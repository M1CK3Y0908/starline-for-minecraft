#ifndef STARLINE_WIN32_API_H
#define STARLINE_WIN32_API_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdbool.h>
#include <stdint.h>

#define STARLINE_MAX_VERSIONS 8

typedef struct {
    char status[32];
    char dll_version[32];
    char versions[STARLINE_MAX_VERSIONS][64];
    int version_count;
    char changelog[4096];
} StarlineHandshakeInfo;

typedef struct {
    bool ok;
    char session_token[128];
    char username[64];
    char role[32];
    char expires_at[64];
    char error[256];
} StarlineAuthResp;

typedef void (*StarlineProgressFn)(int percent, const char *status, void *userdata);

/* 硬件指纹与本地凭据持久化 */
bool starline_get_hwid(char *out_buf, int max_len);
bool starline_encode_token(const char *user, const char *pass, char *out_buf, int max_len);
bool starline_decode_token(const char *token, char *out_user, int max_u, char *out_pass, int max_p);
bool starline_save_token(const char *token);
bool starline_load_token(char *out_buf, int max_len);
void starline_clear_token(void);

/* 剩余时长格式化 (UTF-8 -> 返回是否有效) */
bool starline_format_remaining(const char *expires_at, char *out_buf, int max_len);

/* 云端 REST 接口 (硬编码 154.12.90.5:8080) */
bool starline_api_handshake(StarlineHandshakeInfo *out_info);
bool starline_api_auth(const char *username, const char *password, const char *hwid, StarlineAuthResp *out_resp);
bool starline_api_register(const char *username, const char *password, char *out_err, int max_err);
bool starline_api_card_activate(const char *session_token, const char *card_key,
                              char *out_expires, int max_e, char *out_err, int max_err);
bool starline_api_change_password(const char *session_token, const char *old_pass, const char *new_pass,
                                char *out_err, int max_err);
bool starline_api_heartbeat(const char *session_token, const char *ingame_name,
                          char *out_expires, int max_e, char *out_err, int max_err);
int starline_api_fetch_avatar(const char *username, unsigned char *out_buf, int max_len);
bool starline_api_download_dll(const char *session_token, const char *username,
                             wchar_t *out_dll_path, int max_path_chars,
                             char *out_err, int max_err);

/* 目标游戏进程查找与加载 */
DWORD starline_find_game_process(char *out_name, int max_len);
bool starline_load_module_into_game(DWORD pid, const wchar_t *dll_path, char *out_err, int max_err);

#endif /* STARLINE_WIN32_API_H */
