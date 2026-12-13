#include "starline_irc.h"
#include "gui/irc_sound_data.h"
#include "starline/platform.h"
#include "starline/win32.h"
#include "starline/cjson.h"
#include "starline/jids.h"

#ifndef MAX_PATH
#define MAX_PATH 260
#endif
#ifndef FALSE
#define FALSE 0
#endif
#ifndef TRUE
#define TRUE 1
#endif

// Forward declarations from engine / zero-CRT runtime
struct SYSTEMTIME_LITE {
    unsigned short wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds;
};
extern "C" {
    __declspec(dllimport) DWORD WINAPI GetTempPathW(DWORD n, wchar_t *buf);

    void starline_log_write(const char *line);
    void *java_call_entity_get_command_sender_name(void *jvm, void *entity);
    int libc_snprintf(char *buf, size_t n, const char *fmt, ...);
    size_t libc_strlen(const char *str);
    int libc_strcmp(const char *a, const char *b);
    int libc_strncmp(const char *a, const char *b, size_t n);
    void *libc_malloc(size_t n);
    void libc_free(void *ptr);
    void *libc_memcpy(void *dst, const void *src, size_t n);
    cJSON *cjson_parse(const char *value);
    void cjson_delete(cJSON *item);
    cJSON *cjson_get_object_item(const cJSON *const object, const char *const string);
    void Starline_PushNotification(int kind, const char *tag, const char *text, float duration_sec);
}

// =========================================================================
// WinHTTP Typedefs & Dynamic Loader
// =========================================================================
typedef void *HINTERNET;
typedef unsigned short INTERNET_PORT;
typedef ULONG_PTR DWORD_PTR;

typedef enum _WINHTTP_WEB_SOCKET_BUFFER_TYPE {
    WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE = 0,
    WINHTTP_WEB_SOCKET_BINARY_FRAGMENT_BUFFER_TYPE = 1,
    WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE = 2,
    WINHTTP_WEB_SOCKET_UTF8_FRAGMENT_BUFFER_TYPE = 3,
    WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE = 4
} WINHTTP_WEB_SOCKET_BUFFER_TYPE;

#define WINHTTP_ACCESS_TYPE_DEFAULT_PROXY 0
#define WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET 114
#define WINHTTP_WEB_SOCKET_SUCCESS 0

typedef HINTERNET (WINAPI *pfn_WinHttpOpen)(const wchar_t *, DWORD, const wchar_t *, const wchar_t *, DWORD);
typedef HINTERNET (WINAPI *pfn_WinHttpConnect)(HINTERNET, const wchar_t *, INTERNET_PORT, DWORD);
typedef HINTERNET (WINAPI *pfn_WinHttpOpenRequest)(HINTERNET, const wchar_t *, const wchar_t *, const wchar_t *, const wchar_t *, const wchar_t **, DWORD);
typedef BOOL (WINAPI *pfn_WinHttpSendRequest)(HINTERNET, const wchar_t *, DWORD, void *, DWORD, DWORD, DWORD_PTR);
typedef BOOL (WINAPI *pfn_WinHttpReceiveResponse)(HINTERNET, void *);
typedef BOOL (WINAPI *pfn_WinHttpQueryDataAvailable)(HINTERNET, DWORD *);
typedef BOOL (WINAPI *pfn_WinHttpReadData)(HINTERNET, void *, DWORD, DWORD *);
typedef BOOL (WINAPI *pfn_WinHttpSetOption)(HINTERNET, DWORD, void *, DWORD);
typedef HINTERNET (WINAPI *pfn_WinHttpWebSocketCompleteUpgrade)(HINTERNET, DWORD_PTR);
typedef DWORD (WINAPI *pfn_WinHttpWebSocketSend)(HINTERNET, WINHTTP_WEB_SOCKET_BUFFER_TYPE, void *, DWORD);
typedef DWORD (WINAPI *pfn_WinHttpWebSocketReceive)(HINTERNET, void *, DWORD, DWORD *, WINHTTP_WEB_SOCKET_BUFFER_TYPE *);
typedef DWORD (WINAPI *pfn_WinHttpWebSocketClose)(HINTERNET, unsigned short, void *, DWORD);
typedef BOOL (WINAPI *pfn_WinHttpCloseHandle)(HINTERNET);

static pfn_WinHttpOpen pWinHttpOpen = NULL;
static pfn_WinHttpConnect pWinHttpConnect = NULL;
static pfn_WinHttpOpenRequest pWinHttpOpenRequest = NULL;
static pfn_WinHttpSendRequest pWinHttpSendRequest = NULL;
static pfn_WinHttpReceiveResponse pWinHttpReceiveResponse = NULL;
static pfn_WinHttpQueryDataAvailable pWinHttpQueryDataAvailable = NULL;
static pfn_WinHttpReadData pWinHttpReadData = NULL;
static pfn_WinHttpSetOption pWinHttpSetOption = NULL;
static pfn_WinHttpWebSocketCompleteUpgrade pWinHttpWebSocketCompleteUpgrade = NULL;
static pfn_WinHttpWebSocketSend pWinHttpWebSocketSend = NULL;
static pfn_WinHttpWebSocketReceive pWinHttpWebSocketReceive = NULL;
static pfn_WinHttpWebSocketClose pWinHttpWebSocketClose = NULL;
static pfn_WinHttpCloseHandle pWinHttpCloseHandle = NULL;

static bool load_winhttp() {
    if (pWinHttpOpen) return true;
    HMODULE h = LoadLibraryA("winhttp.dll");
    if (!h) return false;
    pWinHttpOpen = (pfn_WinHttpOpen)GetProcAddress(h, "WinHttpOpen");
    pWinHttpConnect = (pfn_WinHttpConnect)GetProcAddress(h, "WinHttpConnect");
    pWinHttpOpenRequest = (pfn_WinHttpOpenRequest)GetProcAddress(h, "WinHttpOpenRequest");
    pWinHttpSendRequest = (pfn_WinHttpSendRequest)GetProcAddress(h, "WinHttpSendRequest");
    pWinHttpReceiveResponse = (pfn_WinHttpReceiveResponse)GetProcAddress(h, "WinHttpReceiveResponse");
    pWinHttpQueryDataAvailable = (pfn_WinHttpQueryDataAvailable)GetProcAddress(h, "WinHttpQueryDataAvailable");
    pWinHttpReadData = (pfn_WinHttpReadData)GetProcAddress(h, "WinHttpReadData");
    pWinHttpSetOption = (pfn_WinHttpSetOption)GetProcAddress(h, "WinHttpSetOption");
    pWinHttpWebSocketCompleteUpgrade = (pfn_WinHttpWebSocketCompleteUpgrade)GetProcAddress(h, "WinHttpWebSocketCompleteUpgrade");
    pWinHttpWebSocketSend = (pfn_WinHttpWebSocketSend)GetProcAddress(h, "WinHttpWebSocketSend");
    pWinHttpWebSocketReceive = (pfn_WinHttpWebSocketReceive)GetProcAddress(h, "WinHttpWebSocketReceive");
    pWinHttpWebSocketClose = (pfn_WinHttpWebSocketClose)GetProcAddress(h, "WinHttpWebSocketClose");
    pWinHttpCloseHandle = (pfn_WinHttpCloseHandle)GetProcAddress(h, "WinHttpCloseHandle");
    return pWinHttpOpen && pWinHttpConnect && pWinHttpOpenRequest &&
           pWinHttpWebSocketCompleteUpgrade && pWinHttpWebSocketSend && pWinHttpWebSocketReceive;
}

// =========================================================================
// WinMM WaveOut Dynamic Loader (zero-CRT notification sound from 123.mp3 PCM)
// =========================================================================
#pragma pack(push, 1)
struct WaveFormatExLite {
    unsigned short wFormatTag;
    unsigned short nChannels;
    unsigned int   nSamplesPerSec;
    unsigned int   nAvgBytesPerSec;
    unsigned short nBlockAlign;
    unsigned short wBitsPerSample;
    unsigned short cbSize;
};
#pragma pack(pop)

struct WaveHdrLite {
    char *lpData;
    unsigned int dwBufferLength;
    unsigned int dwBytesRecorded;
    ULONG_PTR dwUser;
    unsigned int dwFlags;
    unsigned int dwLoops;
    WaveHdrLite *lpNext;
    ULONG_PTR reserved;
};

typedef unsigned int (WINAPI *pfn_waveOutOpen)(void **, unsigned int, const WaveFormatExLite *, ULONG_PTR, ULONG_PTR, unsigned int);
typedef unsigned int (WINAPI *pfn_waveOutPrepareHeader)(void *, WaveHdrLite *, unsigned int);
typedef unsigned int (WINAPI *pfn_waveOutWrite)(void *, WaveHdrLite *, unsigned int);
typedef unsigned int (WINAPI *pfn_waveOutUnprepareHeader)(void *, WaveHdrLite *, unsigned int);
typedef unsigned int (WINAPI *pfn_waveOutReset)(void *);
typedef unsigned int (WINAPI *pfn_waveOutClose)(void *);

static pfn_waveOutOpen pWaveOutOpen = NULL;
static pfn_waveOutPrepareHeader pWaveOutPrepareHeader = NULL;
static pfn_waveOutWrite pWaveOutWrite = NULL;
static pfn_waveOutUnprepareHeader pWaveOutUnprepareHeader = NULL;
static pfn_waveOutReset pWaveOutReset = NULL;
static pfn_waveOutClose pWaveOutClose = NULL;

static bool load_winmm() {
    if (pWaveOutOpen) return true;
    HMODULE h = LoadLibraryA("winmm.dll");
    if (!h) return false;
    pWaveOutOpen = (pfn_waveOutOpen)GetProcAddress(h, "waveOutOpen");
    pWaveOutPrepareHeader = (pfn_waveOutPrepareHeader)GetProcAddress(h, "waveOutPrepareHeader");
    pWaveOutWrite = (pfn_waveOutWrite)GetProcAddress(h, "waveOutWrite");
    pWaveOutUnprepareHeader = (pfn_waveOutUnprepareHeader)GetProcAddress(h, "waveOutUnprepareHeader");
    pWaveOutReset = (pfn_waveOutReset)GetProcAddress(h, "waveOutReset");
    pWaveOutClose = (pfn_waveOutClose)GetProcAddress(h, "waveOutClose");
    return pWaveOutOpen && pWaveOutPrepareHeader && pWaveOutWrite && pWaveOutUnprepareHeader && pWaveOutClose;
}

static volatile long g_audio_active = 0;
static volatile bool g_running = false;
static DWORD g_audio_last_tick = 0;

struct SoundPlayJob {
    float volume;
};

static DWORD WINAPI IrcSoundPlayThread(LPVOID param) {
    SoundPlayJob *job = (SoundPlayJob *)param;
    float vol = job ? job->volume : 0.75f;
    if (job) libc_free(job);
    if (vol < 0.0f) vol = 0.0f;
    if (vol > 1.0f) vol = 1.0f;

    if (g_running && vol > 0.005f && load_winmm() && IRC_SOUND_SAMPLE_COUNT > 0) {
        size_t bytes = (size_t)IRC_SOUND_SAMPLE_COUNT * 2u;
        short *pcm = (short *)libc_malloc(bytes);
        if (pcm) {
            for (unsigned int i = 0; i < IRC_SOUND_SAMPLE_COUNT; i++) {
                int v = (int)((float)kIrcSoundPcm[i] * vol);
                if (v > 32767) v = 32767;
                if (v < -32768) v = -32768;
                pcm[i] = (short)v;
            }
            WaveFormatExLite wf = {};
            wf.wFormatTag = 1; // WAVE_FORMAT_PCM
            wf.nChannels = (unsigned short)IRC_SOUND_CHANNELS;
            wf.nSamplesPerSec = IRC_SOUND_SAMPLE_RATE;
            wf.wBitsPerSample = 16;
            wf.nBlockAlign = (unsigned short)(wf.nChannels * 2);
            wf.nAvgBytesPerSec = wf.nSamplesPerSec * wf.nBlockAlign;
            wf.cbSize = 0;

            void *hwo = NULL;
            if (pWaveOutOpen(&hwo, 0xFFFFFFFFu /* WAVE_MAPPER */, &wf, 0, 0, 0) == 0 && hwo) {
                WaveHdrLite hdr = {};
                hdr.lpData = (char *)pcm;
                hdr.dwBufferLength = (unsigned int)bytes;
                if (pWaveOutPrepareHeader(hwo, &hdr, (unsigned int)sizeof(hdr)) == 0) {
                    if (pWaveOutWrite(hwo, &hdr, (unsigned int)sizeof(hdr)) == 0) {
                        for (int wait_ms = 0; wait_ms < 3000; wait_ms += 20) {
                            if (hdr.dwFlags & 1u /* WHDR_DONE */) break;
                            if (!g_running) {
                                if (pWaveOutReset) pWaveOutReset(hwo);
                                break;
                            }
                            Sleep(20);
                        }
                    }
                    pWaveOutUnprepareHeader(hwo, &hdr, (unsigned int)sizeof(hdr));
                }
                pWaveOutClose(hwo);
            }
            libc_free(pcm);
        }
    }
    __atomic_sub_fetch(&g_audio_active, 1, __ATOMIC_SEQ_CST);
    return 0;
}

static void wait_thread_dyn(HANDLE h, DWORD ms) {
    if (!h) return;
    typedef DWORD (WINAPI *pfn_WaitForSingleObject)(HANDLE, DWORD);
    static pfn_WaitForSingleObject fn = NULL;
    if (!fn) {
        HMODULE k32 = GetModuleHandleA("kernel32.dll");
        if (!k32) k32 = LoadLibraryA("kernel32.dll");
        if (k32) fn = (pfn_WaitForSingleObject)GetProcAddress(k32, "WaitForSingleObject");
    }
    if (fn) fn(h, ms);
}

static DWORD get_tick_count_dyn() {
    typedef DWORD (WINAPI *pfn_GetTickCount)(void);
    static pfn_GetTickCount fn = NULL;
    if (!fn) {
        HMODULE k32 = LoadLibraryA("kernel32.dll");
        if (k32) fn = (pfn_GetTickCount)GetProcAddress(k32, "GetTickCount");
    }
    return fn ? fn() : 0u;
}

static void get_local_time_dyn(SYSTEMTIME_LITE *st) {
    typedef void (WINAPI *pfn_GetLocalTime)(SYSTEMTIME_LITE *);
    static pfn_GetLocalTime fn = NULL;
    if (!fn) {
        HMODULE k32 = LoadLibraryA("kernel32.dll");
        if (k32) fn = (pfn_GetLocalTime)GetProcAddress(k32, "GetLocalTime");
    }
    if (fn) fn(st);
}

extern "C" bool StreamProof_ShouldMuteAudio(void);

extern "C" void StarlineIrc_PlayNotificationSound(float volume, int force_test) {
    if (volume <= 0.005f) return;
    if (!force_test && StreamProof_ShouldMuteAudio()) return;
    DWORD now = get_tick_count_dyn();
    if (!force_test && (now - g_audio_last_tick) < 280u) return;
    if (__atomic_load_n(&g_audio_active, __ATOMIC_SEQ_CST) >= 2) return;
    g_audio_last_tick = now;

    SoundPlayJob *job = (SoundPlayJob *)libc_malloc(sizeof(SoundPlayJob));
    if (!job) return;
    job->volume = volume;
    __atomic_add_fetch(&g_audio_active, 1, __ATOMIC_SEQ_CST);
    HANDLE h = CreateThread(NULL, 0, IrcSoundPlayThread, job, 0, NULL);
    if (h) {
        CloseHandle(h);
    } else {
        libc_free(job);
        __atomic_sub_fetch(&g_audio_active, 1, __ATOMIC_SEQ_CST);
    }
}

// =========================================================================
// Global State & Spinlocks
// =========================================================================
static unsigned char g_irc_lock = 0;
static inline void irc_lock() {
    while (__atomic_exchange_n(&g_irc_lock, 1, __ATOMIC_SEQ_CST)) __builtin_ia32_pause();
}
static inline void irc_unlock() {
    __atomic_store_n(&g_irc_lock, 0, __ATOMIC_SEQ_CST);
}

static unsigned char g_send_lock = 0;
static inline void send_lock() {
    while (__atomic_exchange_n(&g_send_lock, 1, __ATOMIC_SEQ_CST)) __builtin_ia32_pause();
}
static inline void send_unlock() {
    __atomic_store_n(&g_send_lock, 0, __ATOMIC_SEQ_CST);
}

static unsigned char g_av_lock = 0;
static inline void av_lock() {
    while (__atomic_exchange_n(&g_av_lock, 1, __ATOMIC_SEQ_CST)) __builtin_ia32_pause();
}
static inline void av_unlock() {
    __atomic_store_n(&g_av_lock, 0, __ATOMIC_SEQ_CST);
}

static volatile bool g_connected = false;
static HANDLE g_worker_thread = NULL;
static HANDLE g_hb_thread = NULL;
static HANDLE g_av_thread = NULL;
static HINTERNET g_ws_handle = NULL;

// Active WinHTTP handles tracked so StarlineIrc_Shutdown can immediately abort any blocking I/O.
static unsigned char g_http_lock = 0;
static inline void http_lock() {
    while (__atomic_exchange_n(&g_http_lock, 1, __ATOMIC_SEQ_CST)) __builtin_ia32_pause();
}
static inline void http_unlock() {
    __atomic_store_n(&g_http_lock, 0, __ATOMIC_SEQ_CST);
}
static HINTERNET g_ws_active_req  = NULL;
static HINTERNET g_ws_active_conn = NULL;
static HINTERNET g_ws_active_sess = NULL;
static HINTERNET g_av_active_req  = NULL;
static HINTERNET g_av_active_conn = NULL;
static HINTERNET g_av_active_sess = NULL;

static void irc_close_slot(HINTERNET *slot) {
    http_lock();
    HINTERNET h = *slot;
    *slot = NULL;
    http_unlock();
    if (h && pWinHttpCloseHandle) pWinHttpCloseHandle(h);
}

static void irc_sleep_interruptible(int total_ms) {
    for (int elapsed = 0; elapsed < total_ms && g_running; elapsed += 50) {
        int step = (total_ms - elapsed) < 50 ? (total_ms - elapsed) : 50;
        Sleep((DWORD)step);
    }
}

static char g_cfg_host[64] = "154.12.90.5";
static int g_cfg_port = 8080;
static char g_cfg_token[1024] = "";
static char g_cfg_username[64] = "";
static char g_cfg_role[24] = "USER";
static char g_cfg_avatar_path[512] = "";
static char g_last_reported_ign[64] = "";

static volatile int g_ui_gui_open = 0;
static volatile int g_ui_on_irc_tab = 0;
static volatile int g_unread_count = 0;
static volatile unsigned int g_msg_revision = 1;

static IrcSettings g_settings = {
    1,                    // sound_enabled
    0,                    // mute_when_gui_open
    1,                    // show_timestamps
    1,                    // show_online_panel
    1,                    // popup_alerts
    IRC_SND_DEFAULT_MASK, // sound_mask
    0.75f,                // sound_volume
    6.0f                  // popup_duration (longer default display time for IRC!)
};
static bool g_settings_loaded = false;

// =========================================================================
// String Helpers (Zero-CRT)
// =========================================================================
static void copy_str(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = 0; return; }
    size_t i = 0;
    for (; src[i] && i + 1 < cap; i++) dst[i] = src[i];
    dst[i] = 0;
}

static void copy_utf8_safe(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = 0; return; }
    size_t i = 0;
    while (src[i] && i + 1 < cap) {
        unsigned char c = (unsigned char)src[i];
        size_t seq = 1;
        if ((c & 0x80u) == 0) seq = 1;
        else if ((c & 0xE0u) == 0xC0u) seq = 2;
        else if ((c & 0xF0u) == 0xE0u) seq = 3;
        else if ((c & 0xF8u) == 0xF0u) seq = 4;
        if (i + seq >= cap) break;
        for (size_t k = 0; k < seq && src[i + k]; k++) dst[i + k] = src[i + k];
        i += seq;
    }
    dst[i] = 0;
}

static bool ascii_ieq(const char *a, const char *b) {
    if (!a || !b) return false;
    while (*a && *b) {
        char ca = (*a >= 'A' && *a <= 'Z') ? (char)(*a + 32) : *a;
        char cb = (*b >= 'A' && *b <= 'Z') ? (char)(*b + 32) : *b;
        if (ca != cb) return false;
        a++; b++;
    }
    return *a == 0 && *b == 0;
}

static bool ascii_ieq_n(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (!a[i] || !b[i]) return false;
        char ca = (a[i] >= 'A' && a[i] <= 'Z') ? (char)(a[i] + 32) : a[i];
        char cb = (b[i] >= 'A' && b[i] <= 'Z') ? (char)(b[i] + 32) : b[i];
        if (ca != cb) return false;
    }
    return true;
}

static bool is_ident_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '-';
}

static int parse_int_simple(const char *s, int def_val) {
    if (!s || !*s) return def_val;
    int neg = 0;
    if (*s == '-') { neg = 1; s++; }
    if (*s < '0' || *s > '9') return def_val;
    int v = 0;
    while (*s >= '0' && *s <= '9') {
        v = v * 10 + (*s - '0');
        s++;
    }
    return neg ? -v : v;
}

static bool detect_has_emoji(const char *s) {
    if (!s) return false;
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        unsigned char c = *p;
        if ((c & 0xF8u) == 0xF0u && p[1] && p[2] && p[3]) {
            // 4-byte UTF-8 (U+10000..U+10FFFF — covers all modern Unicode emojis including 🐖!)
            return true;
        }
        if ((c & 0xF0u) == 0xE0u && p[1] && p[2]) {
            unsigned int cp = ((unsigned int)(c & 0x0Fu) << 12) |
                              ((unsigned int)(p[1] & 0x3Fu) << 6) |
                              ((unsigned int)(p[2] & 0x3Fu));
            if (cp == 0x2764u || cp == 0x2728u || cp == 0x2694u || cp == 0x2B50u ||
                (cp >= 0x2600u && cp <= 0x27BFu)) {
                return true;
            }
            p += 3;
            continue;
        }
        p++;
    }
    return false;
}

static bool detect_mentions_me(const char *body, const char *me) {
    if (!body || !body[0]) return false;
    size_t me_len = (me && me[0]) ? libc_strlen(me) : 0;
    for (const char *p = body; *p; p++) {
        if (*p == '@') {
            const char *t = p + 1;
            // Match @<my_username>
            if (me_len > 0 && ascii_ieq_n(t, me, me_len) && !is_ident_char(t[me_len])) {
                return true;
            }
            // Match @all or @所有人
            if (ascii_ieq_n(t, "all", 3) && !is_ident_char(t[3])) {
                return true;
            }
            if (libc_strncmp(t, "\xe6\x89\x80\xe6\x9c\x89\xe4\xba\xba", 9) == 0) {
                return true;
            }
        }
    }
    return false;
}

static void extract_timestamp_hhmm(const char *created_at, char out[12]) {
    if (created_at && created_at[0]) {
        // Expect ISO "YYYY-MM-DDTHH:MM:SS..." or "YYYY-MM-DD HH:MM:SS"
        for (const char *p = created_at; *p; p++) {
            if ((*p == 'T' || *p == ' ') && p[1] >= '0' && p[1] <= '9' &&
                p[2] >= '0' && p[2] <= '9' && p[3] == ':' &&
                p[4] >= '0' && p[4] <= '9' && p[5] >= '0' && p[5] <= '9') {
                out[0] = p[1]; out[1] = p[2]; out[2] = ':';
                out[3] = p[4]; out[4] = p[5]; out[5] = 0;
                return;
            }
        }
    }
    SYSTEMTIME_LITE st = {};
    get_local_time_dyn(&st);
    libc_snprintf(out, 12, "%02u:%02u", (unsigned)st.wHour, (unsigned)st.wMinute);
}

// =========================================================================
// IRC Settings Persistence (%TEMP%\starline_irc_settings.ini)
// =========================================================================
static bool build_settings_path(wchar_t *out, int cap) {
    DWORD len = GetTempPathW((DWORD)(cap - 32), out);
    if (!len || (int)len >= cap - 32) return false;
    const wchar_t nm[] = L"starline_irc_settings.ini";
    for (int i = 0; i <= 24; i++) out[len + i] = nm[i];
    return true;
}

static void load_irc_settings() {
    g_settings_loaded = true;
    wchar_t path[MAX_PATH] = {};
    if (!build_settings_path(path, MAX_PATH)) return;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | 2u, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE) return;
    char buf[512];
    DWORD got = 0;
    if (ReadFile(f, buf, sizeof(buf) - 1, &got, NULL) && got > 0) {
        buf[got] = 0;
        char *line = buf;
        while (*line) {
            char *next = line;
            while (*next && *next != '\r' && *next != '\n') next++;
            char save = *next;
            *next = 0;
            if (libc_strncmp(line, "sound_enabled=", 14) == 0) {
                g_settings.sound_enabled = (unsigned char)(parse_int_simple(line + 14, 1) ? 1 : 0);
            } else if (libc_strncmp(line, "mute_when_gui_open=", 19) == 0) {
                g_settings.mute_when_gui_open = (unsigned char)(parse_int_simple(line + 19, 0) ? 1 : 0);
            } else if (libc_strncmp(line, "show_timestamps=", 16) == 0) {
                g_settings.show_timestamps = (unsigned char)(parse_int_simple(line + 16, 1) ? 1 : 0);
            } else if (libc_strncmp(line, "show_online_panel=", 18) == 0) {
                g_settings.show_online_panel = (unsigned char)(parse_int_simple(line + 18, 1) ? 1 : 0);
            } else if (libc_strncmp(line, "sound_mask=", 11) == 0) {
                g_settings.sound_mask = (unsigned int)parse_int_simple(line + 11, (int)IRC_SND_DEFAULT_MASK);
            } else if (libc_strncmp(line, "sound_volume=", 13) == 0) {
                int v = parse_int_simple(line + 13, 75);
                if (v < 0) v = 0;
                if (v > 100) v = 100;
                g_settings.sound_volume = (float)v / 100.0f;
            } else if (libc_strncmp(line, "popup_alerts=", 13) == 0) {
                g_settings.popup_alerts = (unsigned char)(parse_int_simple(line + 13, 1) ? 1 : 0);
            } else if (libc_strncmp(line, "popup_duration=", 15) == 0) {
                int d10 = parse_int_simple(line + 15, 60);
                if (d10 < 20) d10 = 20;
                if (d10 > 150) d10 = 150;
                g_settings.popup_duration = (float)d10 / 10.0f;
            }
            if (!save) break;
            line = next + 1;
            while (*line == '\r' || *line == '\n') line++;
        }
    }
    CloseHandle(f);
}

static void save_irc_settings() {
    wchar_t path[MAX_PATH] = {};
    if (!build_settings_path(path, MAX_PATH)) return;
    HANDLE f = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE) return;
    int vol_pct = (int)(g_settings.sound_volume * 100.0f + 0.5f);
    if (vol_pct < 0) vol_pct = 0;
    if (vol_pct > 100) vol_pct = 100;
    int dur_10 = (int)(g_settings.popup_duration * 10.0f + 0.5f);
    if (dur_10 < 20) dur_10 = 20;
    if (dur_10 > 150) dur_10 = 150;
    char buf[320];
    int n = libc_snprintf(buf, sizeof(buf),
                          "sound_enabled=%d\r\nmute_when_gui_open=%d\r\nshow_timestamps=%d\r\nshow_online_panel=%d\r\npopup_alerts=%d\r\nsound_mask=%u\r\nsound_volume=%d\r\npopup_duration=%d\r\n",
                          (int)g_settings.sound_enabled,
                          (int)g_settings.mute_when_gui_open,
                          (int)g_settings.show_timestamps,
                          (int)g_settings.show_online_panel,
                          (int)g_settings.popup_alerts,
                          g_settings.sound_mask,
                          vol_pct,
                          dur_10);
    if (n > 0) {
        DWORD written = 0;
        WriteFile(f, buf, (DWORD)n, &written, NULL);
    }
    CloseHandle(f);
}

extern "C" void StarlineIrc_GetSettings(IrcSettings *out) {
    if (!out) return;
    if (!g_settings_loaded) load_irc_settings();
    irc_lock();
    *out = g_settings;
    irc_unlock();
}

extern "C" void StarlineIrc_SetSettings(const IrcSettings *in) {
    if (!in) return;
    irc_lock();
    g_settings = *in;
    if (g_settings.sound_volume < 0.0f) g_settings.sound_volume = 0.0f;
    if (g_settings.sound_volume > 1.0f) g_settings.sound_volume = 1.0f;
    if (g_settings.popup_duration < 2.0f) g_settings.popup_duration = 2.0f;
    if (g_settings.popup_duration > 15.0f) g_settings.popup_duration = 15.0f;
    irc_unlock();
    save_irc_settings();
}

// =========================================================================
// Online Users Table
// =========================================================================
#define MAX_STARLINE_USERS 256
struct StarlineUserInfo {
    char username[36];
    char ign[36];
    char role[20];
    int is_admin;
    int valid;
};
static StarlineUserInfo g_users[MAX_STARLINE_USERS];

static void StarlineIrc_UpdateUser(const char *username, const char *ign, const char *role, int is_admin) {
    if (!username || !username[0]) return;
    irc_lock();
    int slot = -1;
    for (int i = 0; i < MAX_STARLINE_USERS; i++) {
        if (g_users[i].valid) {
            if (libc_strcmp(g_users[i].username, username) == 0) {
                slot = i;
                break;
            }
        } else if (slot == -1) {
            slot = i;
        }
    }
    if (slot != -1) {
        g_users[slot].valid = 1;
        copy_str(g_users[slot].username, sizeof(g_users[slot].username), username);
        copy_str(g_users[slot].ign, sizeof(g_users[slot].ign), ign ? ign : "");
        copy_str(g_users[slot].role, sizeof(g_users[slot].role), (role && role[0]) ? role : (is_admin ? "ADMIN" : "USER"));
        g_users[slot].is_admin = is_admin;
    }
    irc_unlock();
}

static void StarlineIrc_RemoveUser(const char *username) {
    if (!username || !username[0]) return;
    irc_lock();
    for (int i = 0; i < MAX_STARLINE_USERS; i++) {
        if (g_users[i].valid && libc_strcmp(g_users[i].username, username) == 0) {
            g_users[i].valid = 0;
            g_users[i].username[0] = 0;
            g_users[i].ign[0] = 0;
            break;
        }
    }
    irc_unlock();
}

static void StarlineIrc_ClearUsers() {
    irc_lock();
    for (int i = 0; i < MAX_STARLINE_USERS; i++) g_users[i].valid = 0;
    irc_unlock();
}

extern "C" bool StarlineIrc_FindUser(const char *ign, char *out_user, int *out_is_admin) {
    if (!ign || !ign[0]) return false;
    irc_lock();
    for (int i = 0; i < MAX_STARLINE_USERS; i++) {
        if (g_users[i].valid && g_users[i].ign[0] && ascii_ieq(ign, g_users[i].ign)) {
            if (out_user) copy_str(out_user, 32, g_users[i].username);
            if (out_is_admin) *out_is_admin = g_users[i].is_admin;
            irc_unlock();
            return true;
        }
    }
    irc_unlock();
    return false;
}

extern "C" int StarlineIrc_CopyOnlineUsers(IrcOnlineUser *out, int max_count) {
    if (!out || max_count <= 0) return 0;
    int n = 0;
    irc_lock();
    // Admins first, then regular users
    for (int pass = 0; pass < 2 && n < max_count; pass++) {
        int want_admin = (pass == 0) ? 1 : 0;
        for (int i = 0; i < MAX_STARLINE_USERS && n < max_count; i++) {
            if (g_users[i].valid && (g_users[i].is_admin ? 1 : 0) == want_admin) {
                copy_str(out[n].username, sizeof(out[n].username), g_users[i].username);
                copy_str(out[n].ign, sizeof(out[n].ign), g_users[i].ign);
                copy_str(out[n].role, sizeof(out[n].role), g_users[i].role);
                out[n].is_admin = g_users[i].is_admin;
                n++;
            }
        }
    }
    irc_unlock();
    return n;
}

extern "C" int StarlineIrc_GetOnlineCount(void) {
    int n = 0;
    irc_lock();
    for (int i = 0; i < MAX_STARLINE_USERS; i++) {
        if (g_users[i].valid) n++;
    }
    irc_unlock();
    return n;
}

// =========================================================================
// Structured IRC Chat History Ring Buffer (for ClickGUI IRC Tab)
// =========================================================================
#define MAX_IRC_HISTORY 120
static IrcChatMessage g_history[MAX_IRC_HISTORY];
static int g_history_count = 0;
static int g_history_start = 0;

static void push_irc_message(const IrcChatMessage &msg, bool is_live) {
    bool play_sound = false;
    float play_vol = 0.75f;
    bool show_popup = false;
    float popup_dur = 6.0f;

    irc_lock();
    // Deduplicate by server message id if positive
    if (msg.id > 0) {
        for (int i = 0; i < g_history_count; i++) {
            int idx = (g_history_start + i) % MAX_IRC_HISTORY;
            if (g_history[idx].id == msg.id) {
                irc_unlock();
                return;
            }
        }
    }

    int write_idx;
    if (g_history_count < MAX_IRC_HISTORY) {
        write_idx = (g_history_start + g_history_count) % MAX_IRC_HISTORY;
        g_history_count++;
    } else {
        write_idx = g_history_start;
        g_history_start = (g_history_start + 1) % MAX_IRC_HISTORY;
    }
    g_history[write_idx] = msg;
    __atomic_add_fetch(&g_msg_revision, 1, __ATOMIC_SEQ_CST);

    if (is_live && !msg.is_self) {
        bool viewing_irc = (g_ui_gui_open && g_ui_on_irc_tab);
        if (!viewing_irc) {
            int u = __atomic_load_n(&g_unread_count, __ATOMIC_SEQ_CST);
            if (u < 99) __atomic_store_n(&g_unread_count, u + 1, __ATOMIC_SEQ_CST);
            if (g_settings.popup_alerts) {
                show_popup = true;
                popup_dur = g_settings.popup_duration > 1.5f ? g_settings.popup_duration : 6.0f;
            }
        }
        if (g_settings.sound_enabled && g_settings.sound_volume > 0.005f) {
            if (!(g_settings.mute_when_gui_open && g_ui_gui_open)) {
                unsigned int m = g_settings.sound_mask;
                if ((m & IRC_SND_ALL_MSG) ||
                    ((m & IRC_SND_MENTION_ME) && msg.mentions_me) ||
                    ((m & IRC_SND_REPLY_ME) && msg.replies_me) ||
                    ((m & IRC_SND_ADMIN) && msg.is_admin) ||
                    ((m & IRC_SND_EMOJI) && msg.has_emoji)) {
                    play_sound = true;
                    play_vol = g_settings.sound_volume;
                }
            }
        }
    }
    irc_unlock();

    if (show_popup) {
        char pbuf[256];
        if (msg.reply_user[0]) {
            libc_snprintf(pbuf, sizeof(pbuf), "%s (-> @%s): %s",
                          msg.username, msg.reply_user, msg.body);
        } else {
            libc_snprintf(pbuf, sizeof(pbuf), "%s: %s",
                          msg.username, msg.body);
        }
        Starline_PushNotification(5 /* STARLINE_NOTE_IRC */, "IRC", pbuf, popup_dur);
    }

    if (play_sound) {
        StarlineIrc_PlayNotificationSound(play_vol, 0);
    }
}

static void parse_and_store_chat_item(cJSON *item, bool is_live) {
    if (!item) return;
    cJSON *jid = cjson_get_object_item(item, "id");
    cJSON *un = cjson_get_object_item(item, "username");
    cJSON *ign = cjson_get_object_item(item, "ingameName");
    cJSON *content = cjson_get_object_item(item, "content");
    cJSON *role = cjson_get_object_item(item, "role");
    cJSON *adm = cjson_get_object_item(item, "isAdmin");
    cJSON *created = cjson_get_object_item(item, "createdAt");

    int is_admin = 0;
    if (adm && (adm->type & cJSON_True)) is_admin = 1;
    else if (role && role->valuestring && ascii_ieq(role->valuestring, "ADMIN")) is_admin = 1;

    const char *username_str = (un && un->valuestring) ? un->valuestring : "unknown";
    const char *ign_str = (ign && ign->valuestring) ? ign->valuestring : "";
    const char *content_str = (content && content->valuestring) ? content->valuestring : "";

    // Cross-check session role & online user list so ADMIN badges stay accurate on history messages too
    if (!is_admin) {
        if (g_cfg_username[0] && ascii_ieq(username_str, g_cfg_username) && ascii_ieq(g_cfg_role, "ADMIN")) {
            is_admin = 1;
        } else {
            irc_lock();
            for (int i = 0; i < MAX_STARLINE_USERS; i++) {
                if (g_users[i].valid && g_users[i].is_admin && ascii_ieq(g_users[i].username, username_str)) {
                    is_admin = 1;
                    break;
                }
            }
            irc_unlock();
        }
    }
    const char *role_str = is_admin ? "ADMIN"
                                    : ((role && role->valuestring && role->valuestring[0]) ? role->valuestring : "USER");

    IrcChatMessage msg = {};
    if (jid) msg.id = (long long)jid->valuedouble;
    copy_str(msg.username, sizeof(msg.username), username_str);
    copy_str(msg.ign, sizeof(msg.ign), ign_str);
    copy_str(msg.role, sizeof(msg.role), role_str);
    msg.is_admin = is_admin;
    msg.is_self = (g_cfg_username[0] && ascii_ieq(username_str, g_cfg_username)) ? 1 : 0;
    extract_timestamp_hhmm((created && created->valuestring) ? created->valuestring : NULL, msg.timestamp);

    // Parse structured reply prefix: "[reply:@user|snippet] actual body"
    const char *body_ptr = content_str;
    if (libc_strncmp(content_str, "[reply:@", 8) == 0) {
        const char *u_start = content_str + 8;
        const char *bar = u_start;
        while (*bar && *bar != '|' && *bar != ']') bar++;
        const char *end = bar;
        while (*end && *end != ']') end++;
        if (*bar == '|' && *end == ']') {
            size_t ulen = (size_t)(bar - u_start);
            if (ulen >= sizeof(msg.reply_user)) ulen = sizeof(msg.reply_user) - 1;
            for (size_t k = 0; k < ulen; k++) msg.reply_user[k] = u_start[k];
            msg.reply_user[ulen] = 0;

            const char *p_start = bar + 1;
            size_t plen = (size_t)(end - p_start);
            char tmp_prev[96];
            if (plen >= sizeof(tmp_prev)) plen = sizeof(tmp_prev) - 1;
            for (size_t k = 0; k < plen; k++) tmp_prev[k] = p_start[k];
            tmp_prev[plen] = 0;
            copy_utf8_safe(msg.reply_preview, sizeof(msg.reply_preview), tmp_prev);

            body_ptr = end + 1;
            if (*body_ptr == ' ') body_ptr++;
        }
    }

    copy_utf8_safe(msg.body, sizeof(msg.body), body_ptr);
    msg.mentions_me = detect_mentions_me(msg.body, g_cfg_username) ? 1 : 0;
    msg.replies_me = (msg.reply_user[0] && g_cfg_username[0] && ascii_ieq(msg.reply_user, g_cfg_username)) ? 1 : 0;
    msg.has_emoji = detect_has_emoji(msg.body) ? 1 : 0;

    push_irc_message(msg, is_live);

    // Queue remote user's avatar proactively if not self
    if (!msg.is_self && msg.username[0]) {
        StarlineIrc_RequestUserAvatar(msg.username, msg.ign);
    }
}

extern "C" int StarlineIrc_CopyMessages(IrcChatMessage *out, int max_count) {
    if (!out || max_count <= 0) return 0;
    irc_lock();
    int total = g_history_count;
    int skip = (total > max_count) ? (total - max_count) : 0;
    int n = total - skip;
    for (int i = 0; i < n; i++) {
        int idx = (g_history_start + skip + i) % MAX_IRC_HISTORY;
        out[i] = g_history[idx];
    }
    irc_unlock();
    return n;
}

extern "C" unsigned int StarlineIrc_GetMsgRevision(void) {
    return __atomic_load_n(&g_msg_revision, __ATOMIC_SEQ_CST);
}

extern "C" int StarlineIrc_GetUnreadCount(void) {
    return __atomic_load_n(&g_unread_count, __ATOMIC_SEQ_CST);
}

extern "C" void StarlineIrc_ClearUnread(void) {
    __atomic_store_n(&g_unread_count, 0, __ATOMIC_SEQ_CST);
}

extern "C" void StarlineIrc_SetUiOpenState(int gui_open, int on_irc_tab) {
    g_ui_gui_open = gui_open;
    g_ui_on_irc_tab = on_irc_tab;
    if (gui_open && on_irc_tab) {
        __atomic_store_n(&g_unread_count, 0, __ATOMIC_SEQ_CST);
    }
}

extern "C" bool StarlineIrc_IsConnected(void) {
    return g_connected;
}

// Legacy chat polling API (disabled — IRC is now exclusively inside ClickGUI)
extern "C" bool StarlineIrc_PollIncomingChat(char *out_buf, int max_len) {
    (void)out_buf;
    (void)max_len;
    return false;
}

// =========================================================================
// Remote User Avatar Cache & Background WinHTTP Fetcher
// =========================================================================
#define MAX_AVATAR_CACHE 64
struct AvatarEntry {
    char username[36];
    char ign[36];
    int state; // 0=empty, 1=queued, 2=fetching, 3=ready, 4=failed
    unsigned char *png;
    int png_len;
};
static AvatarEntry g_avatars[MAX_AVATAR_CACHE];

static void url_encode_ascii(const char *in, char *out, size_t cap) {
    static const char hex[] = "0123456789ABCDEF";
    size_t j = 0;
    for (size_t i = 0; in && in[i] && j + 4 < cap; i++) {
        unsigned char c = (unsigned char)in[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') {
            out[j++] = (char)c;
        } else {
            out[j++] = '%';
            out[j++] = hex[(c >> 4) & 0xF];
            out[j++] = hex[c & 0xF];
        }
    }
    out[j] = 0;
}

static bool http_fetch_avatar_png(const char *username, const char *ign, unsigned char **out_data, int *out_len) {
    if (!load_winhttp() || !pWinHttpQueryDataAvailable || !pWinHttpReadData) return false;

    wchar_t w_host[128] = {};
    MultiByteToWideChar(0, 0, g_cfg_host, -1, w_host, 127);

    char u_enc[128], i_enc[128], path_a[360];
    url_encode_ascii(username, u_enc, sizeof(u_enc));
    url_encode_ascii(ign ? ign : "", i_enc, sizeof(i_enc));
    if (i_enc[0]) {
        libc_snprintf(path_a, sizeof(path_a), "/api/client/avatar?username=%s&ingameName=%s", u_enc, i_enc);
    } else {
        libc_snprintf(path_a, sizeof(path_a), "/api/client/avatar?username=%s", u_enc);
    }
    wchar_t w_path[360] = {};
    MultiByteToWideChar(65001, 0, path_a, -1, w_path, 359);

    HINTERNET hSess = pWinHttpOpen(L"StarlineNative/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, NULL, NULL, 0);
    if (!hSess) return false;
    http_lock(); g_av_active_sess = hSess; http_unlock();
    HINTERNET hConn = g_running ? pWinHttpConnect(hSess, w_host, (INTERNET_PORT)g_cfg_port, 0) : NULL;
    if (!hConn) { irc_close_slot(&g_av_active_sess); return false; }
    http_lock(); g_av_active_conn = hConn; http_unlock();
    HINTERNET hReq = g_running ? pWinHttpOpenRequest(hConn, L"GET", w_path, NULL, NULL, NULL, 0) : NULL;
    if (!hReq) { irc_close_slot(&g_av_active_conn); irc_close_slot(&g_av_active_sess); return false; }
    http_lock(); g_av_active_req = hReq; http_unlock();

    bool ok = false;
    if (g_running && pWinHttpSendRequest(hReq, NULL, 0, NULL, 0, 0, 0) && g_running && pWinHttpReceiveResponse(hReq, NULL)) {
        const int MAX_AV = 256 * 1024;
        unsigned char *buf = (unsigned char *)libc_malloc(MAX_AV);
        if (buf) {
            int total = 0;
            while (g_running && total < MAX_AV) {
                DWORD avail = 0;
                if (!pWinHttpQueryDataAvailable(hReq, &avail) || avail == 0) break;
                if (total + (int)avail > MAX_AV) avail = (DWORD)(MAX_AV - total);
                DWORD got = 0;
                if (!pWinHttpReadData(hReq, buf + total, avail, &got) || got == 0) break;
                total += (int)got;
            }
            // Verify PNG signature (\x89PNG\r\n\x1a\n)
            if (g_running && total > 24 &&
                buf[0] == 0x89 && buf[1] == 0x50 && buf[2] == 0x4E && buf[3] == 0x47 &&
                buf[4] == 0x0D && buf[5] == 0x0A && buf[6] == 0x1A && buf[7] == 0x0A) {
                *out_data = buf;
                *out_len = total;
                ok = true;
            } else {
                libc_free(buf);
            }
        }
    }
    irc_close_slot(&g_av_active_req);
    irc_close_slot(&g_av_active_conn);
    irc_close_slot(&g_av_active_sess);
    return ok;
}

extern "C" void StarlineIrc_RequestUserAvatar(const char *username, const char *ign) {
    if (!username || !username[0]) return;
    if (g_cfg_username[0] && ascii_ieq(username, g_cfg_username)) return;
    av_lock();
    int empty_slot = -1;
    for (int i = 0; i < MAX_AVATAR_CACHE; i++) {
        if (g_avatars[i].state != 0 && ascii_ieq(g_avatars[i].username, username)) {
            av_unlock();
            return;
        }
        if (g_avatars[i].state == 0 && empty_slot == -1) empty_slot = i;
    }
    if (empty_slot != -1) {
        copy_str(g_avatars[empty_slot].username, sizeof(g_avatars[empty_slot].username), username);
        copy_str(g_avatars[empty_slot].ign, sizeof(g_avatars[empty_slot].ign), ign ? ign : "");
        g_avatars[empty_slot].state = 1; // queued
        g_avatars[empty_slot].png = NULL;
        g_avatars[empty_slot].png_len = 0;
    }
    av_unlock();
}

extern "C" bool StarlineIrc_CopyUserAvatarPng(const char *username, unsigned char **out_buf, int *out_len) {
    if (!username || !username[0] || !out_buf || !out_len) return false;
    *out_buf = NULL;
    *out_len = 0;
    av_lock();
    for (int i = 0; i < MAX_AVATAR_CACHE; i++) {
        if (g_avatars[i].state == 3 && g_avatars[i].png && g_avatars[i].png_len > 0 &&
            ascii_ieq(g_avatars[i].username, username)) {
            unsigned char *cp = (unsigned char *)libc_malloc((size_t)g_avatars[i].png_len);
            if (cp) {
                libc_memcpy(cp, g_avatars[i].png, (size_t)g_avatars[i].png_len);
                *out_buf = cp;
                *out_len = g_avatars[i].png_len;
                av_unlock();
                return true;
            }
            break;
        }
    }
    av_unlock();
    return false;
}

static DWORD WINAPI IrcAvatarWorkerThread(LPVOID) {
    while (g_running) {
        int slot = -1;
        char uname[36] = {};
        char ign[36] = {};
        av_lock();
        for (int i = 0; i < MAX_AVATAR_CACHE; i++) {
            if (g_avatars[i].state == 1) {
                g_avatars[i].state = 2; // fetching
                slot = i;
                copy_str(uname, sizeof(uname), g_avatars[i].username);
                copy_str(ign, sizeof(ign), g_avatars[i].ign);
                break;
            }
        }
        av_unlock();

        if (slot == -1) {
            irc_sleep_interruptible(250);
            continue;
        }

        unsigned char *png = NULL;
        int png_len = 0;
        bool ok = g_running && http_fetch_avatar_png(uname, ign, &png, &png_len);
        av_lock();
        if (g_running && ok && png && png_len > 0) {
            g_avatars[slot].png = png;
            g_avatars[slot].png_len = png_len;
            g_avatars[slot].state = 3; // ready
        } else {
            if (png) libc_free(png);
            g_avatars[slot].state = 4; // failed
        }
        av_unlock();
        irc_sleep_interruptible(50);
    }
    return 0;
}

// =========================================================================
// WebSocket Sending Helpers
// =========================================================================
static bool send_ws_text(const char *payload, int len) {
    if (!g_connected || !pWinHttpWebSocketSend) return false;
    send_lock();
    HINTERNET ws = g_ws_handle;
    DWORD err = (ws && g_connected)
        ? pWinHttpWebSocketSend(ws, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE, (void *)payload, (DWORD)len)
        : 1u;
    send_unlock();
    return err == WINHTTP_WEB_SOCKET_SUCCESS;
}

static void json_escape(const char *in, char *out, size_t max_out) {
    size_t j = 0;
    for (size_t i = 0; in[i] && j + 2 < max_out; i++) {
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
    out[j] = 0;
}

extern "C" bool StarlineIrc_SendChat(const char *text) {
    if (!text || !text[0] || !g_connected) return false;
    char escaped[1024];
    json_escape(text, escaped, sizeof(escaped));
    char payload[1152];
    int len = libc_snprintf(payload, sizeof(payload), "{\"type\":\"chat_send\",\"data\":{\"content\":\"%s\"}}", escaped);
    if (len <= 0) return false;
    return send_ws_text(payload, len);
}

extern "C" bool StarlineIrc_SendMessage(const char *body, const char *reply_user, const char *reply_preview) {
    if (!body || !body[0] || !g_connected) return false;
    if (reply_user && reply_user[0]) {
        char clean_prev[64];
        copy_utf8_safe(clean_prev, sizeof(clean_prev), reply_preview ? reply_preview : "");
        for (int i = 0; clean_prev[i]; i++) {
            if (clean_prev[i] == '|' || clean_prev[i] == ']' || clean_prev[i] == '\r' || clean_prev[i] == '\n') {
                clean_prev[i] = ' ';
            }
        }
        char full[560];
        libc_snprintf(full, sizeof(full), "[reply:@%s|%s] %s", reply_user, clean_prev, body);
        return StarlineIrc_SendChat(full);
    }
    return StarlineIrc_SendChat(body);
}

static void send_ign_heartbeat() {
    if (!g_connected) return;
    char payload[256];
    int len = 0;
    if (g_last_reported_ign[0]) {
        char escaped[128];
        json_escape(g_last_reported_ign, escaped, sizeof(escaped));
        len = libc_snprintf(payload, sizeof(payload), "{\"type\":\"ping\",\"data\":{\"ingameName\":\"%s\"}}", escaped);
    } else {
        len = libc_snprintf(payload, sizeof(payload), "{\"type\":\"ping\"}");
    }
    if (len > 0) send_ws_text(payload, len);
}

extern "C" void StarlineIrc_ReportIGN(const char *ign) {
    if (!ign || !ign[0]) return;
    if (libc_strcmp(g_last_reported_ign, ign) == 0) return;
    copy_str(g_last_reported_ign, sizeof(g_last_reported_ign), ign);
    if (!g_connected) return;
    send_ign_heartbeat();
}

// =========================================================================
// Session Config Reader
// =========================================================================
static bool read_session_file_w(const wchar_t *filename) {
    wchar_t temp_dir[MAX_PATH];
    DWORD len = GetTempPathW(MAX_PATH, temp_dir);
    if (!len || len >= MAX_PATH - 32) return false;
    int i = 0;
    for (; filename[i]; i++) temp_dir[len + i] = filename[i];
    temp_dir[len + i] = 0;

    HANDLE f = CreateFileW(temp_dir, GENERIC_READ, FILE_SHARE_READ | 2u, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE) return false;

    char buf[2048];
    DWORD done = 0;
    bool ok = false;
    if (ReadFile(f, buf, sizeof(buf) - 1, &done, NULL) && done > 0) {
        ok = true;
        buf[done] = 0;
        char *line = buf;
        while (*line) {
            char *next = line;
            while (*next && *next != '\r' && *next != '\n') next++;
            char save = *next;
            *next = 0;

            if (libc_strncmp(line, "token=", 6) == 0) {
                char *val = line + 6;
                int k = 0;
                while (*val && *val != ' ' && *val != '\r' && *val != '\n' && k < 1023) g_cfg_token[k++] = *val++;
                g_cfg_token[k] = 0;
            } else if (libc_strncmp(line, "username=", 9) == 0) {
                char *val = line + 9;
                int k = 0;
                while (*val && *val != ' ' && *val != '\r' && *val != '\n' && k < 63) g_cfg_username[k++] = *val++;
                g_cfg_username[k] = 0;
            } else if (libc_strncmp(line, "avatar=", 7) == 0) {
                char *val = line + 7;
                int k = 0;
                while (*val && *val != '\r' && *val != '\n' && k < 511) g_cfg_avatar_path[k++] = *val++;
                g_cfg_avatar_path[k] = 0;
            }

            if (!save) break;
            line = next + 1;
            while (*line == '\r' || *line == '\n') line++;
        }
    }
    CloseHandle(f);
    return ok;
}

static void read_session_config() {
    read_session_file_w(L"starline_session.ini");
}

extern "C" void Starline_RefreshSessionConfig(void) { read_session_config(); }
extern "C" const char *Starline_GetSessionUsername(void) {
    if (!g_cfg_username[0]) read_session_config();
    return g_cfg_username;
}
extern "C" const char *Starline_GetSessionRole(void) { return g_cfg_role; }
extern "C" const char *Starline_GetSessionAvatarPath(void) {
    if (!g_cfg_avatar_path[0]) read_session_config();
    return g_cfg_avatar_path;
}

// =========================================================================
// WebSocket Payload Dispatcher & Worker Thread
// =========================================================================
static void sync_user_array(cJSON *arr) {
    if (!arr || !arr->child) return;
    StarlineIrc_ClearUsers();
    for (cJSON *u = arr->child; u; u = u->next) {
        cJSON *un = cjson_get_object_item(u, "username");
        cJSON *ign = cjson_get_object_item(u, "ingameName");
        cJSON *role = cjson_get_object_item(u, "role");
        cJSON *adm = cjson_get_object_item(u, "isAdmin");
        int is_admin = 0;
        if (adm && (adm->type & cJSON_True)) is_admin = 1;
        else if (role && role->valuestring && ascii_ieq(role->valuestring, "ADMIN")) is_admin = 1;
        const char *u_str = un ? un->valuestring : NULL;
        const char *i_str = ign ? ign->valuestring : NULL;
        StarlineIrc_UpdateUser(u_str, i_str, role ? role->valuestring : "USER", is_admin);
        if (u_str && u_str[0]) StarlineIrc_RequestUserAvatar(u_str, i_str);
    }
}

static void handle_server_payload(const char *payload) {
    cJSON *root = cjson_parse(payload);
    if (!root) return;

    cJSON *type_item = cjson_get_object_item(root, "type");
    cJSON *data_item = cjson_get_object_item(root, "data");

    if (type_item && type_item->valuestring) {
        const char *t = type_item->valuestring;
        if (libc_strcmp(t, "auth_ok") == 0) {
            starline_log_write("IRC: Connected and authenticated");
            if (data_item) {
                cJSON *un = cjson_get_object_item(data_item, "username");
                cJSON *rl = cjson_get_object_item(data_item, "role");
                if (un && un->valuestring && un->valuestring[0]) {
                    copy_str(g_cfg_username, sizeof(g_cfg_username), un->valuestring);
                }
                if (rl && rl->valuestring && rl->valuestring[0]) {
                    copy_str(g_cfg_role, sizeof(g_cfg_role), rl->valuestring);
                }
            }
            if (g_last_reported_ign[0]) {
                char escaped[128];
                json_escape(g_last_reported_ign, escaped, sizeof(escaped));
                char p[256];
                int len = libc_snprintf(p, sizeof(p), "{\"type\":\"irc_hello\",\"data\":{\"ingameName\":\"%s\"}}", escaped);
                if (len > 0) send_ws_text(p, len);
            }
        } else if (libc_strcmp(t, "pong") == 0) {
            if (data_item) {
                cJSON *synced = cjson_get_object_item(data_item, "syncedUsers");
                if (synced) sync_user_array(synced);
            }
        } else if (libc_strcmp(t, "irc_online") == 0) {
            sync_user_array(data_item);
        } else if (libc_strcmp(t, "chat_history") == 0) {
            // Load historical chat messages silently (no notification sound / no unread badge)
            if (data_item && data_item->child) {
                for (cJSON *m = data_item->child; m; m = m->next) {
                    parse_and_store_chat_item(m, false);
                }
            }
        } else if (libc_strcmp(t, "kick") == 0 || libc_strcmp(t, "irc_kick") == 0) {
            starline_log_write("IRC: Kicked by server");
            g_connected = false;
        } else if (libc_strcmp(t, "irc_join") == 0 || libc_strcmp(t, "irc_update") == 0) {
            if (data_item) {
                cJSON *un = cjson_get_object_item(data_item, "username");
                cJSON *ign = cjson_get_object_item(data_item, "ingameName");
                cJSON *role = cjson_get_object_item(data_item, "role");
                cJSON *adm = cjson_get_object_item(data_item, "isAdmin");
                int is_admin = 0;
                if (adm && (adm->type & cJSON_True)) is_admin = 1;
                else if (role && role->valuestring && ascii_ieq(role->valuestring, "ADMIN")) is_admin = 1;
                const char *u_str = un ? un->valuestring : NULL;
                const char *i_str = ign ? ign->valuestring : NULL;
                StarlineIrc_UpdateUser(u_str, i_str, role ? role->valuestring : "USER", is_admin);
                if (u_str && u_str[0]) StarlineIrc_RequestUserAvatar(u_str, i_str);
            }
        } else if (libc_strcmp(t, "irc_leave") == 0) {
            if (data_item) {
                cJSON *un = cjson_get_object_item(data_item, "username");
                if (un && un->valuestring) StarlineIrc_RemoveUser(un->valuestring);
            }
        } else if (libc_strcmp(t, "chat_message") == 0) {
            if (data_item) {
                parse_and_store_chat_item(data_item, true);
            }
        }
    }
    cjson_delete(root);
}

static DWORD WINAPI StarlineIrc_WorkerThread(LPVOID) {
    if (!load_winhttp()) {
        starline_log_write("IRC: winhttp.dll failed to load");
        return 0;
    }

    const size_t RECV_CAP = 65536u;
    char *recv_buf = (char *)libc_malloc(RECV_CAP);
    if (!recv_buf) return 0;

    while (g_running) {
        read_session_config();

        wchar_t w_host[128] = {};
        MultiByteToWideChar(0, 0, g_cfg_host, -1, w_host, 127);

        char path_a[1200];
        libc_snprintf(path_a, sizeof(path_a), "/ws/client?token=%s", g_cfg_token);
        wchar_t w_path[1200] = {};
        MultiByteToWideChar(0, 0, path_a, -1, w_path, 1199);

        HINTERNET hSession = pWinHttpOpen(L"StarlineNative/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, NULL, NULL, 0);
        if (!hSession) { irc_sleep_interruptible(3000); continue; }
        http_lock(); g_ws_active_sess = hSession; http_unlock();

        HINTERNET hConnect = g_running ? pWinHttpConnect(hSession, w_host, (INTERNET_PORT)g_cfg_port, 0) : NULL;
        if (!hConnect) { irc_close_slot(&g_ws_active_sess); irc_sleep_interruptible(3000); continue; }
        http_lock(); g_ws_active_conn = hConnect; http_unlock();

        HINTERNET hRequest = g_running ? pWinHttpOpenRequest(hConnect, L"GET", w_path, NULL, NULL, NULL, 0) : NULL;
        if (!hRequest) {
            irc_close_slot(&g_ws_active_conn);
            irc_close_slot(&g_ws_active_sess);
            irc_sleep_interruptible(3000);
            continue;
        }
        http_lock(); g_ws_active_req = hRequest; http_unlock();

        pWinHttpSetOption(hRequest, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, NULL, 0);
        BOOL bSend = g_running ? pWinHttpSendRequest(hRequest, NULL, 0, NULL, 0, 0, 0) : FALSE;
        BOOL bRecv = (bSend && g_running) ? pWinHttpReceiveResponse(hRequest, NULL) : FALSE;

        HINTERNET hWs = (bRecv && g_running) ? pWinHttpWebSocketCompleteUpgrade(hRequest, 0) : NULL;
        irc_close_slot(&g_ws_active_req);

        if (!hWs) {
            irc_close_slot(&g_ws_active_conn);
            irc_close_slot(&g_ws_active_sess);
            irc_sleep_interruptible(4000);
            continue;
        }

        http_lock(); g_ws_handle = hWs; http_unlock();
        g_connected = true;

        DWORD total_read = 0;
        while (g_running && g_connected) {
            DWORD bytes_read = 0;
            WINHTTP_WEB_SOCKET_BUFFER_TYPE btype;
            DWORD remain = (DWORD)(RECV_CAP - 1u - total_read);
            if (remain == 0) {
                total_read = 0;
                remain = (DWORD)(RECV_CAP - 1u);
            }
            DWORD err = pWinHttpWebSocketReceive(hWs, recv_buf + total_read, remain, &bytes_read, &btype);
            if (err != WINHTTP_WEB_SOCKET_SUCCESS) break;
            if (btype == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) break;

            total_read += bytes_read;
            if (btype == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE) {
                if (total_read > 0) {
                    recv_buf[total_read] = 0;
                    handle_server_payload(recv_buf);
                }
                total_read = 0;
            }
        }

        g_connected = false;
        http_lock();
        HINTERNET ws_to_close = g_ws_handle;
        g_ws_handle = NULL;
        http_unlock();
        if (ws_to_close) {
            if (pWinHttpWebSocketClose) pWinHttpWebSocketClose(ws_to_close, 1000, NULL, 0);
            if (pWinHttpCloseHandle) pWinHttpCloseHandle(ws_to_close);
        }
        irc_close_slot(&g_ws_active_conn);
        irc_close_slot(&g_ws_active_sess);
        StarlineIrc_ClearUsers();

        if (g_running) irc_sleep_interruptible(3000);
    }

    libc_free(recv_buf);
    return 0;
}

static DWORD WINAPI StarlineIrc_HeartbeatThread(LPVOID) {
    while (g_running) {
        irc_sleep_interruptible(15000);
        if (g_running && g_connected) send_ign_heartbeat();
    }
    return 0;
}

extern "C" void StarlineIrc_Init(void) {
    if (g_running) return;
    if (!g_settings_loaded) load_irc_settings();
    g_running = true;
    g_connected = false;
    g_worker_thread = CreateThread(NULL, 0, StarlineIrc_WorkerThread, NULL, 0, NULL);
    g_hb_thread = CreateThread(NULL, 0, StarlineIrc_HeartbeatThread, NULL, 0, NULL);
    g_av_thread = CreateThread(NULL, 0, IrcAvatarWorkerThread, NULL, 0, NULL);
}

extern "C" void StarlineIrc_Shutdown(void) {
    g_running = false;
    g_connected = false;

    // Immediately abort any blocking WinHTTP WebSocket/HTTP calls across worker & avatar threads.
    http_lock();
    HINTERNET ws = g_ws_handle;
    g_ws_handle = NULL;
    http_unlock();
    if (ws) {
        if (pWinHttpWebSocketClose) pWinHttpWebSocketClose(ws, 1000, NULL, 0);
        if (pWinHttpCloseHandle) pWinHttpCloseHandle(ws);
    }
    irc_close_slot(&g_ws_active_req);
    irc_close_slot(&g_ws_active_conn);
    irc_close_slot(&g_ws_active_sess);
    irc_close_slot(&g_av_active_req);
    irc_close_slot(&g_av_active_conn);
    irc_close_slot(&g_av_active_sess);

    // Join all background threads cleanly before FreeLibraryAndExitThread unmaps our DLL!
    if (g_worker_thread) {
        wait_thread_dyn(g_worker_thread, 3500);
        CloseHandle(g_worker_thread);
        g_worker_thread = NULL;
    }
    if (g_hb_thread) {
        wait_thread_dyn(g_hb_thread, 1500);
        CloseHandle(g_hb_thread);
        g_hb_thread = NULL;
    }
    if (g_av_thread) {
        wait_thread_dyn(g_av_thread, 3500);
        CloseHandle(g_av_thread);
        g_av_thread = NULL;
    }

    // Wait for any in-flight WaveOut audio thread to stop cleanly
    for (int waited = 0; waited < 1500 && __atomic_load_n(&g_audio_active, __ATOMIC_SEQ_CST) > 0; waited += 25) {
        Sleep(25);
    }

    // Free all cached remote avatar PNG buffers on the heap
    av_lock();
    for (int i = 0; i < MAX_AVATAR_CACHE; i++) {
        if (g_avatars[i].png) {
            libc_free(g_avatars[i].png);
            g_avatars[i].png = NULL;
        }
        g_avatars[i].png_len = 0;
        g_avatars[i].state = 0;
        g_avatars[i].username[0] = 0;
        g_avatars[i].ign[0] = 0;
    }
    av_unlock();

    StarlineIrc_ClearUsers();
    irc_lock();
    g_history_count = 0;
    g_history_start = 0;
    irc_unlock();
}

extern "C" void StarlineIrc_Tick(void *jvm, void *player) {
    if (!jvm) return;
    // Report local player IGN only (IRC chat is rendered inside ClickGUI, not Minecraft chat)
    if (player) {
        void *name_obj = java_call_entity_get_command_sender_name(jvm, player);
        if (name_obj) {
            JNIEnv *env = ((Jvm *)jvm)->env;
            const char *ign = (*env)->GetStringUTFChars(env, (jstring)name_obj, NULL);
            if (ign) {
                StarlineIrc_ReportIGN(ign);
                (*env)->ReleaseStringUTFChars(env, (jstring)name_obj, ign);
            }
        }
    }
}
