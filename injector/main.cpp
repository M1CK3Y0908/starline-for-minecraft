// Starline: the loader's terminal UI and a cross-platform injector.
//
// The page flow, wording, pacing and mascot are reproduced from the reference Java
// launcher (Starline-source/native/launcher.cpp):
//
//   INITIALIZING -> DOWNLOADING UPDATES -> INJECTING -> DONE / ERROR / SKIPPED
//   and, when no target is found, WAITING.
//
// Usage:
//   Starline.exe                             find Minecraft, inject the library beside it
//   Starline.exe <pid|name>               choose the target
//   Starline.exe <pid|name> <library>     inject that library
//   Starline.exe --lib <library>          choose the library only
//   Starline.exe --pid <pid>              choose the target only
//   Starline.exe --list                   list the Java processes
//
// Linux injects with ptrace + the target's own dlopen; Windows uses
// CreateRemoteThread(LoadLibraryW).
#include "inject.hpp"
#include "tui.hpp"
#include "client_auth.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <tlhelp32.h>
#else
#include <limits.h>
#include <unistd.h>
#endif

namespace {

// Set by Ctrl+C. The reference keeps a `cancelled` flag for the same purpose: it stops
// the stage holds, ends the startup wait early and turns the timeout page into STOPPED.
std::atomic<bool> g_cancelled{false};

#ifdef _WIN32
BOOL WINAPI console_control(DWORD event) {
    if (event == CTRL_C_EVENT || event == CTRL_BREAK_EVENT) {
        g_cancelled.store(true);
        return TRUE;
    }
    return FALSE;
}
#else
void install_signal_handler() {
    std::signal(SIGINT, [](int) { g_cancelled.store(true); });
}
#endif

struct Options {
    bool list = false;
    bool help = false;
    bool no_anim = false;
    bool pid_given = false;
    unsigned long pid = 0;
    std::string target;
    std::string library;
    std::string auth_host;
    int auth_port = 0;
    std::string username;
    std::string password;
};

void usage(const char *program) {
    std::cout << "usage: " << program << " [options] [target]\n"
              << "\n"
              << "  target    pid or process name (default: the running Minecraft)\n"
              << "\n"
              << "options:\n"
              << "  -p, --pid <pid>      target a pid\n"
              << "  -n, --name <name>    target a process name\n"
              << "      --user <name>    authentication username\n"
              << "      --pass <pwd>     authentication password\n"
              << "      --host <host>    auth server host (default: 127.0.0.1)\n"
              << "      --port <port>    auth server port (default: 8080)\n"
              << "      --list           list the Java processes and exit\n"
              << "      --no-anim        plain output, no mascot pages\n"
              << "  -h, --help           this text\n";
}

bool parse_options(int argc, char **argv, Options &options, std::string &error) {
    std::vector<std::string> positional;
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        auto value = [&](const char *what) -> bool {
            if (i + 1 >= argc) {
                error = std::string(what) + " needs a value";
                return false;
            }
            return true;
        };

        if (arg == "-h" || arg == "--help") {
            options.help = true;
        } else if (arg == "--list") {
            options.list = true;
        } else if (arg == "--no-anim") {
            options.no_anim = true;
        } else if (arg == "-p" || arg == "--pid") {
            if (!value("--pid")) return false;
            char *end = nullptr;
            options.pid = std::strtoul(argv[++i], &end, 10);
            options.pid_given = true;
            if (!end || *end || !options.pid) {
                error = "invalid pid '" + std::string(argv[i]) + "'";
                return false;
            }
        } else if (arg == "-n" || arg == "--name") {
            if (!value("--name")) return false;
            options.target = argv[++i];
        } else if (arg == "--user") {
            if (!value("--user")) return false;
            options.username = argv[++i];
        } else if (arg == "--pass") {
            if (!value("--pass")) return false;
            options.password = argv[++i];
        } else if (arg == "--host") {
            if (!value("--host")) return false;
            options.auth_host = argv[++i];
        } else if (arg == "--port") {
            if (!value("--port")) return false;
            options.auth_port = std::atoi(argv[++i]);
        } else if (!arg.empty() && arg[0] == '-') {
            error = "unknown option '" + arg + "'";
            return false;
        } else {
            positional.push_back(arg);
        }
    }

    // Positional argument defines the target process or window
    for (const std::string &item : positional) {
        if (options.target.empty()) options.target = item;
    }
    return true;
}

std::string base_name(const std::string &path) {
    size_t slash = path.find_last_of("\\/");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

void sleep_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

// The reference refuses to inject into a process with no threads at all and reports it
// in exactly this wording. A healthy JVM always has one, so this only trips on a
// process that is exiting or was never a JVM.
bool has_thread(unsigned long pid) {
#ifdef _WIN32
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (!snapshot || snapshot == INVALID_HANDLE_VALUE) return true;   // cannot tell: do not block
    THREADENTRY32 entry{};
    entry.dwSize = sizeof entry;
    bool found = false;
    if (Thread32First(snapshot, &entry)) {
        do {
            if (entry.th32OwnerProcessID == (DWORD)pid) {
                found = true;
                break;
            }
        } while (Thread32Next(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return found;
#else
    // /proc/<pid>/task lists the threads; an empty directory means none.
    std::error_code ec;
    std::filesystem::directory_iterator it("/proc/" + std::to_string(pid) + "/task", ec);
    return !ec && it != std::filesystem::directory_iterator();
#endif
}

void print_list(const std::vector<Injector::Process> &processes) {    // On Windows every Java application is java.exe/javaw.exe, so the name alone cannot
    // tell the game from a launcher; the GAME column is the one that matters.
    std::cout << "   PID  GAME  NAME                 WINDOW\n";
    for (const auto &process : processes) {
        std::string detail = process.command_line.empty() ? process.window_title : process.command_line;
        if (detail.size() > 80) detail = detail.substr(0, 77) + "...";
        std::cout << std::setw(6) << process.pid << "  " << (process.is_minecraft ? " yes " : "  -  ") << "  "
                  << std::setw(20) << std::left << process.name << " " << detail << "\n";
    }
    bool any_game = false;
    for (const auto &process : processes) any_game = any_game || process.is_minecraft;
    if (!any_game)
        std::cout << "\n" << "No process has LWJGL loaded: Minecraft is not running, or it is still starting.\n";
}

// ---- startup status, read from the client's own log ----
// A DLL can load into the game and still fail to bootstrap, so the outcome is taken
// from the lines the native client writes to %TEMP%\starline.log instead of from the
// injection call alone. The markers are the client's own, from its source:
//   hook_installer.cpp      "classhooks: installed, hook stays enabled, first_error=%d"
//                           "classhooks: install called with bad jvm=%p"
//   init.cpp                "Initialization failed: %u"
//   hooks.cpp               "GUI setup failed (no NanoVG context)" / "(font load)"
//   java_natives_frame.cpp  "unload: starting unload thread"
// The reference launcher's "FINAL STATUS:" lines belong to the Java client and are
// never written here, so they are not matched.
enum class StartupStatus { Waiting, Running, AlreadyRunning, Failed, Reloaded };

StartupStatus status_from_line(const std::string &line) {
    // A deliberate unload is a clean end rather than a failure, and it happens after a
    // successful start, so it is reported separately.
    if (line.find("unload: starting unload thread") != std::string::npos) return StartupStatus::Reloaded;
    if (line.find("Initialization failed:") != std::string::npos ||
        line.find("classhooks: install called with bad jvm") != std::string::npos ||
        line.find("GUI setup failed") != std::string::npos)
        return StartupStatus::Failed;
    // Hooks staying enabled with no error is the point where the client is actually
    // live: every line before it can still be rolled back.
    if (line.find("classhooks: installed, hook stays enabled") != std::string::npos) return StartupStatus::Running;
    return StartupStatus::Waiting;
}

// Polls the log for the final status, with the mascot still walking. Returns true only
// when the client confirmed it started. `process_closed` is set when the game exits
// before any status arrived, which the reference reports on its own page.
bool wait_for_startup(Tui::Screen &screen, unsigned long pid, const std::string &library,
                      StartupStatus &status, bool &process_closed, std::streamoff start_offset) {
    process_closed = false;
    const std::string path = Injector::NativeLogPathFor(pid);
    // Only lines written after the injection count. The log is shared by every process
    // that ever loaded the client, so an older "classhooks: installed" line from a
    // previous session would otherwise be read as this injection's success.
    std::streamoff offset = start_offset;
    std::string pending;
    status = StartupStatus::Waiting;
    auto began = std::chrono::steady_clock::now();

    auto consume = [&](const std::string &line) {
        StartupStatus next = status_from_line(line);
        if (next == StartupStatus::Waiting) return;
        // A failure is final: a later "installed" line cannot undo it. A success is kept
        // unless a failure already arrived, so the first real verdict wins.
        if (status == StartupStatus::Waiting) status = next;
        else if (next == StartupStatus::Failed) status = next;
    };

    // The DLL is already mapped when this function starts. Give the client a short
    // window to publish its detailed startup result, then use the module map as the
    // fallback. This prevents a stale or unavailable shared log from leaving the
    // injector in "Injecting" forever.
    std::chrono::steady_clock::time_point settled_at{};
    bool have_settled_at = false;

    while (!g_cancelled.load() && std::chrono::steady_clock::now() - began < std::chrono::seconds(15)) {
        {
            std::ifstream in(path, std::ios::binary);
            if (in) {
                in.seekg(0, std::ios::end);
                std::streamoff size = in.tellg();
                if (size >= 0 && size < offset) {        // the log was recreated
                    offset = 0;
                    pending.clear();
                    status = StartupStatus::Waiting;
                    have_settled_at = false;
                }
                in.seekg(offset, std::ios::beg);
                std::string chunk((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                offset += (std::streamoff)chunk.size();
                pending += chunk;
                size_t newline;
                while ((newline = pending.find('\n')) != std::string::npos) {
                    std::string line = pending.substr(0, newline + 1);
                    pending.erase(0, newline + 1);
                    if (line.compare(0, 3, "\xef\xbb\xbf") == 0) line.erase(0, 3);   // BOM
                    consume(line);
                }
            }
        }

        if (status != StartupStatus::Waiting) {
            if (!have_settled_at) {
                have_settled_at = true;
                settled_at = std::chrono::steady_clock::now();
            }
            // The client writes several lines around startup, and a failure can follow
            // the success line, so a verdict is held for half a second to let the rest
            // of the burst arrive before the page is drawn.
            if (std::chrono::steady_clock::now() - settled_at >= std::chrono::milliseconds(500)) break;
        } else if (!has_thread(pid)) {
            // The game went away before saying anything: reported on its own page rather
            // than waiting out the full timeout.
            process_closed = true;
            break;
        }
        if (screen.Animated()) screen.RepaintMascot();
        sleep_ms(150);
    }
    if (!pending.empty()) consume(pending);
    if (status == StartupStatus::Waiting && Injector::IsLibraryLoaded(pid, library))
        status = StartupStatus::Running;
    return status == StartupStatus::Running || status == StartupStatus::Reloaded;
}
// Page shown once the log reports an outcome.
void report_status(Tui::Screen &screen, StartupStatus status) {
    screen.NewPage();
    switch (status) {
    case StartupStatus::Running:
    case StartupStatus::Reloaded:
        screen.Section("DONE");
        screen.Emit(Tui::green(), "loaded successfully.");
        break;
    case StartupStatus::AlreadyRunning:
        screen.Section("SKIPPED");
        screen.Emit(Tui::yellow(), "Starline is already active in this game.");
        screen.Emit(Tui::white(), "Unload it from the Starline menu, then run Starline again.");
        break;
    case StartupStatus::Failed:
        screen.SetFailed(true);
        screen.NewPage();
        screen.Section("ERROR", Tui::errorRed());
        screen.Emit(Tui::white(), "Starline could not finish starting.");
        screen.SupportNote();
        break;
    default:
        break;
    }
    // This page ends the run, so nothing repaints afterwards and the buffer would
    // never reach the console.
    screen.FlushPage();
}

// The DOWNLOADING UPDATES page: connects to Starline auth server, verifies credentials and license,
// downloads client DLL from the cloud, and manages the TUI status updates.
bool download_updates_page(Tui::Screen &screen, const StarlineAuth::AuthConfig &authConfig,
                           std::string &library_path, std::string &session_token, std::string &error) {
    screen.NewPage();
    screen.Section("DOWNLOADING UPDATES");

    screen.Emit(Tui::white(), "Connecting to Starline Authentication Server...");
    screen.RepaintMascot();

    StarlineAuth::AuthResult auth = StarlineAuth::Authenticate(authConfig);
    if (!auth.success) {
        error = auth.error_message;
        return false;
    }
    session_token = auth.session_token;
#ifdef _WIN32
    {
        char tempPath[MAX_PATH];
        DWORD len = GetTempPathA(MAX_PATH, tempPath);
        if (len > 0 && len < MAX_PATH) {
            std::string path = std::string(tempPath) + "starline_session.ini";
            std::ofstream out(path, std::ios::trunc);
            if (out) {
                out << "[session]\n";
                out << "host=" << authConfig.host << "\n";
                out << "port=" << authConfig.port << "\n";
                out << "token=" << session_token << "\n";
                out << "username=" << auth.username << "\n";
            }
        }
    }
#endif

    std::string auth_info = "OK (" + auth.username + ")";
    screen.PlainDetail("Auth", auth_info.c_str(), Tui::green());
    screen.RepaintMascot();

    screen.Emit(Tui::white(), "Downloading client module from cloud...");
    screen.RepaintMascot();

    std::string downloaded_dll;
    if (!StarlineAuth::DownloadClientDll(authConfig, auth.session_token, downloaded_dll, error)) {
        return false;
    }

    library_path = downloaded_dll;
    screen.PlainDetail("Client", "Done", Tui::white());
    screen.HoldStage(0.8);
    return true;
}

}  // namespace

int main(int argc, char **argv) {
    Options options;
    std::string error;
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    SetConsoleCtrlHandler(console_control, TRUE);
#else
    install_signal_handler();
#endif
    if (!parse_options(argc, argv, options, error)) {
        std::cerr << "Starline: " << error << "\n\n";
        usage(argv[0]);
        return 1;
    }
    if (options.help) {
        usage(argv[0]);
        return 0;
    }

    if (options.list) {
        print_list(Injector::ListProcesses());
        return 0;
    }

    struct HeartbeatGuard {
        ~HeartbeatGuard() { StarlineAuth::StopHeartbeat(); }
    } heartbeat_guard;

    StarlineAuth::AuthConfig authConfig;
    if (!options.auth_host.empty()) authConfig.host = options.auth_host;
    if (options.auth_port > 0) authConfig.port = options.auth_port;
    if (!options.username.empty()) authConfig.username = options.username;
    if (!options.password.empty()) authConfig.password = options.password;

    std::string auth_err;
    if (!StarlineAuth::LoadOrPromptCredentials(authConfig, true, auth_err)) {
        std::cerr << "Starline: " << auth_err << "\n";
        return 1;
    }

    const bool interactive = Tui::EnableAnsi() && Tui::StdoutIsTty() && !options.no_anim;
    Tui::Screen screen(interactive);

    // ---- find the target, before the run takes over the screen ----
    Injector::Process target;
    bool found = false;
    if (options.pid_given) {
        found = Injector::FindTarget(std::to_string(options.pid), target, error);
        if (found) target.pid = options.pid;
    } else if (!options.target.empty()) {
        found = Injector::FindTarget(options.target, target, error);
    } else {
        found = Injector::FindMinecraft(target, error);
    }

    auto fail_page = [&](const char *heading, const std::string &line1, const std::string &line2 = {},
                         bool support = true) {
        if (interactive) {
            screen.EnterScreen();
            screen.SetFailed(true);
            screen.NewPage();
            screen.Section(heading, Tui::errorRed());
            screen.Emit(Tui::white(), line1);
            if (!line2.empty()) screen.Emit(Tui::white(), line2);
            if (support) screen.SupportNote();
            screen.FlushPage();
            screen.WaitForDismissal();
        } else {
            std::cerr << "Starline: " << line1;
            if (!line2.empty()) std::cerr << " " << line2;
            std::cerr << "\n";
        }
    };

    if (!found) {
        // The reference has two separate outcomes here: nothing found shows WAITING,
        // while more than one candidate means the target is ambiguous and it shows an
        // ERROR that tells the user to close the others. A name or pid was given
        // explicitly, so the reason is reported as-is instead.
        bool ambiguous = options.target.empty() && !options.pid_given && Injector::CountMinecraftCandidates() > 1;
        if (interactive) {
            screen.EnterScreen();
            screen.SetFailed(true);
            screen.NewPage();
            if (ambiguous) {
                screen.Section("ERROR", Tui::errorRed());
                screen.Emit(Tui::white(), error.c_str());
                screen.Emit(Tui::white(), "Close the other Java applications and run Starline again.");
            } else {
                // One line instead of the reference's two: the same fact said twice was
                // the bulk of this page, and the heading already says it is waiting. The
                // underlying reason is kept as a dim detail, since it is the only thing
                // that distinguishes "not started" from "started but no LWJGL yet".
                screen.Section("WAITING");
                screen.Emit(Tui::white(), "Minecraft 1.8.9 is not running.");
                if (!error.empty()) screen.Detail("Reason", error, Tui::dim());
            }
            screen.FlushPage();
            screen.WaitForDismissal();
        } else {
            std::cerr << "Starline: " << error << "\n" << Injector::EnvironmentHint() << "\n";
        }
        return 1;
    }

    // A name cannot confirm the game: every Java application is java.exe/javaw.exe, so a
    // launcher window would pass a name test. Only LWJGL loaded in the process proves it.
    if (!target.is_minecraft) {
        std::string name = target.name.empty() ? std::to_string(target.pid) : target.name;
        std::string line1 = std::string("This is not Minecraft: ") + name +
                            " has no LWJGL loaded.";
        std::string line2 = "Inject into the game process itself, not a launcher.";
        if (!target.window_title.empty())
            line1 += std::string(" Window title: ") + target.window_title;
        fail_page("ERROR", line1, line2, false);
        return 1;
    }

    std::string session_token;
    std::string update_err;

    // ---- INITIALIZING flash, then the download page, then INJECTING ----
    if (interactive) {
        screen.EnterScreen();
        screen.NewPage();
        screen.Section("INITIALIZING");
        screen.FlashStage(350);
        if (!download_updates_page(screen, authConfig, options.library, session_token, update_err)) {
            screen.SetFailed(true);
            screen.NewPage();
            screen.Section("AUTH ERROR", Tui::errorRed());
            screen.Emit(Tui::white(), update_err);
            screen.SupportNote();
            screen.FlushPage();
            screen.WaitForDismissal();
            return 1;
        }
    } else {
        std::cout << "Authenticating with Starline Server (" << authConfig.host << ":" << authConfig.port << ")...\n";
        StarlineAuth::AuthResult auth = StarlineAuth::Authenticate(authConfig);
        if (!auth.success) {
            std::cerr << "Starline Auth Error: " << auth.error_message << "\n";
            return 1;
        }
        session_token = auth.session_token;
#ifdef _WIN32
    {
        char tempPath[MAX_PATH];
        DWORD len = GetTempPathA(MAX_PATH, tempPath);
        if (len > 0 && len < MAX_PATH) {
            std::string path = std::string(tempPath) + "starline_session.ini";
            std::ofstream out(path, std::ios::trunc);
            if (out) {
                out << "[session]\n";
                out << "host=" << authConfig.host << "\n";
                out << "port=" << authConfig.port << "\n";
                out << "token=" << session_token << "\n";
                out << "username=" << auth.username << "\n";
            }
        }
    }
#endif
        std::cout << "Auth successful! User: " << auth.username << ", Expiration: " << auth.expires_at << "\n";
        std::cout << "Downloading client library from cloud...\n";
        if (!StarlineAuth::DownloadClientDll(authConfig, session_token, options.library, update_err)) {
            std::cerr << "Download DLL Error: " << update_err << "\n";
            return 1;
        }
        std::cout << "Cloud library downloaded to: " << options.library << "\n";
        std::cout << "Injecting into pid " << target.pid << "...\n";
    }

    if (!session_token.empty()) {
        StarlineAuth::StartHeartbeat(authConfig, session_token);
    }

    if (interactive) {
        screen.NewPage();
        screen.Section("INJECTING");
        screen.Emit(Tui::white(), "Injecting into Minecraft...");
        // The status line has to be readable before the work starts: injection is fast
        // enough that the page would otherwise be replaced almost immediately.
        screen.HoldStage(2.0);
    }

    if (!has_thread(target.pid)) {
        fail_page("ERROR",
                  "Main thread not found. You are likely injecting into an incompatible Minecraft version.",
                  std::string(), false);
        return 1;
    }

    std::string last_log;
    std::mutex log_mutex;
    std::atomic<bool> done{false};
    std::atomic<bool> injected{false};

    // The log is shared, so the position is taken before the injection starts and only
    // what is appended afterwards is read as this run's outcome.
    std::streamoff log_start = Injector::NativeLogSize(target.pid);

    std::thread worker([&]() {
        bool ok = Injector::Inject(target.pid, options.library, [&](const std::string &line) {
            std::lock_guard<std::mutex> lock(log_mutex);
            last_log = line;
        });
        injected.store(ok);
        done.store(true);
    });

    if (interactive) {
        // Keep the mascot walking while the worker runs.
        while (!done.load()) {
            screen.RepaintMascot();
            sleep_ms(150);
        }
    }
    worker.join();

    if (!injected.load()) {
        std::string detail;
        {
            std::lock_guard<std::mutex> lock(log_mutex);
            detail = last_log;
        }
        fail_page("ERROR", detail.empty() ? std::string("Injection failed.") : detail,
                  Injector::EnvironmentHint());
        return 1;
    }

    // ---- confirm through the client's own log, as the reference does ----
    if (interactive) {
        StartupStatus status = StartupStatus::Waiting;
        bool process_closed = false;
        bool confirmed = wait_for_startup(screen, target.pid, options.library, status, process_closed, log_start);

        if (confirmed) {
            // The dog holds a still frame now that the outcome is known, and the
            // countdown rewrites the success line in place for five seconds.
            screen.SetWalking(false);
            screen.NewPage();
            screen.Section("DONE");
            screen.Emit(Tui::green(), "loaded successfully.");
            screen.CountdownClose(5, "loaded successfully.", true);
            return 0;
        }

        if (process_closed) {
            screen.SetFailed(true);
            screen.NewPage();
            screen.Section("ERROR", Tui::errorRed());
            screen.Emit(Tui::white(), "The selected game process closed before startup finished.");
            screen.SupportNote();
            screen.FlushPage();
            screen.WaitForDismissal();
            return 1;
        }

        if (status == StartupStatus::AlreadyRunning) {
            report_status(screen, status);
            screen.WaitForDismissal();
            return 2;
        }
        if (status == StartupStatus::Failed) {
            report_status(screen, status);
            screen.WaitForDismissal();
            return 1;
        }

        // No status line ever arrived: the reference shows STOPPED when the user
        // interrupted and TIMEOUT when the wait simply ran out, and keeps the log path
        // on screen so the reason can still be found.
        screen.SetFailed(true);
        screen.NewPage();
        if (g_cancelled.load()) {
            screen.Section("STOPPED");
            screen.Emit(Tui::yellow(), "Stopped waiting. Startup was not confirmed.");
        } else {
            screen.Section("TIMEOUT", Tui::yellow());
            screen.Emit(Tui::yellow(), "Starline never confirmed it finished starting.");
        }
        screen.Detail("Keep the log", Injector::NativeLogPathFor(target.pid), Tui::dim());
        screen.FlushPage();
        screen.WaitForDismissal();
        return 1;
    }

    std::cout << "Injected successfully into pid " << target.pid << ".\n";
    return 0;
}
