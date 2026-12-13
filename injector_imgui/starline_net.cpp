#include "starline_net.hpp"

#include <winhttp.h>
#include <wincrypt.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <commdlg.h>
#include <shlobj.h>
#include <objbase.h>
#include <gdiplus.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#include "stb_image.h"

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "gdiplus.lib")

namespace starline {
namespace {

constexpr const wchar_t *kServerHost = L"154.12.90.5";
constexpr INTERNET_PORT kServerPort = 8080;

constexpr uint8_t kTokenXorKey[16] = {
    0x53, 0x74, 0x61, 0x72, 0x6C, 0x69, 0x6E, 0x65,
    0x5F, 0x4B, 0x65, 0x79, 0x5F, 0x32, 0x36, 0x21
};

std::wstring Utf8ToWide(const std::string &s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

std::string WideToUtf8(const std::wstring &w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

std::string JsonEscape(const std::string &in) {
    std::string out;
    out.reserve(in.size() + 8);
    for (char c : in) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default: out.push_back(c); break;
        }
    }
    return out;
}

std::string ExtractJsonString(const std::string &json, const std::string &key) {
    std::string pat = "\"" + key + "\":\"";
    size_t pos = json.find(pat);
    if (pos == std::string::npos) return {};
    pos += pat.size();
    std::string out;
    for (size_t i = pos; i < json.size(); ++i) {
        char c = json[i];
        if (c == '\\' && i + 1 < json.size()) {
            char nx = json[++i];
            switch (nx) {
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            default: out.push_back(nx); break;
            }
        } else if (c == '"') {
            break;
        } else {
            out.push_back(c);
        }
    }
    return out;
}

int ExtractJsonInt(const std::string &json, const std::string &key, int def_val) {
    std::string pat = "\"" + key + "\":";
    size_t pos = json.find(pat);
    if (pos == std::string::npos) return def_val;
    pos += pat.size();
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) ++pos;
    if (pos >= json.size() || (json[pos] != '-' && !std::isdigit((unsigned char)json[pos]))) return def_val;
    return std::atoi(json.c_str() + pos);
}

bool ExtractJsonBool(const std::string &json, const std::string &key, bool def_val) {
    std::string pat = "\"" + key + "\":";
    size_t pos = json.find(pat);
    if (pos == std::string::npos) return def_val;
    pos += pat.size();
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) ++pos;
    if (json.compare(pos, 4, "true") == 0) return true;
    if (json.compare(pos, 5, "false") == 0) return false;
    return def_val;
}

std::vector<std::string> ExtractJsonStringArray(const std::string &json, const std::string &key) {
    std::vector<std::string> res;
    std::string pat = "\"" + key + "\":[";
    size_t pos = json.find(pat);
    if (pos == std::string::npos) return res;
    pos += pat.size();
    size_t end = json.find(']', pos);
    if (end == std::string::npos) return res;
    while (pos < end) {
        size_t q1 = json.find('"', pos);
        if (q1 == std::string::npos || q1 >= end) break;
        size_t q2 = json.find('"', q1 + 1);
        if (q2 == std::string::npos || q2 >= end) break;
        res.push_back(json.substr(q1 + 1, q2 - q1 - 1));
        pos = q2 + 1;
    }
    return res;
}

struct HttpResp {
    DWORD status = 0;
    std::vector<uint8_t> body;
    std::string text() const { return std::string(reinterpret_cast<const char *>(body.data()), body.size()); }
};

bool WinHttpCall(const wchar_t *method, const std::wstring &path,
                 const void *body_ptr, DWORD body_len,
                 const std::wstring &extra_headers, HttpResp &out) {
    out = {};
    HINTERNET hSession = WinHttpOpen(L"StarlineLoader/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0);
    if (!hSession) return false;
    WinHttpSetTimeouts(hSession, 8000, 8000, 15000, 30000);

    HINTERNET hConnect = WinHttpConnect(hSession, kServerHost, kServerPort, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        return false;
    }

    HINTERNET hRequest = WinHttpOpenRequest(hConnect, method, path.c_str(), nullptr, nullptr, nullptr, 0);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    LPCWSTR hdr = extra_headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : extra_headers.c_str();
    DWORD hdr_len = extra_headers.empty() ? 0 : (DWORD)extra_headers.size();

    BOOL ok = WinHttpSendRequest(hRequest, hdr, hdr_len,
                                 const_cast<void *>(body_ptr), body_len, body_len, 0);
    if (ok) ok = WinHttpReceiveResponse(hRequest, nullptr);
    if (!ok) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    DWORD sc = 0, sc_len = sizeof(sc);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &sc, &sc_len, WINHTTP_NO_HEADER_INDEX);
    out.status = sc;

    uint8_t chunk[8192];
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(hRequest, &avail) || avail == 0) break;
        while (avail > 0) {
            DWORD to_read = avail > sizeof(chunk) ? (DWORD)sizeof(chunk) : avail;
            DWORD got = 0;
            if (!WinHttpReadData(hRequest, chunk, to_read, &got) || got == 0) break;
            out.body.insert(out.body.end(), chunk, chunk + got);
            avail -= got;
        }
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return true;
}

bool WinHttpJson(const wchar_t *method, const std::wstring &path,
                 const std::string &json_body, const std::string &bearer_jwt, HttpResp &out) {
    std::wstring hdrs;
    if (!json_body.empty()) hdrs += L"Content-Type: application/json; charset=utf-8\r\n";
    if (!bearer_jwt.empty()) hdrs += L"Authorization: Bearer " + Utf8ToWide(bearer_jwt) + L"\r\n";
    const void *ptr = json_body.empty() ? nullptr : json_body.data();
    return WinHttpCall(method, path, ptr, (DWORD)json_body.size(), hdrs, out);
}

std::wstring GetExeDir() {
    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    wchar_t *slash = wcsrchr(exe, L'\\');
    if (slash) slash[1] = L'\0';
    return std::wstring(exe);
}

std::wstring GetTempDir() {
    wchar_t tmp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tmp);
    return std::wstring(tmp);
}

std::wstring GetAppDataStarlineDir() {
    wchar_t appdata[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, appdata))) {
        std::wstring dir = std::wstring(appdata) + L"\\Starline";
        CreateDirectoryW(dir.c_str(), nullptr);
        return dir;
    }
    return GetTempDir();
}

std::wstring SanitizeFileName(const std::string &u) {
    std::string clean;
    for (char c : u) {
        if (std::isalnum((unsigned char)c) || c == '_' || c == '-') clean.push_back(c);
    }
    if (clean.empty()) clean = "user";
    return Utf8ToWide(clean);
}

std::wstring GetPersistentAvatarPath(const std::string &username) {
    return GetAppDataStarlineDir() + L"\\avatar_" + SanitizeFileName(username) + L".png";
}

std::wstring GetActiveTempAvatarPath() {
    return GetTempDir() + L"starline_avatar.png";
}

bool ReadFileBytes(const std::wstring &path, std::vector<uint8_t> &out) {
    HANDLE hf = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) return false;
    DWORD sz = GetFileSize(hf, nullptr);
    if (sz == INVALID_FILE_SIZE || sz == 0 || sz > 16u * 1024u * 1024u) {
        CloseHandle(hf);
        return false;
    }
    out.resize(sz);
    DWORD got = 0;
    BOOL ok = ReadFile(hf, out.data(), sz, &got, nullptr);
    CloseHandle(hf);
    if (!ok || got == 0) {
        out.clear();
        return false;
    }
    out.resize(got);
    return true;
}

bool WriteFileBytes(const std::wstring &path, const void *data, size_t len) {
    HANDLE hf = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) return false;
    DWORD wr = 0;
    BOOL ok = WriteFile(hf, data, (DWORD)len, &wr, nullptr);
    CloseHandle(hf);
    return ok && wr == len;
}

// Decode any PNG/JPG/BMP into center-cropped 128x128 RGBA
bool DecodeAndResizeAvatar(const uint8_t *bytes, size_t len, AvatarImage &out) {
    int w = 0, h = 0, comp = 0;
    unsigned char *pix = stbi_load_from_memory(bytes, (int)len, &w, &h, &comp, 4);
    if (!pix || w <= 0 || h <= 0) return false;

    const int dst_sz = 128;
    const int side = (w < h) ? w : h;
    const float sx0 = (w - side) * 0.5f;
    const float sy0 = (h - side) * 0.5f;

    out.width = dst_sz;
    out.height = dst_sz;
    out.rgba.resize((size_t)dst_sz * dst_sz * 4);

    for (int y = 0; y < dst_sz; ++y) {
        float fy = sy0 + ((y + 0.5f) * (float)side / (float)dst_sz) - 0.5f;
        int y0 = (int)fy;
        if (y0 < 0) y0 = 0;
        int y1 = (y0 + 1 < h) ? y0 + 1 : h - 1;
        float wy = fy - (float)y0;
        if (wy < 0.0f) wy = 0.0f;
        if (wy > 1.0f) wy = 1.0f;

        for (int x = 0; x < dst_sz; ++x) {
            float fx = sx0 + ((x + 0.5f) * (float)side / (float)dst_sz) - 0.5f;
            int x0 = (int)fx;
            if (x0 < 0) x0 = 0;
            int x1 = (x0 + 1 < w) ? x0 + 1 : w - 1;
            float wx = fx - (float)x0;
            if (wx < 0.0f) wx = 0.0f;
            if (wx > 1.0f) wx = 1.0f;

            const uint8_t *p00 = pix + ((size_t)y0 * w + x0) * 4;
            const uint8_t *p10 = pix + ((size_t)y0 * w + x1) * 4;
            const uint8_t *p01 = pix + ((size_t)y1 * w + x0) * 4;
            const uint8_t *p11 = pix + ((size_t)y1 * w + x1) * 4;

            uint8_t *dst = out.rgba.data() + ((size_t)y * dst_sz + x) * 4;
            for (int c = 0; c < 4; ++c) {
                float top = p00[c] * (1.0f - wx) + p10[c] * wx;
                float bot = p01[c] * (1.0f - wx) + p11[c] * wx;
                float val = top * (1.0f - wy) + bot * wy + 0.5f;
                dst[c] = (uint8_t)(val < 0.0f ? 0 : (val > 255.0f ? 255 : (int)val));
            }
        }
    }
    stbi_image_free(pix);
    return true;
}

bool GetPngEncoderClsid(CLSID *out_clsid) {
    UINT num = 0, size = 0;
    Gdiplus::GetImageEncodersSize(&num, &size);
    if (size == 0) return false;
    std::vector<uint8_t> buf(size);
    auto *codecs = reinterpret_cast<Gdiplus::ImageCodecInfo *>(buf.data());
    Gdiplus::GetImageEncoders(num, size, codecs);
    for (UINT i = 0; i < num; ++i) {
        if (wcscmp(codecs[i].MimeType, L"image/png") == 0) {
            *out_clsid = codecs[i].Clsid;
            return true;
        }
    }
    return false;
}

bool EncodeRgbaToPngFile(const AvatarImage &img, const std::wstring &dest_path, std::vector<uint8_t> *out_png_bytes) {
    if (!img.valid()) return false;
    CLSID png_clsid{};
    if (!GetPngEncoderClsid(&png_clsid)) return false;

    // GDI+ PixelFormat32bppARGB expects BGRA byte order in memory
    std::vector<uint8_t> bgra(img.rgba.size());
    for (size_t i = 0; i < img.rgba.size(); i += 4) {
        bgra[i + 0] = img.rgba[i + 2]; // B
        bgra[i + 1] = img.rgba[i + 1]; // G
        bgra[i + 2] = img.rgba[i + 0]; // R
        bgra[i + 3] = img.rgba[i + 3]; // A
    }

    Gdiplus::Bitmap bmp(img.width, img.height, img.width * 4, PixelFormat32bppARGB, bgra.data());
    IStream *stream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream))) return false;
    Gdiplus::Status st = bmp.Save(stream, &png_clsid, nullptr);
    if (st != Gdiplus::Ok) {
        stream->Release();
        return false;
    }

    HGLOBAL hMem = nullptr;
    GetHGlobalFromStream(stream, &hMem);
    SIZE_T sz = GlobalSize(hMem);
    void *ptr = GlobalLock(hMem);
    bool ok = false;
    if (ptr && sz > 0) {
        ok = WriteFileBytes(dest_path, ptr, (size_t)sz);
        if (out_png_bytes) {
            out_png_bytes->assign(reinterpret_cast<uint8_t *>(ptr), reinterpret_cast<uint8_t *>(ptr) + sz);
        }
        GlobalUnlock(hMem);
    }
    stream->Release();
    return ok;
}

bool IsDllLoadedInProcess(DWORD pid, const wchar_t *base_lower_a, const wchar_t *base_lower_b) {
    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!hProc) return false;
    HMODULE mods[1024];
    DWORD needed = 0;
    bool found = false;
    if (EnumProcessModulesEx(hProc, mods, sizeof(mods), &needed, LIST_MODULES_ALL)) {
        DWORD count = needed / sizeof(HMODULE);
        if (count > 1024) count = 1024;
        for (DWORD i = 0; i < count; ++i) {
            wchar_t name[MAX_PATH] = {};
            if (GetModuleBaseNameW(hProc, mods[i], name, MAX_PATH) > 0) {
                for (wchar_t *p = name; *p; ++p) *p = (wchar_t)towlower(*p);
                if ((base_lower_a && wcsstr(name, base_lower_a) != nullptr) ||
                    (base_lower_b && wcsstr(name, base_lower_b) != nullptr)) {
                    found = true;
                    break;
                }
            }
        }
    }
    CloseHandle(hProc);
    return found;
}

} // namespace

std::string GetHardwareId() {
    DWORD vol = 0;
    GetVolumeInformationW(L"C:\\", nullptr, 0, &vol, nullptr, nullptr, nullptr, 0);

    wchar_t wcomp[MAX_COMPUTERNAME_LENGTH + 1] = {};
    DWORD clen = MAX_COMPUTERNAME_LENGTH + 1;
    GetComputerNameW(wcomp, &clen);
    std::string comp = WideToUtf8(wcomp);

    char raw[256];
    snprintf(raw, sizeof(raw), "%s-%08lX", comp.c_str(), vol);

    HCRYPTPROV hProv = 0;
    HCRYPTHASH hHash = 0;
    if (!CryptAcquireContextA(&hProv, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) return {};
    if (!CryptCreateHash(hProv, CALG_SHA_256, 0, 0, &hHash)) {
        CryptReleaseContext(hProv, 0);
        return {};
    }
    CryptHashData(hHash, reinterpret_cast<const BYTE *>(raw), (DWORD)strlen(raw), 0);
    BYTE digest[32] = {};
    DWORD dlen = sizeof(digest);
    CryptGetHashParam(hHash, HP_HASHVAL, digest, &dlen, 0);
    CryptDestroyHash(hHash);
    CryptReleaseContext(hProv, 0);

    static const char kHex[] = "0123456789abcdef";
    std::string hex(64, '0');
    for (int i = 0; i < 32; ++i) {
        hex[i * 2]     = kHex[(digest[i] >> 4) & 0xF];
        hex[i * 2 + 1] = kHex[digest[i] & 0xF];
    }
    return hex;
}

std::string EncodeCredentialToken(const std::string &user, const std::string &pass) {
    if (user.empty() || pass.empty()) return {};
    std::string raw = user + "\t" + pass;
    std::vector<uint8_t> masked(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) masked[i] = (uint8_t)raw[i] ^ kTokenXorKey[i % 16];

    DWORD b64_len = 0;
    CryptBinaryToStringA(masked.data(), (DWORD)masked.size(), CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &b64_len);
    std::string b64(b64_len, '\0');
    CryptBinaryToStringA(masked.data(), (DWORD)masked.size(), CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, &b64[0], &b64_len);
    while (!b64.empty() && (b64.back() == '\0' || b64.back() == '\r' || b64.back() == '\n')) b64.pop_back();
    return "STRTK_" + b64;
}

bool DecodeCredentialToken(const std::string &token, std::string &out_user, std::string &out_pass) {
    if (token.size() < 7) return false;
    if (token.rfind("STRTK_", 0) != 0) return false;
    std::string b64 = token.substr(6);
    DWORD mlen = 0;
    if (!CryptStringToBinaryA(b64.c_str(), (DWORD)b64.size(), CRYPT_STRING_BASE64, nullptr, &mlen, nullptr, nullptr) || mlen == 0)
        return false;
    std::vector<uint8_t> masked(mlen);
    if (!CryptStringToBinaryA(b64.c_str(), (DWORD)b64.size(), CRYPT_STRING_BASE64, masked.data(), &mlen, nullptr, nullptr))
        return false;
    std::string raw(mlen, '\0');
    for (DWORD i = 0; i < mlen; ++i) raw[i] = (char)(masked[i] ^ kTokenXorKey[i % 16]);
    size_t tab = raw.find('\t');
    if (tab == std::string::npos) return false;
    out_user = raw.substr(0, tab);
    out_pass = raw.substr(tab + 1);
    return !out_user.empty() && !out_pass.empty();
}

bool SaveCredentialToken(const std::string &token) {
    std::wstring path = GetAppDataStarlineDir() + L"\\starline_token.dat";
    return WriteFileBytes(path, token.data(), token.size());
}

bool LoadCredentialToken(std::string &out_token) {
    std::vector<std::wstring> candidates = {
        GetAppDataStarlineDir() + L"\\starline_token.dat",
        GetExeDir() + L"starline_token.dat",
        GetExeDir() + L"starline_token.dat",
        GetTempDir() + L"starline_token.dat"
    };
    for (const auto &p : candidates) {
        std::vector<uint8_t> bytes;
        if (ReadFileBytes(p, bytes)) {
            std::string s(reinterpret_cast<const char *>(bytes.data()), bytes.size());
            while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ')) s.pop_back();
            if (s.rfind("STRTK_", 0) == 0) {
                out_token = s;
                return true;
            }
        }
    }
    return false;
}

void ClearCredentialToken() {
    DeleteFileW((GetAppDataStarlineDir() + L"\\starline_token.dat").c_str());
    DeleteFileW((GetExeDir() + L"starline_token.dat").c_str());
    DeleteFileW((GetExeDir() + L"starline_token.dat").c_str());
    DeleteFileW((GetTempDir() + L"starline_token.dat").c_str());
}

bool LoadLoaderPrefs(LoaderPrefs &out_prefs) {
    out_prefs = {};
    std::vector<uint8_t> bytes;
    if (!ReadFileBytes(GetAppDataStarlineDir() + L"\\loader.ini", bytes)) return false;
    std::string s(reinterpret_cast<const char *>(bytes.data()), bytes.size());
    out_prefs.auto_inject = (s.find("auto_inject=1") != std::string::npos);
    out_prefs.minimize_on_inject = (s.find("minimize_on_inject=1") != std::string::npos);
    return true;
}

void SaveLoaderPrefs(const LoaderPrefs &prefs) {
    std::string s = std::string("auto_inject=") + (prefs.auto_inject ? "1\n" : "0\n") +
                    std::string("minimize_on_inject=") + (prefs.minimize_on_inject ? "1\n" : "0\n");
    WriteFileBytes(GetAppDataStarlineDir() + L"\\loader.ini", s.data(), s.size());
}

bool CopyTextToClipboard(HWND owner, const std::string &text) {
    if (text.empty() || !OpenClipboard(owner)) return false;
    EmptyClipboard();
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, text.size() + 1);
    if (!hMem) {
        CloseClipboard();
        return false;
    }
    void *dst = GlobalLock(hMem);
    if (dst) {
        memcpy(dst, text.c_str(), text.size() + 1);
        GlobalUnlock(hMem);
    }
    SetClipboardData(CF_TEXT, hMem);
    CloseClipboard();
    return true;
}

bool FormatRemainingTime(const std::string &expires_at, std::string &out_text) {
    if (expires_at.empty()) {
        out_text = "inactive";
        return false;
    }
    int Y = 0, M = 0, D = 0, h = 0, m = 0, s = 0;
    if (sscanf_s(expires_at.c_str(), "%d-%d-%d %d:%d:%d", &Y, &M, &D, &h, &m, &s) != 6) {
        out_text = expires_at;
        return true;
    }
    SYSTEMTIME st_exp{}, st_now{};
    st_exp.wYear = (WORD)Y; st_exp.wMonth = (WORD)M; st_exp.wDay = (WORD)D;
    st_exp.wHour = (WORD)h; st_exp.wMinute = (WORD)m; st_exp.wSecond = (WORD)s;
    GetLocalTime(&st_now);

    FILETIME ft_exp{}, ft_now{};
    SystemTimeToFileTime(&st_exp, &ft_exp);
    SystemTimeToFileTime(&st_now, &ft_now);
    ULARGE_INTEGER u_exp, u_now;
    u_exp.LowPart = ft_exp.dwLowDateTime; u_exp.HighPart = ft_exp.dwHighDateTime;
    u_now.LowPart = ft_now.dwLowDateTime; u_now.HighPart = ft_now.dwHighDateTime;

    if (u_exp.QuadPart <= u_now.QuadPart) {
        out_text = "expired";
        return false;
    }
    uint64_t diff_secs = (u_exp.QuadPart - u_now.QuadPart) / 10000000ULL;
    uint64_t total_mins = diff_secs / 60;
    uint64_t days = total_mins / (60 * 24);
    uint64_t hours = (total_mins % (60 * 24)) / 60;
    uint64_t mins = total_mins % 60;

    char buf[96];
    if (days > 0) snprintf(buf, sizeof(buf), "%llud %lluh", (unsigned long long)days, (unsigned long long)hours);
    else if (hours > 0) snprintf(buf, sizeof(buf), "%lluh %llum", (unsigned long long)hours, (unsigned long long)mins);
    else snprintf(buf, sizeof(buf), "%llum", (unsigned long long)(mins ? mins : 1));
    out_text = buf;
    return true;
}

bool ApiHandshake(HandshakeInfo &out_info) {
    out_info = {};
    HttpResp resp;
    if (!WinHttpJson(L"GET", L"/api/client/handshake", "", "", resp)) return false;
    std::string j = resp.text();
    if (ExtractJsonInt(j, "code", -1) != 0) return false;

    out_info.online = true;
    out_info.status = ExtractJsonString(j, "status");
    if (out_info.status.empty()) out_info.status = "ONLINE";
    out_info.dll_version = ExtractJsonString(j, "dllVersion");
    if (out_info.dll_version.empty()) out_info.dll_version = "1.0.14";
    out_info.supported_versions = ExtractJsonStringArray(j, "supportedVersions");
    if (out_info.supported_versions.empty()) {
        out_info.supported_versions = {
            "Minecraft 1.8.9 Vanilla", "Minecraft 1.8.9 Forge", "Minecraft 1.8.9 OptiFine",
            "Lunar Client 1.8.9", "Badlion Client 1.8.9", "Feather Client 1.8.9"
        };
    }
    out_info.changelog = ExtractJsonString(j, "changelog");
    return true;
}

bool ApiWebLogin(const std::string &username, const std::string &password, std::string &out_jwt, std::string &out_err) {
    std::string body = "{\"username\":\"" + JsonEscape(username) + "\",\"password\":\"" + JsonEscape(password) + "\"}";
    HttpResp resp;
    if (!WinHttpJson(L"POST", L"/api/auth/login", body, "", resp)) {
        out_err = "connection failed";
        return false;
    }
    std::string j = resp.text();
    int code = ExtractJsonInt(j, "code", -1);
    if (code != 0) {
        out_err = ExtractJsonString(j, "msg");
        if (out_err.empty()) out_err = "auth failed (" + std::to_string(code) + ")";
        return false;
    }
    out_jwt = ExtractJsonString(j, "token");
    if (out_jwt.empty()) {
        out_err = "token missing";
        return false;
    }
    return true;
}

bool ApiAuth(const std::string &username, const std::string &password, const std::string &hwid, AuthResp &out_resp) {
    out_resp = {};
    std::string body = "{\"username\":\"" + JsonEscape(username) + "\",\"password\":\"" + JsonEscape(password) +
                       "\",\"hwid\":\"" + JsonEscape(hwid) + "\",\"version\":\"1.0.14\"}";
    HttpResp resp;
    if (!WinHttpJson(L"POST", L"/api/client/auth", body, "", resp)) {
        out_resp.error = "connection failed";
        return false;
    }
    std::string j = resp.text();
    int code = ExtractJsonInt(j, "code", -1);
    if (code != 0) {
        out_resp.error = ExtractJsonString(j, "msg");
        if (out_resp.error.empty()) out_resp.error = "login failed (" + std::to_string(code) + ")";
        return false;
    }
    out_resp.ok = true;
    out_resp.session_token = ExtractJsonString(j, "sessionToken");
    out_resp.username = ExtractJsonString(j, "username");
    if (out_resp.username.empty()) out_resp.username = username;
    out_resp.role = ExtractJsonString(j, "role");
    if (out_resp.role.empty()) out_resp.role = "USER";
    out_resp.expires_at = ExtractJsonString(j, "expiresAt");

    // Also acquire web JWT quietly for HWID profile & reset support
    std::string jwt_err;
    ApiWebLogin(username, password, out_resp.jwt_token, jwt_err);
    return true;
}

bool ApiRegister(const std::string &username, const std::string &password, std::string &out_err) {
    std::string body = "{\"username\":\"" + JsonEscape(username) + "\",\"password\":\"" + JsonEscape(password) + "\"}";
    HttpResp resp;
    if (!WinHttpJson(L"POST", L"/api/client/register", body, "", resp)) {
        out_err = "connection failed";
        return false;
    }
    std::string j = resp.text();
    int code = ExtractJsonInt(j, "code", -1);
    if (code != 0) {
        out_err = ExtractJsonString(j, "msg");
        if (out_err.empty()) out_err = "register failed (" + std::to_string(code) + ")";
        return false;
    }
    return true;
}

bool ApiCardActivate(const std::string &session_token, const std::string &card_key, std::string &out_expires, std::string &out_err) {
    std::string body = "{\"sessionToken\":\"" + JsonEscape(session_token) + "\",\"cardKey\":\"" + JsonEscape(card_key) + "\"}";
    HttpResp resp;
    if (!WinHttpJson(L"POST", L"/api/client/card/activate", body, "", resp)) {
        out_err = "connection failed";
        return false;
    }
    std::string j = resp.text();
    int code = ExtractJsonInt(j, "code", -1);
    if (code != 0) {
        out_err = ExtractJsonString(j, "msg");
        if (out_err.empty()) out_err = "activation failed";
        return false;
    }
    out_expires = ExtractJsonString(j, "expiresAt");
    return true;
}

bool ApiChangePassword(const std::string &session_token, const std::string &old_pass, const std::string &new_pass, std::string &out_err) {
    std::string body = "{\"sessionToken\":\"" + JsonEscape(session_token) + "\",\"oldPassword\":\"" +
                       JsonEscape(old_pass) + "\",\"newPassword\":\"" + JsonEscape(new_pass) + "\"}";
    HttpResp resp;
    if (!WinHttpJson(L"POST", L"/api/client/change-password", body, "", resp)) {
        out_err = "connection failed";
        return false;
    }
    std::string j = resp.text();
    int code = ExtractJsonInt(j, "code", -1);
    if (code != 0) {
        out_err = ExtractJsonString(j, "msg");
        if (out_err.empty()) out_err = "update failed";
        return false;
    }
    return true;
}

bool ApiHeartbeat(const std::string &session_token, std::string &out_expires, std::string &out_err) {
    std::string body = "{\"sessionToken\":\"" + JsonEscape(session_token) + "\"}";
    HttpResp resp;
    if (!WinHttpJson(L"POST", L"/api/client/heartbeat", body, "", resp)) {
        out_err = "timeout";
        return false;
    }
    std::string j = resp.text();
    if (ExtractJsonInt(j, "code", -1) != 0 || !ExtractJsonBool(j, "valid", true)) {
        out_err = "session expired";
        return false;
    }
    out_expires = ExtractJsonString(j, "expiresAt");
    return true;
}

bool ApiGetHwidProfile(const std::string &jwt_token, HwidProfile &out_profile) {
    out_profile = {};
    if (jwt_token.empty()) return false;
    HttpResp resp;
    if (!WinHttpJson(L"GET", L"/api/user/profile", "", jwt_token, resp)) return false;
    std::string j = resp.text();
    if (ExtractJsonInt(j, "code", -1) != 0) return false;
    out_profile.ok = true;
    out_profile.is_bound = ExtractJsonBool(j, "isHwidBound", false);
    out_profile.can_unbind = ExtractJsonBool(j, "canUnbind", false);
    out_profile.next_unbind_time = ExtractJsonString(j, "nextUnbindTime");
    return true;
}

bool ApiResetHwid(const std::string &username, const std::string &password, std::string &io_jwt, std::string &out_msg, std::string &out_err) {
    if (io_jwt.empty()) {
        if (!ApiWebLogin(username, password, io_jwt, out_err)) {
            return false;
        }
    }
    HttpResp resp;
    if (!WinHttpJson(L"POST", L"/api/user/unbind-hwid", "{}", io_jwt, resp)) {
        out_err = "connection failed";
        return false;
    }
    // Retry once if cached JWT expired
    if (resp.status == 401 && !username.empty() && !password.empty()) {
        io_jwt.clear();
        if (!ApiWebLogin(username, password, io_jwt, out_err)) return false;
        if (!WinHttpJson(L"POST", L"/api/user/unbind-hwid", "{}", io_jwt, resp)) {
            out_err = "connection failed";
            return false;
        }
    }
    std::string j = resp.text();
    int code = ExtractJsonInt(j, "code", -1);
    if (code != 0) {
        out_err = ExtractJsonString(j, "msg");
        if (out_err.empty()) out_err = "reset failed (" + std::to_string(code) + ")";
        return false;
    }
    out_msg = "hwid reset";
    return true;
}

bool WriteSessionFiles(const std::string &session_token, const std::string &username) {
    std::wstring av_path = GetActiveTempAvatarPath();
    std::string content =
        "token=" + session_token + "\n"
        "username=" + username + "\n"
        "avatar=" + WideToUtf8(av_path) + "\n";

    bool ok1 = WriteFileBytes(GetTempDir() + L"starline_session.ini", content.data(), content.size());
    WriteFileBytes(GetTempDir() + L"starline_session.ini", content.data(), content.size());
    return ok1;
}

bool LoadAvatarForUser(const std::string &username, AvatarImage &out_img) {
    out_img = {};
    std::wstring persist = GetPersistentAvatarPath(username);
    std::wstring temp_av = GetActiveTempAvatarPath();

    // 1. Prefer user's locally uploaded persistent avatar
    std::vector<uint8_t> bytes;
    if (ReadFileBytes(persist, bytes) && DecodeAndResizeAvatar(bytes.data(), bytes.size(), out_img)) {
        WriteFileBytes(temp_av, bytes.data(), bytes.size());
        return true;
    }

    // 2. Fallback to server-generated avatar (/api/client/avatar?username=...)
    if (!username.empty()) {
        HttpResp resp;
        std::wstring path = L"/api/client/avatar?username=" + Utf8ToWide(username);
        if (WinHttpCall(L"GET", path, nullptr, 0, L"", resp) && resp.body.size() >= 8) {
            if (DecodeAndResizeAvatar(resp.body.data(), resp.body.size(), out_img)) {
                WriteFileBytes(temp_av, resp.body.data(), resp.body.size());
                return true;
            }
        }
    }
    return false;
}

bool UploadAndSaveAvatar(const std::string &username, const std::string &session_token,
                         const std::wstring &src_image_path, AvatarImage &out_img, std::string &out_err) {
    std::vector<uint8_t> raw;
    if (!ReadFileBytes(src_image_path, raw)) {
        out_err = "read failed";
        return false;
    }
    AvatarImage decoded;
    if (!DecodeAndResizeAvatar(raw.data(), raw.size(), decoded)) {
        out_err = "invalid image";
        return false;
    }

    std::wstring persist = GetPersistentAvatarPath(username);
    std::wstring temp_av = GetActiveTempAvatarPath();
    std::vector<uint8_t> png_bytes;
    if (!EncodeRgbaToPngFile(decoded, persist, &png_bytes)) {
        out_err = "save failed";
        return false;
    }
    WriteFileBytes(temp_av, png_bytes.data(), png_bytes.size());
    if (!session_token.empty()) WriteSessionFiles(session_token, username);

    // Optional best-effort sync to backend if endpoint exists
    if (!session_token.empty() && !png_bytes.empty()) {
        HttpResp ignore_resp;
        std::wstring up_path = L"/api/client/avatar/upload?token=" + Utf8ToWide(session_token);
        WinHttpCall(L"POST", up_path, png_bytes.data(), (DWORD)png_bytes.size(),
                    L"Content-Type: image/png\r\n", ignore_resp);
    }

    out_img = std::move(decoded);
    return true;
}

bool OpenAvatarFileDialog(HWND owner, std::wstring &out_path) {
    wchar_t file_buf[MAX_PATH] = {};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = L"Images (*.png;*.jpg;*.jpeg;*.bmp)\0*.png;*.jpg;*.jpeg;*.bmp\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = file_buf;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    ofn.lpstrTitle = L"Select Avatar";
    if (!GetOpenFileNameW(&ofn)) return false;
    out_path = file_buf;
    return true;
}

void EnumMinecraftProcesses(std::vector<McProcess> &out_procs) {
    out_procs.clear();

    struct EnumCtx {
        std::vector<McProcess> *list;
    } ctx{&out_procs};

    auto has_pid = [&](DWORD pid) -> bool {
        for (const auto &p : out_procs) {
            if (p.pid == pid) return true;
        }
        return false;
    };

    // 1. Enumerate all top-level LWJGL / GLFW30 game windows (supports multiple MC instances)
    EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        if (!IsWindowVisible(hwnd)) return TRUE;
        char cls[64] = {};
        if (GetClassNameA(hwnd, cls, sizeof(cls)) <= 0) return TRUE;
        if (strcmp(cls, "LWJGL") != 0 && strcmp(cls, "GLFW30") != 0) return TRUE;

        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid == 0) return TRUE;

        auto *ec = reinterpret_cast<EnumCtx *>(lp);
        for (const auto &p : *ec->list) {
            if (p.pid == pid) return TRUE;
        }

        wchar_t title[256] = {};
        GetWindowTextW(hwnd, title, 255);
        std::string t = WideToUtf8(title);
        if (t.empty()) t = "Minecraft 1.8.9";

        McProcess item;
        item.pid = pid;
        item.title = t;
        item.injected = IsDllLoadedInProcess(pid, L"starlinenative", nullptr);
        ec->list->push_back(std::move(item));
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));

    // 2. Fallback: scan Java processes hosting lwjgl64.dll / lwjgl.dll (e.g. minimized or custom window class)
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);
        if (Process32FirstW(snap, &pe)) {
            do {
                if (has_pid(pe.th32ProcessID)) continue;
                std::wstring exe = pe.szExeFile;
                for (auto &c : exe) c = (wchar_t)towlower(c);
                if (exe == L"javaw.exe" || exe == L"java.exe") {
                    if (IsDllLoadedInProcess(pe.th32ProcessID, L"lwjgl64.dll", L"lwjgl.dll")) {
                        McProcess item;
                        item.pid = pe.th32ProcessID;
                        item.title = WideToUtf8(pe.szExeFile) + " (Minecraft)";
                        item.injected = IsDllLoadedInProcess(pe.th32ProcessID, L"starlinenative", nullptr);
                        out_procs.push_back(std::move(item));
                    }
                }
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
    }
}

DWORD FindMinecraftProcess(std::string &out_name) {
    out_name.clear();
    std::vector<McProcess> procs;
    EnumMinecraftProcesses(procs);
    if (procs.empty()) return 0;
    out_name = procs[0].title;
    return procs[0].pid;
}

bool DownloadAndInject(DWORD pid, const std::string &session_token, const std::string &username,
                       const ProgressCallback &cb, std::string &out_err) {
    auto report = [&](int p, const char *s) { if (cb) cb(p, s); };
    report(10, "checking process...");

    if (IsDllLoadedInProcess(pid, L"starlinenative", nullptr)) {
        out_err = "already injected";
        return false;
    }

    report(24, "downloading payload...");
    HttpResp resp;
    std::wstring dl_path = L"/api/client/download/dll?token=" + Utf8ToWide(session_token);
    if (!WinHttpCall(L"GET", dl_path, nullptr, 0, L"", resp)) {
        out_err = "download failed";
        return false;
    }
    if (resp.status != 200 || resp.body.size() < 2 || resp.body[0] != 'M' || resp.body[1] != 'Z') {
        std::string msg = ExtractJsonString(resp.text(), "msg");
        out_err = msg.empty() ? "download denied" : msg;
        return false;
    }

    report(54, "staging binary...");
    std::wstring dll_path = GetTempDir() + L"StarlineNative.dll";
    bool wrote = false;
    for (int attempt = 0; attempt < 6; ++attempt) {
        if (WriteFileBytes(dll_path, resp.body.data(), resp.body.size())) {
            wrote = true;
            break;
        }
        Sleep(100);
    }
    if (!wrote) {
        // Fallback unique name if a freshly unloaded image is still flushing handle
        wchar_t alt[64];
        swprintf_s(alt, L"StarlineNative_%llu.dll", (unsigned long long)(GetTickCount64() & 0xFFFFFu));
        dll_path = GetTempDir() + alt;
        wrote = WriteFileBytes(dll_path, resp.body.data(), resp.body.size());
    }
    if (!wrote) {
        out_err = "write failed";
        return false;
    }
    WriteSessionFiles(session_token, username);

    report(70, "attaching...");
    HANDLE hProc = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
                               PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ,
                               FALSE, pid);
    if (!hProc) {
        DWORD err = GetLastError();
        out_err = (err == ERROR_ACCESS_DENIED)
                      ? "access denied (run as admin)"
                      : ("open failed (" + std::to_string(err) + ")");
        return false;
    }

    SIZE_T bytes = (dll_path.size() + 1) * sizeof(wchar_t);
    void *remote = VirtualAllocEx(hProc, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remote) {
        CloseHandle(hProc);
        out_err = "alloc failed";
        return false;
    }

    SIZE_T written = 0;
    if (!WriteProcessMemory(hProc, remote, dll_path.c_str(), bytes, &written) || written != bytes) {
        VirtualFreeEx(hProc, remote, 0, MEM_RELEASE);
        CloseHandle(hProc);
        out_err = "write memory failed";
        return false;
    }

    report(86, "injecting...");
    HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
    auto load_lib = reinterpret_cast<LPTHREAD_START_ROUTINE>(GetProcAddress(k32, "LoadLibraryW"));
    HANDLE hThread = load_lib ? CreateRemoteThread(hProc, nullptr, 0, load_lib, remote, 0, nullptr) : nullptr;
    if (!hThread) {
        VirtualFreeEx(hProc, remote, 0, MEM_RELEASE);
        CloseHandle(hProc);
        out_err = "thread failed";
        return false;
    }

    DWORD wait = WAIT_TIMEOUT;
    ULONGLONG t0 = GetTickCount64();
    while (GetTickCount64() - t0 < 25000) {
        wait = WaitForSingleObject(hThread, 100);
        if (wait != WAIT_TIMEOUT) break;
    }

    bool ok = false;
    if (wait == WAIT_OBJECT_0) {
        DWORD exit_code = 0;
        if (GetExitCodeThread(hThread, &exit_code) && exit_code != 0) ok = true;
        if (!ok) {
            for (int i = 0; i < 40 && !ok; ++i) {
                if (IsDllLoadedInProcess(pid, L"starlinenative", nullptr)) ok = true;
                else Sleep(50);
            }
        }
        VirtualFreeEx(hProc, remote, 0, MEM_RELEASE);
    } else {
        out_err = "timeout";
    }

    CloseHandle(hThread);
    CloseHandle(hProc);

    if (!ok) {
        if (out_err.empty()) out_err = "load failed";
        return false;
    }

    report(100, "injected");
    return true;
}

} // namespace starline
