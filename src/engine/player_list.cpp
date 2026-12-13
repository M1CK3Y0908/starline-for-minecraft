// Live World/Match Player List + Official Hypixel API v2 (BedWars & SkyWars) Stats Client.
// Zero-CRT /NODEFAULTLIB compatible: dynamically loads winhttp.dll, uses cJSON & JNI accessors.
#include "starline/player_list.h"
#include "starline/engine.h"
#include "starline/jids.h"
#include "starline/win32.h"
#include "starline/cjson.h"
#include "starline/insomnia_ui.h"

#ifndef FALSE
#define FALSE 0
#endif
#ifndef TRUE
#define TRUE 1
#endif

struct Vec3dPl { double x, y, z; };

extern "C" {
    void starline_logf(const char *fmt, ...);
    int libc_snprintf(char *buf, size_t n, const char *fmt, ...);
    size_t libc_strlen(const char *str);
    int libc_strcmp(const char *a, const char *b);
    int libc_strncmp(const char *a, const char *b, size_t n);
    void *libc_malloc(size_t n);
    void libc_free(void *ptr);
    void *libc_memcpy(void *dst, const void *src, size_t n);
    double time_now(void);

    cJSON *cjson_parse(const char *value);
    void cjson_delete(cJSON *item);
    cJSON *cjson_get_object_item(const cJSON *const object, const char *const string);

    // Existing JNI engine accessors
    void *java_call_minecraft_get_net_handler(Jvm *jvm, void *minecraft);
    void *java_get_net_handler_play_client(Jvm *jvm, void *net_handler);
    void *java_get_world_player_entities(Jvm *jvm, void *world);
    int   java_call_list_size(Jvm *jvm, void *list);
    void *java_call_list_get(Jvm *jvm, void *list, int index);
    void *java_call_entity_get_command_sender_name(Jvm *jvm, void *entity);
    void *java_get_entity_uuid(Jvm *jvm, void *entity);
    jlong java_jni_call_long_method_uuid_get_most_significant_bits(Jvm *jvm, void *uuid);
    jlong java_jni_call_long_method_uuid_get_least_significant_bits(Jvm *jvm, void *uuid);
    Vec3dPl java_get_entity_pos_x(Jvm *jvm, void *entity);
}

// =========================================================================
// WinHTTP Dynamic Loader (HTTPS to api.hypixel.net & api.mojang.com)
// =========================================================================
typedef void *HINTERNET;
typedef unsigned short INTERNET_PORT;
typedef ULONG_PTR DWORD_PTR;

#define PL_WINHTTP_ACCESS_TYPE_DEFAULT_PROXY 0u
#define PL_WINHTTP_FLAG_SECURE               0x00800000u
#define PL_WINHTTP_QUERY_STATUS_CODE         19u
#define PL_WINHTTP_QUERY_FLAG_NUMBER         0x20000000u

typedef HINTERNET (WINAPI *pfn_WinHttpOpen)(const wchar_t *, DWORD, const wchar_t *, const wchar_t *, DWORD);
typedef HINTERNET (WINAPI *pfn_WinHttpConnect)(HINTERNET, const wchar_t *, INTERNET_PORT, DWORD);
typedef HINTERNET (WINAPI *pfn_WinHttpOpenRequest)(HINTERNET, const wchar_t *, const wchar_t *, const wchar_t *, const wchar_t *, const wchar_t **, DWORD);
typedef BOOL (WINAPI *pfn_WinHttpSetTimeouts)(HINTERNET, int, int, int, int);
typedef BOOL (WINAPI *pfn_WinHttpSendRequest)(HINTERNET, const wchar_t *, DWORD, void *, DWORD, DWORD, DWORD_PTR);
typedef BOOL (WINAPI *pfn_WinHttpReceiveResponse)(HINTERNET, void *);
typedef BOOL (WINAPI *pfn_WinHttpQueryHeaders)(HINTERNET, DWORD, const wchar_t *, void *, DWORD *, DWORD *);
typedef BOOL (WINAPI *pfn_WinHttpQueryDataAvailable)(HINTERNET, DWORD *);
typedef BOOL (WINAPI *pfn_WinHttpReadData)(HINTERNET, void *, DWORD, DWORD *);
typedef BOOL (WINAPI *pfn_WinHttpCloseHandle)(HINTERNET);

static pfn_WinHttpOpen               pl_WinHttpOpen = 0;
static pfn_WinHttpConnect            pl_WinHttpConnect = 0;
static pfn_WinHttpOpenRequest        pl_WinHttpOpenRequest = 0;
static pfn_WinHttpSetTimeouts        pl_WinHttpSetTimeouts = 0;
static pfn_WinHttpSendRequest        pl_WinHttpSendRequest = 0;
static pfn_WinHttpReceiveResponse    pl_WinHttpReceiveResponse = 0;
static pfn_WinHttpQueryHeaders       pl_WinHttpQueryHeaders = 0;
static pfn_WinHttpQueryDataAvailable pl_WinHttpQueryDataAvailable = 0;
static pfn_WinHttpReadData           pl_WinHttpReadData = 0;
static pfn_WinHttpCloseHandle        pl_WinHttpCloseHandle = 0;

static bool pl_load_winhttp(void) {
    if (pl_WinHttpOpen) return true;
    HMODULE h = LoadLibraryA("winhttp.dll");
    if (!h) return false;
    pl_WinHttpOpen               = (pfn_WinHttpOpen)GetProcAddress(h, "WinHttpOpen");
    pl_WinHttpConnect            = (pfn_WinHttpConnect)GetProcAddress(h, "WinHttpConnect");
    pl_WinHttpOpenRequest        = (pfn_WinHttpOpenRequest)GetProcAddress(h, "WinHttpOpenRequest");
    pl_WinHttpSetTimeouts        = (pfn_WinHttpSetTimeouts)GetProcAddress(h, "WinHttpSetTimeouts");
    pl_WinHttpSendRequest        = (pfn_WinHttpSendRequest)GetProcAddress(h, "WinHttpSendRequest");
    pl_WinHttpReceiveResponse    = (pfn_WinHttpReceiveResponse)GetProcAddress(h, "WinHttpReceiveResponse");
    pl_WinHttpQueryHeaders       = (pfn_WinHttpQueryHeaders)GetProcAddress(h, "WinHttpQueryHeaders");
    pl_WinHttpQueryDataAvailable = (pfn_WinHttpQueryDataAvailable)GetProcAddress(h, "WinHttpQueryDataAvailable");
    pl_WinHttpReadData           = (pfn_WinHttpReadData)GetProcAddress(h, "WinHttpReadData");
    pl_WinHttpCloseHandle        = (pfn_WinHttpCloseHandle)GetProcAddress(h, "WinHttpCloseHandle");
    return pl_WinHttpOpen && pl_WinHttpConnect && pl_WinHttpOpenRequest &&
           pl_WinHttpSendRequest && pl_WinHttpReceiveResponse &&
           pl_WinHttpQueryDataAvailable && pl_WinHttpReadData && pl_WinHttpCloseHandle;
}

// =========================================================================
// Shared State & Spinlocks
// =========================================================================
static unsigned char g_pl_lock = 0;
static inline void pl_lock(void) {
    while (__atomic_exchange_n(&g_pl_lock, 1, __ATOMIC_SEQ_CST)) __builtin_ia32_pause();
}
static inline void pl_unlock(void) {
    __atomic_store_n(&g_pl_lock, 0, __ATOMIC_SEQ_CST);
}

static volatile long g_pl_shutting_down = 0;
static volatile long g_pl_active_workers = 0;
static unsigned char g_pl_http_lock = 0;
static inline void pl_http_lock(void) {
    while (__atomic_exchange_n(&g_pl_http_lock, 1, __ATOMIC_SEQ_CST)) __builtin_ia32_pause();
}
static inline void pl_http_unlock(void) {
    __atomic_store_n(&g_pl_http_lock, 0, __ATOMIC_SEQ_CST);
}
#define PL_MAX_ACTIVE_HTTP 16
static HINTERNET g_pl_active_handles[PL_MAX_ACTIVE_HTTP] = {};

static int pl_http_track(HINTERNET h) {
    if (!h) return -1;
    pl_http_lock();
    if (__atomic_load_n(&g_pl_shutting_down, __ATOMIC_SEQ_CST)) {
        pl_http_unlock();
        if (pl_WinHttpCloseHandle) pl_WinHttpCloseHandle(h);
        return -2;
    }
    int slot = -1;
    for (int i = 0; i < PL_MAX_ACTIVE_HTTP; i++) {
        if (!g_pl_active_handles[i]) {
            g_pl_active_handles[i] = h;
            slot = i;
            break;
        }
    }
    pl_http_unlock();
    return slot;
}

static void pl_http_release(int slot, HINTERNET fallback) {
    HINTERNET h = 0;
    if (slot >= 0 && slot < PL_MAX_ACTIVE_HTTP) {
        pl_http_lock();
        h = g_pl_active_handles[slot];
        g_pl_active_handles[slot] = 0;
        pl_http_unlock();
    } else if (slot == -1) {
        h = fallback;
    }
    if (h && pl_WinHttpCloseHandle) pl_WinHttpCloseHandle(h);
}

static PlayerListEntry g_players[PLIST_MAX_PLAYERS];
static int g_player_count = 0;
static double g_last_scan_time = 0.0;
static unsigned char g_force_refresh = 1;

static HypixelPlayerStats g_stats_cache[PLIST_CACHE_MAX];
static int g_stats_count = 0;

static char g_api_key[96] = "";
static bool g_api_key_loaded = false;

// Thread-safe queued in-game command buffer
#define PL_CMD_QUEUE_MAX 8
static char g_cmd_queue[PL_CMD_QUEUE_MAX][160];
static int g_cmd_head = 0;
static int g_cmd_tail = 0;

// =========================================================================
// String & Utility Helpers
// =========================================================================
static bool pl_ieq(const char *a, const char *b) {
    if (!a || !b) return false;
    while (*a && *b) {
        char ca = (*a >= 'A' && *a <= 'Z') ? (char)(*a + 32) : *a;
        char cb = (*b >= 'A' && *b <= 'Z') ? (char)(*b + 32) : *b;
        if (ca != cb) return false;
        a++; b++;
    }
    return *a == 0 && *b == 0;
}

static void pl_copy_str(char *dst, int cap, const char *src) {
    if (!dst || cap <= 0) return;
    if (!src) { dst[0] = 0; return; }
    int i = 0;
    while (src[i] && i + 1 < cap) { dst[i] = src[i]; i++; }
    dst[i] = 0;
}

static bool pl_is_valid_mc_name(const char *s) {
    if (!s || !s[0]) return false;
    int len = 0;
    for (; s[len]; len++) {
        char c = s[len];
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '_';
        if (!ok) return false;
        if (len >= 16) return false;
    }
    return len >= 1 && len <= 16;
}

static void pl_format_uuid_hex(unsigned long long msb, unsigned long long lsb, char out[36]) {
    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < 16; i++) {
        out[i] = hex[(msb >> ((15 - i) * 4)) & 0xFu];
    }
    for (int i = 0; i < 16; i++) {
        out[16 + i] = hex[(lsb >> ((15 - i) * 4)) & 0xFu];
    }
    out[32] = 0;
}

static void pl_ascii_to_wide(const char *src, wchar_t *dst, int cap) {
    if (!dst || cap <= 0) return;
    if (!src) { dst[0] = 0; return; }
    int i = 0;
    while (src[i] && i + 1 < cap) {
        dst[i] = (wchar_t)(unsigned char)src[i];
        i++;
    }
    dst[i] = 0;
}

// =========================================================================
// API Key Persistence (%APPDATA%\Starline\hypixel_apikey.txt)
// =========================================================================
static bool pl_get_apikey_path(wchar_t *out, int cap) {
    const wchar_t *appdata = _wgetenv(L"APPDATA");
    if (!appdata || !appdata[0]) return false;
    int pos = 0;
    while (appdata[pos] && pos < cap - 40) { out[pos] = appdata[pos]; pos++; }
    const wchar_t *dir = L"\\Starline";
    for (int i = 0; dir[i] && pos < cap - 32; i++) out[pos++] = dir[i];
    out[pos] = 0;
    CreateDirectoryW(out, 0);
    const wchar_t *file = L"\\hypixel_apikey.txt";
    for (int i = 0; file[i] && pos < cap - 1; i++) out[pos++] = file[i];
    out[pos] = 0;
    return true;
}

static void pl_load_apikey_once(void) {
    if (g_api_key_loaded) return;
    g_api_key_loaded = true;
    wchar_t path[300];
    if (!pl_get_apikey_path(path, 300)) return;
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE) return;
    char buf[128] = {};
    DWORD rd = 0;
    if (ReadFile(h, buf, sizeof(buf) - 1, &rd, 0) && rd > 0) {
        buf[rd] = 0;
        // Trim whitespace/newlines
        int s = 0;
        while (buf[s] == ' ' || buf[s] == '\t' || buf[s] == '\r' || buf[s] == '\n') s++;
        int e = (int)rd;
        while (e > s && (buf[e - 1] == ' ' || buf[e - 1] == '\t' || buf[e - 1] == '\r' || buf[e - 1] == '\n')) e--;
        buf[e] = 0;
        pl_copy_str(g_api_key, sizeof(g_api_key), buf + s);
    }
    CloseHandle(h);
}

static void pl_save_apikey_disk(const char *key) {
    wchar_t path[300];
    if (!pl_get_apikey_path(path, 300)) return;
    HANDLE h = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE) return;
    DWORD wr = 0;
    size_t len = libc_strlen(key);
    if (len > 0) WriteFile(h, key, (DWORD)len, &wr, 0);
    CloseHandle(h);
}

extern "C" void PlayerList_GetApiKey(char *out_buf, int cap) {
    pl_lock();
    pl_load_apikey_once();
    pl_copy_str(out_buf, cap, g_api_key);
    pl_unlock();
}

extern "C" void PlayerList_SetApiKey(const char *key) {
    char trimmed[96] = {};
    if (key) {
        int s = 0;
        while (key[s] == ' ' || key[s] == '\t' || key[s] == '\r' || key[s] == '\n') s++;
        int len = (int)libc_strlen(key + s);
        while (len > 0 && (key[s + len - 1] == ' ' || key[s + len - 1] == '\t' || key[s + len - 1] == '\r' || key[s + len - 1] == '\n')) len--;
        if (len >= (int)sizeof(trimmed)) len = (int)sizeof(trimmed) - 1;
        if (len > 0) libc_memcpy(trimmed, key + s, (size_t)len);
        trimmed[len] = 0;
    }
    pl_lock();
    g_api_key_loaded = true;
    pl_copy_str(g_api_key, sizeof(g_api_key), trimmed);
    pl_unlock();
    pl_save_apikey_disk(trimmed);
}

// =========================================================================
// JNI Chat Command Execution
// =========================================================================
extern "C" void PlayerList_QueueCommand(const char *cmd) {
    if (!cmd || !cmd[0]) return;
    pl_lock();
    int next = (g_cmd_tail + 1) % PL_CMD_QUEUE_MAX;
    if (next != g_cmd_head) {
        pl_copy_str(g_cmd_queue[g_cmd_tail], sizeof(g_cmd_queue[0]), cmd);
        g_cmd_tail = next;
    }
    pl_unlock();
}

static void pl_send_chat_jni(Jvm *jvm, void *player, const char *msg) {
    if (!jvm || !jvm->env || !player || !msg || !msg[0]) return;
    JNIEnv *env = jvm->env;
    jclass cls = (*env)->GetObjectClass(env, (jobject)player);
    if (!cls) return;
    jmethodID mid = (*env)->GetMethodID(env, cls, "sendChatMessage", "(Ljava/lang/String;)V");
    if (!mid) {
        (*env)->ExceptionClear(env);
        mid = (*env)->GetMethodID(env, cls, "func_71165_d", "(Ljava/lang/String;)V");
        if (!mid) {
            (*env)->ExceptionClear(env);
            mid = (*env)->GetMethodID(env, cls, "e", "(Ljava/lang/String;)V");
            if (!mid) (*env)->ExceptionClear(env);
        }
    }
    if (mid) {
        jstring jmsg = (*env)->NewStringUTF(env, msg);
        if (jmsg) {
            (*env)->CallVoidMethod(env, (jobject)player, mid, jmsg);
            if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
            (*env)->DeleteLocalRef(env, jmsg);
        }
    }
    (*env)->DeleteLocalRef(env, cls);
}

// =========================================================================
// Live Match / World Player Collector (Tab List + World Entities)
// =========================================================================
static int pl_find_entry(PlayerListEntry *arr, int count, const char *name) {
    for (int i = 0; i < count; i++) {
        if (pl_ieq(arr[i].name, name)) return i;
    }
    return -1;
}

static void pl_scan_players(Jvm *jvm, void *minecraft, void *world, void *local_player) {
    JNIEnv *env = jvm->env;
    PlayerListEntry tmp[PLIST_MAX_PLAYERS];
    int count = 0;

    // Identify local player name & position
    char self_name[24] = "";
    Vec3dPl self_pos = {0.0, 0.0, 0.0};
    if (local_player) {
        jstring jself = (jstring)java_call_entity_get_command_sender_name(jvm, local_player);
        if (jself) {
            const char *u = (*env)->GetStringUTFChars(env, jself, 0);
            if (u) {
                pl_copy_str(self_name, sizeof(self_name), u);
                (*env)->ReleaseStringUTFChars(env, jself, u);
            }
            (*env)->DeleteLocalRef(env, jself);
        }
        self_pos = java_get_entity_pos_x(jvm, local_player);
    }

    // 1) Scan NetHandlerPlayClient.playerInfoMap (entire match / lobby tab-list)
    if (minecraft) {
        jobject nh = (jobject)java_call_minecraft_get_net_handler(jvm, minecraft);
        if (nh) {
            jobject pmap = (jobject)java_get_net_handler_play_client(jvm, nh);
            if (pmap) {
                jclass mapCls = (*env)->GetObjectClass(env, pmap);
                jmethodID midValues = mapCls ? (*env)->GetMethodID(env, mapCls, "values", "()Ljava/util/Collection;") : 0;
                if (midValues) {
                    jobject col = (*env)->CallObjectMethod(env, pmap, midValues);
                    if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); col = 0; }
                    if (col) {
                        jclass colCls = (*env)->GetObjectClass(env, col);
                        jmethodID midToArr = colCls ? (*env)->GetMethodID(env, colCls, "toArray", "()[Ljava/lang/Object;") : 0;
                        if (midToArr) {
                            jobjectArray arr = (jobjectArray)(*env)->CallObjectMethod(env, col, midToArr);
                            if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); arr = 0; }
                            if (arr) {
                                jsize len = (*env)->GetArrayLength(env, arr);
                                jmethodID midGP = 0;
                                jmethodID midPing = 0;
                                jmethodID midName = 0;
                                jmethodID midId = 0;
                                bool resolved_npi = false;
                                bool resolved_gp = false;

                                for (jsize i = 0; i < len && count < PLIST_MAX_PLAYERS; i++) {
                                    jobject npi = (*env)->GetObjectArrayElement(env, arr, i);
                                    if (!npi) continue;

                                    if (!resolved_npi) {
                                        resolved_npi = true;
                                        jclass npiCls = (*env)->GetObjectClass(env, npi);
                                        if (npiCls) {
                                            midGP = (*env)->GetMethodID(env, npiCls, "getGameProfile", "()Lcom/mojang/authlib/GameProfile;");
                                            if (!midGP) { (*env)->ExceptionClear(env); midGP = (*env)->GetMethodID(env, npiCls, "func_178845_a", "()Lcom/mojang/authlib/GameProfile;"); }
                                            if (!midGP) { (*env)->ExceptionClear(env); midGP = (*env)->GetMethodID(env, npiCls, "a", "()Lcom/mojang/authlib/GameProfile;"); }
                                            if (!midGP) (*env)->ExceptionClear(env);

                                            midPing = (*env)->GetMethodID(env, npiCls, "getResponseTime", "()I");
                                            if (!midPing) { (*env)->ExceptionClear(env); midPing = (*env)->GetMethodID(env, npiCls, "func_178853_c", "()I"); }
                                            if (!midPing) { (*env)->ExceptionClear(env); midPing = (*env)->GetMethodID(env, npiCls, "c", "()I"); }
                                            if (!midPing) (*env)->ExceptionClear(env);
                                            (*env)->DeleteLocalRef(env, npiCls);
                                        }
                                    }

                                    if (midGP) {
                                        jobject gp = (*env)->CallObjectMethod(env, npi, midGP);
                                        if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); gp = 0; }
                                        if (gp) {
                                            if (!resolved_gp) {
                                                resolved_gp = true;
                                                jclass gpCls = (*env)->GetObjectClass(env, gp);
                                                if (gpCls) {
                                                    midName = (*env)->GetMethodID(env, gpCls, "getName", "()Ljava/lang/String;");
                                                    if (!midName) (*env)->ExceptionClear(env);
                                                    midId = (*env)->GetMethodID(env, gpCls, "getId", "()Ljava/util/UUID;");
                                                    if (!midId) (*env)->ExceptionClear(env);
                                                    (*env)->DeleteLocalRef(env, gpCls);
                                                }
                                            }

                                            char pname[24] = "";
                                            if (midName) {
                                                jstring jn = (jstring)(*env)->CallObjectMethod(env, gp, midName);
                                                if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); jn = 0; }
                                                if (jn) {
                                                    const char *u = (*env)->GetStringUTFChars(env, jn, 0);
                                                    if (u) {
                                                        pl_copy_str(pname, sizeof(pname), u);
                                                        (*env)->ReleaseStringUTFChars(env, jn, u);
                                                    }
                                                    (*env)->DeleteLocalRef(env, jn);
                                                }
                                            }

                                            char uuid_hex[36] = "";
                                            bool is_npc_uuid = false;
                                            if (midId) {
                                                jobject ju = (*env)->CallObjectMethod(env, gp, midId);
                                                if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); ju = 0; }
                                                if (ju) {
                                                    unsigned long long msb = (unsigned long long)java_jni_call_long_method_uuid_get_most_significant_bits(jvm, ju);
                                                    unsigned long long lsb = (unsigned long long)java_jni_call_long_method_uuid_get_least_significant_bits(jvm, ju);
                                                    if ((msb | lsb) != 0) {
                                                        unsigned int ver = (unsigned int)((msb >> 12) & 0xFu);
                                                        if (ver == 2u) is_npc_uuid = true; // Hypixel NPC / Watchdog bot
                                                        pl_format_uuid_hex(msb, lsb, uuid_hex);
                                                    }
                                                    (*env)->DeleteLocalRef(env, ju);
                                                }
                                            }

                                            int ping = -1;
                                            if (midPing) {
                                                ping = (int)(*env)->CallIntMethod(env, npi, midPing);
                                                if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); ping = -1; }
                                            }

                                            if (!is_npc_uuid && pl_is_valid_mc_name(pname) && pl_find_entry(tmp, count, pname) < 0) {
                                                PlayerListEntry &e = tmp[count++];
                                                __builtin_memset(&e, 0, sizeof(e));
                                                pl_copy_str(e.name, sizeof(e.name), pname);
                                                pl_copy_str(e.uuid_hex, sizeof(e.uuid_hex), uuid_hex);
                                                e.ping = ping;
                                                e.dist = -1.0f;
                                                e.in_world = 0;
                                                e.is_self = (self_name[0] && pl_ieq(pname, self_name)) ? 1 : 0;
                                            }

                                            (*env)->DeleteLocalRef(env, gp);
                                        }
                                    }

                                    (*env)->DeleteLocalRef(env, npi);
                                }
                                (*env)->DeleteLocalRef(env, arr);
                            }
                        } else {
                            (*env)->ExceptionClear(env);
                        }
                        if (colCls) (*env)->DeleteLocalRef(env, colCls);
                        (*env)->DeleteLocalRef(env, col);
                    }
                } else {
                    (*env)->ExceptionClear(env);
                }
                if (mapCls) (*env)->DeleteLocalRef(env, mapCls);
                (*env)->DeleteLocalRef(env, pmap);
            }
            (*env)->DeleteLocalRef(env, nh);
        }
    }

    // 2) Merge loaded World.playerEntities (marks nearby players + singleplayer fallback)
    if (world) {
        jobject wlist = (jobject)java_get_world_player_entities(jvm, world);
        if (wlist) {
            int n = java_call_list_size(jvm, wlist);
            for (int i = 0; i < n; i++) {
                jobject ent = (jobject)java_call_list_get(jvm, wlist, i);
                if (!ent) continue;

                char pname[24] = "";
                jstring jn = (jstring)java_call_entity_get_command_sender_name(jvm, ent);
                if (jn) {
                    const char *u = (*env)->GetStringUTFChars(env, jn, 0);
                    if (u) {
                        pl_copy_str(pname, sizeof(pname), u);
                        (*env)->ReleaseStringUTFChars(env, jn, u);
                    }
                    (*env)->DeleteLocalRef(env, jn);
                }

                char uuid_hex[36] = "";
                bool is_npc_uuid = false;
                jobject ju = (jobject)java_get_entity_uuid(jvm, ent);
                if (ju) {
                    unsigned long long msb = (unsigned long long)java_jni_call_long_method_uuid_get_most_significant_bits(jvm, ju);
                    unsigned long long lsb = (unsigned long long)java_jni_call_long_method_uuid_get_least_significant_bits(jvm, ju);
                    if ((msb | lsb) != 0) {
                        unsigned int ver = (unsigned int)((msb >> 12) & 0xFu);
                        if (ver == 2u) is_npc_uuid = true;
                        pl_format_uuid_hex(msb, lsb, uuid_hex);
                    }
                    (*env)->DeleteLocalRef(env, ju);
                }

                float dist = -1.0f;
                if (local_player) {
                    Vec3dPl p = java_get_entity_pos_x(jvm, ent);
                    double dx = p.x - self_pos.x, dy = p.y - self_pos.y, dz = p.z - self_pos.z;
                    dist = (float)__builtin_sqrt(dx * dx + dy * dy + dz * dz);
                }

                if (!is_npc_uuid && pl_is_valid_mc_name(pname)) {
                    int idx = pl_find_entry(tmp, count, pname);
                    if (idx >= 0) {
                        tmp[idx].in_world = 1;
                        tmp[idx].dist = dist;
                        if (!tmp[idx].uuid_hex[0] && uuid_hex[0]) {
                            pl_copy_str(tmp[idx].uuid_hex, sizeof(tmp[idx].uuid_hex), uuid_hex);
                        }
                    } else if (count < PLIST_MAX_PLAYERS) {
                        PlayerListEntry &e = tmp[count++];
                        __builtin_memset(&e, 0, sizeof(e));
                        pl_copy_str(e.name, sizeof(e.name), pname);
                        pl_copy_str(e.uuid_hex, sizeof(e.uuid_hex), uuid_hex);
                        e.ping = -1;
                        e.dist = dist;
                        e.in_world = 1;
                        e.is_self = (self_name[0] && pl_ieq(pname, self_name)) ? 1 : 0;
                    }
                }
                (*env)->DeleteLocalRef(env, ent);
            }
            (*env)->DeleteLocalRef(env, wlist);
        }
    }

    // 3) Sort cleanly: nearby in-world players first (excluding self at top or self first), then alphabetical
    for (int i = 1; i < count; i++) {
        PlayerListEntry key = tmp[i];
        int j = i - 1;
        while (j >= 0) {
            bool swap = false;
            if (key.is_self != tmp[j].is_self) {
                swap = key.is_self > tmp[j].is_self;
            } else if (key.in_world != tmp[j].in_world) {
                swap = key.in_world > tmp[j].in_world;
            } else {
                // Case-insensitive alphabetical
                const char *a = key.name, *b = tmp[j].name;
                int cmp = 0;
                while (*a && *b) {
                    char ca = (*a >= 'A' && *a <= 'Z') ? (char)(*a + 32) : *a;
                    char cb = (*b >= 'A' && *b <= 'Z') ? (char)(*b + 32) : *b;
                    if (ca != cb) { cmp = (int)(unsigned char)ca - (int)(unsigned char)cb; break; }
                    a++; b++;
                }
                if (cmp == 0) cmp = (int)(unsigned char)*a - (int)(unsigned char)*b;
                swap = cmp < 0;
            }
            if (!swap) break;
            tmp[j + 1] = tmp[j];
            j--;
        }
        tmp[j + 1] = key;
    }

    pl_lock();
    g_player_count = count;
    if (count > 0) libc_memcpy(g_players, tmp, (size_t)count * sizeof(PlayerListEntry));
    pl_unlock();
}

extern "C" void PlayerList_Tick(void *jvm_ptr, void *minecraft, void *world, void *local_player) {
    Jvm *jvm = (Jvm *)jvm_ptr;
    if (!jvm || !jvm->env) return;

    // Drain any queued in-game chat commands immediately when player exists
    if (local_player) {
        char cmd[160] = "";
        bool has_cmd = false;
        pl_lock();
        if (g_cmd_head != g_cmd_tail) {
            pl_copy_str(cmd, sizeof(cmd), g_cmd_queue[g_cmd_head]);
            g_cmd_head = (g_cmd_head + 1) % PL_CMD_QUEUE_MAX;
            has_cmd = true;
        }
        pl_unlock();
        if (has_cmd) {
            pl_send_chat_jni(jvm, local_player, cmd);
        }
    }

    // Clear roster cleanly when outside a world
    if (!minecraft || !world) {
        if (g_player_count > 0) {
            pl_lock();
            g_player_count = 0;
            pl_unlock();
        }
        return;
    }

    double now = time_now();
    bool need = (__atomic_exchange_n(&g_force_refresh, 0, __ATOMIC_SEQ_CST) != 0);
    if (need || (now - g_last_scan_time >= 0.75)) {
        g_last_scan_time = now;
        pl_scan_players(jvm, minecraft, world, local_player);
    }
}

extern "C" void PlayerList_RequestRefresh(void) {
    __atomic_store_n(&g_force_refresh, 1, __ATOMIC_SEQ_CST);
}

extern "C" int PlayerList_GetPlayers(PlayerListEntry *out_buf, int max_count) {
    if (!out_buf || max_count <= 0) return 0;
    pl_lock();
    int n = g_player_count < max_count ? g_player_count : max_count;
    if (n > 0) libc_memcpy(out_buf, g_players, (size_t)n * sizeof(PlayerListEntry));
    pl_unlock();
    return n;
}

// =========================================================================
// HTTPS GET Helper via WinHTTP (dynamic growable response buffer up to 4 MB)
// =========================================================================
static char *pl_https_get(const wchar_t *host, const wchar_t *path, const wchar_t *extra_headers,
                          DWORD *out_status, char *err_buf, int err_cap) {
    if (out_status) *out_status = 0;
    if (__atomic_load_n(&g_pl_shutting_down, __ATOMIC_SEQ_CST)) {
        pl_copy_str(err_buf, err_cap, "Shutting down");
        return 0;
    }
    if (!pl_load_winhttp()) {
        pl_copy_str(err_buf, err_cap, "winhttp.dll unavailable");
        return 0;
    }

    HINTERNET hSession = pl_WinHttpOpen(L"Starline/1.0", PL_WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, 0, 0, 0);
    if (!hSession) {
        pl_copy_str(err_buf, err_cap, "WinHttpOpen failed");
        return 0;
    }
    int s_slot = pl_http_track(hSession);
    if (s_slot == -2) return 0;
    if (pl_WinHttpSetTimeouts) {
        pl_WinHttpSetTimeouts(hSession, 6000, 6000, 6000, 12000);
    }

    HINTERNET hConnect = pl_WinHttpConnect(hSession, host, 443, 0);
    if (!hConnect) {
        pl_http_release(s_slot, hSession);
        pl_copy_str(err_buf, err_cap, "Connection failed");
        return 0;
    }
    int c_slot = pl_http_track(hConnect);
    if (c_slot == -2) {
        pl_http_release(s_slot, hSession);
        return 0;
    }

    HINTERNET hRequest = pl_WinHttpOpenRequest(hConnect, L"GET", path, 0, 0, 0, PL_WINHTTP_FLAG_SECURE);
    if (!hRequest) {
        pl_http_release(c_slot, hConnect);
        pl_http_release(s_slot, hSession);
        pl_copy_str(err_buf, err_cap, "OpenRequest failed");
        return 0;
    }
    int r_slot = pl_http_track(hRequest);
    if (r_slot == -2) {
        pl_http_release(c_slot, hConnect);
        pl_http_release(s_slot, hSession);
        return 0;
    }

    DWORD hdr_len = extra_headers ? (DWORD)-1L : 0u;
    BOOL ok = !__atomic_load_n(&g_pl_shutting_down, __ATOMIC_SEQ_CST) &&
              pl_WinHttpSendRequest(hRequest, extra_headers, hdr_len, 0, 0, 0, 0);
    if (ok && !__atomic_load_n(&g_pl_shutting_down, __ATOMIC_SEQ_CST)) {
        ok = pl_WinHttpReceiveResponse(hRequest, 0);
    } else {
        ok = FALSE;
    }
    if (!ok) {
        DWORD le = GetLastError();
        pl_http_release(r_slot, hRequest);
        pl_http_release(c_slot, hConnect);
        pl_http_release(s_slot, hSession);
        libc_snprintf(err_buf, (size_t)err_cap, "Network error (%lu)", (unsigned long)le);
        return 0;
    }

    DWORD status = 0;
    DWORD st_sz = sizeof(status);
    if (pl_WinHttpQueryHeaders) {
        pl_WinHttpQueryHeaders(hRequest, PL_WINHTTP_QUERY_STATUS_CODE | PL_WINHTTP_QUERY_FLAG_NUMBER, 0, &status, &st_sz, 0);
    }
    if (out_status) *out_status = status;

    size_t cap = 65536;
    size_t len = 0;
    char *buf = (char *)libc_malloc(cap);
    if (!buf) {
        pl_http_release(r_slot, hRequest);
        pl_http_release(c_slot, hConnect);
        pl_http_release(s_slot, hSession);
        pl_copy_str(err_buf, err_cap, "Out of memory");
        return 0;
    }

    const size_t kMaxResp = 4 * 1024 * 1024; // 4 MB safety cap
    for (;;) {
        if (__atomic_load_n(&g_pl_shutting_down, __ATOMIC_SEQ_CST)) {
            libc_free(buf);
            buf = 0;
            break;
        }
        DWORD avail = 0;
        if (!pl_WinHttpQueryDataAvailable(hRequest, &avail) || avail == 0) break;
        if (len + avail + 1 > cap) {
            size_t new_cap = cap * 2;
            while (new_cap < len + avail + 1) new_cap *= 2;
            if (new_cap > kMaxResp) {
                if (len + 1 >= kMaxResp) break;
                avail = (DWORD)(kMaxResp - len - 1);
                new_cap = kMaxResp;
            }
            char *nb = (char *)libc_malloc(new_cap);
            if (!nb) break;
            libc_memcpy(nb, buf, len);
            libc_free(buf);
            buf = nb;
            cap = new_cap;
        }
        DWORD read_n = 0;
        if (!pl_WinHttpReadData(hRequest, buf + len, avail, &read_n) || read_n == 0) break;
        len += read_n;
        if (len + 1 >= kMaxResp) break;
    }
    if (buf) buf[len] = 0;

    pl_http_release(r_slot, hRequest);
    pl_http_release(c_slot, hConnect);
    pl_http_release(s_slot, hSession);
    return buf;
}

// =========================================================================
// Hypixel Stat Formulas & JSON Parsing
// =========================================================================
static long long pl_json_i64(const cJSON *obj, const char *key, bool *found = 0) {
    if (found) *found = false;
    if (!obj) return 0;
    cJSON *it = cjson_get_object_item(obj, key);
    if (!it || (it->type & 0xFF) != cJSON_Number) return 0;
    if (found) *found = true;
    return (long long)(it->valuedouble + (it->valuedouble >= 0.0 ? 0.5 : -0.5));
}

static double pl_json_dbl(const cJSON *obj, const char *key, bool *found = 0) {
    if (found) *found = false;
    if (!obj) return 0.0;
    cJSON *it = cjson_get_object_item(obj, key);
    if (!it || (it->type & 0xFF) != cJSON_Number) return 0.0;
    if (found) *found = true;
    return it->valuedouble;
}

static const char *pl_json_str(const cJSON *obj, const char *key) {
    if (!obj) return 0;
    cJSON *it = cjson_get_object_item(obj, key);
    if (!it || (it->type & 0xFF) != cJSON_String || !it->valuestring) return 0;
    return it->valuestring;
}

// Official Hypixel BedWars XP -> Star calculation (487,000 XP per 100-star prestige)
static int pl_calc_bedwars_stars(double exp) {
    if (exp <= 0.0) return 0;
    long long prestiges = (long long)(exp / 487000.0);
    double rem = exp - (double)prestiges * 487000.0;
    int lvl = (int)(prestiges * 100);
    if (rem < 500.0) return lvl;
    lvl++; rem -= 500.0;
    if (rem < 1000.0) return lvl;
    lvl++; rem -= 1000.0;
    if (rem < 2000.0) return lvl;
    lvl++; rem -= 2000.0;
    if (rem < 3500.0) return lvl;
    lvl++; rem -= 3500.0;
    return lvl + (int)(rem / 5000.0);
}

// Official Hypixel SkyWars XP -> Level calculation
static int pl_calc_skywars_level(double exp) {
    static const double xps[12] = {
        0.0, 20.0, 70.0, 150.0, 250.0, 500.0,
        1000.0, 2000.0, 3500.0, 6000.0, 10000.0, 15000.0
    };
    if (exp < 0.0) return 1;
    if (exp >= 15000.0) {
        return 12 + (int)((exp - 15000.0) / 10000.0);
    }
    for (int i = 11; i >= 0; i--) {
        if (exp >= xps[i]) return i + 1;
    }
    return 1;
}

static void pl_extract_rank(const cJSON *player, char out[20]) {
    const char *rank = pl_json_str(player, "rank");
    if (rank && libc_strcmp(rank, "NORMAL") != 0 && libc_strcmp(rank, "NONE") != 0) {
        if (libc_strcmp(rank, "YOUTUBER") == 0) { pl_copy_str(out, 20, "YOUTUBE"); return; }
        pl_copy_str(out, 20, rank);
        return;
    }
    const char *mpr = pl_json_str(player, "monthlyPackageRank");
    if (mpr && libc_strcmp(mpr, "SUPERSTAR") == 0) {
        pl_copy_str(out, 20, "MVP++");
        return;
    }
    const char *npr = pl_json_str(player, "newPackageRank");
    if (!npr || libc_strcmp(npr, "NONE") == 0) npr = pl_json_str(player, "packageRank");
    if (npr) {
        if (libc_strcmp(npr, "MVP_PLUS") == 0) { pl_copy_str(out, 20, "MVP+"); return; }
        if (libc_strcmp(npr, "MVP") == 0)      { pl_copy_str(out, 20, "MVP");  return; }
        if (libc_strcmp(npr, "VIP_PLUS") == 0) { pl_copy_str(out, 20, "VIP+"); return; }
        if (libc_strcmp(npr, "VIP") == 0)      { pl_copy_str(out, 20, "VIP");  return; }
    }
    pl_copy_str(out, 20, "NON");
}

static int pl_cache_find_or_alloc_locked(const char *name) {
    for (int i = 0; i < g_stats_count; i++) {
        if (pl_ieq(g_stats_cache[i].key_name, name)) return i;
    }
    int slot = g_stats_count;
    if (slot >= PLIST_CACHE_MAX) {
        // Evict oldest slot (shift left by 1)
        for (int i = 1; i < PLIST_CACHE_MAX; i++) g_stats_cache[i - 1] = g_stats_cache[i];
        slot = PLIST_CACHE_MAX - 1;
    } else {
        g_stats_count++;
    }
    __builtin_memset(&g_stats_cache[slot], 0, sizeof(HypixelPlayerStats));
    pl_copy_str(g_stats_cache[slot].key_name, sizeof(g_stats_cache[slot].key_name), name);
    pl_copy_str(g_stats_cache[slot].display_name, sizeof(g_stats_cache[slot].display_name), name);
    return slot;
}

struct QueryJob {
    char name[24];
    char uuid_hex[36];
    char api_key[96];
};

static DWORD WINAPI pl_query_worker(LPVOID param) {
    QueryJob *job = (QueryJob *)param;
    if (!job) {
        __atomic_sub_fetch(&g_pl_active_workers, 1, __ATOMIC_SEQ_CST);
        return 0;
    }

    HypixelPlayerStats res = {};
    pl_copy_str(res.key_name, sizeof(res.key_name), job->name);
    pl_copy_str(res.display_name, sizeof(res.display_name), job->name);
    pl_copy_str(res.uuid_hex, sizeof(res.uuid_hex), job->uuid_hex);

    // 1) Resolve UUID via Mojang API if missing
    if (!res.uuid_hex[0]) {
        char path_a[96];
        wchar_t path_w[96];
        libc_snprintf(path_a, sizeof(path_a), "/users/profiles/minecraft/%s", job->name);
        pl_ascii_to_wide(path_a, path_w, 96);
        DWORD m_status = 0;
        char merr[96] = "";
        char *mbody = pl_https_get(L"api.mojang.com", path_w, 0, &m_status, merr, sizeof(merr));
        if (!mbody) {
            res.status = HSTATS_ERROR;
            pl_copy_str(res.error_msg, sizeof(res.error_msg), merr);
            goto store;
        }
        if (m_status == 204 || m_status == 404) {
            libc_free(mbody);
            res.status = HSTATS_NICKED;
            pl_copy_str(res.error_msg, sizeof(res.error_msg), "Player not found (nicked?)");
            goto store;
        }
        cJSON *mroot = cjson_parse(mbody);
        libc_free(mbody);
        const char *mid = mroot ? pl_json_str(mroot, "id") : 0;
        if (mid && libc_strlen(mid) >= 32) {
            pl_copy_str(res.uuid_hex, sizeof(res.uuid_hex), mid);
        }
        if (mroot) cjson_delete(mroot);
        if (!res.uuid_hex[0]) {
            res.status = HSTATS_NICKED;
            pl_copy_str(res.error_msg, sizeof(res.error_msg), "UUID not found (nicked?)");
            goto store;
        }
    }

    // 2) Call official Hypixel API v2: GET https://api.hypixel.net/v2/player?uuid=<uuid>
    //    Header: API-Key: <key>
    {
        char path_a[128];
        wchar_t path_w[128];
        libc_snprintf(path_a, sizeof(path_a), "/v2/player?uuid=%s", res.uuid_hex);
        pl_ascii_to_wide(path_a, path_w, 128);

        char hdr_a[160];
        wchar_t hdr_w[160];
        libc_snprintf(hdr_a, sizeof(hdr_a), "API-Key: %s\r\nAccept: application/json\r\n", job->api_key);
        pl_ascii_to_wide(hdr_a, hdr_w, 160);

        DWORD status = 0;
        char herr[96] = "";
        char *body = pl_https_get(L"api.hypixel.net", path_w, hdr_w, &status, herr, sizeof(herr));
        if (!body) {
            res.status = HSTATS_ERROR;
            pl_copy_str(res.error_msg, sizeof(res.error_msg), herr);
            goto store;
        }

        cJSON *root = cjson_parse(body);
        libc_free(body);
        if (!root) {
            res.status = HSTATS_ERROR;
            if (status == 403) pl_copy_str(res.error_msg, sizeof(res.error_msg), "Invalid API key (403)");
            else if (status == 429) pl_copy_str(res.error_msg, sizeof(res.error_msg), "Rate limited (429)");
            else libc_snprintf(res.error_msg, sizeof(res.error_msg), "JSON parse error (HTTP %lu)", (unsigned long)status);
            goto store;
        }

        cJSON *jsucc = cjson_get_object_item(root, "success");
        bool succ = jsucc && ((jsucc->type & 0xFF) == cJSON_True);
        if (!succ) {
            const char *cause = pl_json_str(root, "cause");
            res.status = HSTATS_ERROR;
            if (cause && cause[0]) {
                pl_copy_str(res.error_msg, sizeof(res.error_msg), cause);
            } else if (status == 403) {
                pl_copy_str(res.error_msg, sizeof(res.error_msg), "Invalid API key (403)");
            } else if (status == 429) {
                pl_copy_str(res.error_msg, sizeof(res.error_msg), "API rate limited (429)");
            } else {
                libc_snprintf(res.error_msg, sizeof(res.error_msg), "Hypixel error (HTTP %lu)", (unsigned long)status);
            }
            cjson_delete(root);
            goto store;
        }

        cJSON *player = cjson_get_object_item(root, "player");
        if (!player || (player->type & 0xFF) != cJSON_Object) {
            res.status = HSTATS_NICKED;
            pl_copy_str(res.error_msg, sizeof(res.error_msg), "Not found on Hypixel (nicked?)");
            cjson_delete(root);
            goto store;
        }

        const char *dname = pl_json_str(player, "displayname");
        if (dname && dname[0]) pl_copy_str(res.display_name, sizeof(res.display_name), dname);
        pl_extract_rank(player, res.rank);

        double net_exp = pl_json_dbl(player, "networkExp");
        if (net_exp > 0.0) {
            res.network_level = (float)((__builtin_sqrt(2.0 * net_exp + 30625.0) / 50.0) - 2.5);
            if (res.network_level < 1.0f) res.network_level = 1.0f;
        } else {
            res.network_level = 1.0f;
        }

        cJSON *ach = cjson_get_object_item(player, "achievements");
        cJSON *stats = cjson_get_object_item(player, "stats");

        // ---- BedWars ----
        cJSON *bw = stats ? cjson_get_object_item(stats, "Bedwars") : 0;
        bool has_bw_exp = false;
        double bw_exp = pl_json_dbl(bw, "Experience", &has_bw_exp);
        if (has_bw_exp && bw_exp > 0.0) {
            res.bw_stars = pl_calc_bedwars_stars(bw_exp);
        } else {
            res.bw_stars = (int)pl_json_i64(ach, "bedwars_level");
        }
        res.bw_wins         = pl_json_i64(bw, "wins_bedwars");
        res.bw_losses       = pl_json_i64(bw, "losses_bedwars");
        res.bw_final_kills  = pl_json_i64(bw, "final_kills_bedwars");
        res.bw_final_deaths = pl_json_i64(bw, "final_deaths_bedwars");
        res.bw_beds_broken  = pl_json_i64(bw, "beds_broken_bedwars");
        res.bw_beds_lost    = pl_json_i64(bw, "beds_lost_bedwars");
        bool has_bw_ws = false;
        res.bw_winstreak    = pl_json_i64(bw, "winstreak", &has_bw_ws);
        res.bw_has_winstreak = has_bw_ws ? 1 : 0;

        res.bw_fkdr     = res.bw_final_deaths > 0 ? (float)((double)res.bw_final_kills / (double)res.bw_final_deaths) : (float)res.bw_final_kills;
        res.bw_wlr      = res.bw_losses > 0 ? (float)((double)res.bw_wins / (double)res.bw_losses) : (float)res.bw_wins;
        long long bw_g  = res.bw_wins + res.bw_losses;
        res.bw_win_rate = bw_g > 0 ? (float)(100.0 * (double)res.bw_wins / (double)bw_g) : 0.0f;
        res.bw_bblr     = res.bw_beds_lost > 0 ? (float)((double)res.bw_beds_broken / (double)res.bw_beds_lost) : (float)res.bw_beds_broken;

        // ---- SkyWars ----
        cJSON *sw = stats ? cjson_get_object_item(stats, "SkyWars") : 0;
        double sw_exp   = pl_json_dbl(sw, "skywars_experience");
        res.sw_level    = pl_calc_skywars_level(sw_exp);
        res.sw_wins     = pl_json_i64(sw, "wins");
        res.sw_losses   = pl_json_i64(sw, "losses");
        res.sw_kills    = pl_json_i64(sw, "kills");
        res.sw_deaths   = pl_json_i64(sw, "deaths");
        res.sw_heads    = pl_json_i64(sw, "heads");
        bool has_sw_ws = false;
        res.sw_winstreak    = pl_json_i64(sw, "winstreak", &has_sw_ws);
        res.sw_has_winstreak = has_sw_ws ? 1 : 0;

        res.sw_kdr      = res.sw_deaths > 0 ? (float)((double)res.sw_kills / (double)res.sw_deaths) : (float)res.sw_kills;
        res.sw_wlr      = res.sw_losses > 0 ? (float)((double)res.sw_wins / (double)res.sw_losses) : (float)res.sw_wins;
        long long sw_g  = res.sw_wins + res.sw_losses;
        res.sw_win_rate = sw_g > 0 ? (float)(100.0 * (double)res.sw_wins / (double)sw_g) : 0.0f;
        res.sw_kills_per_game = sw_g > 0 ? (float)((double)res.sw_kills / (double)sw_g) : 0.0f;

        res.status = HSTATS_OK;
        cjson_delete(root);
    }

store:
    if (!__atomic_load_n(&g_pl_shutting_down, __ATOMIC_SEQ_CST)) {
        pl_lock();
        int slot = pl_cache_find_or_alloc_locked(job->name);
        g_stats_cache[slot] = res;
        pl_unlock();
    }

    libc_free(job);
    __atomic_sub_fetch(&g_pl_active_workers, 1, __ATOMIC_SEQ_CST);
    return 0;
}

extern "C" void PlayerList_QueryStats(const char *player_name, const char *uuid_hex, int force_refresh) {
    if (__atomic_load_n(&g_pl_shutting_down, __ATOMIC_SEQ_CST)) return;
    if (!player_name || !player_name[0]) return;

    char api_key[96] = "";
    pl_lock();
    pl_load_apikey_once();
    pl_copy_str(api_key, sizeof(api_key), g_api_key);

    if (!api_key[0]) {
        int slot = pl_cache_find_or_alloc_locked(player_name);
        g_stats_cache[slot].status = HSTATS_ERROR;
        pl_copy_str(g_stats_cache[slot].error_msg, sizeof(g_stats_cache[slot].error_msg), "Enter Hypixel API key first");
        pl_unlock();
        return;
    }

    int slot = pl_cache_find_or_alloc_locked(player_name);
    if (g_stats_cache[slot].status == HSTATS_LOADING) {
        pl_unlock();
        return;
    }
    if (!force_refresh && (g_stats_cache[slot].status == HSTATS_OK || g_stats_cache[slot].status == HSTATS_NICKED)) {
        pl_unlock();
        return;
    }
    g_stats_cache[slot].status = HSTATS_LOADING;
    g_stats_cache[slot].error_msg[0] = 0;
    pl_unlock();

    QueryJob *job = (QueryJob *)libc_malloc(sizeof(QueryJob));
    if (!job) return;
    __builtin_memset(job, 0, sizeof(QueryJob));
    pl_copy_str(job->name, sizeof(job->name), player_name);
    if (uuid_hex && uuid_hex[0]) pl_copy_str(job->uuid_hex, sizeof(job->uuid_hex), uuid_hex);
    pl_copy_str(job->api_key, sizeof(job->api_key), api_key);

    __atomic_add_fetch(&g_pl_active_workers, 1, __ATOMIC_SEQ_CST);
    HANDLE h = CreateThread(0, 0, pl_query_worker, job, 0, 0);
    if (h) {
        CloseHandle(h);
    } else {
        __atomic_sub_fetch(&g_pl_active_workers, 1, __ATOMIC_SEQ_CST);
        libc_free(job);
        pl_lock();
        int s2 = pl_cache_find_or_alloc_locked(player_name);
        g_stats_cache[s2].status = HSTATS_ERROR;
        pl_copy_str(g_stats_cache[s2].error_msg, sizeof(g_stats_cache[s2].error_msg), "Failed to spawn worker thread");
        pl_unlock();
    }
}

extern "C" void PlayerList_Shutdown(void) {
    __atomic_store_n(&g_pl_shutting_down, 1, __ATOMIC_SEQ_CST);
    // Abort any in-flight WinHTTP requests so worker threads exit promptly before DLL unload.
    pl_http_lock();
    HINTERNET to_close[PL_MAX_ACTIVE_HTTP];
    for (int i = 0; i < PL_MAX_ACTIVE_HTTP; i++) {
        to_close[i] = g_pl_active_handles[i];
        g_pl_active_handles[i] = 0;
    }
    pl_http_unlock();
    if (pl_WinHttpCloseHandle) {
        for (int i = 0; i < PL_MAX_ACTIVE_HTTP; i++) {
            if (to_close[i]) pl_WinHttpCloseHandle(to_close[i]);
        }
    }
    for (int waited = 0; waited < 3500 && __atomic_load_n(&g_pl_active_workers, __ATOMIC_SEQ_CST) > 0; waited += 25) {
        Sleep(25);
    }
    pl_lock();
    g_player_count = 0;
    g_stats_count = 0;
    g_cmd_head = g_cmd_tail = 0;
    pl_unlock();
}

extern "C" bool PlayerList_GetCachedStats(const char *player_name, HypixelPlayerStats *out_stats) {
    if (!player_name || !player_name[0] || !out_stats) return false;
    pl_lock();
    for (int i = 0; i < g_stats_count; i++) {
        if (pl_ieq(g_stats_cache[i].key_name, player_name)) {
            *out_stats = g_stats_cache[i];
            pl_unlock();
            return true;
        }
    }
    pl_unlock();
    return false;
}
