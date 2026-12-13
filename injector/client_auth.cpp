#include "client_auth.hpp"

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#include <wincrypt.h>
#endif

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <thread>
#include <vector>

namespace StarlineAuth {

namespace {

std::atomic<bool> g_heartbeat_running{false};
std::thread g_heartbeat_thread;

std::wstring to_wide(const std::string &str) {
    if (str.empty()) return L"";
    int size = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, nullptr, 0);
    std::wstring wstr(size, 0);
    MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, &wstr[0], size);
    if (!wstr.empty() && wstr.back() == L'\0') wstr.pop_back();
    return wstr;
}

std::string compute_sha256(const std::string &input) {
#ifdef _WIN32
    HCRYPTPROV hProv = 0;
    HCRYPTHASH hHash = 0;
    if (!CryptAcquireContext(&hProv, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) {
        return input;
    }
    if (!CryptCreateHash(hProv, CALG_SHA_256, 0, 0, &hHash)) {
        CryptReleaseContext(hProv, 0);
        return input;
    }
    CryptHashData(hHash, (const BYTE*)input.c_str(), (DWORD)input.length(), 0);
    DWORD hashLen = 32;
    BYTE hashBuf[32];
    CryptGetHashParam(hHash, HP_HASHVAL, hashBuf, &hashLen, 0);
    CryptDestroyHash(hHash);
    CryptReleaseContext(hProv, 0);

    std::ostringstream oss;
    for (DWORD i = 0; i < hashLen; i++) {
        oss << std::hex << std::setw(2) << std::setfill('0') << (int)hashBuf[i];
    }
    return oss.str();
#else
    return input;
#endif
}

std::string extract_json_field(const std::string &json, const std::string &field) {
    std::string key = "\"" + field + "\":";
    size_t pos = json.find(key);
    if (pos == std::string::npos) return "";
    pos += key.length();

    // 跳过空格
    while (pos < json.length() && (json[pos] == ' ' || json[pos] == '\t')) pos++;
    if (pos >= json.length()) return "";

    if (json[pos] == '\"') {
        pos++;
        size_t end = json.find('\"', pos);
        if (end == std::string::npos) return "";
        return json.substr(pos, end - pos);
    } else {
        size_t end = pos;
        while (end < json.length() && json[end] != ',' && json[end] != '}' && json[end] != ' ' && json[end] != '\r' && json[end] != '\n') {
            end++;
        }
        return json.substr(pos, end - pos);
    }
}

// 获取 token 存储文件路径
std::filesystem::path get_token_file_path() {
    std::filesystem::path p = "starline_token.dat";
#ifdef _WIN32
    char exe_path[MAX_PATH];
    if (GetModuleFileNameA(NULL, exe_path, MAX_PATH)) {
        std::filesystem::path ep(exe_path);
        p = ep.parent_path() / "starline_token.dat";
    }
#endif
    return p;
}

// 简单高效的 Base64 编解码与异或混淆
std::string base64_encode(const std::vector<uint8_t> &data) {
    static const char *kChars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    int val = 0, valb = -6;
    for (uint8_t c : data) {
        val = (val << 8) + c;
        valb += 8;
        while (valb >= 0) {
            out.push_back(kChars[(val >> valb) & 0x3F]);
            valb -= 6;
        }
    }
    if (valb > -6) out.push_back(kChars[((val << 8) >> (valb + 8)) & 0x3F]);
    while (out.size() % 4) out.push_back('=');
    return out;
}

std::vector<uint8_t> base64_decode(const std::string &in) {
    std::vector<uint8_t> out;
    std::vector<int> T(256, -1);
    for (int i = 0; i < 64; i++) {
        static const char *kChars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        T[(unsigned char)kChars[i]] = i;
    }
    int val = 0, valb = -8;
    for (unsigned char c : in) {
        if (T[c] == -1) break;
        val = (val << 6) + T[c];
        valb += 6;
        if (valb >= 0) {
            out.push_back(uint8_t((val >> valb) & 0xFF));
            valb -= 8;
        }
    }
    return out;
}

} // namespace

std::string GetHardwareId() {
#ifdef _WIN32
    std::string raw;
    // 1. 读取注册表 MachineGuid
    HKEY hKey;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Cryptography", 0, KEY_READ | KEY_WOW64_64KEY, &hKey) == ERROR_SUCCESS) {
        char guid[256] = {0};
        DWORD size = sizeof(guid);
        if (RegQueryValueExA(hKey, "MachineGuid", NULL, NULL, (LPBYTE)guid, &size) == ERROR_SUCCESS) {
            raw += guid;
        }
        RegCloseKey(hKey);
    }

    // 2. 结合系统盘卷序列号
    DWORD volSerial = 0;
    if (GetVolumeInformationA("C:\\", NULL, 0, &volSerial, NULL, NULL, NULL, 0)) {
        raw += "-" + std::to_string(volSerial);
    }

    if (raw.empty()) {
        raw = "STARLINE_DEFAULT_HWID_2026";
    }

    return compute_sha256(raw);
#else
    return "LINUX_HWID_PLACEHOLDER";
#endif
}

std::string EncodeCredentialToken(const std::string &username, const std::string &password) {
    if (username.empty() || password.empty()) return "";
    std::string raw = username + "\t" + password;
    std::vector<uint8_t> masked(raw.size());
    const uint8_t kKey = 0x5C;
    for (size_t i = 0; i < raw.size(); i++) {
        masked[i] = (uint8_t)(raw[i] ^ (kKey + (i % 7)));
    }
    return "STRTK_" + base64_encode(masked);
}

bool DecodeCredentialToken(const std::string &token, std::string &out_username, std::string &out_password) {
    if (token.length() < 7 || token.rfind("STRTK_", 0) != 0) return false;
    std::string b64 = token.substr(6);
    std::vector<uint8_t> masked = base64_decode(b64);
    if (masked.empty()) return false;
    
    std::string raw;
    raw.resize(masked.size());
    const uint8_t kKey = 0x5C;
    for (size_t i = 0; i < masked.size(); i++) {
        raw[i] = (char)(masked[i] ^ (kKey + (i % 7)));
    }

    size_t tab = raw.find('\t');
    if (tab == std::string::npos) return false;
    out_username = raw.substr(0, tab);
    out_password = raw.substr(tab + 1);
    return (!out_username.empty() && !out_password.empty());
}

bool SaveToken(const std::string &token) {
    try {
        std::filesystem::path p = get_token_file_path();
        std::ofstream out(p, std::ios::trunc);
        if (!out) return false;
        out << token;
        return true;
    } catch (...) {
        return false;
    }
}

std::string LoadSavedToken() {
    try {
        std::filesystem::path p = get_token_file_path();
        if (!std::filesystem::exists(p)) return "";
        std::ifstream in(p);
        if (!in) return "";
        std::string token;
        std::getline(in, token);
        // trim
        while (!token.empty() && (token.back() == '\r' || token.back() == '\n' || token.back() == ' ')) token.pop_back();
        return token;
    } catch (...) {
        return "";
    }
}

void ClearSavedToken() {
    try {
        std::filesystem::path p = get_token_file_path();
        if (std::filesystem::exists(p)) {
            std::filesystem::remove(p);
        }
    } catch (...) {}
}

AuthResult Authenticate(const AuthConfig &config) {
    AuthResult res;
#ifdef _WIN32
    HINTERNET hSession = WinHttpOpen(L"StarlineInjectorQt/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        res.error_message = "网络组件初始化失败 (WinHttpOpen)";
        return res;
    }

    std::wstring wHost = to_wide(config.host);
    HINTERNET hConnect = WinHttpConnect(hSession, wHost.c_str(), (INTERNET_PORT)config.port, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        res.error_message = "无法连接至鉴权服务端 " + config.host + ":" + std::to_string(config.port);
        return res;
    }

    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"POST", L"/api/client/auth", NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        res.error_message = "创建 HTTP 请求失败";
        return res;
    }

    std::string hwid = GetHardwareId();
    std::string body = "{\"username\":\"" + config.username + "\",\"password\":\"" + config.password +
                       "\",\"hwid\":\"" + hwid + "\",\"version\":\"" + config.version + "\"}";

    LPCWSTR headers = L"Content-Type: application/json; charset=utf-8\r\n";
    BOOL bSend = WinHttpSendRequest(hRequest, headers, (DWORD)-1, (LPVOID)body.c_str(), (DWORD)body.length(), (DWORD)body.length(), 0);
    if (!bSend || !WinHttpReceiveResponse(hRequest, NULL)) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        res.error_message = "鉴权请求发送超时或服务端未响应";
        return res;
    }

    std::string respBody;
    DWORD dwSize = 0;
    do {
        DWORD dwDownloaded = 0;
        WinHttpQueryDataAvailable(hRequest, &dwSize);
        if (dwSize == 0) break;
        std::vector<char> buf(dwSize + 1);
        WinHttpReadData(hRequest, buf.data(), dwSize, &dwDownloaded);
        respBody.append(buf.data(), dwDownloaded);
    } while (dwSize > 0);

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    std::string code = extract_json_field(respBody, "code");
    if (code == "0") {
        res.success = true;
        res.session_token = extract_json_field(respBody, "sessionToken");
        res.username = extract_json_field(respBody, "username");
        res.expires_at = extract_json_field(respBody, "expiresAt");
        res.role = extract_json_field(respBody, "role");
    } else {
        std::string msg = extract_json_field(respBody, "msg");
        res.error_message = msg.empty() ? ("鉴权失败，错误码: " + code) : msg;
    }
#else
    res.error_message = "非 Windows 平台暂不支持 WinHTTP 鉴权";
#endif
    return res;
}

bool DownloadClientDll(const std::string &session_token, std::string &out_dll_path, std::string &error) {
#ifdef _WIN32
    HINTERNET hSession = WinHttpOpen(L"StarlineInjectorQt/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        error = "网络初始化失败";
        return false;
    }

    std::wstring wHost = to_wide(SERVER_HOST);
    HINTERNET hConnect = WinHttpConnect(hSession, wHost.c_str(), (INTERNET_PORT)SERVER_PORT, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        error = "连接服务端失败";
        return false;
    }

    std::wstring path = L"/api/client/download/dll?token=" + to_wide(session_token);
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path.c_str(), NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0);

    BOOL bSend = WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
    if (!bSend || !WinHttpReceiveResponse(hRequest, NULL)) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        error = "请求下载模块超时";
        return false;
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);

    if (statusCode != 200) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        error = "云端模块下载拒绝 (HTTP " + std::to_string(statusCode) + ")";
        return false;
    }

    char tempPath[MAX_PATH];
    DWORD len = GetTempPathA(MAX_PATH, tempPath);
    if (len == 0 || len >= MAX_PATH) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        error = "获取临时目录失败";
        return false;
    }

    std::string dllDest = std::string(tempPath) + "StarlineNative.dll";
    std::ofstream outFile(dllDest, std::ios::binary | std::ios::trunc);
    if (!outFile) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        error = "无法在临时目录创建目标 DLL 文件: " + dllDest;
        return false;
    }

    DWORD dwSize = 0;
    do {
        DWORD dwDownloaded = 0;
        WinHttpQueryDataAvailable(hRequest, &dwSize);
        if (dwSize == 0) break;
        std::vector<char> buf(dwSize);
        if (WinHttpReadData(hRequest, buf.data(), dwSize, &dwDownloaded) && dwDownloaded > 0) {
            outFile.write(buf.data(), dwDownloaded);
        }
    } while (dwSize > 0);

    outFile.close();
    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    out_dll_path = dllDest;
    return true;
#else
    error = "非 Windows 平台暂不支持";
    return false;
#endif
}

bool WriteSessionConfig(const std::string &session_token, const std::string &username) {
#ifdef _WIN32
    char tempPath[MAX_PATH];
    DWORD len = GetTempPathA(MAX_PATH, tempPath);
    if (len > 0 && len < MAX_PATH) {
        std::string path = std::string(tempPath) + "starline_session.ini";
        std::ofstream out(path, std::ios::trunc);
        if (out) {
            out << "[session]\n";
            out << "host=" << SERVER_HOST << "\n";
            out << "port=" << SERVER_PORT << "\n";
            out << "token=" << session_token << "\n";
            out << "username=" << username << "\n";
            return true;
        }
    }
#endif
    return false;
}

void StartHeartbeat(const std::string &session_token) {
    if (g_heartbeat_running.load()) return;
    g_heartbeat_running.store(true);

    g_heartbeat_thread = std::thread([session_token]() {
        while (g_heartbeat_running.load()) {
            std::this_thread::sleep_for(std::chrono::seconds(30));
            if (!g_heartbeat_running.load()) break;

#ifdef _WIN32
            HINTERNET hSession = WinHttpOpen(L"StarlineHeartbeat/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
            if (!hSession) continue;

            std::wstring wHost = to_wide(SERVER_HOST);
            HINTERNET hConnect = WinHttpConnect(hSession, wHost.c_str(), (INTERNET_PORT)SERVER_PORT, 0);
            if (!hConnect) {
                WinHttpCloseHandle(hSession);
                continue;
            }

            std::wstring path = L"/api/client/heartbeat?token=" + to_wide(session_token);
            HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"POST", path.c_str(), NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
            if (hRequest) {
                WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
                WinHttpReceiveResponse(hRequest, NULL);
                WinHttpCloseHandle(hRequest);
            }
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
#endif
        }
    });
    g_heartbeat_thread.detach();
}

void StopHeartbeat() {
    g_heartbeat_running.store(false);
}

} // namespace StarlineAuth
