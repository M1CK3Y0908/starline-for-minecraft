#include "starline_api.h"

#include <winhttp.h>
#include <wincrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "advapi32.lib")

static const wchar_t *STARLINE_HOST = L"154.12.90.5";
static const INTERNET_PORT STARLINE_PORT = 8080;

static const unsigned char TOKEN_XOR_KEY[16] = {
    0x53, 0x74, 0x61, 0x72, 0x6C, 0x69, 0x6E, 0x65,
    0x5F, 0x4B, 0x65, 0x79, 0x5F, 0x32, 0x36, 0x21
};

static void copy_str(char *dst, int max_len, const char *src) {
    if (!dst || max_len <= 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    strncpy_s(dst, (size_t)max_len, src, _TRUNCATE);
}

static void json_escape(const char *in, char *out, int max_len) {
    int j = 0;
    if (!in || !out || max_len <= 1) {
        if (out && max_len > 0) out[0] = '\0';
        return;
    }
    for (int i = 0; in[i] && j + 2 < max_len; i++) {
        char c = in[i];
        if (c == '"' || c == '\\') {
            out[j++] = '\\';
            out[j++] = c;
        } else if (c == '\n') {
            out[j++] = '\\';
            out[j++] = 'n';
        } else if (c == '\r') {
            out[j++] = '\\';
            out[j++] = 'r';
        } else if (c == '\t') {
            out[j++] = '\\';
            out[j++] = 't';
        } else {
            out[j++] = c;
        }
    }
    out[j] = '\0';
}

static bool extract_json_string(const char *json, const char *key, char *out, int max_len) {
    if (!json || !key || !out || max_len <= 0) return false;
    out[0] = '\0';
    char pat[128];
    snprintf(pat, sizeof(pat), "\"%s\":\"", key);
    const char *p = strstr(json, pat);
    if (!p) return false;
    p += strlen(pat);

    int j = 0;
    while (*p && j < max_len - 1) {
        if (*p == '\\' && p[1]) {
            p++;
            switch (*p) {
                case 'n': out[j++] = '\n'; break;
                case 'r': out[j++] = '\r'; break;
                case 't': out[j++] = '\t'; break;
                case '"': out[j++] = '"'; break;
                case '\\': out[j++] = '\\'; break;
                case '/': out[j++] = '/'; break;
                default: out[j++] = *p; break;
            }
            p++;
        } else if (*p == '"') {
            break;
        } else {
            out[j++] = *p++;
        }
    }
    out[j] = '\0';
    return true;
}

static int extract_json_int(const char *json, const char *key, int def_val) {
    if (!json || !key) return def_val;
    char pat[128];
    snprintf(pat, sizeof(pat), "\"%s\":", key);
    const char *p = strstr(json, pat);
    if (!p) return def_val;
    p += strlen(pat);
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '-' && !isdigit((unsigned char)*p)) return def_val;
    return atoi(p);
}

static int extract_json_string_array(const char *json, const char *key, char out_arr[][64], int max_items) {
    if (!json || !key || max_items <= 0) return 0;
    char pat[128];
    snprintf(pat, sizeof(pat), "\"%s\":[", key);
    const char *p = strstr(json, pat);
    if (!p) return 0;
    p += strlen(pat);
    const char *end = strchr(p, ']');
    if (!end) return 0;

    int count = 0;
    while (p < end && count < max_items) {
        const char *q1 = strchr(p, '"');
        if (!q1 || q1 >= end) break;
        const char *q2 = strchr(q1 + 1, '"');
        if (!q2 || q2 >= end) break;
        int len = (int)(q2 - q1 - 1);
        if (len > 63) len = 63;
        memcpy(out_arr[count], q1 + 1, (size_t)len);
        out_arr[count][len] = '\0';
        count++;
        p = q2 + 1;
    }
    return count;
}

typedef struct {
    unsigned char *data;
    size_t len;
    size_t cap;
    DWORD status_code;
} HttpBuf;

static void http_buf_free(HttpBuf *b) {
    if (b->data) free(b->data);
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

static bool http_buf_append(HttpBuf *b, const void *src, size_t n) {
    if (b->len + n + 1 > b->cap) {
        size_t next_cap = b->cap ? b->cap * 2 : 8192;
        while (next_cap < b->len + n + 1) next_cap *= 2;
        unsigned char *nb = (unsigned char *)realloc(b->data, next_cap);
        if (!nb) return false;
        b->data = nb;
        b->cap = next_cap;
    }
    memcpy(b->data + b->len, src, n);
    b->len += n;
    b->data[b->len] = '\0';
    return true;
}

static bool winhttp_request(const wchar_t *method, const wchar_t *path,
                            const char *json_body, HttpBuf *out) {
    memset(out, 0, sizeof(*out));
    HINTERNET hSession = WinHttpOpen(L"StarlineWin32/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, NULL, NULL, 0);
    if (!hSession) return false;

    WinHttpSetTimeouts(hSession, 8000, 8000, 15000, 30000);

    HINTERNET hConnect = WinHttpConnect(hSession, STARLINE_HOST, STARLINE_PORT, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        return false;
    }

    HINTERNET hRequest = WinHttpOpenRequest(hConnect, method, path, NULL, NULL, NULL, 0);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    const wchar_t *headers = json_body ? L"Content-Type: application/json; charset=utf-8\r\n" : NULL;
    DWORD headers_len = headers ? (DWORD)wcslen(headers) : 0;
    DWORD body_len = json_body ? (DWORD)strlen(json_body) : 0;

    BOOL ok = WinHttpSendRequest(hRequest, headers, headers_len,
                                 (LPVOID)json_body, body_len, body_len, 0);
    if (ok) ok = WinHttpReceiveResponse(hRequest, NULL);

    if (!ok) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    DWORD sc = 0, sc_len = sizeof(sc);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &sc, &sc_len, WINHTTP_NO_HEADER_INDEX);
    out->status_code = sc;

    unsigned char chunk[8192];
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(hRequest, &avail) || avail == 0) break;
        while (avail > 0) {
            DWORD to_read = avail > sizeof(chunk) ? (DWORD)sizeof(chunk) : avail;
            DWORD got = 0;
            if (!WinHttpReadData(hRequest, chunk, to_read, &got) || got == 0) break;
            if (!http_buf_append(out, chunk, got)) {
                http_buf_free(out);
                WinHttpCloseHandle(hRequest);
                WinHttpCloseHandle(hConnect);
                WinHttpCloseHandle(hSession);
                return false;
            }
            avail -= got;
        }
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return true;
}

/* ---------------- HWID & Token ---------------- */

bool starline_get_hwid(char *out_buf, int max_len) {
    if (!out_buf || max_len < 65) return false;
    DWORD vol = 0;
    GetVolumeInformationW(L"C:\\", NULL, 0, &vol, NULL, NULL, NULL, 0);

    wchar_t wcomp[MAX_COMPUTERNAME_LENGTH + 1] = {0};
    DWORD clen = MAX_COMPUTERNAME_LENGTH + 1;
    GetComputerNameW(wcomp, &clen);

    char comp[128] = {0};
    WideCharToMultiByte(CP_UTF8, 0, wcomp, -1, comp, sizeof(comp) - 1, NULL, NULL);

    char raw[256];
    snprintf(raw, sizeof(raw), "%s-%08lX", comp, vol);

    HCRYPTPROV hProv = 0;
    HCRYPTHASH hHash = 0;
    if (!CryptAcquireContextA(&hProv, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) return false;
    if (!CryptCreateHash(hProv, CALG_SHA_256, 0, 0, &hHash)) {
        CryptReleaseContext(hProv, 0);
        return false;
    }

    CryptHashData(hHash, (const BYTE *)raw, (DWORD)strlen(raw), 0);
    BYTE digest[32] = {0};
    DWORD dlen = sizeof(digest);
    CryptGetHashParam(hHash, HP_HASHVAL, digest, &dlen, 0);
    CryptDestroyHash(hHash);
    CryptReleaseContext(hProv, 0);

    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        out_buf[i * 2] = hex[(digest[i] >> 4) & 0xF];
        out_buf[i * 2 + 1] = hex[digest[i] & 0xF];
    }
    out_buf[64] = '\0';
    return true;
}

static void get_token_file_path(wchar_t *out, int max_chars) {
    wchar_t exe[MAX_PATH] = {0};
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    wchar_t *slash = wcsrchr(exe, L'\\');
    if (slash) {
        slash[1] = L'\0';
        _snwprintf_s(out, (size_t)max_chars, _TRUNCATE, L"%sstarline_token.dat", exe);
    } else {
        wcsncpy_s(out, (size_t)max_chars, L"starline_token.dat", _TRUNCATE);
    }
}

bool starline_encode_token(const char *user, const char *pass, char *out_buf, int max_len) {
    if (!user || !pass || !out_buf || max_len < 32) return false;
    char raw[256];
    int rlen = snprintf(raw, sizeof(raw), "%s\t%s", user, pass);
    if (rlen <= 0 || rlen >= (int)sizeof(raw)) return false;

    unsigned char masked[256];
    for (int i = 0; i < rlen; i++) {
        masked[i] = (unsigned char)raw[i] ^ TOKEN_XOR_KEY[i % 16];
    }

    char b64[512] = {0};
    DWORD b64_len = sizeof(b64);
    if (!CryptBinaryToStringA(masked, (DWORD)rlen, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, b64, &b64_len)) {
        return false;
    }
    while (b64_len > 0 && (b64[b64_len - 1] == '\0' || b64[b64_len - 1] == '\r' || b64[b64_len - 1] == '\n')) {
        b64[--b64_len] = '\0';
    }
    snprintf(out_buf, (size_t)max_len, "STRTK_%s", b64);
    return true;
}

bool starline_decode_token(const char *token, char *out_user, int max_u, char *out_pass, int max_p) {
    if (!token || strncmp(token, "STRTK_", 6) != 0) return false;
    const char *b64 = token + 6;
    unsigned char masked[256] = {0};
    DWORD mlen = sizeof(masked) - 1;
    if (!CryptStringToBinaryA(b64, (DWORD)strlen(b64), CRYPT_STRING_BASE64, masked, &mlen, NULL, NULL)) {
        return false;
    }
    char raw[256] = {0};
    for (DWORD i = 0; i < mlen; i++) {
        raw[i] = (char)(masked[i] ^ TOKEN_XOR_KEY[i % 16]);
    }
    raw[mlen] = '\0';

    char *tab = strchr(raw, '\t');
    if (!tab) return false;
    *tab = '\0';
    copy_str(out_user, max_u, raw);
    copy_str(out_pass, max_p, tab + 1);
    return true;
}

bool starline_save_token(const char *token) {
    if (!token) return false;
    wchar_t path[MAX_PATH];
    get_token_file_path(path, MAX_PATH);
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    WriteFile(h, token, (DWORD)strlen(token), &written, NULL);
    CloseHandle(h);
    return true;
}

bool starline_load_token(char *out_buf, int max_len) {
    if (!out_buf || max_len < 16) return false;
    wchar_t path[MAX_PATH];
    get_token_file_path(path, MAX_PATH);
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        wchar_t tmp[MAX_PATH];
        GetTempPathW(MAX_PATH, tmp);
        _snwprintf_s(path, MAX_PATH, _TRUNCATE, L"%sstarline_token.dat", tmp);
        h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h == INVALID_HANDLE_VALUE) return false;
    }
    DWORD rd = 0;
    BOOL ok = ReadFile(h, out_buf, (DWORD)(max_len - 1), &rd, NULL);
    CloseHandle(h);
    if (!ok || rd == 0) return false;
    out_buf[rd] = '\0';
    while (rd > 0 && (out_buf[rd - 1] == '\r' || out_buf[rd - 1] == '\n' || out_buf[rd - 1] == ' ')) {
        out_buf[--rd] = '\0';
    }
    return strncmp(out_buf, "STRTK_", 6) == 0;
}

void starline_clear_token(void) {
    wchar_t path[MAX_PATH];
    get_token_file_path(path, MAX_PATH);
    DeleteFileW(path);
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    _snwprintf_s(path, MAX_PATH, _TRUNCATE, L"%sstarline_token.dat", tmp);
    DeleteFileW(path);
}

/* ---------------- Remaining Time ---------------- */

bool starline_format_remaining(const char *expires_at, char *out_buf, int max_len) {
    if (!expires_at || !expires_at[0]) {
        copy_str(out_buf, max_len, "未激活");
        return false;
    }
    int Y = 0, M = 0, D = 0, h = 0, m = 0, s = 0;
    if (sscanf_s(expires_at, "%d-%d-%d %d:%d:%d", &Y, &M, &D, &h, &m, &s) != 6) {
        copy_str(out_buf, max_len, expires_at);
        return true;
    }

    SYSTEMTIME st_exp = {0};
    st_exp.wYear = (WORD)Y;
    st_exp.wMonth = (WORD)M;
    st_exp.wDay = (WORD)D;
    st_exp.wHour = (WORD)h;
    st_exp.wMinute = (WORD)m;
    st_exp.wSecond = (WORD)s;

    SYSTEMTIME st_now = {0};
    GetLocalTime(&st_now);

    FILETIME ft_exp = {0}, ft_now = {0};
    SystemTimeToFileTime(&st_exp, &ft_exp);
    SystemTimeToFileTime(&st_now, &ft_now);

    ULARGE_INTEGER u_exp, u_now;
    u_exp.LowPart = ft_exp.dwLowDateTime;
    u_exp.HighPart = ft_exp.dwHighDateTime;
    u_now.LowPart = ft_now.dwLowDateTime;
    u_now.HighPart = ft_now.dwHighDateTime;

    if (u_exp.QuadPart <= u_now.QuadPart) {
        copy_str(out_buf, max_len, "已过期");
        return false;
    }

    uint64_t diff_secs = (u_exp.QuadPart - u_now.QuadPart) / 10000000ULL;
    uint64_t total_mins = diff_secs / 60;
    uint64_t days = total_mins / (60 * 24);
    uint64_t hours = (total_mins % (60 * 24)) / 60;
    uint64_t mins = total_mins % 60;

    if (days > 0) {
        snprintf(out_buf, (size_t)max_len, "%llu 天 %llu 小时", (unsigned long long)days, (unsigned long long)hours);
    } else if (hours > 0) {
        snprintf(out_buf, (size_t)max_len, "%llu 小时 %llu 分", (unsigned long long)hours, (unsigned long long)mins);
    } else {
        if (mins == 0) mins = 1;
        snprintf(out_buf, (size_t)max_len, "%llu 分钟", (unsigned long long)mins);
    }
    return true;
}

/* ---------------- REST APIs ---------------- */

bool starline_api_handshake(StarlineHandshakeInfo *out_info) {
    memset(out_info, 0, sizeof(*out_info));
    copy_str(out_info->status, sizeof(out_info->status), "OFFLINE");
    copy_str(out_info->dll_version, sizeof(out_info->dll_version), "1.0.8");

    HttpBuf resp;
    if (!winhttp_request(L"GET", L"/api/client/handshake", NULL, &resp) || !resp.data) {
        return false;
    }
    const char *json = (const char *)resp.data;
    int code = extract_json_int(json, "code", -1);
    if (code != 0) {
        http_buf_free(&resp);
        return false;
    }

    if (!extract_json_string(json, "status", out_info->status, sizeof(out_info->status))) {
        copy_str(out_info->status, sizeof(out_info->status), "ONLINE");
    }
    extract_json_string(json, "dllVersion", out_info->dll_version, sizeof(out_info->dll_version));
    out_info->version_count = extract_json_string_array(json, "supportedVersions", out_info->versions, STARLINE_MAX_VERSIONS);
    extract_json_string(json, "changelog", out_info->changelog, sizeof(out_info->changelog));

    http_buf_free(&resp);
    return true;
}

bool starline_api_auth(const char *username, const char *password, const char *hwid, StarlineAuthResp *out_resp) {
    memset(out_resp, 0, sizeof(*out_resp));
    char eu[128], ep[128], eh[160];
    json_escape(username, eu, sizeof(eu));
    json_escape(password, ep, sizeof(ep));
    json_escape(hwid, eh, sizeof(eh));

    char body[512];
    snprintf(body, sizeof(body),
             "{\"username\":\"%s\",\"password\":\"%s\",\"hwid\":\"%s\",\"version\":\"1.0.8\"}",
             eu, ep, eh);

    HttpBuf resp;
    if (!winhttp_request(L"POST", L"/api/client/auth", body, &resp) || !resp.data) {
        copy_str(out_resp->error, sizeof(out_resp->error), "无法连接服务器");
        return false;
    }

    const char *json = (const char *)resp.data;
    int code = extract_json_int(json, "code", -1);
    if (code != 0) {
        if (!extract_json_string(json, "msg", out_resp->error, sizeof(out_resp->error)) || !out_resp->error[0]) {
            snprintf(out_resp->error, sizeof(out_resp->error), "登录失败 (%d)", code);
        }
        http_buf_free(&resp);
        return false;
    }

    extract_json_string(json, "sessionToken", out_resp->session_token, sizeof(out_resp->session_token));
    extract_json_string(json, "username", out_resp->username, sizeof(out_resp->username));
    if (!out_resp->username[0]) copy_str(out_resp->username, sizeof(out_resp->username), username);
    if (!extract_json_string(json, "role", out_resp->role, sizeof(out_resp->role)) || !out_resp->role[0]) {
        copy_str(out_resp->role, sizeof(out_resp->role), "USER");
    }
    extract_json_string(json, "expiresAt", out_resp->expires_at, sizeof(out_resp->expires_at));
    out_resp->ok = true;

    http_buf_free(&resp);
    return true;
}

bool starline_api_register(const char *username, const char *password, char *out_err, int max_err) {
    char eu[128], ep[128];
    json_escape(username, eu, sizeof(eu));
    json_escape(password, ep, sizeof(ep));

    char body[384];
    snprintf(body, sizeof(body), "{\"username\":\"%s\",\"password\":\"%s\"}", eu, ep);

    HttpBuf resp;
    if (!winhttp_request(L"POST", L"/api/client/register", body, &resp) || !resp.data) {
        copy_str(out_err, max_err, "无法连接服务器");
        return false;
    }
    const char *json = (const char *)resp.data;
    int code = extract_json_int(json, "code", -1);
    if (code != 0) {
        if (!extract_json_string(json, "msg", out_err, max_err) || !out_err[0]) {
            snprintf(out_err, (size_t)max_err, "注册失败 (%d)", code);
        }
        http_buf_free(&resp);
        return false;
    }
    http_buf_free(&resp);
    return true;
}

bool starline_api_card_activate(const char *session_token, const char *card_key,
                              char *out_expires, int max_e, char *out_err, int max_err) {
    char es[256], ek[256];
    json_escape(session_token, es, sizeof(es));
    json_escape(card_key, ek, sizeof(ek));

    char body[640];
    snprintf(body, sizeof(body), "{\"sessionToken\":\"%s\",\"cardKey\":\"%s\"}", es, ek);

    HttpBuf resp;
    if (!winhttp_request(L"POST", L"/api/client/card/activate", body, &resp) || !resp.data) {
        copy_str(out_err, max_err, "无法连接服务器");
        return false;
    }
    const char *json = (const char *)resp.data;
    int code = extract_json_int(json, "code", -1);
    if (code != 0) {
        if (!extract_json_string(json, "msg", out_err, max_err) || !out_err[0]) {
            copy_str(out_err, max_err, "卡密激活失败");
        }
        http_buf_free(&resp);
        return false;
    }
    extract_json_string(json, "expiresAt", out_expires, max_e);
    http_buf_free(&resp);
    return true;
}

bool starline_api_change_password(const char *session_token, const char *old_pass, const char *new_pass,
                                char *out_err, int max_err) {
    char es[256], eo[128], en[128];
    json_escape(session_token, es, sizeof(es));
    json_escape(old_pass, eo, sizeof(eo));
    json_escape(new_pass, en, sizeof(en));

    char body[640];
    snprintf(body, sizeof(body),
             "{\"sessionToken\":\"%s\",\"oldPassword\":\"%s\",\"newPassword\":\"%s\"}",
             es, eo, en);

    HttpBuf resp;
    if (!winhttp_request(L"POST", L"/api/client/change-password", body, &resp) || !resp.data) {
        copy_str(out_err, max_err, "无法连接服务器");
        return false;
    }
    const char *json = (const char *)resp.data;
    int code = extract_json_int(json, "code", -1);
    if (code != 0) {
        if (!extract_json_string(json, "msg", out_err, max_err) || !out_err[0]) {
            copy_str(out_err, max_err, "密码更改失败");
        }
        http_buf_free(&resp);
        return false;
    }
    http_buf_free(&resp);
    return true;
}

bool starline_api_heartbeat(const char *session_token, const char *ingame_name,
                          char *out_expires, int max_e, char *out_err, int max_err) {
    char es[256];
    json_escape(session_token, es, sizeof(es));

    char body[512];
    if (ingame_name && ingame_name[0]) {
        char ei[128];
        json_escape(ingame_name, ei, sizeof(ei));
        snprintf(body, sizeof(body), "{\"sessionToken\":\"%s\",\"ingameName\":\"%s\"}", es, ei);
    } else {
        snprintf(body, sizeof(body), "{\"sessionToken\":\"%s\"}", es);
    }

    HttpBuf resp;
    if (!winhttp_request(L"POST", L"/api/client/heartbeat", body, &resp) || !resp.data) {
        copy_str(out_err, max_err, "心跳失败");
        return false;
    }
    const char *json = (const char *)resp.data;
    int code = extract_json_int(json, "code", -1);
    if (code != 0) {
        copy_str(out_err, max_err, "会话已失效");
        http_buf_free(&resp);
        return false;
    }
    if (out_expires) {
        extract_json_string(json, "expiresAt", out_expires, max_e);
    }
    http_buf_free(&resp);
    return true;
}

int starline_api_fetch_avatar(const char *username, unsigned char *out_buf, int max_len) {
    if (!username || !username[0] || !out_buf || max_len <= 0) return 0;
    wchar_t wuser[128] = {0};
    MultiByteToWideChar(CP_UTF8, 0, username, -1, wuser, 127);
    wchar_t path[256];
    _snwprintf_s(path, 256, _TRUNCATE, L"/api/client/avatar?username=%s", wuser);

    HttpBuf resp;
    if (!winhttp_request(L"GET", path, NULL, &resp) || !resp.data) return 0;
    if (resp.len < 8 || resp.data[0] != 0x89 || resp.data[1] != 'P' || resp.data[2] != 'N' || resp.data[3] != 'G') {
        http_buf_free(&resp);
        return 0;
    }
    int n = (int)resp.len < max_len ? (int)resp.len : max_len;
    memcpy(out_buf, resp.data, (size_t)n);
    http_buf_free(&resp);
    return n;
}

bool starline_api_download_dll(const char *session_token, const char *username,
                             wchar_t *out_dll_path, int max_path_chars,
                             char *out_err, int max_err) {
    wchar_t wtok[256] = {0};
    MultiByteToWideChar(CP_UTF8, 0, session_token, -1, wtok, 255);
    wchar_t path[512];
    _snwprintf_s(path, 512, _TRUNCATE, L"/api/client/download/dll?token=%s", wtok);

    HttpBuf resp;
    if (!winhttp_request(L"GET", path, NULL, &resp) || !resp.data) {
        copy_str(out_err, max_err, "下载连接失败");
        return false;
    }
    if (resp.status_code != 200 || resp.len < 2 || resp.data[0] != 'M' || resp.data[1] != 'Z') {
        if (!extract_json_string((const char *)resp.data, "msg", out_err, max_err) || !out_err[0]) {
            copy_str(out_err, max_err, "下载失败：授权无效或未发布核心文件");
        }
        http_buf_free(&resp);
        return false;
    }

    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    _snwprintf_s(out_dll_path, (size_t)max_path_chars, _TRUNCATE, L"%sStarlineNative.dll", tmp);

    HANDLE hf = CreateFileW(out_dll_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hf == INVALID_HANDLE_VALUE) {
        http_buf_free(&resp);
        copy_str(out_err, max_err, "无法写入临时文件");
        return false;
    }
    DWORD written = 0;
    WriteFile(hf, resp.data, (DWORD)resp.len, &written, NULL);
    CloseHandle(hf);
    http_buf_free(&resp);

    /* 写入会话配置供 StarlineNative.dll 读取 */
    wchar_t ini_path[MAX_PATH];
    _snwprintf_s(ini_path, MAX_PATH, _TRUNCATE, L"%sstarline_session.ini", tmp);
    HANDLE hi = CreateFileW(ini_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hi != INVALID_HANDLE_VALUE) {
        char ini_buf[512];
        int ilen = snprintf(ini_buf, sizeof(ini_buf), "token=%s\nusername=%s\n",
                            session_token ? session_token : "",
                            username ? username : "");
        DWORD iw = 0;
        WriteFile(hi, ini_buf, (DWORD)ilen, &iw, NULL);
        CloseHandle(hi);
    }
    return true;
}
