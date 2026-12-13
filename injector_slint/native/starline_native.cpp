#include "starline_native.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#include <wincrypt.h>
#include <tlhelp32.h>
#include <psapi.h>

#include <string>
#include <vector>
#include <sstream>
#include <iomanip>
#include <fstream>
#include <atomic>
#include <chrono>

#include <dwmapi.h>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "dwmapi.lib")

namespace {

constexpr const wchar_t *SERVER_HOST = L"154.12.90.5";
constexpr INTERNET_PORT SERVER_PORT = 8080;

const uint8_t TOKEN_XOR_KEY[] = {
    0x53, 0x74, 0x61, 0x72, 0x6C, 0x69, 0x6E, 0x65,
    0x5F, 0x4B, 0x65, 0x79, 0x5F, 0x32, 0x36, 0x21
}; // "Starline_Key_26!"

std::string Base64Encode(const std::string &in) {
    DWORD out_len = 0;
    CryptBinaryToStringA(reinterpret_cast<const BYTE *>(in.data()), static_cast<DWORD>(in.size()),
                         CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &out_len);
    std::string out(out_len, '\0');
    CryptBinaryToStringA(reinterpret_cast<const BYTE *>(in.data()), static_cast<DWORD>(in.size()),
                         CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, &out[0], &out_len);
    while (!out.empty() && (out.back() == '\0' || out.back() == '\r' || out.back() == '\n')) {
        out.pop_back();
    }
    return out;
}

std::string Base64Decode(const std::string &in) {
    DWORD out_len = 0;
    CryptStringToBinaryA(in.c_str(), static_cast<DWORD>(in.size()),
                        CRYPT_STRING_BASE64, nullptr, &out_len, nullptr, nullptr);
    std::string out(out_len, '\0');
    CryptStringToBinaryA(in.c_str(), static_cast<DWORD>(in.size()),
                        CRYPT_STRING_BASE64, reinterpret_cast<BYTE *>(&out[0]), &out_len, nullptr, nullptr);
    return out;
}

std::string EscapeJson(const char *s) {
    if (!s) return "";
    std::string out;
    for (const char *p = s; *p; ++p) {
        switch (*p) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out.push_back(*p); break;
        }
    }
    return out;
}

// JSON 字符串字段提取器 (支持转义字符解码)
std::string ExtractJsonString(const std::string &json, const std::string &key) {
    std::string pattern = "\"" + key + "\":\"";
    size_t pos = json.find(pattern);
    if (pos == std::string::npos) return "";
    pos += pattern.length();
    std::string out;
    for (size_t i = pos; i < json.size(); ++i) {
        char c = json[i];
        if (c == '\\' && i + 1 < json.size()) {
            char next = json[++i];
            switch (next) {
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                default: out.push_back(next); break;
            }
        } else if (c == '"') {
            break;
        } else {
            out.push_back(c);
        }
    }
    return out;
}

// JSON 字符串数组提取器 (用换行符连接)
std::string ExtractJsonStringArray(const std::string &json, const std::string &key) {
    std::string pattern = "\"" + key + "\":[";
    size_t pos = json.find(pattern);
    if (pos == std::string::npos) return "";
    pos += pattern.length();
    size_t end = json.find(']', pos);
    if (end == std::string::npos) return "";
    std::string arr = json.substr(pos, end - pos);
    std::string out;
    size_t cur = 0;
    while (cur < arr.size()) {
        size_t q1 = arr.find('"', cur);
        if (q1 == std::string::npos) break;
        size_t q2 = arr.find('"', q1 + 1);
        if (q2 == std::string::npos) break;
        if (!out.empty()) out.push_back('\n');
        out += arr.substr(q1 + 1, q2 - q1 - 1);
        cur = q2 + 1;
    }
    return out;
}

int ExtractJsonInt(const std::string &json, const std::string &key, int def_val = 0) {
    std::string pattern = "\"" + key + "\":";
    size_t pos = json.find(pattern);
    if (pos == std::string::npos) return def_val;
    pos += pattern.length();
    while (pos < json.length() && (json[pos] == ' ' || json[pos] == '\t')) pos++;
    size_t end = pos;
    while (end < json.length() && (isdigit(json[end]) || json[end] == '-')) end++;
    if (end == pos) return def_val;
    try {
        return std::stoi(json.substr(pos, end - pos));
    } catch (...) {
        return def_val;
    }
}

// 基于 WinHTTP 发送 HTTP POST 请求
bool WinHttpPost(const std::wstring &path, const std::string &json_body, std::string &out_response) {
    HINTERNET hSession = WinHttpOpen(L"StarlineSlintInjector/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, NULL, NULL, 0);
    if (!hSession) return false;

    HINTERNET hConnect = WinHttpConnect(hSession, SERVER_HOST, SERVER_PORT, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        return false;
    }

    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"POST", path.c_str(), NULL, NULL, NULL, 0);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    std::wstring headers = L"Content-Type: application/json; charset=utf-8\r\n";
    BOOL bSend = WinHttpSendRequest(hRequest, headers.c_str(), (DWORD)headers.length(),
                                    (LPVOID)json_body.c_str(), (DWORD)json_body.length(),
                                    (DWORD)json_body.length(), 0);
    if (!bSend) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    WinHttpReceiveResponse(hRequest, NULL);

    DWORD dwSize = 0;
    DWORD dwDownloaded = 0;
    std::string resp;
    do {
        dwSize = 0;
        if (!WinHttpQueryDataAvailable(hRequest, &dwSize)) break;
        if (dwSize == 0) break;
        std::vector<char> buf(dwSize + 1, 0);
        if (WinHttpReadData(hRequest, buf.data(), dwSize, &dwDownloaded)) {
            resp.append(buf.data(), dwDownloaded);
        }
    } while (dwSize > 0);

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    out_response = resp;
    return true;
}

// 基于 WinHTTP 发送 HTTP GET 请求
bool WinHttpGet(const std::wstring &path, std::string &out_response) {
    HINTERNET hSession = WinHttpOpen(L"StarlineSlintInjector/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, NULL, NULL, 0);
    if (!hSession) return false;

    HINTERNET hConnect = WinHttpConnect(hSession, SERVER_HOST, SERVER_PORT, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        return false;
    }

    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path.c_str(), NULL, NULL, NULL, 0);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    BOOL bSend = WinHttpSendRequest(hRequest, NULL, 0, NULL, 0, 0, 0);
    if (!bSend) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    WinHttpReceiveResponse(hRequest, NULL);

    DWORD dwSize = 0;
    DWORD dwDownloaded = 0;
    std::string resp;
    do {
        dwSize = 0;
        if (!WinHttpQueryDataAvailable(hRequest, &dwSize)) break;
        if (dwSize == 0) break;
        std::vector<char> buf(dwSize + 1, 0);
        if (WinHttpReadData(hRequest, buf.data(), dwSize, &dwDownloaded)) {
            resp.append(buf.data(), dwDownloaded);
        }
    } while (dwSize > 0);

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    out_response = resp;
    return true;
}

std::wstring GetTokenFilePath() {
    wchar_t exePath[MAX_PATH] = {0};
    GetModuleFileNameW(NULL, exePath, MAX_PATH);
    wchar_t *pSlash = wcsrchr(exePath, L'\\');
    if (pSlash) {
        *(pSlash + 1) = L'\0';
        return std::wstring(exePath) + L"starline_token.dat";
    }
    return L"starline_token.dat";
}

} // namespace

extern "C" {

bool starline_native_get_hwid(char *out_buf, int max_len) {
    if (!out_buf || max_len < 65) return false;

    DWORD volume_serial = 0;
    GetVolumeInformationW(L"C:\\", nullptr, 0, &volume_serial, nullptr, nullptr, nullptr, 0);

    wchar_t comp_name[MAX_COMPUTERNAME_LENGTH + 1] = {0};
    DWORD comp_name_len = MAX_COMPUTERNAME_LENGTH + 1;
    GetComputerNameW(comp_name, &comp_name_len);

    char comp_name_a[128] = {0};
    WideCharToMultiByte(CP_UTF8, 0, comp_name, -1, comp_name_a, sizeof(comp_name_a) - 1, nullptr, nullptr);

    char raw_hwid[256];
    snprintf(raw_hwid, sizeof(raw_hwid), "%s-%08lX", comp_name_a, volume_serial);

    HCRYPTPROV hProv = 0;
    HCRYPTHASH hHash = 0;
    if (!CryptAcquireContext(&hProv, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) return false;
    if (!CryptCreateHash(hProv, CALG_SHA_256, 0, 0, &hHash)) {
        CryptReleaseContext(hProv, 0);
        return false;
    }

    CryptHashData(hHash, reinterpret_cast<const BYTE *>(raw_hwid), static_cast<DWORD>(strlen(raw_hwid)), 0);

    BYTE hash_bytes[32];
    DWORD hash_len = sizeof(hash_bytes);
    CryptGetHashParam(hHash, HP_HASHVAL, hash_bytes, &hash_len, 0);

    CryptDestroyHash(hHash);
    CryptReleaseContext(hProv, 0);

    std::ostringstream ss;
    for (BYTE b : hash_bytes) {
        ss << std::hex << std::setw(2) << std::setfill('0') << (int)b;
    }
    std::string hex_str = ss.str();
    strncpy_s(out_buf, max_len, hex_str.c_str(), _TRUNCATE);
    return true;
}

bool starline_native_encode_token(const char *user, const char *pass, char *out_buf, int max_len) {
    if (!user || !pass || !out_buf || max_len < 16) return false;
    std::string raw = std::string(user) + "\t" + pass;
    std::string masked = raw;
    for (size_t i = 0; i < raw.size(); i++) {
        masked[i] = raw[i] ^ TOKEN_XOR_KEY[i % sizeof(TOKEN_XOR_KEY)];
    }
    std::string token = "STRTK_" + Base64Encode(masked);
    strncpy_s(out_buf, max_len, token.c_str(), _TRUNCATE);
    return true;
}

bool starline_native_decode_token(const char *token, char *out_user, int max_u, char *out_pass, int max_p) {
    if (!token || !out_user || !out_pass) return false;
    std::string tok(token);
    if (tok.rfind("STRTK_", 0) != 0) return false;
    std::string b64 = tok.substr(6);
    std::string masked = Base64Decode(b64);
    std::string raw = masked;
    for (size_t i = 0; i < masked.size(); i++) {
        raw[i] = masked[i] ^ TOKEN_XOR_KEY[i % sizeof(TOKEN_XOR_KEY)];
    }
    size_t tab = raw.find('\t');
    if (tab == std::string::npos) return false;
    std::string u = raw.substr(0, tab);
    std::string p = raw.substr(tab + 1);
    strncpy_s(out_user, max_u, u.c_str(), _TRUNCATE);
    strncpy_s(out_pass, max_p, p.c_str(), _TRUNCATE);
    return true;
}

bool starline_native_save_token(const char *token) {
    if (!token) return false;
    std::wstring path = GetTokenFilePath();
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) return false;
    ofs << token;
    return true;
}

bool starline_native_load_token(char *out_buf, int max_len) {
    if (!out_buf || max_len < 16) return false;
    std::wstring path = GetTokenFilePath();
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        // 尝试临时目录后备
        wchar_t tempPath[MAX_PATH];
        GetTempPathW(MAX_PATH, tempPath);
        ifs.open(std::wstring(tempPath) + L"starline_token.dat", std::ios::binary);
        if (!ifs.is_open()) return false;
    }
    std::string token;
    ifs >> token;
    if (token.rfind("STRTK_", 0) != 0) return false;
    strncpy_s(out_buf, max_len, token.c_str(), _TRUNCATE);
    return true;
}

void starline_native_clear_token(void) {
    std::wstring path = GetTokenFilePath();
    DeleteFileW(path.c_str());
    wchar_t tempPath[MAX_PATH];
    GetTempPathW(MAX_PATH, tempPath);
    DeleteFileW((std::wstring(tempPath) + L"starline_token.dat").c_str());
}

static HWND FindOwnMainWindow() {
    DWORD myPid = GetCurrentProcessId();
    HWND cur = GetTopWindow(nullptr);
    while (cur) {
        DWORD pid = 0;
        GetWindowThreadProcessId(cur, &pid);
        if (pid == myPid && IsWindowVisible(cur)) {
            return cur;
        }
        cur = GetNextWindow(cur, GW_HWNDNEXT);
    }
    return nullptr;
}

static bool g_resizing = false;
static int g_resize_mask = 0; // bit0=Left, bit1=Right, bit2=Top, bit3=Bottom
static POINT g_resize_start_pt = {0, 0};
static RECT g_resize_start_rect = {0, 0, 0, 0};

void starline_native_apply_backdrop(void) {
    HWND found = FindOwnMainWindow();
    if (!found) return;

    // 启用深色模式属性，确保任务栏预览与系统效果一致
    BOOL dark = TRUE;
    DwmSetWindowAttribute(found, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));

    // 为无边框透明圆角窗口保留圆角裁切与系统阴影
    DWORD corner = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute(found, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner, sizeof(corner));
}

void starline_native_start_drag(void) {
    HWND hwnd = FindOwnMainWindow();
    if (!hwnd) return;
    ReleaseCapture();
    SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
}

void starline_native_minimize(void) {
    HWND hwnd = FindOwnMainWindow();
    if (!hwnd) return;
    ShowWindow(hwnd, SW_MINIMIZE);
}

bool starline_native_toggle_maximize(void) {
    HWND hwnd = FindOwnMainWindow();
    if (!hwnd) return false;
    if (IsZoomed(hwnd)) {
        ShowWindow(hwnd, SW_RESTORE);
        return false;
    } else {
        ShowWindow(hwnd, SW_MAXIMIZE);
        return true;
    }
}

void starline_native_begin_resize(int edge_mask) {
    HWND hwnd = FindOwnMainWindow();
    if (!hwnd || IsZoomed(hwnd)) return;
    g_resizing = true;
    g_resize_mask = edge_mask;
    GetCursorPos(&g_resize_start_pt);
    GetWindowRect(hwnd, &g_resize_start_rect);
}

void starline_native_update_resize(void) {
    if (!g_resizing) return;
    HWND hwnd = FindOwnMainWindow();
    if (!hwnd) return;

    POINT cur = {0, 0};
    GetCursorPos(&cur);
    int dx = cur.x - g_resize_start_pt.x;
    int dy = cur.y - g_resize_start_pt.y;

    UINT dpi = GetDpiForWindow(hwnd);
    if (dpi == 0) dpi = 96;
    int min_w = MulDiv(820, dpi, 96);
    int min_h = MulDiv(540, dpi, 96);

    int left = g_resize_start_rect.left;
    int top = g_resize_start_rect.top;
    int right = g_resize_start_rect.right;
    int bottom = g_resize_start_rect.bottom;

    if (g_resize_mask & 1) { // Left
        left = g_resize_start_rect.left + dx;
        if (right - left < min_w) left = right - min_w;
    }
    if (g_resize_mask & 2) { // Right
        right = g_resize_start_rect.right + dx;
        if (right - left < min_w) right = left + min_w;
    }
    if (g_resize_mask & 4) { // Top
        top = g_resize_start_rect.top + dy;
        if (bottom - top < min_h) top = bottom - min_h;
    }
    if (g_resize_mask & 8) { // Bottom
        bottom = g_resize_start_rect.bottom + dy;
        if (bottom - top < min_h) bottom = top + min_h;
    }

    SetWindowPos(hwnd, nullptr, left, top, right - left, bottom - top, SWP_NOZORDER | SWP_NOACTIVATE);
}

void starline_native_end_resize(void) {
    g_resizing = false;
    g_resize_mask = 0;
}

bool starline_native_handshake(char *out_status, int max_st,
                             char *out_version, int max_ver,
                             char *out_supported, int max_sp,
                             char *out_changelog, int max_cl) {
    std::string resp;
    if (!WinHttpGet(L"/api/client/handshake", resp)) {
        if (out_status) strncpy_s(out_status, max_st, "OFFLINE", _TRUNCATE);
        return false;
    }

    int code = ExtractJsonInt(resp, "code", -1);
    if (code != 0) {
        if (out_status) strncpy_s(out_status, max_st, "ERROR", _TRUNCATE);
        return false;
    }

    std::string status = ExtractJsonString(resp, "status");
    if (status.empty()) status = "ONLINE";
    if (out_status) strncpy_s(out_status, max_st, status.c_str(), _TRUNCATE);

    std::string dll_ver = ExtractJsonString(resp, "dllVersion");
    if (dll_ver.empty()) dll_ver = "1.0.8";
    if (out_version) strncpy_s(out_version, max_ver, dll_ver.c_str(), _TRUNCATE);

    if (out_supported) {
        std::string supported = ExtractJsonStringArray(resp, "supportedVersions");
        if (supported.empty()) {
            supported = "Minecraft 1.8.9 Vanilla\nMinecraft 1.8.9 Forge\nMinecraft 1.8.9 OptiFine\nLunar Client 1.8.9\nBadlion Client 1.8.9\nFeather Client 1.8.9";
        }
        strncpy_s(out_supported, max_sp, supported.c_str(), _TRUNCATE);
    }

    if (out_changelog) {
        std::string cl = ExtractJsonString(resp, "changelog");
        if (cl.empty()) {
            cl = "v1.0.8\n- Backtrack 服务端位置碰撞箱渲染\n- BedWars 己方床位白名单保护\n- IRC 与心跳同步合并，按游戏名称匹配同步";
        }
        strncpy_s(out_changelog, max_cl, cl.c_str(), _TRUNCATE);
    }

    return true;
}

int starline_native_fetch_avatar(const char *username, unsigned char *out_buf, int max_len) {
    if (!username || !username[0] || !out_buf || max_len <= 0) return 0;

    wchar_t w_user[128] = {0};
    MultiByteToWideChar(CP_UTF8, 0, username, -1, w_user, 127);
    std::wstring path = L"/api/client/avatar?username=";
    path += w_user;

    std::string resp;
    if (!WinHttpGet(path, resp)) return 0;
    if (resp.size() < 8) return 0;
    // 验证 PNG 文件头签名
    if (static_cast<unsigned char>(resp[0]) != 0x89 || resp[1] != 'P' || resp[2] != 'N' || resp[3] != 'G') {
        return 0;
    }
    int copy_len = (static_cast<int>(resp.size()) < max_len) ? static_cast<int>(resp.size()) : max_len;
    memcpy(out_buf, resp.data(), copy_len);
    return copy_len;
}

bool starline_native_auth(const char *username, const char *password, const char *hwid,
                        char *out_session, int max_s,
                        char *out_role, int max_r,
                        char *out_expires, int max_e,
                        char *out_err, int max_err) {
    std::ostringstream ss;
    ss << "{\"username\":\"" << EscapeJson(username) << "\",\"password\":\"" << EscapeJson(password)
       << "\",\"hwid\":\"" << EscapeJson(hwid) << "\",\"version\":\"1.0.8\"}";

    std::string resp;
    if (!WinHttpPost(L"/api/client/auth", ss.str(), resp)) {
        if (out_err) strncpy_s(out_err, max_err, "无法连接服务器 (154.12.90.5:8080)", _TRUNCATE);
        return false;
    }

    int code = ExtractJsonInt(resp, "code", -1);
    if (code != 0) {
        std::string msg = ExtractJsonString(resp, "msg");
        if (msg.empty()) msg = "登录失败，错误码: " + std::to_string(code);
        if (out_err) strncpy_s(out_err, max_err, msg.c_str(), _TRUNCATE);
        return false;
    }

    std::string session = ExtractJsonString(resp, "sessionToken");
    std::string role = ExtractJsonString(resp, "role");
    if (role.empty()) role = "USER";
    std::string expires = ExtractJsonString(resp, "expiresAt");

    if (out_session) strncpy_s(out_session, max_s, session.c_str(), _TRUNCATE);
    if (out_role) strncpy_s(out_role, max_r, role.c_str(), _TRUNCATE);
    if (out_expires) strncpy_s(out_expires, max_e, expires.c_str(), _TRUNCATE);
    return true;
}

bool starline_native_register(const char *username, const char *password, char *out_err, int max_err) {
    std::ostringstream ss;
    ss << "{\"username\":\"" << EscapeJson(username) << "\",\"password\":\"" << EscapeJson(password) << "\"}";

    std::string resp;
    if (!WinHttpPost(L"/api/client/register", ss.str(), resp)) {
        if (out_err) strncpy_s(out_err, max_err, "无法连接服务器", _TRUNCATE);
        return false;
    }

    int code = ExtractJsonInt(resp, "code", -1);
    if (code != 0) {
        std::string msg = ExtractJsonString(resp, "msg");
        if (msg.empty()) msg = "注册失败，错误码: " + std::to_string(code);
        if (out_err) strncpy_s(out_err, max_err, msg.c_str(), _TRUNCATE);
        return false;
    }
    return true;
}

bool starline_native_card_activate(const char *session_token, const char *card_key,
                                 char *out_expires, int max_e,
                                 char *out_err, int max_err) {
    std::ostringstream ss;
    ss << "{\"sessionToken\":\"" << EscapeJson(session_token) << "\",\"cardKey\":\"" << EscapeJson(card_key) << "\"}";

    std::string resp;
    if (!WinHttpPost(L"/api/client/card/activate", ss.str(), resp)) {
        if (out_err) strncpy_s(out_err, max_err, "无法连接服务器", _TRUNCATE);
        return false;
    }

    int code = ExtractJsonInt(resp, "code", -1);
    if (code != 0) {
        std::string msg = ExtractJsonString(resp, "msg");
        if (msg.empty()) msg = "卡密激活失败";
        if (out_err) strncpy_s(out_err, max_err, msg.c_str(), _TRUNCATE);
        return false;
    }

    std::string exp = ExtractJsonString(resp, "expiresAt");
    if (out_expires && !exp.empty()) strncpy_s(out_expires, max_e, exp.c_str(), _TRUNCATE);
    return true;
}

bool starline_native_change_password(const char *session_token, const char *old_pass, const char *new_pass,
                                   char *out_err, int max_err) {
    std::ostringstream ss;
    ss << "{\"sessionToken\":\"" << EscapeJson(session_token) << "\",\"oldPassword\":\"" << EscapeJson(old_pass)
       << "\",\"newPassword\":\"" << EscapeJson(new_pass) << "\"}";

    std::string resp;
    if (!WinHttpPost(L"/api/client/change-password", ss.str(), resp)) {
        if (out_err) strncpy_s(out_err, max_err, "无法连接服务器", _TRUNCATE);
        return false;
    }

    int code = ExtractJsonInt(resp, "code", -1);
    if (code != 0) {
        std::string msg = ExtractJsonString(resp, "msg");
        if (msg.empty()) msg = "密码修改失败";
        if (out_err) strncpy_s(out_err, max_err, msg.c_str(), _TRUNCATE);
        return false;
    }
    return true;
}

unsigned long starline_native_find_minecraft(char *out_name, int max_n) {
    // 1. 通过 LWJGL 窗口句柄快速定位
    HWND hwnd = FindWindowA("LWJGL", nullptr);
    if (!hwnd) hwnd = FindWindowA("GLFW30", nullptr);
    if (hwnd) {
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid != 0) {
            if (out_name) strncpy_s(out_name, max_n, "javaw.exe (LWJGL Window)", _TRUNCATE);
            return pid;
        }
    }

    // 2. 遍历进程快照匹配 java / javaw 进程，并校验 lwjgl.dll
    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap == INVALID_HANDLE_VALUE) return 0;

    PROCESSENTRY32W pe;
    pe.dwSize = sizeof(pe);

    unsigned long matched_pid = 0;

    if (Process32FirstW(hSnap, &pe)) {
        do {
            std::wstring procName = pe.szExeFile;
            for (auto &c : procName) c = towlower(c);

            if (procName == L"javaw.exe" || procName == L"java.exe" ||
                procName == L"minecraft.exe" || procName == L"hmcl.exe") {
                
                HANDLE hProc = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pe.th32ProcessID);
                if (hProc) {
                    HMODULE hMods[1024];
                    DWORD cbNeeded = 0;
                    if (EnumProcessModules(hProc, hMods, sizeof(hMods), &cbNeeded)) {
                        DWORD modCount = cbNeeded / sizeof(HMODULE);
                        for (DWORD i = 0; i < modCount; i++) {
                            wchar_t modName[MAX_PATH];
                            if (GetModuleBaseNameW(hProc, hMods[i], modName, MAX_PATH)) {
                                std::wstring mn = modName;
                                for (auto &c : mn) c = towlower(c);
                                if (mn == L"lwjgl64.dll" || mn == L"lwjgl.dll") {
                                    matched_pid = pe.th32ProcessID;
                                    break;
                                }
                            }
                        }
                    }
                    CloseHandle(hProc);
                }
                if (matched_pid != 0) break;
            }
        } while (Process32NextW(hSnap, &pe));
    }
    CloseHandle(hSnap);

    if (matched_pid != 0 && out_name) {
        strncpy_s(out_name, max_n, "javaw.exe (Minecraft 1.8.9)", _TRUNCATE);
    }
    return matched_pid;
}

bool starline_native_download_and_inject(unsigned long pid, const char *session_token, const char *username,
                                      starline_progress_callback cb,
                                      char *out_err, int max_err) {
    if (cb) cb(15, "正在校验会话权限并请求核心二进制包...");

    // 1. 下载 StarlineNative.dll
    wchar_t temp_dir[MAX_PATH];
    GetTempPathW(MAX_PATH, temp_dir);
    std::wstring dll_path_w = std::wstring(temp_dir) + L"StarlineNative.dll";

    HINTERNET hSession = WinHttpOpen(L"StarlineSlintInjector/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, NULL, NULL, 0);
    if (!hSession) {
        if (out_err) strncpy_s(out_err, max_err, "初始化网络会话失败", _TRUNCATE);
        return false;
    }

    HINTERNET hConnect = WinHttpConnect(hSession, SERVER_HOST, SERVER_PORT, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        if (out_err) strncpy_s(out_err, max_err, "连接鉴权中心失败", _TRUNCATE);
        return false;
    }

    std::wstring path_w = L"/api/client/download/dll?token=";
    wchar_t w_token[512] = {0};
    MultiByteToWideChar(CP_UTF8, 0, session_token, -1, w_token, 512);
    path_w += w_token;

    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path_w.c_str(), NULL, NULL, NULL, 0);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        if (out_err) strncpy_s(out_err, max_err, "创建下载请求失败", _TRUNCATE);
        return false;
    }

    if (!WinHttpSendRequest(hRequest, NULL, 0, NULL, 0, 0, 0) || !WinHttpReceiveResponse(hRequest, NULL)) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        if (out_err) strncpy_s(out_err, max_err, "下载请求响应超时", _TRUNCATE);
        return false;
    }

    DWORD status_code = 0;
    DWORD sc_len = sizeof(status_code);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &sc_len, WINHTTP_NO_HEADER_INDEX);

    if (status_code != 200) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        if (out_err) strncpy_s(out_err, max_err, "下载拒绝：令牌已消费或已失效", _TRUNCATE);
        return false;
    }

    if (cb) cb(40, "正在接收动态链接库数据流...");

    DWORD dwSize = 0;
    DWORD dwDownloaded = 0;
    std::vector<char> buf(8192);
    std::string payload;

    do {
        dwSize = 0;
        if (!WinHttpQueryDataAvailable(hRequest, &dwSize)) break;
        if (dwSize == 0) break;
        if (dwSize > buf.size()) buf.resize(dwSize);
        if (WinHttpReadData(hRequest, buf.data(), dwSize, &dwDownloaded)) {
            payload.append(buf.data(), dwDownloaded);
        }
    } while (dwSize > 0);

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    // 校验返回体是否为合法 PE 二进制文件，避免服务端业务错误 JSON 被误保存
    if (payload.size() < 2 || payload[0] != 'M' || payload[1] != 'Z') {
        std::string msg = ExtractJsonString(payload, "msg");
        if (msg.empty()) msg = "下载失败：授权无效或服务端未发布 DLL";
        if (out_err) strncpy_s(out_err, max_err, msg.c_str(), _TRUNCATE);
        return false;
    }

    std::ofstream ofs(dll_path_w, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        if (out_err) strncpy_s(out_err, max_err, "无法写入临时目录文件", _TRUNCATE);
        return false;
    }
    ofs.write(payload.data(), payload.size());
    ofs.close();

    if (cb) cb(65, "正在写入会话配置...");

    // 2. 写入 %TEMP%\starline_session.ini 供 DLL 读取
    std::wstring ini_path = std::wstring(temp_dir) + L"starline_session.ini";
    std::ofstream ini_ofs(ini_path, std::ios::trunc);
    if (ini_ofs.is_open()) {
        ini_ofs << "token=" << session_token << "\n";
        ini_ofs << "username=" << (username ? username : "") << "\n";
        ini_ofs.close();
    }

    if (cb) cb(80, "正在附加目标进程并分配内存空间...");

    // 3. 执行远程注入
    HANDLE hProcess = OpenProcess(PROCESS_ALL_ACCESS, FALSE, pid);
    if (!hProcess) {
        if (out_err) strncpy_s(out_err, max_err, "无法打开游戏进程句柄 (请以管理员身份运行注入器)", _TRUNCATE);
        return false;
    }

    size_t path_bytes = (dll_path_w.length() + 1) * sizeof(wchar_t);
    void *pRemotePath = VirtualAllocEx(hProcess, NULL, path_bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!pRemotePath) {
        CloseHandle(hProcess);
        if (out_err) strncpy_s(out_err, max_err, "在目标进程中分配虚拟内存失败", _TRUNCATE);
        return false;
    }

    if (!WriteProcessMemory(hProcess, pRemotePath, dll_path_w.c_str(), path_bytes, NULL)) {
        VirtualFreeEx(hProcess, pRemotePath, 0, MEM_RELEASE);
        CloseHandle(hProcess);
        if (out_err) strncpy_s(out_err, max_err, "写入目标进程内存失败", _TRUNCATE);
        return false;
    }

    if (cb) cb(90, "正在创建远程执行线程 LoadLibraryW...");

    LPTHREAD_START_ROUTINE pfnLoadLib = (LPTHREAD_START_ROUTINE)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW");
    HANDLE hThread = CreateRemoteThread(hProcess, NULL, 0, pfnLoadLib, pRemotePath, 0, NULL);
    if (!hThread) {
        VirtualFreeEx(hProcess, pRemotePath, 0, MEM_RELEASE);
        CloseHandle(hProcess);
        if (out_err) strncpy_s(out_err, max_err, "创建远程线程失败", _TRUNCATE);
        return false;
    }

    WaitForSingleObject(hThread, 6000);
    CloseHandle(hThread);
    VirtualFreeEx(hProcess, pRemotePath, 0, MEM_RELEASE);
    CloseHandle(hProcess);

    if (cb) cb(100, "StarlineNative.dll 注入成功！");
    return true;
}

bool starline_native_heartbeat(const char *session_token, const char *ingame_name,
                             char *out_expires, int max_e,
                             char *out_synced_users, int max_u,
                             char *out_err, int max_err) {
    std::ostringstream ss;
    ss << "{\"sessionToken\":\"" << EscapeJson(session_token) << "\"";
    if (ingame_name && ingame_name[0]) {
        ss << ",\"ingameName\":\"" << EscapeJson(ingame_name) << "\"";
    }
    ss << "}";

    std::string resp;
    if (!WinHttpPost(L"/api/client/heartbeat", ss.str(), resp)) {
        if (out_err) strncpy_s(out_err, max_err, "心跳超时", _TRUNCATE);
        return false;
    }

    int code = ExtractJsonInt(resp, "code", -1);
    if (code != 0) {
        std::string msg = ExtractJsonString(resp, "msg");
        if (msg.empty()) msg = "心跳失效";
        if (out_err) strncpy_s(out_err, max_err, msg.c_str(), _TRUNCATE);
        return false;
    }

    std::string exp = ExtractJsonString(resp, "expiresAt");
    if (out_expires && !exp.empty()) strncpy_s(out_expires, max_e, exp.c_str(), _TRUNCATE);

    if (out_synced_users) {
        strncpy_s(out_synced_users, max_u, "OK", _TRUNCATE);
    }
    return true;
}

} // extern "C"
