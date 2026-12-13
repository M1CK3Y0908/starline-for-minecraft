#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// 硬件指纹 (SHA-256)
bool starline_native_get_hwid(char *out_buf, int max_len);

// 为当前进程主窗口应用圆角/深色窗口控制
void starline_native_apply_backdrop(void);
void starline_native_start_drag(void);
void starline_native_minimize(void);
bool starline_native_toggle_maximize(void);
void starline_native_begin_resize(int edge_mask);
void starline_native_update_resize(void);
void starline_native_end_resize(void);

// 凭据 Token 编解码与持久化 (starline_token.dat)
bool starline_native_save_token(const char *token);
bool starline_native_load_token(char *out_buf, int max_len);
void starline_native_clear_token(void);
bool starline_native_encode_token(const char *user, const char *pass, char *out_buf, int max_len);
bool starline_native_decode_token(const char *token, char *out_user, int max_u, char *out_pass, int max_p);

// 1. 握手接口
bool starline_native_handshake(char *out_status, int max_st,
                             char *out_version, int max_ver,
                             char *out_supported, int max_sp,
                             char *out_changelog, int max_cl);

// 2. 登录鉴权
bool starline_native_auth(const char *username, const char *password, const char *hwid,
                        char *out_session, int max_s,
                        char *out_role, int max_r,
                        char *out_expires, int max_e,
                        char *out_err, int max_err);

// 3. 注册新账号
bool starline_native_register(const char *username, const char *password, char *out_err, int max_err);

// 4. 拉取头像 PNG 二进制数据 (返回实际写入字节数，失败返回 0)
int starline_native_fetch_avatar(const char *username, unsigned char *out_buf, int max_len);

// 5. 卡密激活
bool starline_native_card_activate(const char *session_token, const char *card_key,
                                 char *out_expires, int max_e,
                                 char *out_err, int max_err);

// 6. 修改密码
bool starline_native_change_password(const char *session_token, const char *old_pass, const char *new_pass,
                                   char *out_err, int max_err);

// 7. 目标进程查找
unsigned long starline_native_find_minecraft(char *out_name, int max_n);

// 8. DLL 下载与注入
typedef void (*starline_progress_callback)(int percent, const char *status);
bool starline_native_download_and_inject(unsigned long pid, const char *session_token, const char *username,
                                      starline_progress_callback cb,
                                      char *out_err, int max_err);

// 9. 心跳与同步 (只上传游戏名称，不上传所在服务器)
bool starline_native_heartbeat(const char *session_token, const char *ingame_name,
                             char *out_expires, int max_e,
                             char *out_synced_users, int max_u,
                             char *out_err, int max_err);

#ifdef __cplusplus
}
#endif
