// Starline Loader — Modern Insomnia-style C++ ImGui + DirectX 11 standalone single-exe injector.
// Features live multi-instance Minecraft detection, auto-inject arming, real-time stage progress,
// live license & server version status, HWID profile with 2-click safety unbind, and smooth transitions.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <d3d11.h>
#include <objbase.h>
#include <gdiplus.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#define IMGUI_DEFINE_MATH_OPERATORS
#include "imgui.h"
#include "imgui_internal.h"
#include "backends/imgui_impl_win32.h"
#include "backends/imgui_impl_dx11.h"

#include "insomnia_style.hpp"
#include "starline_net.hpp"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "ole32.lib")

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {

constexpr int kWinW = 388;
constexpr int kWinH = 362;

// DirectX 11 state
ID3D11Device *g_pd3dDevice = nullptr;
ID3D11DeviceContext *g_pd3dDeviceContext = nullptr;
IDXGISwapChain *g_pSwapChain = nullptr;
ID3D11RenderTargetView *g_mainRenderTargetView = nullptr;
HWND g_hwnd = nullptr;

// Avatar DX11 texture
ID3D11ShaderResourceView *g_avatarSrv = nullptr;

void ReleaseAvatarTexture() {
    if (g_avatarSrv) {
        g_avatarSrv->Release();
        g_avatarSrv = nullptr;
    }
}

void UploadAvatarTexture(const starline::AvatarImage &img) {
    ReleaseAvatarTexture();
    if (!g_pd3dDevice || !img.valid()) return;

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = (UINT)img.width;
    desc.Height = (UINT)img.height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA init{};
    init.pSysMem = img.rgba.data();
    init.SysMemPitch = (UINT)(img.width * 4);

    ID3D11Texture2D *tex = nullptr;
    if (FAILED(g_pd3dDevice->CreateTexture2D(&desc, &init, &tex)) || !tex) return;

    D3D11_SHADER_RESOURCE_VIEW_DESC srv_desc{};
    srv_desc.Format = desc.Format;
    srv_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srv_desc.Texture2D.MipLevels = 1;
    g_pd3dDevice->CreateShaderResourceView(tex, &srv_desc, &g_avatarSrv);
    tex->Release();
}

void CreateRenderTarget() {
    ID3D11Texture2D *pBackBuffer = nullptr;
    if (SUCCEEDED(g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBackBuffer))) && pBackBuffer) {
        g_pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &g_mainRenderTargetView);
        pBackBuffer->Release();
    }
}

void CleanupRenderTarget() {
    if (g_mainRenderTargetView) {
        g_mainRenderTargetView->Release();
        g_mainRenderTargetView = nullptr;
    }
}

bool CreateDeviceD3D(HWND hWnd) {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Width = 0;
    sd.BufferDesc.Height = 0;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hWnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    D3D_FEATURE_LEVEL fl;
    const D3D_FEATURE_LEVEL levels[2] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
                                               levels, 2, D3D11_SDK_VERSION, &sd,
                                               &g_pSwapChain, &g_pd3dDevice, &fl, &g_pd3dDeviceContext);
    if (FAILED(hr)) {
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0,
                                           levels, 2, D3D11_SDK_VERSION, &sd,
                                           &g_pSwapChain, &g_pd3dDevice, &fl, &g_pd3dDeviceContext);
        if (FAILED(hr)) return false;
    }
    CreateRenderTarget();
    return true;
}

void CleanupDeviceD3D() {
    ReleaseAvatarTexture();
    CleanupRenderTarget();
    if (g_pSwapChain) { g_pSwapChain->Release(); g_pSwapChain = nullptr; }
    if (g_pd3dDeviceContext) { g_pd3dDeviceContext->Release(); g_pd3dDeviceContext = nullptr; }
    if (g_pd3dDevice) { g_pd3dDevice->Release(); g_pd3dDevice = nullptr; }
}

struct App {
    std::mutex mtx;
    std::atomic<bool> quitting{false};
    std::atomic<bool> scan_now{false};

    // Views & tabs
    int view = 0;       // 0 = auth, 1 = main
    int auth_tab = 0;   // 0 = login, 1 = register, 2 = hwid
    int main_tab = 0;   // 0 = launch, 1 = account

    // Smooth UI animations
    float open_alpha = 0.0f;
    float content_alpha = 1.0f;
    float content_slide = 0.0f;
    float auth_ul_x = 0.0f, auth_ul_w = 0.0f;
    bool  auth_ul_init = false;
    float main_ul_x = 0.0f, main_ul_w = 0.0f;
    bool  main_ul_init = false;
    float anim_progress = 0.0f;
    float ui_time = 0.0f;

    // Form buffers
    char login_user[64] = "";
    char login_pass[64] = "";
    bool remember_token = true;
    bool show_login_pass = false;

    char reg_user[64] = "";
    char reg_pass[64] = "";
    char reg_confirm[64] = "";

    char rh_user[64] = "";
    char rh_pass[64] = "";

    char card_key[128] = "";
    char new_pass[64] = "";

    // Server handshake info
    starline::HandshakeInfo handshake;
    bool handshake_done = false;

    // Session state
    std::string session_token;
    std::string jwt_token;
    std::string username;
    std::string cached_password;
    std::string hwid_cached;
    std::string sub_remaining;
    bool sub_active = false;
    starline::HwidProfile hwid_profile;

    // Live Minecraft process detection + modern workflow state
    std::vector<starline::McProcess> mc_procs;
    int selected_proc = 0;
    starline::LoaderPrefs prefs;
    bool auto_inject_armed = false;
    DWORD last_auto_injected_pid = 0;
    ULONGLONG proc_first_seen_tick = 0;
    DWORD proc_first_seen_pid = 0;

    // 2-click safety confirmation for HWID unbind
    float unbind_confirm_timer = 0.0f;

    // Pending avatar texture upload -> main thread
    bool avatar_dirty = false;
    starline::AvatarImage pending_avatar;

    // Busy flags
    bool busy_auth = false;
    bool busy_card = false;
    bool busy_hwid = false;
    bool busy_pass = false;
    bool busy_avatar = false;
    bool is_injecting = false;
    int  target_progress = 0;
    std::string inject_stage;

    // Smooth fading toast feedback
    std::string toast_msg;
    bool  toast_err = false;
    float toast_timer = 0.0f;
    float toast_alpha = 0.0f;
};

App g_app;
ImFont *g_font_regular = nullptr;
ImFont *g_font_title   = nullptr;
ImFont *g_font_small   = nullptr;

void ShowToast(const std::string &msg, bool err, float ttl = 3.8f) {
    std::lock_guard<std::mutex> lk(g_app.mtx);
    g_app.toast_msg = msg;
    g_app.toast_err = err;
    g_app.toast_timer = ttl;
}

void TriggerTransition() {
    g_app.content_alpha = 0.0f;
    g_app.content_slide = 6.0f;
}

void StartHandshake() {
    std::thread([]() {
        starline::HandshakeInfo info;
        starline::ApiHandshake(info);
        std::lock_guard<std::mutex> lk(g_app.mtx);
        g_app.handshake = std::move(info);
        g_app.handshake_done = true;
    }).detach();
}

void StartLoadAvatar(const std::string &username) {
    std::thread([username]() {
        starline::AvatarImage img;
        if (starline::LoadAvatarForUser(username, img)) {
            std::lock_guard<std::mutex> lk(g_app.mtx);
            g_app.pending_avatar = std::move(img);
            g_app.avatar_dirty = true;
        }
    }).detach();
}

void StartRefreshHwidProfile() {
    std::string jwt;
    {
        std::lock_guard<std::mutex> lk(g_app.mtx);
        jwt = g_app.jwt_token;
    }
    if (jwt.empty()) return;
    std::thread([jwt]() {
        starline::HwidProfile prof;
        if (starline::ApiGetHwidProfile(jwt, prof)) {
            std::lock_guard<std::mutex> lk(g_app.mtx);
            g_app.hwid_profile = std::move(prof);
        }
    }).detach();
}

void StartLogin(const std::string &user, const std::string &pass, bool save_pref) {
    if (user.empty() || pass.empty()) {
        ShowToast("enter username and password", true);
        return;
    }
    {
        std::lock_guard<std::mutex> lk(g_app.mtx);
        if (g_app.busy_auth) return;
        g_app.busy_auth = true;
    }

    std::thread([user, pass, save_pref]() {
        std::string hwid = starline::GetHardwareId();
        starline::AuthResp resp;
        starline::ApiAuth(user, pass, hwid, resp);

        if (resp.ok) {
            if (save_pref) {
                std::string tok = starline::EncodeCredentialToken(user, pass);
                if (!tok.empty()) starline::SaveCredentialToken(tok);
            } else {
                starline::ClearCredentialToken();
            }
            starline::WriteSessionFiles(resp.session_token, resp.username);

            std::string rem;
            bool active = starline::FormatRemainingTime(resp.expires_at, rem);
            {
                std::lock_guard<std::mutex> lk(g_app.mtx);
                g_app.busy_auth = false;
                g_app.session_token = resp.session_token;
                g_app.jwt_token = resp.jwt_token;
                g_app.username = resp.username;
                g_app.cached_password = pass;
                g_app.hwid_cached = hwid;
                g_app.sub_active = active;
                g_app.sub_remaining = rem;
                g_app.view = 1;
                g_app.main_tab = 0;
                g_app.main_ul_init = false;
                g_app.last_auto_injected_pid = 0;
                g_app.auto_inject_armed = g_app.prefs.auto_inject && active;
                g_app.content_alpha = 0.0f;
                g_app.content_slide = 8.0f;
                g_app.toast_timer = 0.0f;
                g_app.toast_msg.clear();
            }
            g_app.scan_now.store(true);
            StartLoadAvatar(resp.username);
            StartRefreshHwidProfile();
        } else {
            std::lock_guard<std::mutex> lk(g_app.mtx);
            g_app.busy_auth = false;
            g_app.toast_msg = resp.error;
            g_app.toast_err = true;
            g_app.toast_timer = 4.8f;
        }
    }).detach();
}

void StartRegister(const std::string &user, const std::string &pass, const std::string &confirm) {
    if (user.size() < 3 || user.size() > 16) {
        ShowToast("username must be 3-16 chars", true);
        return;
    }
    if (pass.size() < 6 || pass.size() > 32) {
        ShowToast("password must be 6-32 chars", true);
        return;
    }
    if (pass != confirm) {
        ShowToast("passwords do not match", true);
        return;
    }
    {
        std::lock_guard<std::mutex> lk(g_app.mtx);
        if (g_app.busy_auth) return;
        g_app.busy_auth = true;
    }

    std::thread([user, pass]() {
        std::string err;
        bool ok = starline::ApiRegister(user, pass, err);
        std::lock_guard<std::mutex> lk(g_app.mtx);
        g_app.busy_auth = false;
        if (ok) {
            strncpy_s(g_app.login_user, sizeof(g_app.login_user), user.c_str(), _TRUNCATE);
            strncpy_s(g_app.login_pass, sizeof(g_app.login_pass), pass.c_str(), _TRUNCATE);
            g_app.reg_user[0] = g_app.reg_pass[0] = g_app.reg_confirm[0] = '\0';
            g_app.auth_tab = 0;
            g_app.toast_msg = "account registered — ready to login";
            g_app.toast_err = false;
            g_app.toast_timer = 3.5f;
            g_app.content_alpha = 0.0f;
            g_app.content_slide = 6.0f;
        } else {
            g_app.toast_msg = err;
            g_app.toast_err = true;
            g_app.toast_timer = 4.8f;
        }
    }).detach();
}

void StartResetHwid(const std::string &user, const std::string &pass, bool from_auth) {
    if (user.empty() || pass.empty()) {
        ShowToast(from_auth ? "enter username and password" : "re-login required", true);
        return;
    }
    std::string cached_jwt;
    {
        std::lock_guard<std::mutex> lk(g_app.mtx);
        if (g_app.busy_hwid) return;
        g_app.busy_hwid = true;
        g_app.unbind_confirm_timer = 0.0f;
        cached_jwt = from_auth ? "" : g_app.jwt_token;
    }

    std::thread([user, pass, cached_jwt, from_auth]() mutable {
        std::string msg, err;
        bool ok = starline::ApiResetHwid(user, pass, cached_jwt, msg, err);
        {
            std::lock_guard<std::mutex> lk(g_app.mtx);
            g_app.busy_hwid = false;
            if (!from_auth && !cached_jwt.empty()) g_app.jwt_token = cached_jwt;
            g_app.toast_msg = ok ? (msg.empty() ? "hwid unbound" : msg) : err;
            g_app.toast_err = !ok;
            g_app.toast_timer = 4.2f;
        }
        if (ok && !from_auth) StartRefreshHwidProfile();
    }).detach();
}

void StartCardActivate(const std::string &key) {
    if (key.empty()) {
        ShowToast("enter license key", true);
        return;
    }
    std::string tok;
    {
        std::lock_guard<std::mutex> lk(g_app.mtx);
        if (g_app.busy_card) return;
        g_app.busy_card = true;
        tok = g_app.session_token;
    }

    std::thread([tok, key]() {
        std::string exp, err;
        bool ok = starline::ApiCardActivate(tok, key, exp, err);
        std::lock_guard<std::mutex> lk(g_app.mtx);
        g_app.busy_card = false;
        if (ok) {
            if (!exp.empty()) {
                std::string rem;
                g_app.sub_active = starline::FormatRemainingTime(exp, rem);
                g_app.sub_remaining = rem;
            } else {
                g_app.sub_active = true;
                g_app.sub_remaining = "active";
            }
            g_app.card_key[0] = '\0';
            g_app.toast_msg = "license activated";
            g_app.toast_err = false;
            g_app.toast_timer = 3.5f;
        } else {
            g_app.toast_msg = err;
            g_app.toast_err = true;
            g_app.toast_timer = 4.5f;
        }
    }).detach();
}

void StartChangePassword(const std::string &new_p) {
    if (new_p.size() < 6 || new_p.size() > 32) {
        ShowToast("password must be 6-32 chars", true);
        return;
    }
    std::string tok, old_p, uname;
    bool save_tok = false;
    {
        std::lock_guard<std::mutex> lk(g_app.mtx);
        if (g_app.busy_pass) return;
        g_app.busy_pass = true;
        tok = g_app.session_token;
        old_p = g_app.cached_password;
        uname = g_app.username;
        save_tok = g_app.remember_token;
    }

    std::thread([tok, old_p, new_p, uname, save_tok]() {
        std::string err;
        bool ok = starline::ApiChangePassword(tok, old_p, new_p, err);
        std::lock_guard<std::mutex> lk(g_app.mtx);
        g_app.busy_pass = false;
        if (ok) {
            g_app.cached_password = new_p;
            g_app.new_pass[0] = '\0';
            if (save_tok && !uname.empty()) {
                std::string enc = starline::EncodeCredentialToken(uname, new_p);
                if (!enc.empty()) starline::SaveCredentialToken(enc);
            }
            g_app.toast_msg = "password updated";
            g_app.toast_err = false;
            g_app.toast_timer = 3.5f;
        } else {
            g_app.toast_msg = err;
            g_app.toast_err = true;
            g_app.toast_timer = 4.5f;
        }
    }).detach();
}

void StartAvatarUpload() {
    std::wstring picked;
    if (!starline::OpenAvatarFileDialog(g_hwnd, picked)) return;

    std::string uname, tok;
    {
        std::lock_guard<std::mutex> lk(g_app.mtx);
        if (g_app.busy_avatar) return;
        g_app.busy_avatar = true;
        uname = g_app.username;
        tok = g_app.session_token;
    }

    std::thread([uname, tok, picked]() {
        starline::AvatarImage img;
        std::string err;
        bool ok = starline::UploadAndSaveAvatar(uname, tok, picked, img, err);
        std::lock_guard<std::mutex> lk(g_app.mtx);
        g_app.busy_avatar = false;
        if (ok) {
            g_app.pending_avatar = std::move(img);
            g_app.avatar_dirty = true;
            g_app.toast_msg = "avatar updated";
            g_app.toast_err = false;
            g_app.toast_timer = 3.0f;
        } else {
            g_app.toast_msg = err;
            g_app.toast_err = true;
            g_app.toast_timer = 4.5f;
        }
    }).detach();
}

void StartInjectPid(DWORD target_pid) {
    std::string tok, uname;
    bool sub_ok = false;
    bool minimize_after = false;
    {
        std::lock_guard<std::mutex> lk(g_app.mtx);
        if (g_app.is_injecting) return;
        sub_ok = g_app.sub_active;
        tok = g_app.session_token;
        uname = g_app.username;
        minimize_after = g_app.prefs.minimize_on_inject;
    }
    if (!sub_ok) {
        ShowToast("no active license", true);
        return;
    }

    DWORD pid = target_pid;
    if (pid == 0) {
        std::string gname;
        pid = starline::FindMinecraftProcess(gname);
    }
    if (pid == 0) {
        ShowToast("minecraft not found", true);
        return;
    }

    {
        std::lock_guard<std::mutex> lk(g_app.mtx);
        g_app.is_injecting = true;
        g_app.auto_inject_armed = false;
        g_app.target_progress = 8;
        g_app.anim_progress = 8.0f;
        g_app.inject_stage = "preparing...";
    }

    std::thread([pid, tok, uname, minimize_after]() {
        std::string err;
        bool ok = starline::DownloadAndInject(
            pid, tok, uname,
            [](int pct, const std::string &stage) {
                std::lock_guard<std::mutex> lk(g_app.mtx);
                g_app.target_progress = pct;
                if (!stage.empty()) g_app.inject_stage = stage;
            },
            err);
        {
            std::lock_guard<std::mutex> lk(g_app.mtx);
            g_app.is_injecting = false;
            g_app.target_progress = 0;
            g_app.inject_stage.clear();
            if (ok) {
                g_app.last_auto_injected_pid = pid;
                g_app.toast_msg = "injected — press Right Shift in game";
                g_app.toast_err = false;
                g_app.toast_timer = 4.0f;
            } else {
                g_app.toast_msg = err.empty() ? "inject failed" : err;
                g_app.toast_err = true;
                g_app.toast_timer = 4.8f;
            }
        }
        g_app.scan_now.store(true);
        if (ok && minimize_after && g_hwnd) {
            PostMessageW(g_hwnd, WM_SYSCOMMAND, SC_MINIMIZE, 0);
        }
    }).detach();
}

void DoLogout() {
    starline::ClearCredentialToken();
    ReleaseAvatarTexture();
    std::lock_guard<std::mutex> lk(g_app.mtx);
    g_app.session_token.clear();
    g_app.jwt_token.clear();
    g_app.username.clear();
    g_app.cached_password.clear();
    g_app.sub_remaining.clear();
    g_app.sub_active = false;
    g_app.hwid_profile = {};
    g_app.mc_procs.clear();
    g_app.selected_proc = 0;
    g_app.is_injecting = false;
    g_app.auto_inject_armed = false;
    g_app.target_progress = 0;
    g_app.anim_progress = 0.0f;
    g_app.inject_stage.clear();
    g_app.card_key[0] = '\0';
    g_app.new_pass[0] = '\0';
    g_app.unbind_confirm_timer = 0.0f;
    g_app.view = 0;
    g_app.auth_tab = 0;
    g_app.auth_ul_init = false;
    g_app.main_ul_init = false;
    g_app.toast_msg.clear();
    g_app.toast_timer = 0.0f;
    g_app.content_alpha = 0.0f;
    g_app.content_slide = 6.0f;
}

// Background loop: silent 30s session heartbeat + 1s live Minecraft process scanner & auto-inject trigger
void BackgroundWorkerLoop() {
    int tick_100ms = 0;
    int hb_ticks = 0;
    while (!g_app.quitting.load()) {
        bool need_scan = g_app.scan_now.exchange(false);
        if (++tick_100ms >= 10) {
            tick_100ms = 0;
            need_scan = true;
        }

        int cur_view = 0;
        {
            std::lock_guard<std::mutex> lk(g_app.mtx);
            cur_view = g_app.view;
        }

        if (need_scan && cur_view == 1) {
            std::vector<starline::McProcess> found;
            starline::EnumMinecraftProcesses(found);

            DWORD auto_pid = 0;
            {
                std::lock_guard<std::mutex> lk(g_app.mtx);
                // Preserve selected PID across refreshes if still alive
                DWORD prev_pid = 0;
                if (g_app.selected_proc >= 0 && g_app.selected_proc < (int)g_app.mc_procs.size()) {
                    prev_pid = g_app.mc_procs[g_app.selected_proc].pid;
                }
                g_app.mc_procs = std::move(found);
                int new_sel = 0;
                if (prev_pid != 0) {
                    for (int i = 0; i < (int)g_app.mc_procs.size(); ++i) {
                        if (g_app.mc_procs[i].pid == prev_pid) { new_sel = i; break; }
                    }
                }
                g_app.selected_proc = new_sel;

                // Track first-seen timestamp so auto-inject waits ~1.5s for LWJGL/JVM init
                if (!g_app.mc_procs.empty()) {
                    const auto &sel = g_app.mc_procs[g_app.selected_proc];
                    if (sel.pid != g_app.proc_first_seen_pid) {
                        g_app.proc_first_seen_pid = sel.pid;
                        g_app.proc_first_seen_tick = GetTickCount64();
                    }
                    // If user unhooked in-game, allow clean manual re-inject (don't auto-reinject loop!)
                    bool settled = (GetTickCount64() - g_app.proc_first_seen_tick) >= 1500;
                    if (g_app.auto_inject_armed && g_app.sub_active && !g_app.is_injecting &&
                        !sel.injected && sel.pid != g_app.last_auto_injected_pid && settled) {
                        auto_pid = sel.pid;
                    }
                } else {
                    g_app.proc_first_seen_pid = 0;
                    g_app.proc_first_seen_tick = 0;
                    // Re-arm if persistent auto_inject pref is enabled and Minecraft closed
                    if (g_app.prefs.auto_inject && g_app.sub_active) {
                        g_app.auto_inject_armed = true;
                        g_app.last_auto_injected_pid = 0;
                    }
                }
            }
            if (auto_pid != 0) {
                StartInjectPid(auto_pid);
            }
        }

        if (++hb_ticks >= 300) { // every 30s
            hb_ticks = 0;
            std::string tok;
            {
                std::lock_guard<std::mutex> lk(g_app.mtx);
                if (g_app.view == 1) tok = g_app.session_token;
            }
            if (!tok.empty()) {
                std::string exp, err;
                if (starline::ApiHeartbeat(tok, exp, err) && !exp.empty()) {
                    std::string rem;
                    bool act = starline::FormatRemainingTime(exp, rem);
                    std::lock_guard<std::mutex> lk(g_app.mtx);
                    g_app.sub_active = act;
                    g_app.sub_remaining = rem;
                }
            }
        }
        Sleep(100);
    }
}

std::string Ellipsize(const std::string &s, size_t max_chars) {
    if (s.size() <= max_chars) return s;
    if (max_chars <= 3) return s.substr(0, max_chars);
    return s.substr(0, max_chars - 3) + "...";
}

// Modern header bar: brand + version pill on left, animated tabs (+ optional logout) + window buttons on right
void DrawHeaderBar(const char *const *tabs, int tab_count, int *active_tab,
                   float &ul_x, float &ul_w, bool &ul_init, bool show_logout) {
    ImDrawList *dl = ImGui::GetWindowDrawList();
    float dt = ImGui::GetIO().DeltaTime;

    ImGui::PushFont(g_font_title);
    ImVec2 bsz = ImGui::CalcTextSize("Starline");
    dl->AddText(ImVec2(16.0f, std::floor((38.0f - bsz.y) * 0.5f)), ins::col::text_title, "Starline");
    ImGui::PopFont();

    // Subtle version badge right next to brand
    std::string ver_tag;
    bool online = false;
    {
        std::lock_guard<std::mutex> lk(g_app.mtx);
        if (g_app.handshake_done) {
            online = g_app.handshake.online;
            ver_tag = online ? ("v" + g_app.handshake.dll_version) : "offline";
        }
    }
    if (!ver_tag.empty()) {
        ins::BadgePill(dl, ImVec2(16.0f + bsz.x + 8.0f, 11.0f), ver_tag.c_str(),
                       online ? ins::col::accent : ins::col::err_col, 0.9f, g_font_small);
    }

    float close_x = kWinW - 28.0f;
    float min_x = kWinW - 52.0f;
    auto draw_win_btn = [&](const char *id, float bx, bool is_close) -> bool {
        ImGui::SetCursorScreenPos(ImVec2(bx, 9.0f));
        ImGui::InvisibleButton(id, ImVec2(20.0f, 20.0f));
        bool hov = ImGui::IsItemHovered();
        float ht = ins::AnimHover(ImGui::GetItemID(), hov);
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImU32 c = is_close ? ins::LerpCol(ins::col::text_dim, ins::col::err_col, ht)
                           : ins::LerpCol(ins::col::text_dim, ins::col::text_active, ht);
        if (is_close) {
            dl->AddLine(ImVec2(bx + 6, 15), ImVec2(bx + 14, 23), c, 1.5f);
            dl->AddLine(ImVec2(bx + 14, 15), ImVec2(bx + 6, 23), c, 1.5f);
        } else {
            dl->AddLine(ImVec2(bx + 5, 19), ImVec2(bx + 15, 19), c, 1.5f);
        }
        return ImGui::IsItemClicked();
    };
    if (draw_win_btn("##min", min_x, false)) ShowWindow(g_hwnd, SW_MINIMIZE);
    if (draw_win_btn("##close", close_x, true)) PostMessageW(g_hwnd, WM_CLOSE, 0, 0);

    float right_edge = min_x - 12.0f;
    float ty = std::floor((38.0f - ImGui::GetFontSize()) * 0.5f);

    if (show_logout) {
        const char *lbl = "logout";
        float lw = ImGui::CalcTextSize(lbl).x;
        float lx = std::floor(right_edge - lw);
        right_edge = lx - 14.0f;
        ImGui::SetCursorScreenPos(ImVec2(lx - 4.0f, 7.0f));
        ImGui::InvisibleButton("##logout_btn", ImVec2(lw + 8.0f, 24.0f));
        bool hov = ImGui::IsItemHovered();
        float ht = ins::AnimHover(ImGui::GetItemID(), hov);
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        dl->AddText(ImVec2(lx, ty), ins::LerpCol(ins::col::text_dim, ins::col::err_col, ht), lbl);
        if (ImGui::IsItemClicked()) {
            DoLogout();
            return;
        }
    }

    float tab_left_bound = right_edge;
    if (tabs && tab_count > 0 && active_tab) {
        float total_tw = 0.0f;
        float tws[4] = {};
        const float gap = 14.0f;
        for (int i = 0; i < tab_count; ++i) {
            tws[i] = ImGui::CalcTextSize(tabs[i]).x;
            total_tw += tws[i] + (i ? gap : 0.0f);
        }
        float tx = std::floor(right_edge - total_tw);
        tab_left_bound = tx - 10.0f;

        float target_ul_x = ul_x, target_ul_w = ul_w;
        for (int i = 0; i < tab_count; ++i) {
            ImGui::SetCursorScreenPos(ImVec2(tx - 4.0f, 7.0f));
            ImGui::InvisibleButton(tabs[i], ImVec2(tws[i] + 8.0f, 24.0f));
            bool hov = ImGui::IsItemHovered();
            bool active = (*active_tab == i);
            float ht = ins::AnimHover(ImGui::GetItemID(), hov);
            if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

            if (ImGui::IsItemClicked() && *active_tab != i) {
                *active_tab = i;
                TriggerTransition();
            }

            ImU32 tc = active ? ins::col::text_active : ins::LerpCol(ins::col::text_dim, ins::col::text_active, ht);
            dl->AddText(ImVec2(tx, ty), tc, tabs[i]);

            if (active) {
                target_ul_x = tx - 1.0f;
                target_ul_w = tws[i] + 2.0f;
            }
            tx += tws[i] + gap;
        }

        if (!ul_init) {
            ul_x = target_ul_x;
            ul_w = target_ul_w;
            ul_init = true;
        } else {
            ul_x = ins::EaseExp(ul_x, target_ul_x, 18.0f, dt);
            ul_w = ins::EaseExp(ul_w, target_ul_w, 18.0f, dt);
        }
        if (ul_w > 1.0f) {
            dl->AddRectFilled(ImVec2(std::floor(ul_x), 34.0f), ImVec2(std::floor(ul_x + ul_w), 36.0f), ins::col::accent, 1.0f);
        }
    }

    dl->AddRectFilled(ImVec2(10.0f, 38.0f), ImVec2(kWinW - 10.0f, 39.0f), ins::col::group_light);

    // Draggable header region
    ImGui::SetCursorScreenPos(ImVec2(4.0f, 4.0f));
    ImGui::InvisibleButton("##header_drag", ImVec2(ImMax(40.0f, tab_left_bound - 4.0f), 34.0f));
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 1.0f)) {
        ReleaseCapture();
        SendMessageW(g_hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
    }
}

void DrawBottomToast(float pad, float content_w) {
    std::string msg;
    bool err = false;
    float dt = ImGui::GetIO().DeltaTime;
    {
        std::lock_guard<std::mutex> lk(g_app.mtx);
        if (g_app.toast_timer > 0.0f) {
            g_app.toast_timer -= dt;
            if (g_app.toast_timer < 0.0f) g_app.toast_timer = 0.0f;
        }
        bool show = (!g_app.toast_msg.empty() && g_app.toast_timer > 0.0f);
        g_app.toast_alpha = ins::EaseExp(g_app.toast_alpha, show ? 1.0f : 0.0f, show ? 16.0f : 10.0f, dt);
        if (g_app.toast_alpha <= 0.01f && !show) g_app.toast_msg.clear();
        msg = g_app.toast_msg;
        err = g_app.toast_err;
    }

    if (g_app.toast_alpha > 0.01f && !msg.empty()) {
        ImGui::PushFont(g_font_small);
        float y = kWinH - 38.0f + (1.0f - g_app.toast_alpha) * 6.0f;
        ins::ToastBanner(ImGui::GetWindowDrawList(), msg.c_str(), err, ImVec2(pad, y), content_w, g_app.toast_alpha);
        ImGui::PopFont();
    }
}

void RenderAuthView(float alpha, float slide_y) {
    static const char *const kAuthTabs[3] = {"login", "register", "hwid"};
    DrawHeaderBar(kAuthTabs, 3, &g_app.auth_tab, g_app.auth_ul_x, g_app.auth_ul_w, g_app.auth_ul_init, false);

    bool busy_auth = false, busy_hwid = false;
    {
        std::lock_guard<std::mutex> lk(g_app.mtx);
        busy_auth = g_app.busy_auth;
        busy_hwid = g_app.busy_hwid;
    }

    const float pad = 24.0f;
    const float content_w = kWinW - pad * 2.0f;
    const float top = 56.0f + slide_y;

    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
    ImGui::SetCursorScreenPos(ImVec2(pad, top));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    ImGui::BeginChild("##auth_body", ImVec2(content_w, kWinH - 96.0f), 0, ImGuiWindowFlags_NoScrollbar);

    if (g_app.auth_tab == 0) {
        ImGui::Dummy(ImVec2(0, 10));
        bool e1 = ins::InputField("username", "##lu", g_app.login_user, sizeof(g_app.login_user),
                                  "enter username", ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::Dummy(ImVec2(0, 12));

        // Password field with inline show/hide toggle
        ImGuiInputTextFlags pflags = ImGuiInputTextFlags_EnterReturnsTrue;
        if (!g_app.show_login_pass) pflags |= ImGuiInputTextFlags_Password;
        ImVec2 pw_label_pos = ImGui::GetCursorScreenPos();
        bool e2 = ins::InputField("password", "##lp", g_app.login_pass, sizeof(g_app.login_pass),
                                  "enter password", pflags);
        {
            ImGui::PushFont(g_font_small);
            const char *tog_lbl = g_app.show_login_pass ? "hide" : "show";
            ImVec2 tsz = ImGui::CalcTextSize(tog_lbl);
            ImVec2 tpos(pw_label_pos.x + content_w - tsz.x - 2.0f, pw_label_pos.y + 1.0f);
            ImVec2 saved_cur = ImGui::GetCursorScreenPos();
            ImGui::SetCursorScreenPos(tpos);
            ImGui::InvisibleButton("##pw_vis", ImVec2(tsz.x + 4.0f, tsz.y + 2.0f));
            bool th = ImGui::IsItemHovered();
            if (th) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (ImGui::IsItemClicked()) g_app.show_login_pass = !g_app.show_login_pass;
            ImGui::GetWindowDrawList()->AddText(tpos, th ? ins::col::accent_hi : ins::col::text_dim, tog_lbl);
            ImGui::SetCursorScreenPos(saved_cur);
            ImGui::PopFont();
        }

        ImGui::Dummy(ImVec2(0, 14));
        ins::Checkbox("remember credentials", &g_app.remember_token);
        ImGui::Dummy(ImVec2(0, 22));
        if (ins::Button(busy_auth ? "signing in..." : "login", ImVec2(-1, 34), true, busy_auth) ||
            ((e1 || e2) && !busy_auth)) {
            StartLogin(g_app.login_user, g_app.login_pass, g_app.remember_token);
        }
    } else if (g_app.auth_tab == 1) {
        ImGui::Dummy(ImVec2(0, 4));
        ins::InputField("username", "##ru", g_app.reg_user, sizeof(g_app.reg_user), "3-16 characters");
        ImGui::Dummy(ImVec2(0, 10));
        ins::InputField("password", "##rp", g_app.reg_pass, sizeof(g_app.reg_pass), "6-32 characters",
                        ImGuiInputTextFlags_Password);
        ImGui::Dummy(ImVec2(0, 10));
        bool e3 = ins::InputField("confirm password", "##rc", g_app.reg_confirm, sizeof(g_app.reg_confirm),
                                  "repeat password", ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::Dummy(ImVec2(0, 18));
        if (ins::Button(busy_auth ? "creating..." : "create account", ImVec2(-1, 34), true, busy_auth) ||
            (e3 && !busy_auth)) {
            StartRegister(g_app.reg_user, g_app.reg_pass, g_app.reg_confirm);
        }
    } else {
        ImGui::Dummy(ImVec2(0, 14));
        ins::InputField("username", "##rhu", g_app.rh_user, sizeof(g_app.rh_user), "account username");
        ImGui::Dummy(ImVec2(0, 12));
        bool er = ins::InputField("password", "##rhp", g_app.rh_pass, sizeof(g_app.rh_pass),
                                  "account password", ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::Dummy(ImVec2(0, 24));
        if (ins::Button(busy_hwid ? "resetting..." : "unbind hwid", ImVec2(-1, 34), true, busy_hwid) ||
            (er && !busy_hwid)) {
            StartResetHwid(g_app.rh_user, g_app.rh_pass, true);
        }
    }

    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();

    DrawBottomToast(pad, content_w);
}

void RenderMainView(float alpha, float slide_y) {
    static const char *const kMainTabs[2] = {"launch", "account"};
    DrawHeaderBar(kMainTabs, 2, &g_app.main_tab, g_app.main_ul_x, g_app.main_ul_w, g_app.main_ul_init, true);
    if (g_app.view != 1) return; // logged out

    std::string uname, sub_rem, inject_stage, hwid_full;
    bool sub_active = false, busy_card = false, busy_hwid = false, busy_pass = false;
    bool busy_avatar = false, is_injecting = false, armed = false;
    int target_prog = 0, sel_idx = 0;
    std::vector<starline::McProcess> procs;
    starline::HwidProfile hwid_prof;
    float dt = ImGui::GetIO().DeltaTime;

    {
        std::lock_guard<std::mutex> lk(g_app.mtx);
        uname = g_app.username;
        sub_active = g_app.sub_active;
        sub_rem = g_app.sub_remaining;
        busy_card = g_app.busy_card;
        busy_hwid = g_app.busy_hwid;
        busy_pass = g_app.busy_pass;
        busy_avatar = g_app.busy_avatar;
        is_injecting = g_app.is_injecting;
        armed = g_app.auto_inject_armed;
        target_prog = g_app.target_progress;
        inject_stage = g_app.inject_stage;
        procs = g_app.mc_procs;
        sel_idx = g_app.selected_proc;
        hwid_full = g_app.hwid_cached;
        hwid_prof = g_app.hwid_profile;
        if (g_app.unbind_confirm_timer > 0.0f) {
            g_app.unbind_confirm_timer -= dt;
            if (g_app.unbind_confirm_timer < 0.0f) g_app.unbind_confirm_timer = 0.0f;
        }
    }

    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        std::lock_guard<std::mutex> lk(g_app.mtx);
        g_app.auto_inject_armed = false;
        g_app.unbind_confirm_timer = 0.0f;
    }

    const float pad = 20.0f;
    const float content_w = kWinW - pad * 2.0f;
    const float top = 52.0f + slide_y;

    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
    ImDrawList *dl = ImGui::GetWindowDrawList();

    if (g_app.main_tab == 0) {
        // =========================================================================
        // TAB 0: LAUNCH DASHBOARD
        // =========================================================================

        // ---- 1. Profile & License Card ----
        ImVec2 pc0(pad, top), pc1(pad + content_w, top + 68.0f);
        ins::DrawCard(dl, pc0, pc1, 6.0f, IM_COL32(17, 17, 20, 255), IM_COL32(36, 36, 42, 255), alpha);

        const float av_sz = 46.0f;
        const float av_r = av_sz * 0.5f;
        ImVec2 av0(pc0.x + 12.0f, pc0.y + 11.0f);
        ImVec2 av1(av0.x + av_sz, av0.y + av_sz);
        ImVec2 av_center(av0.x + av_r, av0.y + av_r);

        ImGui::SetCursorScreenPos(av0);
        ImGui::InvisibleButton("##avatar_btn", ImVec2(av_sz, av_sz));
        bool av_hov = ImGui::IsItemHovered();
        float av_ht = ins::AnimHover(ImGui::GetItemID(), av_hov, 14.0f);
        if (av_hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked() && !busy_avatar) StartAvatarUpload();

        if (g_avatarSrv) {
            dl->AddImageRounded((ImTextureID)g_avatarSrv, av0, av1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, av_r);
        } else {
            dl->AddCircleFilled(av_center, av_r, IM_COL32(25, 25, 32, 255), 48);
            char init_s[2] = {uname.empty() ? 'M' : (char)toupper((unsigned char)uname[0]), 0};
            ImGui::PushFont(g_font_title);
            ImVec2 isz = ImGui::CalcTextSize(init_s);
            dl->AddText(ImVec2(av_center.x - isz.x * 0.5f, av_center.y - isz.y * 0.5f), ins::col::text_active, init_s);
            ImGui::PopFont();
        }
        if (av_ht > 0.01f) {
            dl->AddCircleFilled(av_center, av_r, IM_COL32(8, 8, 12, (int)(185 * av_ht)), 48);
            ImGui::PushFont(g_font_small);
            const char *htxt = busy_avatar ? "..." : "edit";
            ImVec2 hsz = ImGui::CalcTextSize(htxt);
            dl->AddText(ImVec2(av_center.x - hsz.x * 0.5f, av_center.y - hsz.y * 0.5f),
                        ins::MulAlpha(ins::col::text_active, av_ht), htxt);
            ImGui::PopFont();
        }
        dl->AddCircle(av_center, av_r + 1.0f, ins::LerpCol(ins::col::accent, ins::col::text_active, av_ht * 0.6f), 48, 1.5f);

        float text_x = av1.x + 13.0f;
        ImGui::PushFont(g_font_title);
        dl->AddText(ImVec2(text_x, pc0.y + 12.0f), ins::col::text_active, uname.c_str());
        ImGui::PopFont();

        // License pill right below username
        std::string lic_txt = sub_active
            ? ("active  " + (sub_rem.empty() ? "ok" : sub_rem))
            : "no active license  ->";
        float pill_w = 0.0f;
        ImVec2 pill_pos(text_x, pc0.y + 38.0f);
        ins::BadgePill(dl, pill_pos, lic_txt.c_str(),
                       sub_active ? ins::col::ok_col : ins::col::warn_col, alpha, g_font_small, &pill_w);
        if (!sub_active) {
            ImGui::SetCursorScreenPos(pill_pos);
            ImGui::InvisibleButton("##goto_act", ImVec2(pill_w, 20.0f));
            if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (ImGui::IsItemClicked()) {
                g_app.main_tab = 1;
                TriggerTransition();
            }
        }

        // ---- 2. Live Minecraft Target Process Card ----
        float proc_y = pc1.y + 12.0f;
        ImVec2 tc0(pad, proc_y), tc1(pad + content_w, proc_y + 72.0f);
        ins::DrawCard(dl, tc0, tc1, 6.0f, IM_COL32(17, 17, 20, 255), IM_COL32(36, 36, 42, 255), alpha);

        ImGui::PushFont(g_font_small);
        dl->AddText(ImVec2(tc0.x + 12.0f, tc0.y + 9.0f), ins::col::text_dim, "TARGET PROCESS");

        // Right-aligned Refresh + multi-instance switcher
        float right_x = tc1.x - 12.0f;
        const char *ref_lbl = "refresh";
        float ref_w = ImGui::CalcTextSize(ref_lbl).x;
        ImVec2 ref_pos(right_x - ref_w, tc0.y + 9.0f);
        ImGui::SetCursorScreenPos(ImVec2(ref_pos.x - 3.0f, ref_pos.y - 2.0f));
        ImGui::InvisibleButton("##ref_proc", ImVec2(ref_w + 6.0f, 18.0f));
        bool ref_hov = ImGui::IsItemHovered();
        if (ref_hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        dl->AddText(ref_pos, ref_hov ? ins::col::accent_hi : ins::col::text_dim, ref_lbl);
        if (ImGui::IsItemClicked()) g_app.scan_now.store(true);

        if (procs.size() > 1) {
            char sw_lbl[32];
            snprintf(sw_lbl, sizeof(sw_lbl), "< %d/%d >", sel_idx + 1, (int)procs.size());
            float sw_w = ImGui::CalcTextSize(sw_lbl).x;
            ImVec2 sw_pos(ref_pos.x - sw_w - 10.0f, tc0.y + 9.0f);
            ImGui::SetCursorScreenPos(ImVec2(sw_pos.x - 3.0f, sw_pos.y - 2.0f));
            ImGui::InvisibleButton("##sw_proc", ImVec2(sw_w + 6.0f, 18.0f));
            bool sw_hov = ImGui::IsItemHovered();
            if (sw_hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            dl->AddText(sw_pos, sw_hov ? ins::col::text_active : ins::col::accent, sw_lbl);
            if (ImGui::IsItemClicked()) {
                std::lock_guard<std::mutex> lk(g_app.mtx);
                if (!g_app.mc_procs.empty()) {
                    g_app.selected_proc = (g_app.selected_proc + 1) % (int)g_app.mc_procs.size();
                }
            }
        }
        ImGui::PopFont();

        bool has_proc = (!procs.empty() && sel_idx >= 0 && sel_idx < (int)procs.size());
        bool already_injected = has_proc && procs[sel_idx].injected;

        // Pulsing status indicator dot
        float pulse = 0.55f + 0.45f * std::sin(g_app.ui_time * 3.6f);
        ImVec2 dot_c(tc0.x + 19.0f, tc0.y + 45.0f);
        ImU32 dot_col = already_injected ? ins::col::accent
                                         : (has_proc ? ins::col::ok_col : ins::col::warn_col);
        dl->AddCircleFilled(dot_c, 6.5f, ins::MulAlpha(dot_col, 0.22f * pulse * alpha), 20);
        dl->AddCircleFilled(dot_c, 3.6f, ins::MulAlpha(dot_col, alpha), 20);

        if (has_proc) {
            const auto &p = procs[sel_idx];
            std::string short_title = Ellipsize(p.title, 26);
            dl->AddText(ImVec2(tc0.x + 32.0f, tc0.y + 37.0f), ins::col::text_active, short_title.c_str());

            char pid_tag[32];
            snprintf(pid_tag, sizeof(pid_tag), already_injected ? "loaded · %lu" : "pid %lu", (unsigned long)p.pid);
            ImGui::PushFont(g_font_small);
            ImVec2 ptsz = ImGui::CalcTextSize(pid_tag);
            ins::BadgePill(dl, ImVec2(tc1.x - 12.0f - (ptsz.x + 14.0f), tc0.y + 35.0f),
                           pid_tag, already_injected ? ins::col::accent : ins::col::text_dim, alpha);
            ImGui::PopFont();
        } else {
            dl->AddText(ImVec2(tc0.x + 32.0f, tc0.y + 37.0f), ins::col::text,
                        armed ? "Waiting for Minecraft (armed)..." : "Waiting for Minecraft 1.8.9...");
        }

        // ---- 3. Smart Primary Action Button / Animated Progress Bar ----
        float cta_y = tc1.y + 14.0f;
        ImGui::SetCursorScreenPos(ImVec2(pad, cta_y));
        if (is_injecting) {
            g_app.anim_progress = ins::EaseExp(g_app.anim_progress, (float)target_prog, 8.0f, dt);
            ImVec2 p0(pad, cta_y), p1(pad + content_w, cta_y + 38.0f);
            ImGui::Dummy(ImVec2(content_w, 38.0f));
            dl->AddRectFilled(p0, p1, ins::col::frame_border, 4.0f);
            dl->AddRectFilled(ImVec2(p0.x + 1, p0.y + 1), ImVec2(p1.x - 1, p1.y - 1), ins::col::frame_bottom, 3.0f);
            float fw = std::floor((content_w - 2.0f) * ImClamp(g_app.anim_progress / 100.0f, 0.0f, 1.0f));
            if (fw > 2.0f) {
                ImVec2 f0(p0.x + 1, p0.y + 1), f1(p0.x + 1 + fw, p1.y - 1);
                ins::DrawAccentBar(dl, p0, ImVec2(p0.x + 1.0f + fw, p1.y));
                // Animated liquid shimmer sweep across progress bar
                float sx = std::fmod(g_app.ui_time * 140.0f, fw + 70.0f) - 35.0f;
                dl->PushClipRect(f0, f1, true);
                dl->AddRectFilledMultiColor(ImVec2(f0.x + sx, f0.y), ImVec2(f0.x + sx + 34.0f, f1.y),
                                            IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 55),
                                            IM_COL32(255, 255, 255, 55), IM_COL32(255, 255, 255, 0));
                dl->PopClipRect();
            }
            char ptxt[64];
            snprintf(ptxt, sizeof(ptxt), "%s  %d%%",
                     inject_stage.empty() ? "injecting..." : inject_stage.c_str(),
                     (int)(g_app.anim_progress + 0.5f));
            ImVec2 pts = ImGui::CalcTextSize(ptxt);
            dl->AddText(ImVec2(std::floor(p0.x + (content_w - pts.x) * 0.5f) + 1.0f,
                               std::floor(p0.y + (38.0f - pts.y) * 0.5f) + 1.0f),
                        IM_COL32(0, 0, 0, 170), ptxt);
            dl->AddText(ImVec2(std::floor(p0.x + (content_w - pts.x) * 0.5f),
                               std::floor(p0.y + (38.0f - pts.y) * 0.5f)),
                        ins::col::text_active, ptxt);
        } else if (!sub_active) {
            if (ins::Button("activate license ->", ImVec2(content_w, 38.0f), true, false)) {
                g_app.main_tab = 1;
                TriggerTransition();
            }
        } else if (already_injected) {
            ins::Button("injected  ·  press right shift", ImVec2(content_w, 38.0f), false, true);
        } else if (has_proc) {
            if (ins::Button("inject", ImVec2(content_w, 38.0f), true, false)) {
                StartInjectPid(procs[sel_idx].pid);
            }
        } else if (armed) {
            if (ins::Button("waiting for game...  (click to cancel)", ImVec2(content_w, 38.0f), false, false)) {
                std::lock_guard<std::mutex> lk(g_app.mtx);
                g_app.auto_inject_armed = false;
            }
        } else {
            if (ins::Button("wait & auto-inject", ImVec2(content_w, 38.0f), true, false)) {
                std::lock_guard<std::mutex> lk(g_app.mtx);
                g_app.auto_inject_armed = true;
                g_app.last_auto_injected_pid = 0;
            }
        }

        // ---- 4. Compact Modern Preferences Strip ----
        float opt_y = cta_y + 50.0f;
        bool pref_changed = false;
        ImGui::SetCursorScreenPos(ImVec2(pad + 2.0f, opt_y));
        if (ins::Checkbox("auto inject", &g_app.prefs.auto_inject)) {
            pref_changed = true;
            std::lock_guard<std::mutex> lk(g_app.mtx);
            g_app.auto_inject_armed = g_app.prefs.auto_inject && g_app.sub_active;
        }
        ImGui::SetCursorScreenPos(ImVec2(pad + content_w * 0.48f, opt_y));
        if (ins::Checkbox("minimize on inject", &g_app.prefs.minimize_on_inject)) {
            pref_changed = true;
        }
        if (pref_changed) {
            starline::SaveLoaderPrefs(g_app.prefs);
        }

        // Subtle helper hint when idle (covered cleanly by toast when active)
        if (g_app.toast_alpha < 0.05f) {
            ImGui::PushFont(g_font_small);
            const char *hint = already_injected
                ? "unhook inside ClickGUI -> system to re-inject anytime"
                : "supports vanilla, forge, lunar, badlion & feather 1.8.9";
            ImVec2 hsz = ImGui::CalcTextSize(hint);
            dl->AddText(ImVec2(std::floor((kWinW - hsz.x) * 0.5f), kWinH - 30.0f),
                        ins::MulAlpha(ins::col::text_dim, 0.72f * alpha), hint);
            ImGui::PopFont();
        }
    } else {
        // =========================================================================
        // TAB 1: ACCOUNT, LICENSE & HWID MANAGEMENT
        // =========================================================================

        // ---- 1. License Activation Card ----
        ImVec2 lc0(pad, top), lc1(pad + content_w, top + 82.0f);
        ins::DrawCard(dl, lc0, lc1, 6.0f, IM_COL32(17, 17, 20, 255), IM_COL32(36, 36, 42, 255), alpha);

        ImGui::PushFont(g_font_small);
        dl->AddText(ImVec2(lc0.x + 12.0f, lc0.y + 10.0f), ins::col::text_dim, "LICENSE");
        std::string rtxt = sub_active ? (sub_rem.empty() ? "active" : sub_rem) : "inactive";
        ImVec2 rsz = ImGui::CalcTextSize(rtxt.c_str());
        ins::BadgePill(dl, ImVec2(lc1.x - 12.0f - (rsz.x + 14.0f), lc0.y + 8.0f), rtxt.c_str(),
                       sub_active ? ins::col::ok_col : ins::col::warn_col, alpha);
        ImGui::PopFont();

        const float inner_w = content_w - 24.0f;
        const float act_w = 82.0f;
        const float gap = 8.0f;
        const float key_w = inner_w - act_w - gap;
        ImGui::SetCursorScreenPos(ImVec2(lc0.x + 12.0f, lc0.y + 42.0f));
        bool enter_key = ins::InputField("", "##ck", g_app.card_key, sizeof(g_app.card_key),
                                         "enter license key", ImGuiInputTextFlags_EnterReturnsTrue, key_w);
        ImGui::SetCursorScreenPos(ImVec2(lc0.x + 12.0f + key_w + gap, lc0.y + 42.0f));
        if (ins::Button(busy_card ? "..." : "activate", ImVec2(act_w, 26.0f), true, busy_card) ||
            (enter_key && !busy_card)) {
            StartCardActivate(g_app.card_key);
        }

        // ---- 2. Hardware ID Card ----
        float hc_y = lc1.y + 10.0f;
        ImVec2 hc0(pad, hc_y), hc1(pad + content_w, hc_y + 86.0f);
        ins::DrawCard(dl, hc0, hc1, 6.0f, IM_COL32(17, 17, 20, 255), IM_COL32(36, 36, 42, 255), alpha);

        ImGui::PushFont(g_font_small);
        dl->AddText(ImVec2(hc0.x + 12.0f, hc0.y + 10.0f), ins::col::text_dim, "HARDWARE ID");
        const char *hst = !hwid_prof.ok ? "linked"
                         : (!hwid_prof.is_bound ? "unbound"
                         : (hwid_prof.can_unbind ? "bound" : "cooldown"));
        ImU32 hcol = (!hwid_prof.ok || hwid_prof.can_unbind) ? ins::col::accent
                    : (!hwid_prof.is_bound ? ins::col::ok_col : ins::col::warn_col);
        ImVec2 hsz = ImGui::CalcTextSize(hst);
        ins::BadgePill(dl, ImVec2(hc1.x - 12.0f - (hsz.x + 14.0f), hc0.y + 8.0f), hst, hcol, alpha);

        std::string hwid_short = hwid_full.size() > 20
            ? (hwid_full.substr(0, 10) + "..." + hwid_full.substr(hwid_full.size() - 8))
            : (hwid_full.empty() ? "unavailable" : hwid_full);
        dl->AddText(ImVec2(hc0.x + 12.0f, hc0.y + 32.0f), ins::col::text, hwid_short.c_str());
        ImGui::PopFont();

        // Copy HWID + 2-click confirmed Unbind HWID buttons
        const float copy_w = 78.0f;
        const float unb_w = inner_w - copy_w - gap;
        ImGui::SetCursorScreenPos(ImVec2(hc0.x + 12.0f, hc0.y + 52.0f));
        if (ins::Button("copy id", ImVec2(copy_w, 24.0f), false, hwid_full.empty())) {
            if (starline::CopyTextToClipboard(g_hwnd, hwid_full)) {
                ShowToast("hwid copied to clipboard", false, 2.5f);
            }
        }

        bool confirming = (g_app.unbind_confirm_timer > 0.0f);
        const char *unb_lbl = busy_hwid ? "resetting..."
                            : (confirming ? "click again to confirm" : "unbind hwid");
        ImGui::SetCursorScreenPos(ImVec2(hc0.x + 12.0f + copy_w + gap, hc0.y + 52.0f));
        if (ins::Button(unb_lbl, ImVec2(unb_w, 24.0f), confirming, busy_hwid)) {
            if (!confirming) {
                std::lock_guard<std::mutex> lk(g_app.mtx);
                g_app.unbind_confirm_timer = 4.0f;
            } else {
                std::string u, p;
                {
                    std::lock_guard<std::mutex> lk(g_app.mtx);
                    u = g_app.username;
                    p = g_app.cached_password;
                }
                StartResetHwid(u, p, false);
            }
        }

        // ---- 3. Password Update Card ----
        float pw_y = hc1.y + 10.0f;
        ImVec2 pw0(pad, pw_y), pw1(pad + content_w, pw_y + 72.0f);
        ins::DrawCard(dl, pw0, pw1, 6.0f, IM_COL32(17, 17, 20, 255), IM_COL32(36, 36, 42, 255), alpha);

        ImGui::PushFont(g_font_small);
        dl->AddText(ImVec2(pw0.x + 12.0f, pw0.y + 9.0f), ins::col::text_dim, "SECURITY");
        ImGui::PopFont();

        ImGui::SetCursorScreenPos(ImVec2(pw0.x + 12.0f, pw0.y + 34.0f));
        bool enter_pw = ins::InputField("", "##npw", g_app.new_pass, sizeof(g_app.new_pass),
                                        "new password (6-32 chars)",
                                        ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue, key_w);
        ImGui::SetCursorScreenPos(ImVec2(pw0.x + 12.0f + key_w + gap, pw0.y + 34.0f));
        if (ins::Button(busy_pass ? "..." : "update", ImVec2(act_w, 26.0f), false, busy_pass) ||
            (enter_pw && !busy_pass)) {
            StartChangePassword(g_app.new_pass);
        }
    }

    ImGui::PopStyleVar();
    DrawBottomToast(pad, content_w);
}

LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam)) return TRUE;
    switch (msg) {
    case WM_SIZE:
        if (g_pd3dDevice && wParam != SIZE_MINIMIZED) {
            CleanupRenderTarget();
            g_pSwapChain->ResizeBuffers(0, LOWORD(lParam), HIWORD(lParam), DXGI_FORMAT_UNKNOWN, 0);
            CreateRenderTarget();
        }
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR, int) {
    SetProcessDPIAware();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    Gdiplus::GdiplusStartupInput gdip_in{};
    ULONG_PTR gdip_tok = 0;
    Gdiplus::GdiplusStartup(&gdip_tok, &gdip_in, nullptr);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"StarlineLoaderWnd";
    RegisterClassExW(&wc);

    int sx = (GetSystemMetrics(SM_CXSCREEN) - kWinW) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - kWinH) / 2;
    g_hwnd = CreateWindowExW(WS_EX_APPWINDOW, wc.lpszClassName, L"Starline",
                             WS_POPUP | WS_MINIMIZEBOX,
                             sx, sy, kWinW, kWinH, nullptr, nullptr, hInstance, nullptr);
    if (!g_hwnd) return 1;

    BOOL dark = TRUE;
    DwmSetWindowAttribute(g_hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    DWORD corner = 2 /* DWMWCP_ROUND */;
    DwmSetWindowAttribute(g_hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner, sizeof(corner));

    if (!CreateDeviceD3D(g_hwnd)) {
        CleanupDeviceD3D();
        DestroyWindow(g_hwnd);
        return 1;
    }

    ShowWindow(g_hwnd, SW_SHOWDEFAULT);
    UpdateWindow(g_hwnd);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;

    ImGuiStyle &st = ImGui::GetStyle();
    st.WindowPadding = ImVec2(0, 0);
    st.WindowBorderSize = 0.0f;
    st.WindowRounding = 0.0f;
    st.Colors[ImGuiCol_TextSelectedBg] = ImVec4(0.55f, 0.58f, 0.78f, 0.45f);

    const char *en_font = "C:\\Windows\\Fonts\\segoeui.ttf";
    const char *cjk_font = "C:\\Windows\\Fonts\\msyh.ttc";
    if (GetFileAttributesA(cjk_font) == INVALID_FILE_ATTRIBUTES) cjk_font = "C:\\Windows\\Fonts\\msyh.ttf";
    bool has_en = (GetFileAttributesA(en_font) != INVALID_FILE_ATTRIBUTES);
    bool has_cjk = (GetFileAttributesA(cjk_font) != INVALID_FILE_ATTRIBUTES);

    auto load_ui_font = [&](float sz) -> ImFont * {
        ImFont *f = nullptr;
        if (has_en) {
            f = io.Fonts->AddFontFromFileTTF(en_font, sz);
            if (f && has_cjk) {
                ImFontConfig cfg;
                cfg.MergeMode = true;
                io.Fonts->AddFontFromFileTTF(cjk_font, sz, &cfg);
            }
        } else if (has_cjk) {
            f = io.Fonts->AddFontFromFileTTF(cjk_font, sz);
        } else {
            f = io.Fonts->AddFontDefault();
        }
        return f;
    };
    g_font_regular = load_ui_font(15.0f);
    g_font_title   = load_ui_font(17.5f);
    g_font_small   = load_ui_font(13.0f);

    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dDeviceContext);

    // Load saved loader preferences & fetch server handshake version
    starline::LoadLoaderPrefs(g_app.prefs);
    StartHandshake();

    std::thread bg_thread(BackgroundWorkerLoop);

    std::string saved_tok;
    if (starline::LoadCredentialToken(saved_tok)) {
        std::string u, p;
        if (starline::DecodeCredentialToken(saved_tok, u, p)) {
            strncpy_s(g_app.login_user, sizeof(g_app.login_user), u.c_str(), _TRUNCATE);
            strncpy_s(g_app.login_pass, sizeof(g_app.login_pass), p.c_str(), _TRUNCATE);
            g_app.remember_token = true;
            StartLogin(u, p, true);
        }
    }

    MSG msg{};
    bool running = true;
    while (running) {
        while (PeekMessageW(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) running = false;
        }
        if (!running) break;

        {
            std::lock_guard<std::mutex> lk(g_app.mtx);
            if (g_app.avatar_dirty) {
                UploadAvatarTexture(g_app.pending_avatar);
                g_app.avatar_dirty = false;
            }
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        float dt = io.DeltaTime;
        g_app.ui_time += dt;
        g_app.open_alpha = ins::EaseExp(g_app.open_alpha, 1.0f, 10.0f, dt);
        g_app.content_alpha = ins::EaseExp(g_app.content_alpha, 1.0f, 14.0f, dt);
        g_app.content_slide = ins::EaseExp(g_app.content_slide, 0.0f, 16.0f, dt);

        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(ImVec2((float)kWinW, (float)kWinH));
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, g_app.open_alpha);
        ImGui::Begin("##starline_root", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                     ImGuiWindowFlags_NoScrollWithMouse);

        ins::DrawRing(ImGui::GetWindowDrawList(), ImVec2(0, 0), ImVec2((float)kWinW, (float)kWinH), 8.0f,
                      ins::col::border_dark, ins::col::border_light, ins::col::window_bg);

        if (g_app.view == 0) RenderAuthView(g_app.content_alpha, g_app.content_slide);
        else RenderMainView(g_app.content_alpha, g_app.content_slide);

        ImGui::End();
        ImGui::PopStyleVar();

        ImGui::Render();
        const float clear[4] = {0.05f, 0.05f, 0.05f, 1.0f};
        g_pd3dDeviceContext->OMSetRenderTargets(1, &g_mainRenderTargetView, nullptr);
        g_pd3dDeviceContext->ClearRenderTargetView(g_mainRenderTargetView, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g_pSwapChain->Present(1, 0);
    }

    g_app.quitting.store(true);
    if (bg_thread.joinable()) bg_thread.join();

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    CleanupDeviceD3D();
    DestroyWindow(g_hwnd);
    UnregisterClassW(wc.lpszClassName, hInstance);
    Gdiplus::GdiplusShutdown(gdip_tok);
    CoUninitialize();
    return 0;
}
