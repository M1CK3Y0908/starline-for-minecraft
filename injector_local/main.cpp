// Starline local injector.
//
// The only job is: find a client DLL next to this executable (or in the current
// directory), find the running Minecraft process, and load the DLL into it with
// CreateRemoteThread(LoadLibraryW). No authentication, no network, no UI.
//
//   StarlineLocal.exe                 pick the DLL and the game automatically
//   StarlineLocal.exe --list          list the Java/Minecraft processes
//   StarlineLocal.exe --pid 1234      inject into one pid
//   StarlineLocal.exe --name javaw    inject into a process by name
//   StarlineLocal.exe --dll x.dll     inject that DLL instead of searching
//   StarlineLocal.exe --dry-run       show what would be injected, change nothing
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// small string helpers
// ---------------------------------------------------------------------------
static std::string narrow(const std::wstring &text) {
    if (text.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), (int)text.size(), out.data(), n, nullptr, nullptr);
    return out;
}

static std::wstring widen(const std::string &text) {
    if (text.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), out.data(), n);
    return out;
}

static std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return (char)std::tolower(c); });
    return text;
}

static std::string base_name(const std::string &path) {
    size_t slash = path.find_last_of("\\/");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

static std::string describe_error(const char *operation, DWORD error) {
    LPSTR detail = nullptr;
    DWORD n = FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                 FORMAT_MESSAGE_IGNORE_INSERTS,
                             nullptr, error, 0, (LPSTR)&detail, 0, nullptr);
    std::string text = operation ? operation : "";
    text += ": ";
    if (n && detail) {
        std::string message(detail, n);
        while (!message.empty() && (message.back() == '\r' || message.back() == '\n' || message.back() == ' '))
            message.pop_back();
        text += message;
    } else {
        text += "No further details available.";
    }
    if (detail) LocalFree(detail);
    return text;
}

// ---------------------------------------------------------------------------
// process inspection
// ---------------------------------------------------------------------------
struct Process {
    DWORD pid = 0;
    std::string name;
    std::string title;
    bool is_minecraft = false;
    bool already_loaded = false;
};

static std::string window_title_of(DWORD pid) {
    struct Ctx {
        DWORD pid;
        std::string title;
    } ctx{pid, {}};
    EnumWindows(
        [](HWND window, LPARAM param) -> BOOL {
            auto *c = reinterpret_cast<Ctx *>(param);
            DWORD owner = 0;
            GetWindowThreadProcessId(window, &owner);
            if (owner != c->pid) return TRUE;
            if (!IsWindowVisible(window)) return TRUE;
            int len = GetWindowTextLengthW(window);
            if (len <= 0) return TRUE;
            std::wstring buffer((size_t)len + 1, L'\0');
            int got = GetWindowTextW(window, buffer.data(), len + 1);
            if (got > 0) {
                buffer.resize((size_t)got);
                c->title = narrow(buffer);
                return FALSE;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&ctx));
    return ctx.title;
}

// Module base names mapped in the process; empty when it cannot be queried.
static std::vector<std::string> module_names(DWORD pid) {
    std::vector<std::string> out;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!process) return out;
    HMODULE modules[1024];
    DWORD needed = 0;
    if (EnumProcessModulesEx(process, modules, sizeof modules, &needed, LIST_MODULES_ALL)) {
        DWORD count = needed / sizeof(HMODULE);
        if (count > (DWORD)(sizeof modules / sizeof modules[0]))
            count = (DWORD)(sizeof modules / sizeof modules[0]);
        for (DWORD i = 0; i < count; i++) {
            wchar_t path[MAX_PATH];
            if (GetModuleFileNameExW(process, modules[i], path, MAX_PATH) > 0) {
                out.push_back(narrow(path));
            }
        }
    }
    CloseHandle(process);
    return out;
}

static bool has_lwjgl(DWORD pid) {
    for (const std::string &path : module_names(pid)) {
        if (lower(path).find("lwjgl") != std::string::npos) return true;
    }
    return false;
}

static bool is_library_loaded(DWORD pid, const std::string &library) {
    const std::string wanted = lower(base_name(library));
    if (wanted.empty()) return false;
    for (const std::string &path : module_names(pid)) {
        if (lower(base_name(path)) == wanted) return true;
    }
    return false;
}

static std::string process_image_name(DWORD pid) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return {};
    wchar_t path[1024];
    DWORD size = (DWORD)(sizeof path / sizeof path[0]);
    std::string result;
    if (QueryFullProcessImageNameW(process, 0, path, &size)) {
        result = narrow(std::wstring(path, size));
        result = base_name(result);
    }
    CloseHandle(process);
    return result;
}

static bool is_java_process(const std::string &name) {
    const std::string n = lower(name);
    return n == "java.exe" || n == "javaw.exe" || n == "java" || n == "javaw";
}

static std::vector<Process> list_processes() {
    std::vector<Process> out;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return out;

    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof entry;
    if (Process32FirstW(snapshot, &entry)) {
        do {
            Process process;
            process.pid = entry.th32ProcessID;
            process.name = narrow(entry.szExeFile);
            if (!is_java_process(process.name)) continue;
            process.title = window_title_of(entry.th32ProcessID);
            process.is_minecraft = has_lwjgl(entry.th32ProcessID);
            out.push_back(std::move(process));
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);

    std::sort(out.begin(), out.end(), [](const Process &a, const Process &b) {
        if (a.is_minecraft != b.is_minecraft) return a.is_minecraft;
        if (a.name != b.name) return a.name < b.name;
        return a.pid < b.pid;
    });
    return out;
}

// A DLL must match the target's bitness; the client ships 64-bit.
static bool is_target_32bit(DWORD pid, bool &ok) {
    ok = false;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return false;
    BOOL wow64 = FALSE;
    if (IsWow64Process(process, &wow64)) ok = true;
    CloseHandle(process);
    return wow64 != FALSE;
}

// ---------------------------------------------------------------------------
// DLL search
// ---------------------------------------------------------------------------
struct DllCandidate {
    std::wstring path;
    std::string name;
};

static void collect_dlls(const std::wstring &directory, std::vector<DllCandidate> &out) {
    if (directory.empty()) return;
    std::wstring pattern = directory;
    if (!pattern.empty() && pattern.back() != L'\\' && pattern.back() != L'/') pattern += L'\\';
    pattern += L"*.dll";

    WIN32_FIND_DATAW data{};
    HANDLE find = FindFirstFileW(pattern.c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return;
    do {
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        std::wstring full = directory;
        if (!full.empty() && full.back() != L'\\' && full.back() != L'/') full += L'\\';
        full += data.cFileName;
        const std::string name = narrow(data.cFileName);
        out.push_back({full, name});
    } while (FindNextFileW(find, &data));
    FindClose(find);
}

static std::wstring executable_directory() {
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return {};
    std::wstring full(path, n);
    size_t slash = full.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : full.substr(0, slash);
}

static std::wstring current_directory() {
    wchar_t path[MAX_PATH];
    DWORD n = GetCurrentDirectoryW(MAX_PATH, path);
    if (!n || n >= MAX_PATH) return {};
    return std::wstring(path, n);
}

// The client library, if it is sitting next to the injector or in the working directory.
static bool find_client_dll(const std::wstring &explicit_path, std::wstring &out, std::string &error) {
    if (!explicit_path.empty()) {
        DWORD attributes = GetFileAttributesW(explicit_path.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY)) {
            error = "DLL not found: " + narrow(explicit_path);
            return false;
        }
        out = explicit_path;
        return true;
    }

    std::vector<DllCandidate> candidates;
    const std::wstring exe_dir = executable_directory();
    const std::wstring cwd = current_directory();
    collect_dlls(exe_dir, candidates);
    if (lower(narrow(cwd)) != lower(narrow(exe_dir))) collect_dlls(cwd, candidates);

    if (candidates.empty()) {
        error = "no .dll found next to the injector or in the current directory";
        return false;
    }

    // 1. the expected client name, 2. the only DLL there, 3. refuse to guess.
    for (const DllCandidate &c : candidates) {
        if (lower(c.name) == "starlinenative.dll") {
            out = c.path;
            return true;
        }
    }
    const size_t starline = std::count_if(candidates.begin(), candidates.end(), [](const DllCandidate &c) {
        return lower(c.name).rfind("starline", 0) == 0;
    });
    std::vector<const DllCandidate *> pool;
    if (starline == 1) {
        for (const DllCandidate &c : candidates)
            if (lower(c.name).rfind("starline", 0) == 0) pool.push_back(&c);
    } else if (candidates.size() == 1) {
        pool.push_back(&candidates.front());
    }

    if (pool.size() == 1) {
        out = pool.front()->path;
        return true;
    }

    error = "several DLLs could be the client:";
    for (const DllCandidate &c : candidates) error += "\n  " + c.name;
    error += "\npass --dll <path> to choose one";
    return false;
}

// ---------------------------------------------------------------------------
// target selection
// ---------------------------------------------------------------------------
static bool select_target(const std::string &pid_arg, const std::string &name_arg, Process &out,
                          std::string &error) {
    const std::vector<Process> all = list_processes();

    if (!pid_arg.empty()) {
        char *end = nullptr;
        unsigned long pid = strtoul(pid_arg.c_str(), &end, 10);
        if (!pid || !end || *end) {
            error = "invalid pid '" + pid_arg + "'";
            return false;
        }
        HANDLE alive = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid);
        bool exists = alive != nullptr || GetLastError() == ERROR_ACCESS_DENIED;
        if (alive) CloseHandle(alive);
        if (!exists) {
            error = "no process with pid " + pid_arg;
            return false;
        }
        out.pid = (DWORD)pid;
        out.name = process_image_name((DWORD)pid);
        out.title = window_title_of((DWORD)pid);
        out.is_minecraft = has_lwjgl((DWORD)pid);
        return true;
    }

    if (!name_arg.empty()) {
        const std::string needle = lower(name_arg);
        for (const Process &p : all) {
            if (lower(p.name) == needle || lower(p.title).find(needle) != std::string::npos) {
                out = p;
                return true;
            }
        }
        error = "no Java process matching '" + name_arg + "'";
        return false;
    }

    std::vector<Process> matches;
    for (const Process &p : all) {
        if (p.is_minecraft) matches.push_back(p);
    }
    if (matches.empty()) {
        error = "Minecraft is not running (no java/javaw process has LWJGL loaded)";
        return false;
    }
    // Prefer the instance that owns a visible window; a stale JVM may still have LWJGL mapped.
    for (const Process &p : matches) {
        if (!p.title.empty()) {
            out = p;
            return true;
        }
    }
    if (matches.size() > 1) {
        error = "several Minecraft processes are running; pick one with --pid";
        for (const Process &p : matches) error += "\n  pid " + std::to_string(p.pid) + "  " + p.title;
        return false;
    }
    out = matches.front();
    return true;
}

// ---------------------------------------------------------------------------
// injection
// ---------------------------------------------------------------------------
static bool inject(DWORD pid, const std::wstring &library) {
    const std::string library_text = narrow(library);

    if (is_library_loaded(pid, library_text)) {
        printf("[!] %s is already loaded in pid %lu - nothing to do.\n", base_name(library_text).c_str(),
               (unsigned long)pid);
        return true;
    }

    bool probe_ok = false;
    if (is_target_32bit(pid, probe_ok) && probe_ok) {
        printf("[x] the target is a 32-bit process; an x64 DLL cannot be injected into it.\n");
        return false;
    }

    printf("[*] injecting %s into pid %lu\n", library_text.c_str(), (unsigned long)pid);

    HANDLE process = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION |
                                     PROCESS_VM_WRITE | PROCESS_VM_READ,
                                 FALSE, pid);
    if (!process) {
        const DWORD err = GetLastError();
        printf("[x] %s\n", describe_error("Opening the game process", err).c_str());
        if (err == ERROR_ACCESS_DENIED) printf("[!] run this injector as administrator.\n");
        return false;
    }

    const SIZE_T bytes = (library.size() + 1) * sizeof(wchar_t);
    void *remote = VirtualAllocEx(process, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remote) {
        printf("[x] %s\n", describe_error("Allocating the DLL path in the game", GetLastError()).c_str());
        CloseHandle(process);
        return false;
    }

    bool ok = false;
    bool may_free = true;
    SIZE_T written = 0;
    if (!WriteProcessMemory(process, remote, library.c_str(), bytes, &written) || written != bytes) {
        printf("[x] %s\n", describe_error("Copying the DLL path into the game", GetLastError()).c_str());
    } else {
        HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
        auto load_library = reinterpret_cast<LPTHREAD_START_ROUTINE>(GetProcAddress(kernel, "LoadLibraryW"));
        if (!load_library) {
            printf("[x] %s\n", describe_error("Finding the Windows DLL loader", ERROR_PROC_NOT_FOUND).c_str());
        } else {
            HANDLE thread = CreateRemoteThread(process, nullptr, 0, load_library, remote, 0, nullptr);
            if (!thread) {
                printf("[x] %s\n", describe_error("Starting the DLL loader in the game", GetLastError()).c_str());
            } else {
                DWORD wait_result = WAIT_TIMEOUT;
                const ULONGLONG began = GetTickCount64();
                while (GetTickCount64() - began < 30000) {
                    wait_result = WaitForSingleObject(thread, 150);
                    if (wait_result != WAIT_TIMEOUT) break;
                }
                if (wait_result == WAIT_OBJECT_0) {
                    DWORD exit_code = 0;
                    if (GetExitCodeThread(thread, &exit_code) && exit_code) ok = true;
                    // A worker may unload itself after reporting a failure, so confirm by module list.
                    for (int attempt = 0; attempt < 100 && !ok; attempt++) {
                        if (is_library_loaded(pid, library_text)) {
                            ok = true;
                            break;
                        }
                        Sleep(50);
                    }
                } else {
                    // The loader thread may still be reading the remote path: keep it alive.
                    may_free = false;
                    if (wait_result == WAIT_FAILED)
                        printf("[x] %s\n", describe_error("Waiting for the DLL loader", GetLastError()).c_str());
                    else
                        printf("[!] the game did not finish loading the DLL within 30 seconds.\n");
                }
                CloseHandle(thread);
            }
        }
    }

    if (may_free) VirtualFreeEx(process, remote, 0, MEM_RELEASE);
    CloseHandle(process);
    return ok;
}

// ---------------------------------------------------------------------------
static void print_usage(const char *program) {
    printf(
        "Starline local injector - loads the client DLL into Minecraft.\n\n"
        "  %s                     find the DLL and the game automatically\n"
        "  %s --list              list the Java / Minecraft processes\n"
        "  %s --pid <pid>         inject into one process id\n"
        "  %s --name <text>       inject into a process by name or window title\n"
        "  %s --dll <path>        inject this DLL instead of searching\n"
        "  %s --dry-run           show the chosen DLL and target, change nothing\n"
        "  %s --help              this text\n\n"
        "Without --dll the injector looks for StarlineNative.dll next to itself and\n"
        "in the current directory, then falls back to the only DLL it finds.\n",
        program, program, program, program, program, program, program);
}

int wmain(int argc, wchar_t **argv) {
    SetConsoleOutputCP(CP_UTF8);

    std::string pid_arg, name_arg;
    std::wstring dll_arg;
    bool list_only = false;
    bool dry_run = false;

    for (int i = 1; i < argc; i++) {
        const std::wstring arg = argv[i];
        const std::string a = narrow(arg);
        auto next = [&](std::string &out) -> bool {
            if (i + 1 >= argc) {
                printf("[x] %s needs a value\n", a.c_str());
                return false;
            }
            out = narrow(argv[++i]);
            return true;
        };
        if (arg == L"--help" || arg == L"-h" || arg == L"/?") {
            print_usage(base_name(narrow(argv[0])).c_str());
            return 0;
        } else if (arg == L"--list" || arg == L"-l") {
            list_only = true;
        } else if (arg == L"--dry-run") {
            dry_run = true;
        } else if (arg == L"--pid") {
            if (!next(pid_arg)) return 1;
        } else if (arg == L"--name") {
            if (!next(name_arg)) return 1;
        } else if (arg == L"--dll") {
            std::string value;
            if (!next(value)) return 1;
            dll_arg = widen(value);
        } else {
            printf("[x] unknown option: %s (try --help)\n", a.c_str());
            return 1;
        }
    }

    const std::vector<Process> processes = list_processes();

    if (list_only) {
        if (processes.empty()) {
            printf("no Java process found (Minecraft runs as java.exe/javaw.exe)\n");
            return 0;
        }
        printf("%-8s %-12s %-6s %s\n", "PID", "PROCESS", "GAME", "WINDOW");
        for (const Process &p : processes) {
            printf("%-8lu %-12s %-6s %s\n", (unsigned long)p.pid, p.name.c_str(),
                   p.is_minecraft ? "yes" : "no", p.title.c_str());
        }
        return 0;
    }

    std::wstring library;
    std::string error;
    if (!find_client_dll(dll_arg, library, error)) {
        printf("[x] %s\n", error.c_str());
        return 1;
    }

    Process target;
    if (!select_target(pid_arg, name_arg, target, error)) {
        printf("[x] %s\n", error.c_str());
        if (!processes.empty()) {
            printf("\nrunning Java processes:\n");
            for (const Process &p : processes) {
                printf("  pid %-8lu %-12s %s%s\n", (unsigned long)p.pid, p.name.c_str(), p.title.c_str(),
                       p.is_minecraft ? "  [minecraft]" : "");
            }
        }
        return 1;
    }

    printf("[*] dll    : %s\n", narrow(library).c_str());
    printf("[*] target : pid %lu (%s) %s\n", (unsigned long)target.pid, target.name.c_str(),
           target.title.c_str());
    if (!target.is_minecraft) printf("[!] this process has no LWJGL loaded - is it really the game?\n");

    if (dry_run) {
        printf("[*] dry run: nothing was injected\n");
        return 0;
    }

    if (!inject(target.pid, library)) return 1;

    printf("[+] injected successfully.\n");
    return 0;
}
