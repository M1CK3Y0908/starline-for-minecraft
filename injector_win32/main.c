#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <commctrl.h>
#include <objbase.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <math.h>
#include <ctype.h>

#include "starline_api.h"

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='amd64' publicKeyToken='6595b64144ccf1df' language='*'\"")

/* 复用进程探测与模块加载导出符号 */
typedef void (*NativeProgressFn)(int percent, const char *status);
extern unsigned long starline_native_find_minecraft(char *out_name, int max_n);
extern bool starline_native_download_and_inject(unsigned long pid, const char *session_token, const char *username,
                                              NativeProgressFn cb, char *out_err, int max_err);

/* ---------------- GDI+ Flat C API 声明 (Windows 内置 gdiplus.dll，纯 C 调用) ---------------- */
typedef int GpStatus;
typedef void GpGraphics;
typedef void GpPen;
typedef void GpSolidBrush;
typedef void GpPath;
typedef void GpImage;
typedef void GpBitmap;
typedef DWORD ARGB;
typedef float REAL;

typedef struct {
    UINT32 GdiplusVersion;
    void *DebugEventCallback;
    BOOL SuppressBackgroundThread;
    BOOL SuppressExternalCodecs;
} GdiplusStartupInput;

GpStatus __stdcall GdiplusStartup(ULONG_PTR *token, const GdiplusStartupInput *input, void *output);
void __stdcall GdiplusShutdown(ULONG_PTR token);
GpStatus __stdcall GdipCreateFromHDC(HDC hdc, GpGraphics **graphics);
GpStatus __stdcall GdipDeleteGraphics(GpGraphics *graphics);
GpStatus __stdcall GdipSetSmoothingMode(GpGraphics *graphics, int smoothingMode);
GpStatus __stdcall GdipSetInterpolationMode(GpGraphics *graphics, int interpolationMode);
GpStatus __stdcall GdipCreateSolidFill(ARGB color, GpSolidBrush **brush);
GpStatus __stdcall GdipDeleteBrush(GpSolidBrush *brush);
GpStatus __stdcall GdipCreatePen1(ARGB color, REAL width, int unit, GpPen **pen);
GpStatus __stdcall GdipDeletePen(GpPen *pen);
GpStatus __stdcall GdipCreatePath(int brushMode, GpPath **path);
GpStatus __stdcall GdipDeletePath(GpPath *path);
GpStatus __stdcall GdipAddPathArc(GpPath *path, REAL x, REAL y, REAL width, REAL height, REAL startAngle, REAL sweepAngle);
GpStatus __stdcall GdipClosePathFigure(GpPath *path);
GpStatus __stdcall GdipFillPath(GpGraphics *graphics, GpSolidBrush *brush, GpPath *path);
GpStatus __stdcall GdipDrawPath(GpGraphics *graphics, GpPen *pen, GpPath *path);
GpStatus __stdcall GdipFillEllipse(GpGraphics *graphics, GpSolidBrush *brush, REAL x, REAL y, REAL width, REAL height);
GpStatus __stdcall GdipDrawEllipse(GpGraphics *graphics, GpPen *pen, REAL x, REAL y, REAL width, REAL height);
GpStatus __stdcall GdipDrawLine(GpGraphics *graphics, GpPen *pen, REAL x1, REAL y1, REAL x2, REAL y2);
GpStatus __stdcall GdipDrawRectangle(GpGraphics *graphics, GpPen *pen, REAL x, REAL y, REAL width, REAL height);
GpStatus __stdcall GdipSetClipPath(GpGraphics *graphics, GpPath *path, int combineMode);
GpStatus __stdcall GdipSetClipRectI(GpGraphics *graphics, INT x, INT y, INT width, INT height, int combineMode);
GpStatus __stdcall GdipResetClip(GpGraphics *graphics);
GpStatus __stdcall GdipCreateBitmapFromStream(IStream *stream, GpBitmap **bitmap);
GpStatus __stdcall GdipDrawImageRectI(GpGraphics *graphics, GpImage *image, INT x, INT y, INT width, INT height);
GpStatus __stdcall GdipDisposeImage(GpImage *image);

#define MAKE_ARGB(a, r, g, b) ((ARGB)(((DWORD)(a) << 24) | ((DWORD)(r) << 16) | ((DWORD)(g) << 8) | (DWORD)(b)))

/* 纯黑配白色极简高对比调色板 */
#define COL_BG           RGB(0x00, 0x00, 0x00)
#define COL_SIDEBAR      RGB(0x05, 0x05, 0x05)
#define COL_CARD         RGB(0x0B, 0x0B, 0x0B)
#define COL_PILL         RGB(0x11, 0x11, 0x11)
#define COL_INPUT        RGB(0x06, 0x06, 0x06)
#define COL_BORDER       RGB(0x22, 0x22, 0x22)
#define COL_BORDER_HI    RGB(0x3A, 0x3A, 0x3A)
#define COL_WHITE        RGB(0xFF, 0xFF, 0xFF)
#define COL_BLACK        RGB(0x00, 0x00, 0x00)
#define COL_TEXT_PRI     RGB(0xFF, 0xFF, 0xFF)
#define COL_TEXT_SEC     RGB(0xA3, 0xA3, 0xA3)
#define COL_TEXT_MUTED   RGB(0x66, 0x66, 0x66)
#define COL_LOG_BG       RGB(0x04, 0x04, 0x04)

/* 窗口自定义消息 */
#define WM_APP_HANDSHAKE_DONE   (WM_APP + 1)
#define WM_APP_AUTH_DONE        (WM_APP + 2)
#define WM_APP_REG_DONE         (WM_APP + 3)
#define WM_APP_CARD_DONE        (WM_APP + 4)
#define WM_APP_PWD_DONE         (WM_APP + 5)
#define WM_APP_AVATAR_DONE      (WM_APP + 6)
#define WM_APP_INJECT_PROGRESS  (WM_APP + 7)
#define WM_APP_INJECT_DONE      (WM_APP + 8)
#define WM_APP_HEARTBEAT_DONE   (WM_APP + 9)

#define TIMER_POLL  1
#define TIMER_ANIM  2

enum {
    ID_EDIT_LOGIN_USER = 101,
    ID_EDIT_LOGIN_PASS,
    ID_EDIT_REG_USER,
    ID_EDIT_REG_PASS,
    ID_EDIT_REG_CONFIRM,
    ID_EDIT_CARD_KEY,
    ID_EDIT_PWD_OLD,
    ID_EDIT_PWD_NEW,
    ID_EDIT_PWD_CONFIRM,
    ID_EDIT_LOG
};

enum {
    HIT_NONE = 0,
    HIT_WIN_MIN,
    HIT_WIN_MAX,
    HIT_WIN_CLOSE,
    HIT_AUTH_TAB_LOGIN,
    HIT_AUTH_TAB_REG,
    HIT_AUTH_REMEMBER,
    HIT_AUTH_SUBMIT,
    HIT_NAV_HOME,
    HIT_NAV_ACCOUNT,
    HIT_NAV_INJECT,
    HIT_LOGOUT,
    HIT_CARD_ACTIVATE,
    HIT_PWD_SAVE,
    HIT_AUTO_INJECT,
    HIT_DO_INJECT,
    HIT_SCROLLBAR
};

typedef struct {
    int id;
    RECT rc;
    bool in_scroll_area;
} HitArea;

typedef struct {
    HWND hwnd;
    ULONG_PTR gdiplus_token;
    int dpi;

    /* 字体与画刷 */
    HFONT f_brand;
    HFONT f_title;
    HFONT f_sec;
    HFONT f_body;
    HFONT f_body_bold;
    HFONT f_small;
    HFONT f_small_bold;
    HFONT f_mono;
    HFONT f_avatar;
    HBRUSH br_input;
    HBRUSH br_log;

    /* 原生 EDIT 控件 */
    HWND ed_login_user, ed_login_pass;
    HWND ed_reg_user, ed_reg_pass, ed_reg_confirm;
    HWND ed_card_key;
    HWND ed_pwd_old, ed_pwd_new, ed_pwd_confirm;
    HWND ed_log;

    /* 状态 */
    int active_view;     /* 0 = 登录注册, 1 = 主界面 */
    int auth_tab;        /* 0 = 登录, 1 = 注册 */
    int sidebar_tab;     /* 0 = 主页, 1 = 账号, 2 = 注入 */
    bool is_maximized;
    bool remember_token;
    bool auto_inject;
    bool busy_auth;
    bool busy_card;
    bool busy_pwd;
    bool is_injecting;
    bool injected;

    /* 动画与滚动状态 */
    float nav_ind_y;
    float nav_ind_target_y;
    float anim_progress;
    int target_progress;

    float scroll_y;
    float scroll_target_y;
    int content_height;
    int max_scroll;
    RECT rc_viewport;
    RECT rc_scroll_thumb;
    bool dragging_scroll;
    int drag_scroll_start_y;
    float drag_scroll_start_pos;

    int hover_id;
    int press_id;
    bool tracking_mouse;

    /* 业务数据 */
    StarlineHandshakeInfo hs;
    char session_token[128];
    char username[64];
    char role[32];
    char expires_at[64];
    char remaining_text[64];
    bool sub_active;
    GpBitmap *avatar_bmp;

    /* 提示信息 */
    char auth_msg[256];
    bool auth_msg_err;
    char card_msg[256];
    bool card_msg_err;
    char pwd_msg[256];
    bool pwd_msg_err;

    /* 注入状态 */
    DWORD game_pid;
    char game_name[128];
    char inject_status[256];
    int hb_ticks;

    /* 动态布局矩形 */
    HitArea hits[32];
    int hit_count;
    RECT rc_inputs[9];
    bool input_in_scroll[9];
    HWND input_hwnds[9];
    RECT rc_card_main;
    RECT rc_sidebar;
    RECT rc_topbar;
    int cached_changelog_h;
} AppState;

static AppState g_app = {0};

/* ---------------- 工具函数 ---------------- */

static int S(int px) {
    return MulDiv(px, g_app.dpi ? g_app.dpi : 96, 96);
}

static void utf8_to_wide(const char *u8, wchar_t *out, int max_chars) {
    if (!out || max_chars <= 0) return;
    if (!u8 || !u8[0]) {
        out[0] = L'\0';
        return;
    }
    MultiByteToWideChar(CP_UTF8, 0, u8, -1, out, max_chars);
    out[max_chars - 1] = L'\0';
}

static void wide_to_utf8(const wchar_t *ws, char *out, int max_bytes) {
    if (!out || max_bytes <= 0) return;
    if (!ws || !ws[0]) {
        out[0] = '\0';
        return;
    }
    WideCharToMultiByte(CP_UTF8, 0, ws, -1, out, max_bytes, NULL, NULL);
    out[max_bytes - 1] = '\0';
}

static void get_edit_utf8(HWND ed, char *out, int max_bytes) {
    wchar_t wbuf[256] = {0};
    GetWindowTextW(ed, wbuf, 255);
    wide_to_utf8(wbuf, out, max_bytes);
}

static void set_edit_utf8(HWND ed, const char *u8) {
    wchar_t wbuf[256] = {0};
    utf8_to_wide(u8, wbuf, 255);
    SetWindowTextW(ed, wbuf);
}

static void append_console_log(const char *tag, const char *msg) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    char line[512];
    snprintf(line, sizeof(line), "[%02d:%02d:%02d] [%s] %s\r\n",
             st.wHour, st.wMinute, st.wSecond, tag, msg);
    wchar_t wline[512] = {0};
    utf8_to_wide(line, wline, 511);

    int len = GetWindowTextLengthW(g_app.ed_log);
    SendMessageW(g_app.ed_log, EM_SETSEL, (WPARAM)len, (LPARAM)len);
    SendMessageW(g_app.ed_log, EM_REPLACESEL, FALSE, (LPARAM)wline);
}

static void add_hit(int id, RECT rc, bool in_scroll) {
    if (g_app.hit_count < 32) {
        g_app.hits[g_app.hit_count].id = id;
        g_app.hits[g_app.hit_count].rc = rc;
        g_app.hits[g_app.hit_count].in_scroll_area = in_scroll;
        g_app.hit_count++;
    }
}

static int find_hit(int x, int y) {
    POINT pt = {x, y};
    for (int i = g_app.hit_count - 1; i >= 0; i--) {
        if (g_app.hits[i].in_scroll_area && !PtInRect(&g_app.rc_viewport, pt)) {
            continue;
        }
        if (PtInRect(&g_app.hits[i].rc, pt)) {
            return g_app.hits[i].id;
        }
    }
    return HIT_NONE;
}

static void refresh_remaining(void) {
    g_app.sub_active = starline_format_remaining(g_app.expires_at, g_app.remaining_text, sizeof(g_app.remaining_text));
}

static int measure_text_height(HFONT font, const char *u8, int width) {
    if (!u8 || !u8[0] || width <= 10) return S(24);
    HDC hdc = GetDC(g_app.hwnd);
    if (!hdc) return S(60);
    HFONT oldf = (HFONT)SelectObject(hdc, font);
    wchar_t wbuf[4096] = {0};
    utf8_to_wide(u8, wbuf, 4095);
    RECT rc = {0, 0, width, 0};
    DrawTextW(hdc, wbuf, -1, &rc, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_CALCRECT);
    SelectObject(hdc, oldf);
    ReleaseDC(g_app.hwnd, hdc);
    return rc.bottom - rc.top;
}

/* ---------------- GDI+ 绘图辅助 ---------------- */

static GpPath *make_round_rect_path(REAL x, REAL y, REAL w, REAL h, REAL r) {
    GpPath *path = NULL;
    GdipCreatePath(0, &path);
    if (!path) return NULL;
    REAL d = r * 2.0f;
    if (d > w) d = w;
    if (d > h) d = h;
    if (d < 1.0f) d = 1.0f;
    GdipAddPathArc(path, x, y, d, d, 180.0f, 90.0f);
    GdipAddPathArc(path, x + w - d, y, d, d, 270.0f, 90.0f);
    GdipAddPathArc(path, x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    GdipAddPathArc(path, x, y + h - d, d, d, 90.0f, 90.0f);
    GdipClosePathFigure(path);
    return path;
}

static void fill_round_rect(GpGraphics *g, RECT rc, int radius, ARGB fill, ARGB border) {
    if (rc.right <= rc.left || rc.bottom <= rc.top) return;
    GpPath *p = make_round_rect_path((REAL)rc.left, (REAL)rc.top,
                                     (REAL)(rc.right - rc.left), (REAL)(rc.bottom - rc.top), (REAL)radius);
    if (!p) return;
    if ((fill >> 24) != 0) {
        GpSolidBrush *br = NULL;
        GdipCreateSolidFill(fill, &br);
        if (br) {
            GdipFillPath(g, br, p);
            GdipDeleteBrush(br);
        }
    }
    if ((border >> 24) != 0) {
        GpPen *pen = NULL;
        GdipCreatePen1(border, 1.0f, 2, &pen);
        if (pen) {
            GdipDrawPath(g, pen, p);
            GdipDeletePen(pen);
        }
    }
    GdipDeletePath(p);
}

static void draw_text_u8(HDC hdc, HFONT font, COLORREF color, RECT rc, const char *u8, UINT fmt) {
    wchar_t wbuf[4096] = {0};
    utf8_to_wide(u8, wbuf, 4095);
    HFONT oldf = (HFONT)SelectObject(hdc, font);
    SetTextColor(hdc, color);
    SetBkMode(hdc, TRANSPARENT);
    DrawTextW(hdc, wbuf, -1, &rc, fmt);
    SelectObject(hdc, oldf);
}

/* 矢量图标 */
static void draw_icon_home(GpGraphics *g, float cx, float cy, float sz, ARGB col) {
    GpPen *pen = NULL;
    GdipCreatePen1(col, 1.6f, 2, &pen);
    if (!pen) return;
    float s = sz * 0.5f;
    GdipDrawLine(g, pen, cx - s, cy - s * 0.1f, cx, cy - s);
    GdipDrawLine(g, pen, cx, cy - s, cx + s, cy - s * 0.1f);
    GdipDrawLine(g, pen, cx - s * 0.72f, cy - s * 0.25f, cx - s * 0.72f, cy + s * 0.85f);
    GdipDrawLine(g, pen, cx + s * 0.72f, cy - s * 0.25f, cx + s * 0.72f, cy + s * 0.85f);
    GdipDrawLine(g, pen, cx - s * 0.72f, cy + s * 0.85f, cx + s * 0.72f, cy + s * 0.85f);
    GdipDeletePen(pen);
}

static void draw_icon_user(GpGraphics *g, float cx, float cy, float sz, ARGB col) {
    GpPen *pen = NULL;
    GdipCreatePen1(col, 1.6f, 2, &pen);
    if (!pen) return;
    float r = sz * 0.26f;
    GdipDrawEllipse(g, pen, cx - r, cy - sz * 0.45f, r * 2.0f, r * 2.0f);
    GpPath *arc = NULL;
    GdipCreatePath(0, &arc);
    if (arc) {
        GdipAddPathArc(arc, cx - sz * 0.48f, cy + sz * 0.08f, sz * 0.96f, sz * 0.78f, 180.0f, 180.0f);
        GdipDrawPath(g, pen, arc);
        GdipDeletePath(arc);
    }
    GdipDeletePen(pen);
}

static void draw_icon_bolt(GpGraphics *g, float cx, float cy, float sz, ARGB col) {
    GpPen *pen = NULL;
    GdipCreatePen1(col, 1.6f, 2, &pen);
    if (!pen) return;
    float s = sz * 0.5f;
    GdipDrawLine(g, pen, cx + s * 0.15f, cy - s, cx - s * 0.55f, cy + s * 0.1f);
    GdipDrawLine(g, pen, cx - s * 0.55f, cy + s * 0.1f, cx + s * 0.1f, cy + s * 0.1f);
    GdipDrawLine(g, pen, cx + s * 0.1f, cy + s * 0.1f, cx - s * 0.15f, cy + s);
    GdipDrawLine(g, pen, cx - s * 0.15f, cy + s, cx + s * 0.55f, cy - s * 0.1f);
    GdipDrawLine(g, pen, cx + s * 0.55f, cy - s * 0.1f, cx - s * 0.1f, cy - s * 0.1f);
    GdipDeletePen(pen);
}

static void draw_icon_check(GpGraphics *g, float cx, float cy, float sz, ARGB col) {
    GpPen *pen = NULL;
    GdipCreatePen1(col, 2.0f, 2, &pen);
    if (!pen) return;
    float s = sz * 0.5f;
    GdipDrawLine(g, pen, cx - s * 0.7f, cy, cx - s * 0.15f, cy + s * 0.6f);
    GdipDrawLine(g, pen, cx - s * 0.15f, cy + s * 0.6f, cx + s * 0.75f, cy - s * 0.55f);
    GdipDeletePen(pen);
}

/* ---------------- 后台线程逻辑 ---------------- */

static DWORD WINAPI th_handshake(LPVOID lp) {
    (void)lp;
    StarlineHandshakeInfo *info = (StarlineHandshakeInfo *)calloc(1, sizeof(StarlineHandshakeInfo));
    bool ok = starline_api_handshake(info);
    PostMessageW(g_app.hwnd, WM_APP_HANDSHAKE_DONE, (WPARAM)ok, (LPARAM)info);
    return 0;
}

typedef struct { char user[64]; char pass[64]; bool auto_login; } AuthThreadArgs;

static DWORD WINAPI th_auth(LPVOID lp) {
    AuthThreadArgs *args = (AuthThreadArgs *)lp;
    char hwid[128] = {0};
    starline_get_hwid(hwid, sizeof(hwid));

    StarlineAuthResp *resp = (StarlineAuthResp *)calloc(1, sizeof(StarlineAuthResp));
    starline_api_auth(args->user, args->pass, hwid, resp);

    if (resp->ok && !args->auto_login) {
        if (g_app.remember_token) {
            char tok[512] = {0};
            if (starline_encode_token(args->user, args->pass, tok, sizeof(tok))) {
                starline_save_token(tok);
            }
        } else {
            starline_clear_token();
        }
    }
    free(args);
    PostMessageW(g_app.hwnd, WM_APP_AUTH_DONE, 0, (LPARAM)resp);
    return 0;
}

static DWORD WINAPI th_avatar(LPVOID lp) {
    char *user = (char *)lp;
    unsigned char *png = (unsigned char *)malloc(65536);
    int n = starline_api_fetch_avatar(user, png, 65536);
    free(user);
    if (n > 0) PostMessageW(g_app.hwnd, WM_APP_AVATAR_DONE, (WPARAM)n, (LPARAM)png);
    else free(png);
    return 0;
}

typedef struct { char user[64]; char pass[64]; } RegThreadArgs;
typedef struct { bool ok; char user[64]; char pass[64]; char err[256]; } RegThreadResp;

static DWORD WINAPI th_register(LPVOID lp) {
    RegThreadArgs *args = (RegThreadArgs *)lp;
    RegThreadResp *resp = (RegThreadResp *)calloc(1, sizeof(RegThreadResp));
    strncpy_s(resp->user, sizeof(resp->user), args->user, _TRUNCATE);
    strncpy_s(resp->pass, sizeof(resp->pass), args->pass, _TRUNCATE);
    resp->ok = starline_api_register(args->user, args->pass, resp->err, sizeof(resp->err));
    free(args);
    PostMessageW(g_app.hwnd, WM_APP_REG_DONE, 0, (LPARAM)resp);
    return 0;
}

typedef struct { char token[128]; char key[128]; } CardThreadArgs;
typedef struct { bool ok; char expires[64]; char err[256]; } CardThreadResp;

static DWORD WINAPI th_card(LPVOID lp) {
    CardThreadArgs *args = (CardThreadArgs *)lp;
    CardThreadResp *resp = (CardThreadResp *)calloc(1, sizeof(CardThreadResp));
    resp->ok = starline_api_card_activate(args->token, args->key,
                                        resp->expires, sizeof(resp->expires),
                                        resp->err, sizeof(resp->err));
    free(args);
    PostMessageW(g_app.hwnd, WM_APP_CARD_DONE, 0, (LPARAM)resp);
    return 0;
}

typedef struct { char token[128]; char oldp[64]; char newp[64]; } PwdThreadArgs;
typedef struct { bool ok; char err[256]; } PwdThreadResp;

static DWORD WINAPI th_pwd(LPVOID lp) {
    PwdThreadArgs *args = (PwdThreadArgs *)lp;
    PwdThreadResp *resp = (PwdThreadResp *)calloc(1, sizeof(PwdThreadResp));
    resp->ok = starline_api_change_password(args->token, args->oldp, args->newp, resp->err, sizeof(resp->err));
    free(args);
    PostMessageW(g_app.hwnd, WM_APP_PWD_DONE, 0, (LPARAM)resp);
    return 0;
}

typedef struct { DWORD pid; char token[128]; char user[64]; } InjectThreadArgs;
typedef struct { bool ok; DWORD pid; char err[256]; } InjectThreadResp;

static void inject_progress_cb(int percent, const char *status) {
    char *copy = status ? _strdup(status) : NULL;
    PostMessageW(g_app.hwnd, WM_APP_INJECT_PROGRESS, (WPARAM)percent, (LPARAM)copy);
}

static DWORD WINAPI th_inject(LPVOID lp) {
    InjectThreadArgs *args = (InjectThreadArgs *)lp;
    InjectThreadResp *resp = (InjectThreadResp *)calloc(1, sizeof(InjectThreadResp));
    resp->pid = args->pid;
    resp->ok = starline_native_download_and_inject(args->pid, args->token, args->user,
                                                 inject_progress_cb, resp->err, sizeof(resp->err));
    free(args);
    PostMessageW(g_app.hwnd, WM_APP_INJECT_DONE, 0, (LPARAM)resp);
    return 0;
}

static DWORD WINAPI th_heartbeat(LPVOID lp) {
    char *token = (char *)lp;
    char *exp = (char *)calloc(1, 64);
    char err[128] = {0};
    bool ok = starline_api_heartbeat(token, NULL, exp, 64, err, sizeof(err));
    free(token);
    PostMessageW(g_app.hwnd, WM_APP_HEARTBEAT_DONE, (WPARAM)ok, (LPARAM)exp);
    return 0;
}

/* ---------------- 业务触发 ---------------- */

static void layout_ui(void);

static void start_login(bool auto_login) {
    if (g_app.busy_auth) return;
    char u[64] = {0}, p[64] = {0};
    get_edit_utf8(g_app.ed_login_user, u, sizeof(u));
    get_edit_utf8(g_app.ed_login_pass, p, sizeof(p));

    if (!u[0] || !p[0]) {
        strncpy_s(g_app.auth_msg, sizeof(g_app.auth_msg), "请输入用户名和密码", _TRUNCATE);
        g_app.auth_msg_err = true;
        layout_ui();
        InvalidateRect(g_app.hwnd, NULL, FALSE);
        return;
    }

    g_app.busy_auth = true;
    g_app.auth_msg[0] = '\0';
    layout_ui();
    InvalidateRect(g_app.hwnd, NULL, FALSE);

    AuthThreadArgs *args = (AuthThreadArgs *)calloc(1, sizeof(AuthThreadArgs));
    strncpy_s(args->user, sizeof(args->user), u, _TRUNCATE);
    strncpy_s(args->pass, sizeof(args->pass), p, _TRUNCATE);
    args->auto_login = auto_login;
    CreateThread(NULL, 0, th_auth, args, 0, NULL);
}

static void start_register(void) {
    if (g_app.busy_auth) return;
    char u[64] = {0}, p[64] = {0}, c[64] = {0};
    get_edit_utf8(g_app.ed_reg_user, u, sizeof(u));
    get_edit_utf8(g_app.ed_reg_pass, p, sizeof(p));
    get_edit_utf8(g_app.ed_reg_confirm, c, sizeof(c));

    size_t ul = strlen(u), pl = strlen(p);
    if (ul < 3 || ul > 16) {
        strncpy_s(g_app.auth_msg, sizeof(g_app.auth_msg), "用户名须为 3-16 位字母、数字或下划线", _TRUNCATE);
        g_app.auth_msg_err = true;
        layout_ui();
        InvalidateRect(g_app.hwnd, NULL, FALSE);
        return;
    }
    if (pl < 6 || pl > 32) {
        strncpy_s(g_app.auth_msg, sizeof(g_app.auth_msg), "密码长度须为 6-32 位", _TRUNCATE);
        g_app.auth_msg_err = true;
        layout_ui();
        InvalidateRect(g_app.hwnd, NULL, FALSE);
        return;
    }
    if (strcmp(p, c) != 0) {
        strncpy_s(g_app.auth_msg, sizeof(g_app.auth_msg), "两次输入的密码不一致", _TRUNCATE);
        g_app.auth_msg_err = true;
        layout_ui();
        InvalidateRect(g_app.hwnd, NULL, FALSE);
        return;
    }

    g_app.busy_auth = true;
    g_app.auth_msg[0] = '\0';
    layout_ui();
    InvalidateRect(g_app.hwnd, NULL, FALSE);

    RegThreadArgs *args = (RegThreadArgs *)calloc(1, sizeof(RegThreadArgs));
    strncpy_s(args->user, sizeof(args->user), u, _TRUNCATE);
    strncpy_s(args->pass, sizeof(args->pass), p, _TRUNCATE);
    CreateThread(NULL, 0, th_register, args, 0, NULL);
}

static void start_card_activate(void) {
    if (g_app.busy_card) return;
    char key[128] = {0};
    get_edit_utf8(g_app.ed_card_key, key, sizeof(key));
    if (!key[0]) {
        strncpy_s(g_app.card_msg, sizeof(g_app.card_msg), "请输入卡密", _TRUNCATE);
        g_app.card_msg_err = true;
        layout_ui();
        InvalidateRect(g_app.hwnd, NULL, FALSE);
        return;
    }
    g_app.busy_card = true;
    g_app.card_msg[0] = '\0';
    layout_ui();
    InvalidateRect(g_app.hwnd, NULL, FALSE);

    CardThreadArgs *args = (CardThreadArgs *)calloc(1, sizeof(CardThreadArgs));
    strncpy_s(args->token, sizeof(args->token), g_app.session_token, _TRUNCATE);
    strncpy_s(args->key, sizeof(args->key), key, _TRUNCATE);
    CreateThread(NULL, 0, th_card, args, 0, NULL);
}

static void start_pwd_change(void) {
    if (g_app.busy_pwd) return;
    char o[64] = {0}, n[64] = {0}, c[64] = {0};
    get_edit_utf8(g_app.ed_pwd_old, o, sizeof(o));
    get_edit_utf8(g_app.ed_pwd_new, n, sizeof(n));
    get_edit_utf8(g_app.ed_pwd_confirm, c, sizeof(c));

    if (!o[0] || !n[0]) {
        strncpy_s(g_app.pwd_msg, sizeof(g_app.pwd_msg), "请输入原密码和新密码", _TRUNCATE);
        g_app.pwd_msg_err = true;
        layout_ui();
        InvalidateRect(g_app.hwnd, NULL, FALSE);
        return;
    }
    if (strlen(n) < 6 || strlen(n) > 32) {
        strncpy_s(g_app.pwd_msg, sizeof(g_app.pwd_msg), "新密码长度须为 6-32 位", _TRUNCATE);
        g_app.pwd_msg_err = true;
        layout_ui();
        InvalidateRect(g_app.hwnd, NULL, FALSE);
        return;
    }
    if (strcmp(n, c) != 0) {
        strncpy_s(g_app.pwd_msg, sizeof(g_app.pwd_msg), "两次输入的新密码不一致", _TRUNCATE);
        g_app.pwd_msg_err = true;
        layout_ui();
        InvalidateRect(g_app.hwnd, NULL, FALSE);
        return;
    }

    g_app.busy_pwd = true;
    g_app.pwd_msg[0] = '\0';
    layout_ui();
    InvalidateRect(g_app.hwnd, NULL, FALSE);

    PwdThreadArgs *args = (PwdThreadArgs *)calloc(1, sizeof(PwdThreadArgs));
    strncpy_s(args->token, sizeof(args->token), g_app.session_token, _TRUNCATE);
    strncpy_s(args->oldp, sizeof(args->oldp), o, _TRUNCATE);
    strncpy_s(args->newp, sizeof(args->newp), n, _TRUNCATE);
    CreateThread(NULL, 0, th_pwd, args, 0, NULL);
}

static void start_inject(void) {
    if (g_app.is_injecting || g_app.game_pid == 0) return;
    g_app.is_injecting = true;
    g_app.target_progress = 10;
    strncpy_s(g_app.inject_status, sizeof(g_app.inject_status), "准备下载...", _TRUNCATE);
    SetTimer(g_app.hwnd, TIMER_ANIM, 16, NULL);
    InvalidateRect(g_app.hwnd, NULL, FALSE);

    InjectThreadArgs *args = (InjectThreadArgs *)calloc(1, sizeof(InjectThreadArgs));
    args->pid = g_app.game_pid;
    strncpy_s(args->token, sizeof(args->token), g_app.session_token, _TRUNCATE);
    strncpy_s(args->user, sizeof(args->user), g_app.username, _TRUNCATE);
    CreateThread(NULL, 0, th_inject, args, 0, NULL);
}

/* ---------------- 布局计算 (支持上下滚动与子控件智能裁切) ---------------- */

static void place_input(int idx, HWND ed, RECT frame, bool visible, bool in_scroll) {
    g_app.rc_inputs[idx] = frame;
    g_app.input_in_scroll[idx] = in_scroll;
    g_app.input_hwnds[idx] = ed;

    /* 滚动视口外的原生 EDIT 自动隐藏，避免越界覆盖顶栏 */
    if (visible && in_scroll) {
        if (frame.top < g_app.rc_viewport.top + S(2) || frame.bottom > g_app.rc_viewport.bottom - S(2)) {
            visible = false;
        }
    }

    if (visible) {
        int pad_x = S(12);
        int text_h = S(20);
        int y = frame.top + ((frame.bottom - frame.top) - text_h) / 2;
        SetWindowPos(ed, NULL, frame.left + pad_x, y,
                     (frame.right - frame.left) - pad_x * 2, text_h,
                     SWP_NOZORDER | SWP_SHOWWINDOW | SWP_NOACTIVATE);
    } else {
        ShowWindow(ed, SW_HIDE);
    }
}

static void clamp_scroll(void) {
    if (g_app.max_scroll < 0) g_app.max_scroll = 0;
    if (g_app.scroll_target_y < 0.0f) g_app.scroll_target_y = 0.0f;
    if (g_app.scroll_target_y > (float)g_app.max_scroll) g_app.scroll_target_y = (float)g_app.max_scroll;
    if (g_app.scroll_y < 0.0f) g_app.scroll_y = 0.0f;
    if (g_app.scroll_y > (float)g_app.max_scroll) g_app.scroll_y = (float)g_app.max_scroll;
}

static void layout_ui(void) {
    RECT cl;
    GetClientRect(g_app.hwnd, &cl);
    int W = cl.right - cl.left;
    int H = cl.bottom - cl.top;

    g_app.hit_count = 0;
    g_app.rc_scroll_thumb = (RECT){0, 0, 0, 0};

    int top_h = S(38);
    g_app.rc_topbar = (RECT){0, 0, W, top_h};
    int bw = S(40), bh = S(28), by = (top_h - bh) / 2;
    add_hit(HIT_WIN_CLOSE, (RECT){W - S(8) - bw, by, W - S(8), by + bh}, false);
    add_hit(HIT_WIN_MAX,   (RECT){W - S(8) - bw * 2 - S(2), by, W - S(8) - bw - S(2), by + bh}, false);
    add_hit(HIT_WIN_MIN,   (RECT){W - S(8) - bw * 3 - S(4), by, W - S(8) - bw * 2 - S(4), by + bh}, false);

    HWND all_edits[9] = {
        g_app.ed_login_user, g_app.ed_login_pass,
        g_app.ed_reg_user, g_app.ed_reg_pass, g_app.ed_reg_confirm,
        g_app.ed_card_key,
        g_app.ed_pwd_old, g_app.ed_pwd_new, g_app.ed_pwd_confirm
    };
    for (int i = 0; i < 9; i++) {
        g_app.rc_inputs[i] = (RECT){0, 0, 0, 0};
        g_app.input_in_scroll[i] = false;
        g_app.input_hwnds[i] = all_edits[i];
        ShowWindow(all_edits[i], SW_HIDE);
    }
    ShowWindow(g_app.ed_log, SW_HIDE);

    if (g_app.active_view == 0) {
        g_app.max_scroll = 0;
        g_app.scroll_y = g_app.scroll_target_y = 0.0f;
        g_app.rc_viewport = (RECT){0, top_h, W, H};

        int cw = S(396);
        int extra_msg = g_app.auth_msg[0] ? S(38) : 0;
        int ch = (g_app.auth_tab == 0 ? S(392) : S(428)) + extra_msg;
        int cx = (W - cw) / 2;
        int cy = top_h + ((H - top_h) - ch) / 2;
        if (cy < top_h + S(12)) cy = top_h + S(12);
        g_app.rc_card_main = (RECT){cx, cy, cx + cw, cy + ch};

        int px = cx + S(28);
        int iw = cw - S(56);
        int y = cy + S(68);

        int tab_h = S(34);
        add_hit(HIT_AUTH_TAB_LOGIN, (RECT){px + S(2), y + S(2), px + iw / 2 - S(2), y + tab_h - S(2)}, false);
        add_hit(HIT_AUTH_TAB_REG,   (RECT){px + iw / 2 + S(2), y + S(2), px + iw - S(2), y + tab_h - S(2)}, false);
        y += tab_h + S(18);
        if (g_app.auth_msg[0]) y += S(38);

        int in_h = S(38);
        if (g_app.auth_tab == 0) {
            place_input(0, g_app.ed_login_user, (RECT){px, y, px + iw, y + in_h}, true, false);
            y += in_h + S(12);
            place_input(1, g_app.ed_login_pass, (RECT){px, y, px + iw, y + in_h}, true, false);
            y += in_h + S(12);
            add_hit(HIT_AUTH_REMEMBER, (RECT){px, y, px + S(140), y + S(24)}, false);
            y += S(34);
            add_hit(HIT_AUTH_SUBMIT, (RECT){px, y, px + iw, y + S(38)}, false);
        } else {
            place_input(2, g_app.ed_reg_user,    (RECT){px, y, px + iw, y + in_h}, true, false);
            y += in_h + S(12);
            place_input(3, g_app.ed_reg_pass,    (RECT){px, y, px + iw, y + in_h}, true, false);
            y += in_h + S(12);
            place_input(4, g_app.ed_reg_confirm, (RECT){px, y, px + iw, y + in_h}, true, false);
            y += in_h + S(18);
            add_hit(HIT_AUTH_SUBMIT, (RECT){px, y, px + iw, y + S(38)}, false);
        }
    } else {
        int sb_w = S(196);
        g_app.rc_sidebar = (RECT){0, top_h, sb_w, H};
        g_app.rc_viewport = (RECT){sb_w, top_h, W, H};
        int vp_h = H - top_h;

        int ny = top_h + S(64);
        int nh = S(40);
        int ngap = S(6);
        add_hit(HIT_NAV_HOME,    (RECT){S(12), ny, sb_w - S(12), ny + nh}, false);
        add_hit(HIT_NAV_ACCOUNT, (RECT){S(12), ny + (nh + ngap), sb_w - S(12), ny + (nh + ngap) + nh}, false);
        add_hit(HIT_NAV_INJECT,  (RECT){S(12), ny + (nh + ngap) * 2, sb_w - S(12), ny + (nh + ngap) * 2 + nh}, false);

        g_app.nav_ind_target_y = (float)(ny + (nh + ngap) * g_app.sidebar_tab + S(10));
        if (g_app.nav_ind_y < 1.0f) g_app.nav_ind_y = g_app.nav_ind_target_y;

        add_hit(HIT_LOGOUT, (RECT){S(14), H - S(48), sb_w - S(14), H - S(14)}, false);

        /* 计算右侧滚动内容总高度 */
        int rx = sb_w + S(24);
        int rw = W - sb_w - S(52); /* 右侧预留滚动条通道 */
        if (rw < S(200)) rw = S(200);

        if (g_app.sidebar_tab == 0) {
            const char *cl_txt = g_app.hs.changelog[0] ? g_app.hs.changelog
                : "v1.0.8\n- Backtrack 服务端位置碰撞箱渲染与动画开关\n- BedWars 己方床位白名单保护\n- IRC 与心跳同步合并，按游戏名称匹配同步";
            int text_h = measure_text_height(g_app.f_body, cl_txt, rw - S(40));
            if (text_h < S(60)) text_h = S(60);
            g_app.cached_changelog_h = text_h + S(58);
            /* 上卡片(196) + 间距(14) + 中卡片(126) + 间距(14) + 更新日志卡片 + 上下留白(40) */
            g_app.content_height = S(20) + S(196) + S(14) + S(126) + S(14) + g_app.cached_changelog_h + S(24);
        } else if (g_app.sidebar_tab == 1) {
            int c1_h = g_app.card_msg[0] ? S(162) : S(126);
            int c2_h = g_app.pwd_msg[0] ? S(368) : S(332);
            g_app.content_height = S(20) + c1_h + S(16) + c2_h + S(24);
        } else {
            /* 目标进程(86) + 注入控制(160) + 日志卡片(至少 220) */
            int min_total = S(20) + S(86) + S(14) + S(160) + S(14) + S(220) + S(24);
            g_app.content_height = (min_total > vp_h) ? min_total : vp_h;
        }

        g_app.max_scroll = g_app.content_height - vp_h;
        clamp_scroll();

        int sy = (int)(g_app.scroll_y + 0.5f);
        int ry = top_h + S(20) - sy;

        if (g_app.sidebar_tab == 1) {
            int c1_h = g_app.card_msg[0] ? S(162) : S(126);
            int y = ry + S(50);
            if (g_app.card_msg[0]) y += S(36);
            y += S(18); /* 字段标签 */
            int btn_w = S(96);
            place_input(5, g_app.ed_card_key, (RECT){rx + S(20), y, rx + rw - S(20) - btn_w - S(10), y + S(38)}, true, true);
            add_hit(HIT_CARD_ACTIVATE, (RECT){rx + rw - S(20) - btn_w, y, rx + rw - S(20), y + S(38)}, true);

            int c2_y = ry + c1_h + S(16);
            int py = c2_y + S(50);
            if (g_app.pwd_msg[0]) py += S(36);
            int in_w = rw - S(40);

            py += S(18);
            place_input(6, g_app.ed_pwd_old,     (RECT){rx + S(20), py, rx + S(20) + in_w, py + S(38)}, true, true);
            py += S(38) + S(12) + S(18);
            place_input(7, g_app.ed_pwd_new,     (RECT){rx + S(20), py, rx + S(20) + in_w, py + S(38)}, true, true);
            py += S(38) + S(12) + S(18);
            place_input(8, g_app.ed_pwd_confirm, (RECT){rx + S(20), py, rx + S(20) + in_w, py + S(38)}, true, true);
            py += S(38) + S(18);
            add_hit(HIT_PWD_SAVE, (RECT){rx + S(20), py, rx + S(20) + in_w, py + S(38)}, true);
        } else if (g_app.sidebar_tab == 2) {
            int c1_h = S(86);
            int c2_y = ry + c1_h + S(14);
            int c2_h = S(160);
            add_hit(HIT_AUTO_INJECT, (RECT){rx + S(20), c2_y + S(18), rx + S(240), c2_y + S(42)}, true);
            add_hit(HIT_DO_INJECT,   (RECT){rx + S(20), c2_y + S(102), rx + rw - S(20), c2_y + S(140)}, true);

            int c3_y = c2_y + c2_h + S(14);
            int c3_h = g_app.content_height - (c3_y - (top_h - sy)) - S(24);
            if (c3_h < S(160)) c3_h = S(160);

            int log_top = c3_y + S(38);
            int log_bot = c3_y + c3_h - S(14);
            /* 裁切在视口范围内显示原生多行日志框 */
            int vis_top = log_top < top_h + S(4) ? top_h + S(4) : log_top;
            int vis_bot = log_bot > H - S(8) ? H - S(8) : log_bot;
            if (vis_bot - vis_top > S(24)) {
                SetWindowPos(g_app.ed_log, NULL,
                             rx + S(16), vis_top,
                             rw - S(32), vis_bot - vis_top,
                             SWP_NOZORDER | SWP_SHOWWINDOW | SWP_NOACTIVATE);
            } else {
                ShowWindow(g_app.ed_log, SW_HIDE);
            }
        }

        /* 计算右侧滚动条滑块 */
        if (g_app.max_scroll > 0) {
            int track_top = top_h + S(10);
            int track_bot = H - S(10);
            int track_h = track_bot - track_top;
            int thumb_h = (int)((float)track_h * ((float)vp_h / (float)g_app.content_height));
            if (thumb_h < S(32)) thumb_h = S(32);
            if (thumb_h > track_h) thumb_h = track_h;
            float ratio = g_app.scroll_y / (float)g_app.max_scroll;
            int thumb_y = track_top + (int)(ratio * (float)(track_h - thumb_h));
            RECT trc = {W - S(12), thumb_y, W - S(6), thumb_y + thumb_h};
            g_app.rc_scroll_thumb = trc;
            /* 增大点击热区方便拖拽 */
            add_hit(HIT_SCROLLBAR, (RECT){W - S(16), thumb_y - S(4), W - S(2), thumb_y + thumb_h + S(4)}, false);
        }
    }
}

/* ---------------- 按钮/复选框/横幅绘制 (纯黑白极简风) ---------------- */

static void draw_button(HDC hdc, GpGraphics *g, RECT rc, const char *text, bool primary, bool enabled, int id) {
    bool hov = (g_app.hover_id == id) && enabled;
    bool prs = (g_app.press_id == id) && enabled;

    ARGB fill = 0, border = 0;
    COLORREF txt = COL_WHITE;

    if (!enabled) {
        fill = MAKE_ARGB(255, 0x16, 0x16, 0x16);
        border = MAKE_ARGB(255, 0x22, 0x22, 0x22);
        txt = COL_TEXT_MUTED;
    } else if (primary) {
        /* 主按钮: 纯白背景 + 纯黑粗体字 */
        fill = prs ? MAKE_ARGB(255, 0xCC, 0xCC, 0xCC)
                   : (hov ? MAKE_ARGB(255, 0xE6, 0xE6, 0xE6) : MAKE_ARGB(255, 0xFF, 0xFF, 0xFF));
        txt = COL_BLACK;
    } else {
        /* 次按钮: 深黑背景 + 细白灰边框 */
        fill = prs ? MAKE_ARGB(255, 0x14, 0x14, 0x14)
                   : (hov ? MAKE_ARGB(255, 0x1D, 0x1D, 0x1D) : MAKE_ARGB(255, 0x0F, 0x0F, 0x0F));
        border = hov ? MAKE_ARGB(255, 0x4A, 0x4A, 0x4A) : MAKE_ARGB(255, 0x2B, 0x2B, 0x2B);
        txt = COL_WHITE;
    }

    fill_round_rect(g, rc, S(7), fill, border);
    draw_text_u8(hdc, g_app.f_body_bold, txt, rc, text, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

static void draw_checkbox(HDC hdc, GpGraphics *g, RECT rc, const char *label, bool checked) {
    int box = S(17);
    int by = rc.top + ((rc.bottom - rc.top) - box) / 2;
    RECT brc = {rc.left, by, rc.left + box, by + box};
    fill_round_rect(g, brc, S(4),
                    checked ? MAKE_ARGB(255, 0xFF, 0xFF, 0xFF) : MAKE_ARGB(255, 0x06, 0x06, 0x06),
                    checked ? MAKE_ARGB(255, 0xFF, 0xFF, 0xFF) : MAKE_ARGB(255, 0x3D, 0x3D, 0x3D));
    if (checked) {
        draw_icon_check(g, (float)(brc.left + box / 2), (float)(brc.top + box / 2), (float)S(10), MAKE_ARGB(255, 0x00, 0x00, 0x00));
    }
    RECT trc = {rc.left + box + S(8), rc.top, rc.right + S(140), rc.bottom};
    draw_text_u8(hdc, g_app.f_small, COL_TEXT_SEC, trc, label, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
}

static void draw_banner(HDC hdc, GpGraphics *g, RECT rc, const char *msg, bool is_err) {
    /* 黑白高对比横幅: 成功为亮白边框黑底，错误为实心灰白警示 */
    ARGB fill = is_err ? MAKE_ARGB(255, 0x16, 0x16, 0x16) : MAKE_ARGB(255, 0x14, 0x14, 0x14);
    ARGB bdr  = is_err ? MAKE_ARGB(255, 0x66, 0x66, 0x66) : MAKE_ARGB(255, 0xFF, 0xFF, 0xFF);
    COLORREF tc = is_err ? RGB(0xD4, 0xD4, 0xD4) : COL_WHITE;
    fill_round_rect(g, rc, S(6), fill, bdr);
    draw_text_u8(hdc, g_app.f_small, tc, rc, msg, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

/* ---------------- 双缓冲绘制 ---------------- */

static void paint_window(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC hdc_win = BeginPaint(hwnd, &ps);

    RECT cl;
    GetClientRect(hwnd, &cl);
    int W = cl.right - cl.left;
    int H = cl.bottom - cl.top;
    if (W <= 0 || H <= 0) {
        EndPaint(hwnd, &ps);
        return;
    }

    HDC memdc = CreateCompatibleDC(hdc_win);
    HBITMAP bmp = CreateCompatibleBitmap(hdc_win, W, H);
    HBITMAP old_bmp = (HBITMAP)SelectObject(memdc, bmp);

    /* 纯黑背景 */
    HBRUSH bg_br = CreateSolidBrush(COL_BG);
    FillRect(memdc, &cl, bg_br);
    DeleteObject(bg_br);

    GpGraphics *g = NULL;
    GdipCreateFromHDC(memdc, &g);
    GdipSetSmoothingMode(g, 4);
    GdipSetInterpolationMode(g, 7);

    int top_h = S(38);
    int sb_w = S(196);

    /* ===== 1. 顶部栏 ===== */
    {
        GpPen *divp = NULL;
        GdipCreatePen1(MAKE_ARGB(255, 0x1E, 0x1E, 0x1E), 1.0f, 2, &divp);
        if (divp) {
            GdipDrawLine(g, divp, 0, (REAL)(top_h - 1), (REAL)W, (REAL)(top_h - 1));
            GdipDeletePen(divp);
        }

        if (g_app.active_view == 0) {
            GpSolidBrush *dot = NULL;
            GdipCreateSolidFill(MAKE_ARGB(255, 0xFF, 0xFF, 0xFF), &dot);
            if (dot) {
                GdipFillEllipse(g, dot, (REAL)S(16), (REAL)(top_h / 2 - S(3)), (REAL)S(6), (REAL)S(6));
                GdipDeleteBrush(dot);
            }
            draw_text_u8(memdc, g_app.f_small_bold, COL_WHITE, (RECT){S(28), 0, S(160), top_h},
                         "STARLINE", DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        } else {
            const char *titles[3] = {"主页", "账号", "注入"};
            draw_text_u8(memdc, g_app.f_small_bold, COL_TEXT_SEC,
                         (RECT){sb_w + S(24), 0, sb_w + S(200), top_h},
                         titles[g_app.sidebar_tab], DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }

        /* 窗口控制按钮 */
        for (int i = 0; i < g_app.hit_count; i++) {
            int id = g_app.hits[i].id;
            if (id != HIT_WIN_MIN && id != HIT_WIN_MAX && id != HIT_WIN_CLOSE) continue;
            RECT rc = g_app.hits[i].rc;
            bool hov = (g_app.hover_id == id);
            bool prs = (g_app.press_id == id);
            ARGB fill = 0;
            ARGB ic = (hov || prs) ? MAKE_ARGB(255, 0xFF, 0xFF, 0xFF) : MAKE_ARGB(255, 0x8A, 0x8A, 0x8A);

            if (id == HIT_WIN_CLOSE && (hov || prs)) {
                fill = prs ? MAKE_ARGB(255, 0xCC, 0xCC, 0xCC) : MAKE_ARGB(255, 0xFF, 0xFF, 0xFF);
                ic = MAKE_ARGB(255, 0x00, 0x00, 0x00);
            } else if (prs) {
                fill = MAKE_ARGB(255, 0x26, 0x26, 0x26);
            } else if (hov) {
                fill = MAKE_ARGB(255, 0x18, 0x18, 0x18);
            }
            if (fill) fill_round_rect(g, rc, S(5), fill, 0);

            GpPen *pen = NULL;
            GdipCreatePen1(ic, 1.3f, 2, &pen);
            if (pen) {
                float cx = (rc.left + rc.right) * 0.5f;
                float cy = (rc.top + rc.bottom) * 0.5f;
                float d = (float)S(5);
                if (id == HIT_WIN_MIN) {
                    GdipDrawLine(g, pen, cx - d, cy, cx + d, cy);
                } else if (id == HIT_WIN_MAX) {
                    GdipDrawRectangle(g, pen, cx - d, cy - d, d * 2.0f, d * 2.0f);
                } else {
                    GdipDrawLine(g, pen, cx - d, cy - d, cx + d, cy + d);
                    GdipDrawLine(g, pen, cx + d, cy - d, cx - d, cy + d);
                }
                GdipDeletePen(pen);
            }
        }
    }

    if (g_app.active_view == 0) {
        /* ===== 视图 0: 居中登录与注册 ===== */
        RECT cr = g_app.rc_card_main;
        fill_round_rect(g, cr, S(10), MAKE_ARGB(255, 0x0B, 0x0B, 0x0B), MAKE_ARGB(255, 0x24, 0x24, 0x24));

        int px = cr.left + S(28);
        int iw = (cr.right - cr.left) - S(56);
        int y = cr.top + S(24);

        GpSolidBrush *dot = NULL;
        GdipCreateSolidFill(MAKE_ARGB(255, 0xFF, 0xFF, 0xFF), &dot);
        if (dot) {
            GdipFillEllipse(g, dot, (REAL)((cr.left + cr.right) / 2 - S(48)), (REAL)(y + S(10)), (REAL)S(8), (REAL)S(8));
            GdipDeleteBrush(dot);
        }
        draw_text_u8(memdc, g_app.f_brand, COL_WHITE, (RECT){cr.left + S(12), y, cr.right, y + S(28)},
                     "STARLINE", DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        y = cr.top + S(68);
        int tab_h = S(34);
        fill_round_rect(g, (RECT){px, y, px + iw, y + tab_h}, S(7), MAKE_ARGB(255, 0x05, 0x05, 0x05), MAKE_ARGB(255, 0x22, 0x22, 0x22));
        RECT tl = {px + S(2), y + S(2), px + iw / 2 - S(2), y + tab_h - S(2)};
        RECT tr = {px + iw / 2 + S(2), y + S(2), px + iw - S(2), y + tab_h - S(2)};
        if (g_app.auth_tab == 0) fill_round_rect(g, tl, S(5), MAKE_ARGB(255, 0xFF, 0xFF, 0xFF), 0);
        else fill_round_rect(g, tr, S(5), MAKE_ARGB(255, 0xFF, 0xFF, 0xFF), 0);

        draw_text_u8(memdc, g_app.auth_tab == 0 ? g_app.f_body_bold : g_app.f_body,
                     g_app.auth_tab == 0 ? COL_BLACK : COL_TEXT_SEC, tl, "登录", DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        draw_text_u8(memdc, g_app.auth_tab == 1 ? g_app.f_body_bold : g_app.f_body,
                     g_app.auth_tab == 1 ? COL_BLACK : COL_TEXT_SEC, tr, "注册", DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        y += tab_h + S(18);
        if (g_app.auth_msg[0]) {
            draw_banner(memdc, g, (RECT){px, y, px + iw, y + S(30)}, g_app.auth_msg, g_app.auth_msg_err);
        }

        for (int i = 0; i < g_app.hit_count; i++) {
            if (g_app.hits[i].id == HIT_AUTH_REMEMBER) {
                draw_checkbox(memdc, g, g_app.hits[i].rc, "保存凭据", g_app.remember_token);
            } else if (g_app.hits[i].id == HIT_AUTH_SUBMIT) {
                const char *lbl = g_app.busy_auth ? "处理中..." : (g_app.auth_tab == 0 ? "登录" : "注册");
                draw_button(memdc, g, g_app.hits[i].rc, lbl, true, !g_app.busy_auth, HIT_AUTH_SUBMIT);
            }
        }

        char st_line[128];
        snprintf(st_line, sizeof(st_line), "154.12.90.5:8080  |  %s", g_app.hs.status[0] ? g_app.hs.status : "连接中");
        draw_text_u8(memdc, g_app.f_small, COL_TEXT_MUTED,
                     (RECT){cr.left, cr.bottom - S(32), cr.right, cr.bottom - S(10)},
                     st_line, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        /* 登录/注册输入框边框 */
        HWND focused = GetFocus();
        for (int i = 0; i < 5; i++) {
            RECT r = g_app.rc_inputs[i];
            if (r.right <= r.left) continue;
            bool is_foc = (g_app.input_hwnds[i] == focused);
            fill_round_rect(g, r, S(7), MAKE_ARGB(255, 0x06, 0x06, 0x06),
                            is_foc ? MAKE_ARGB(255, 0xFF, 0xFF, 0xFF) : MAKE_ARGB(255, 0x26, 0x26, 0x26));
        }
    } else {
        /* ===== 视图 1: 左侧边栏 + 可滚动主内容区 ===== */
        RECT sb = g_app.rc_sidebar;
        HBRUSH sb_br = CreateSolidBrush(COL_SIDEBAR);
        FillRect(memdc, &sb, sb_br);
        DeleteObject(sb_br);

        GpPen *sp = NULL;
        GdipCreatePen1(MAKE_ARGB(255, 0x1E, 0x1E, 0x1E), 1.0f, 2, &sp);
        if (sp) {
            GdipDrawLine(g, sp, (REAL)(sb.right - 1), (REAL)sb.top, (REAL)(sb.right - 1), (REAL)sb.bottom);
            GdipDrawLine(g, sp, (REAL)S(14), (REAL)(top_h + S(52)), (REAL)(sb.right - S(14)), (REAL)(top_h + S(52)));
            GdipDrawLine(g, sp, (REAL)S(14), (REAL)(H - S(76)), (REAL)(sb.right - S(14)), (REAL)(H - S(76)));
            GdipDeletePen(sp);
        }

        /* 侧边栏品牌 */
        GpSolidBrush *dot = NULL;
        GdipCreateSolidFill(MAKE_ARGB(255, 0xFF, 0xFF, 0xFF), &dot);
        if (dot) {
            GdipFillEllipse(g, dot, (REAL)S(18), (REAL)(top_h + S(22)), (REAL)S(8), (REAL)S(8));
            GdipDeleteBrush(dot);
        }
        draw_text_u8(memdc, g_app.f_title, COL_WHITE, (RECT){S(33), top_h + S(12), S(128), top_h + S(40)},
                     "STARLINE", DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        char vtag[40];
        snprintf(vtag, sizeof(vtag), "v%s", g_app.hs.dll_version[0] ? g_app.hs.dll_version : "1.0.8");
        draw_text_u8(memdc, g_app.f_small, COL_TEXT_MUTED, (RECT){S(112), top_h + S(14), sb.right - S(10), top_h + S(40)},
                     vtag, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        /* 导航条目 */
        const char *nav_labels[3] = {"主页", "账号", "注入"};
        int nav_ids[3] = {HIT_NAV_HOME, HIT_NAV_ACCOUNT, HIT_NAV_INJECT};
        for (int idx = 0; idx < 3; idx++) {
            for (int i = 0; i < g_app.hit_count; i++) {
                if (g_app.hits[i].id != nav_ids[idx]) continue;
                RECT rc = g_app.hits[i].rc;
                bool active = (g_app.sidebar_tab == idx);
                bool hov = (g_app.hover_id == nav_ids[idx]);
                if (active) fill_round_rect(g, rc, S(7), MAKE_ARGB(255, 0x16, 0x16, 0x16), MAKE_ARGB(255, 0x2A, 0x2A, 0x2A));
                else if (hov) fill_round_rect(g, rc, S(7), MAKE_ARGB(255, 0x10, 0x10, 0x10), 0);

                ARGB ic = active ? MAKE_ARGB(255, 0xFF, 0xFF, 0xFF)
                                 : (hov ? MAKE_ARGB(255, 0xD4, 0xD4, 0xD4) : MAKE_ARGB(255, 0x73, 0x73, 0x73));
                float icx = (float)(rc.left + S(22));
                float icy = (float)((rc.top + rc.bottom) / 2);
                if (idx == 0) draw_icon_home(g, icx, icy, (float)S(14), ic);
                else if (idx == 1) draw_icon_user(g, icx, icy, (float)S(14), ic);
                else draw_icon_bolt(g, icx, icy, (float)S(14), ic);

                draw_text_u8(memdc, active ? g_app.f_body_bold : g_app.f_body,
                             active ? COL_WHITE : (hov ? COL_WHITE : COL_TEXT_SEC),
                             (RECT){rc.left + S(40), rc.top, rc.right - S(8), rc.bottom},
                             nav_labels[idx], DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            }
        }

        /* 纯白滑动指示条 */
        fill_round_rect(g, (RECT){S(12), (int)g_app.nav_ind_y, S(15), (int)g_app.nav_ind_y + S(20)},
                        S(2), MAKE_ARGB(255, 0xFF, 0xFF, 0xFF), 0);

        /* 侧边栏底部 */
        draw_text_u8(memdc, g_app.f_small, COL_TEXT_MUTED,
                     (RECT){S(16), H - S(70), sb.right - S(12), H - S(52)},
                     "154.12.90.5:8080", DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        for (int i = 0; i < g_app.hit_count; i++) {
            if (g_app.hits[i].id == HIT_LOGOUT) {
                draw_button(memdc, g, g_app.hits[i].rc, "退出登录", false, true, HIT_LOGOUT);
            }
        }

        /* ===== 右侧可滚动视口 (GDI + GDI+ 双重裁切防止越界) ===== */
        RECT vp = g_app.rc_viewport;
        int saved_dc = SaveDC(memdc);
        IntersectClipRect(memdc, vp.left, vp.top, vp.right, vp.bottom);
        GdipSetClipRectI(g, vp.left, vp.top, vp.right - vp.left, vp.bottom - vp.top, 0);

        int sy = (int)(g_app.scroll_y + 0.5f);
        int rx = sb.right + S(24);
        int rw = W - sb.right - S(52);
        int ry = top_h + S(20) - sy;

        if (g_app.sidebar_tab == 0) {
            /* 1. 顶部偏上: 头像 + 用户名 + 剩余时长 */
            int c1_h = S(196);
            RECT c1 = {rx, ry, rx + rw, ry + c1_h};
            fill_round_rect(g, c1, S(10), MAKE_ARGB(255, 0x0B, 0x0B, 0x0B), MAKE_ARGB(255, 0x22, 0x22, 0x22));

            int av_sz = S(68);
            int av_x = rx + (rw - av_sz) / 2;
            int av_y = ry + S(22);
            if (g_app.avatar_bmp) {
                /* 向内裁切 3px 去除服务端默认彩色边框，由纯白圆环包裹 */
                GpPath *clip = make_round_rect_path((REAL)av_x, (REAL)av_y, (REAL)av_sz, (REAL)av_sz, (REAL)(av_sz / 2));
                if (clip) {
                    GdipSetClipPath(g, clip, 1 /* CombineModeIntersect */);
                    GdipDrawImageRectI(g, (GpImage *)g_app.avatar_bmp, av_x - S(3), av_y - S(3), av_sz + S(6), av_sz + S(6));
                    GdipSetClipRectI(g, vp.left, vp.top, vp.right - vp.left, vp.bottom - vp.top, 0);
                    GdipDeletePath(clip);
                }
            } else {
                GpSolidBrush *ab = NULL;
                GdipCreateSolidFill(MAKE_ARGB(255, 0x14, 0x14, 0x14), &ab);
                if (ab) {
                    GdipFillEllipse(g, ab, (REAL)av_x, (REAL)av_y, (REAL)av_sz, (REAL)av_sz);
                    GdipDeleteBrush(ab);
                }
                char init_s[2] = { (char)(g_app.username[0] ? toupper((unsigned char)g_app.username[0]) : 'S'), '\0' };
                draw_text_u8(memdc, g_app.f_avatar, COL_WHITE, (RECT){av_x, av_y, av_x + av_sz, av_y + av_sz},
                             init_s, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }
            GpPen *ring = NULL;
            GdipCreatePen1(MAKE_ARGB(255, 0xFF, 0xFF, 0xFF), 1.8f, 2, &ring);
            if (ring) {
                GdipDrawEllipse(g, ring, (REAL)av_x, (REAL)av_y, (REAL)av_sz, (REAL)av_sz);
                GdipDeletePen(ring);
            }

            char user_title[128];
            snprintf(user_title, sizeof(user_title), "%s  ·  %s", g_app.username, g_app.role);
            draw_text_u8(memdc, g_app.f_title, COL_WHITE,
                         (RECT){rx, av_y + av_sz + S(12), rx + rw, av_y + av_sz + S(40)},
                         user_title, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            /* 剩余时长条 */
            char rem_full[160];
            if (g_app.expires_at[0]) {
                snprintf(rem_full, sizeof(rem_full), "剩余时长  %s   |   到期  %s", g_app.remaining_text, g_app.expires_at);
            } else {
                snprintf(rem_full, sizeof(rem_full), "剩余时长  %s", g_app.remaining_text[0] ? g_app.remaining_text : "未激活");
            }
            int pill_w = rw - S(48);
            if (pill_w > S(440)) pill_w = S(440);
            int pill_h = S(32);
            RECT prc = {rx + (rw - pill_w) / 2, av_y + av_sz + S(48), rx + (rw + pill_w) / 2, av_y + av_sz + S(48) + pill_h};
            fill_round_rect(g, prc, S(6), MAKE_ARGB(255, 0x05, 0x05, 0x05),
                            g_app.sub_active ? MAKE_ARGB(255, 0x33, 0x33, 0x33) : MAKE_ARGB(255, 0x22, 0x22, 0x22));
            draw_text_u8(memdc, g_app.f_small_bold, g_app.sub_active ? COL_WHITE : COL_TEXT_MUTED, prc,
                         rem_full, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            /* 2. 中间: 支持版本 */
            int c2_y = ry + c1_h + S(14);
            int c2_h = S(126);
            RECT c2 = {rx, c2_y, rx + rw, c2_y + c2_h};
            fill_round_rect(g, c2, S(10), MAKE_ARGB(255, 0x0B, 0x0B, 0x0B), MAKE_ARGB(255, 0x22, 0x22, 0x22));
            fill_round_rect(g, (RECT){rx + S(18), c2_y + S(17), rx + S(21), c2_y + S(31)}, S(1), MAKE_ARGB(255, 0xFF, 0xFF, 0xFF), 0);
            draw_text_u8(memdc, g_app.f_sec, COL_WHITE, (RECT){rx + S(28), c2_y + S(12), rx + rw - S(18), c2_y + S(36)},
                         "支持版本", DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            int vcount = g_app.hs.version_count;
            const char *def_vers[6] = {
                "Minecraft 1.8.9 Vanilla", "Minecraft 1.8.9 Forge", "Minecraft 1.8.9 OptiFine",
                "Lunar Client 1.8.9", "Badlion Client 1.8.9", "Feather Client 1.8.9"
            };
            if (vcount <= 0) vcount = 6;
            int cols = 3, gap = S(8);
            int cell_w = (rw - S(36) - gap * (cols - 1)) / cols;
            int cell_h = S(30);
            for (int vi = 0; vi < vcount && vi < 6; vi++) {
                int r = vi / cols, c = vi % cols;
                int vx = rx + S(18) + c * (cell_w + gap);
                int vy = c2_y + S(44) + r * (cell_h + gap);
                RECT vrc = {vx, vy, vx + cell_w, vy + cell_h};
                fill_round_rect(g, vrc, S(6), MAKE_ARGB(255, 0x11, 0x11, 0x11), MAKE_ARGB(255, 0x26, 0x26, 0x26));
                GpSolidBrush *vd = NULL;
                GdipCreateSolidFill(MAKE_ARGB(255, 0xFF, 0xFF, 0xFF), &vd);
                if (vd) {
                    GdipFillEllipse(g, vd, (REAL)(vx + S(10)), (REAL)(vy + (cell_h - S(4)) / 2), (REAL)S(4), (REAL)S(4));
                    GdipDeleteBrush(vd);
                }
                const char *vname = g_app.hs.version_count > 0 ? g_app.hs.versions[vi] : def_vers[vi];
                draw_text_u8(memdc, g_app.f_small, COL_WHITE, (RECT){vx + S(20), vy, vx + cell_w - S(6), vy + cell_h},
                             vname, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            }

            /* 3. 最下面: 更新日志 (自动扩展完整高度，支持自由滚动) */
            int c3_y = c2_y + c2_h + S(14);
            int c3_h = g_app.cached_changelog_h > S(100) ? g_app.cached_changelog_h : S(120);
            RECT c3 = {rx, c3_y, rx + rw, c3_y + c3_h};
            fill_round_rect(g, c3, S(10), MAKE_ARGB(255, 0x0B, 0x0B, 0x0B), MAKE_ARGB(255, 0x22, 0x22, 0x22));
            fill_round_rect(g, (RECT){rx + S(18), c3_y + S(17), rx + S(21), c3_y + S(31)}, S(1), MAKE_ARGB(255, 0xFF, 0xFF, 0xFF), 0);
            draw_text_u8(memdc, g_app.f_sec, COL_WHITE, (RECT){rx + S(28), c3_y + S(12), rx + rw - S(18), c3_y + S(36)},
                         "更新日志", DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            const char *cl_txt = g_app.hs.changelog[0] ? g_app.hs.changelog
                : "v1.0.8\n- Backtrack 服务端位置碰撞箱渲染与动画开关\n- BedWars 己方床位白名单保护\n- IRC 与心跳同步合并，按游戏名称匹配同步";
            draw_text_u8(memdc, g_app.f_body, COL_TEXT_SEC,
                         (RECT){rx + S(20), c3_y + S(44), rx + rw - S(20), c3_y + c3_h - S(14)},
                         cl_txt, DT_LEFT | DT_TOP | DT_WORDBREAK);
        } else if (g_app.sidebar_tab == 1) {
            /* ===== 账号页: 卡密激活 + 密码更改 (带清晰字段标签 + 完整滚动) ===== */
            int c1_h = g_app.card_msg[0] ? S(162) : S(126);
            RECT c1 = {rx, ry, rx + rw, ry + c1_h};
            fill_round_rect(g, c1, S(10), MAKE_ARGB(255, 0x0B, 0x0B, 0x0B), MAKE_ARGB(255, 0x22, 0x22, 0x22));
            fill_round_rect(g, (RECT){rx + S(20), ry + S(19), rx + S(23), ry + S(33)}, S(1), MAKE_ARGB(255, 0xFF, 0xFF, 0xFF), 0);
            draw_text_u8(memdc, g_app.f_sec, COL_WHITE, (RECT){rx + S(30), ry + S(14), rx + rw - S(20), ry + S(38)},
                         "卡密激活", DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            int cy = ry + S(48);
            if (g_app.card_msg[0]) {
                draw_banner(memdc, g, (RECT){rx + S(20), cy, rx + rw - S(20), cy + S(30)}, g_app.card_msg, g_app.card_msg_err);
                cy += S(36);
            }
            draw_text_u8(memdc, g_app.f_small, COL_TEXT_MUTED, (RECT){rx + S(20), cy, rx + rw - S(20), cy + S(18)},
                         "卡密", DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            int c2_y = ry + c1_h + S(16);
            int c2_h = g_app.pwd_msg[0] ? S(368) : S(332);
            RECT c2 = {rx, c2_y, rx + rw, c2_y + c2_h};
            fill_round_rect(g, c2, S(10), MAKE_ARGB(255, 0x0B, 0x0B, 0x0B), MAKE_ARGB(255, 0x22, 0x22, 0x22));
            fill_round_rect(g, (RECT){rx + S(20), c2_y + S(19), rx + S(23), c2_y + S(33)}, S(1), MAKE_ARGB(255, 0xFF, 0xFF, 0xFF), 0);
            draw_text_u8(memdc, g_app.f_sec, COL_WHITE, (RECT){rx + S(30), c2_y + S(14), rx + rw - S(20), c2_y + S(38)},
                         "密码更改", DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            int py = c2_y + S(48);
            if (g_app.pwd_msg[0]) {
                draw_banner(memdc, g, (RECT){rx + S(20), py, rx + rw - S(20), py + S(30)}, g_app.pwd_msg, g_app.pwd_msg_err);
                py += S(36);
            }
            draw_text_u8(memdc, g_app.f_small, COL_TEXT_MUTED, (RECT){rx + S(20), py, rx + rw - S(20), py + S(18)},
                         "原密码", DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            py += S(18) + S(38) + S(12);
            draw_text_u8(memdc, g_app.f_small, COL_TEXT_MUTED, (RECT){rx + S(20), py, rx + rw - S(20), py + S(18)},
                         "新密码", DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            py += S(18) + S(38) + S(12);
            draw_text_u8(memdc, g_app.f_small, COL_TEXT_MUTED, (RECT){rx + S(20), py, rx + rw - S(20), py + S(18)},
                         "确认新密码", DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            for (int i = 0; i < g_app.hit_count; i++) {
                if (g_app.hits[i].id == HIT_CARD_ACTIVATE) {
                    draw_button(memdc, g, g_app.hits[i].rc, g_app.busy_card ? "处理中" : "激活", true, !g_app.busy_card, HIT_CARD_ACTIVATE);
                } else if (g_app.hits[i].id == HIT_PWD_SAVE) {
                    draw_button(memdc, g, g_app.hits[i].rc, g_app.busy_pwd ? "处理中" : "保存密码", true, !g_app.busy_pwd, HIT_PWD_SAVE);
                }
            }
        } else if (g_app.sidebar_tab == 2) {
            /* ===== 注入页 ===== */
            int c1_h = S(86);
            RECT c1 = {rx, ry, rx + rw, ry + c1_h};
            fill_round_rect(g, c1, S(10), MAKE_ARGB(255, 0x0B, 0x0B, 0x0B), MAKE_ARGB(255, 0x22, 0x22, 0x22));
            fill_round_rect(g, (RECT){rx + S(20), ry + S(17), rx + S(23), ry + S(31)}, S(1), MAKE_ARGB(255, 0xFF, 0xFF, 0xFF), 0);
            draw_text_u8(memdc, g_app.f_sec, COL_WHITE, (RECT){rx + S(30), ry + S(12), rx + rw - S(20), ry + S(36)},
                         "目标进程", DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            bool found = (g_app.game_pid != 0);
            GpSolidBrush *sd = NULL;
            GdipCreateSolidFill(found ? MAKE_ARGB(255, 0xFF, 0xFF, 0xFF) : MAKE_ARGB(255, 0x44, 0x44, 0x44), &sd);
            if (sd) {
                GdipFillEllipse(g, sd, (REAL)(rx + S(20)), (REAL)(ry + S(53)), (REAL)S(9), (REAL)S(9));
                GdipDeleteBrush(sd);
            }
            char proc_line[192];
            if (found) snprintf(proc_line, sizeof(proc_line), "%s (PID: %lu)", g_app.game_name, (unsigned long)g_app.game_pid);
            else strncpy_s(proc_line, sizeof(proc_line), "等待游戏进程启动", _TRUNCATE);
            draw_text_u8(memdc, g_app.f_body, found ? COL_WHITE : COL_TEXT_SEC,
                         (RECT){rx + S(36), ry + S(44), rx + rw - S(20), ry + S(70)},
                         proc_line, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            int c2_y = ry + c1_h + S(14);
            int c2_h = S(160);
            RECT c2 = {rx, c2_y, rx + rw, c2_y + c2_h};
            fill_round_rect(g, c2, S(10), MAKE_ARGB(255, 0x0B, 0x0B, 0x0B), MAKE_ARGB(255, 0x22, 0x22, 0x22));

            /* 纯白进度条 */
            RECT pb = {rx + S(20), c2_y + S(56), rx + rw - S(20), c2_y + S(62)};
            fill_round_rect(g, pb, S(3), MAKE_ARGB(255, 0x1C, 0x1C, 0x1C), 0);
            int fill_w = (int)((pb.right - pb.left) * (g_app.anim_progress / 100.0f));
            if (fill_w > 0) {
                fill_round_rect(g, (RECT){pb.left, pb.top, pb.left + fill_w, pb.bottom}, S(3), MAKE_ARGB(255, 0xFF, 0xFF, 0xFF), 0);
            }
            draw_text_u8(memdc, g_app.f_small, COL_TEXT_SEC,
                         (RECT){rx + S(20), c2_y + S(70), rx + rw - S(80), c2_y + S(92)},
                         g_app.inject_status[0] ? g_app.inject_status : "就绪", DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            char pct[16];
            snprintf(pct, sizeof(pct), "%d%%", (int)(g_app.anim_progress + 0.5f));
            draw_text_u8(memdc, g_app.f_body_bold, COL_WHITE,
                         (RECT){rx + rw - S(70), c2_y + S(70), rx + rw - S(20), c2_y + S(92)},
                         pct, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

            for (int i = 0; i < g_app.hit_count; i++) {
                if (g_app.hits[i].id == HIT_AUTO_INJECT) {
                    draw_checkbox(memdc, g, g_app.hits[i].rc, "检测到游戏进程时自动注入", g_app.auto_inject);
                } else if (g_app.hits[i].id == HIT_DO_INJECT) {
                    const char *bt = g_app.is_injecting ? "正在注入..." : (found ? "开始注入" : "等待游戏启动");
                    draw_button(memdc, g, g_app.hits[i].rc, bt, true, found && !g_app.is_injecting, HIT_DO_INJECT);
                }
            }

            int c3_y = c2_y + c2_h + S(14);
            int c3_h = g_app.content_height - (c3_y - (top_h - sy)) - S(24);
            if (c3_h < S(160)) c3_h = S(160);
            RECT c3 = {rx, c3_y, rx + rw, c3_y + c3_h};
            fill_round_rect(g, c3, S(10), MAKE_ARGB(255, 0x0B, 0x0B, 0x0B), MAKE_ARGB(255, 0x22, 0x22, 0x22));
            draw_text_u8(memdc, g_app.f_small, COL_TEXT_MUTED, (RECT){rx + S(16), c3_y + S(10), rx + rw - S(16), c3_y + S(30)},
                         "日志", DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            fill_round_rect(g, (RECT){rx + S(14), c3_y + S(34), rx + rw - S(14), c3_y + c3_h - S(12)},
                            S(6), MAKE_ARGB(255, 0x04, 0x04, 0x04), MAKE_ARGB(255, 0x1E, 0x1E, 0x1E));
        }

        /* 滚动视口内的输入框圆角边框 */
        HWND focused = GetFocus();
        for (int i = 5; i < 9; i++) {
            RECT r = g_app.rc_inputs[i];
            if (r.right <= r.left) continue;
            bool is_foc = (g_app.input_hwnds[i] == focused);
            fill_round_rect(g, r, S(7), MAKE_ARGB(255, 0x06, 0x06, 0x06),
                            is_foc ? MAKE_ARGB(255, 0xFF, 0xFF, 0xFF) : MAKE_ARGB(255, 0x26, 0x26, 0x26));
        }

        GdipResetClip(g);
        RestoreDC(memdc, saved_dc);

        /* 右侧极简黑白滚动条 */
        if (g_app.max_scroll > 0 && g_app.rc_scroll_thumb.bottom > g_app.rc_scroll_thumb.top) {
            ARGB thumb_col = g_app.dragging_scroll
                ? MAKE_ARGB(255, 0xFF, 0xFF, 0xFF)
                : (g_app.hover_id == HIT_SCROLLBAR ? MAKE_ARGB(255, 0x7A, 0x7A, 0x7A) : MAKE_ARGB(255, 0x36, 0x36, 0x36));
            fill_round_rect(g, g_app.rc_scroll_thumb, S(3), thumb_col, 0);
        }
    }

    GdipDeleteGraphics(g);

    BitBlt(hdc_win, 0, 0, W, H, memdc, 0, 0, SRCCOPY);
    SelectObject(memdc, old_bmp);
    DeleteObject(bmp);
    DeleteDC(memdc);
    EndPaint(hwnd, &ps);
}

/* ---------------- EDIT 子类化 (支持滚轮透传、Enter 提交与 Tab 切换) ---------------- */

static LRESULT CALLBACK edit_subclass_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                           UINT_PTR uid, DWORD_PTR ref) {
    (void)uid;
    (void)ref;
    if (msg == WM_MOUSEWHEEL && hwnd != g_app.ed_log) {
        return SendMessageW(g_app.hwnd, WM_MOUSEWHEEL, wp, lp);
    }
    if (msg == WM_KEYDOWN && wp == VK_RETURN) {
        if (g_app.active_view == 0) {
            if (g_app.auth_tab == 0) start_login(false);
            else start_register();
        } else if (g_app.sidebar_tab == 1) {
            if (hwnd == g_app.ed_card_key) start_card_activate();
            else start_pwd_change();
        }
        return 0;
    }
    if (msg == WM_KEYDOWN && wp == VK_TAB) {
        HWND next = GetNextDlgTabItem(g_app.hwnd, hwnd, (GetKeyState(VK_SHIFT) & 0x8000) != 0);
        if (next) SetFocus(next);
        return 0;
    }
    if (msg == WM_SETFOCUS || msg == WM_KILLFOCUS) {
        InvalidateRect(g_app.hwnd, NULL, FALSE);
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

static HWND make_edit(HWND parent, int id, const wchar_t *placeholder, bool password) {
    DWORD style = WS_CHILD | WS_TABSTOP | ES_AUTOHSCROLL | (password ? ES_PASSWORD : 0);
    HWND h = CreateWindowExW(0, L"EDIT", L"", style, 0, 0, 100, 20,
                             parent, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    SendMessageW(h, WM_SETFONT, (WPARAM)g_app.f_body, TRUE);
    SendMessageW(h, EM_SETCUEBANNER, TRUE, (LPARAM)placeholder);
    SetWindowSubclass(h, edit_subclass_proc, 1, 0);
    return h;
}

static void create_fonts(void) {
    g_app.f_brand      = CreateFontW(-S(20), 0, 0, 0, FW_BOLD,     0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    g_app.f_title      = CreateFontW(-S(18), 0, 0, 0, FW_BOLD,     0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
    g_app.f_sec        = CreateFontW(-S(14), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
    g_app.f_body       = CreateFontW(-S(13), 0, 0, 0, FW_NORMAL,   0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
    g_app.f_body_bold  = CreateFontW(-S(13), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
    g_app.f_small      = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL,   0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
    g_app.f_small_bold = CreateFontW(-S(12), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
    g_app.f_mono       = CreateFontW(-S(11), 0, 0, 0, FW_NORMAL,   0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Consolas");
    g_app.f_avatar     = CreateFontW(-S(28), 0, 0, 0, FW_BOLD,     0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
}

static void apply_win11_round_corners(HWND hwnd) {
    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    DWORD corner = 2; /* DWMWCP_ROUND */
    DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner, sizeof(corner));
    COLORREF bdr = RGB(0x28, 0x28, 0x28);
    DwmSetWindowAttribute(hwnd, 34 /* DWMWA_BORDER_COLOR */, &bdr, sizeof(bdr));
}

/* ---------------- 窗口过程 ---------------- */

static LRESULT CALLBACK main_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            g_app.hwnd = hwnd;
            g_app.dpi = GetDpiForWindow(hwnd);
            if (!g_app.dpi) g_app.dpi = 96;
            g_app.remember_token = true;
            strncpy_s(g_app.hs.status, sizeof(g_app.hs.status), "连接中", _TRUNCATE);
            strncpy_s(g_app.hs.dll_version, sizeof(g_app.hs.dll_version), "1.0.8", _TRUNCATE);
            strncpy_s(g_app.inject_status, sizeof(g_app.inject_status), "就绪", _TRUNCATE);

            create_fonts();
            g_app.br_input = CreateSolidBrush(COL_INPUT);
            g_app.br_log   = CreateSolidBrush(COL_LOG_BG);

            g_app.ed_login_user   = make_edit(hwnd, ID_EDIT_LOGIN_USER,  L"用户名", false);
            g_app.ed_login_pass   = make_edit(hwnd, ID_EDIT_LOGIN_PASS,  L"密码", true);
            g_app.ed_reg_user     = make_edit(hwnd, ID_EDIT_REG_USER,    L"用户名 (3-16位)", false);
            g_app.ed_reg_pass     = make_edit(hwnd, ID_EDIT_REG_PASS,    L"密码 (6-32位)", true);
            g_app.ed_reg_confirm  = make_edit(hwnd, ID_EDIT_REG_CONFIRM, L"确认密码", true);
            g_app.ed_card_key     = make_edit(hwnd, ID_EDIT_CARD_KEY,    L"输入卡密", false);
            g_app.ed_pwd_old      = make_edit(hwnd, ID_EDIT_PWD_OLD,     L"输入原密码", true);
            g_app.ed_pwd_new      = make_edit(hwnd, ID_EDIT_PWD_NEW,     L"输入新密码 (6-32位)", true);
            g_app.ed_pwd_confirm  = make_edit(hwnd, ID_EDIT_PWD_CONFIRM, L"再次输入新密码", true);

            g_app.ed_log = CreateWindowExW(0, L"EDIT", L"",
                WS_CHILD | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
                0, 0, 100, 100, hwnd, (HMENU)(INT_PTR)ID_EDIT_LOG, GetModuleHandleW(NULL), NULL);
            SendMessageW(g_app.ed_log, WM_SETFONT, (WPARAM)g_app.f_mono, TRUE);

            apply_win11_round_corners(hwnd);
            layout_ui();

            CreateThread(NULL, 0, th_handshake, NULL, 0, NULL);

            char saved_tok[512] = {0};
            if (starline_load_token(saved_tok, sizeof(saved_tok))) {
                char u[64] = {0}, p[64] = {0};
                if (starline_decode_token(saved_tok, u, sizeof(u), p, sizeof(p))) {
                    set_edit_utf8(g_app.ed_login_user, u);
                    set_edit_utf8(g_app.ed_login_pass, p);
                    start_login(true);
                }
            }

            SetTimer(hwnd, TIMER_POLL, 1000, NULL);
            return 0;
        }

        case WM_GETMINMAXINFO: {
            MINMAXINFO *mmi = (MINMAXINFO *)lp;
            mmi->ptMinTrackSize.x = S(780);
            mmi->ptMinTrackSize.y = S(480);
            HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi = { sizeof(mi) };
            if (GetMonitorInfoW(mon, &mi)) {
                mmi->ptMaxPosition.x = mi.rcWork.left - mi.rcMonitor.left;
                mmi->ptMaxPosition.y = mi.rcWork.top - mi.rcMonitor.top;
                mmi->ptMaxSize.x = mi.rcWork.right - mi.rcWork.left;
                mmi->ptMaxSize.y = mi.rcWork.bottom - mi.rcWork.top;
            }
            return 0;
        }

        case WM_NCHITTEST: {
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ScreenToClient(hwnd, &pt);
            RECT cl;
            GetClientRect(hwnd, &cl);
            int border = S(6);

            if (!IsZoomed(hwnd)) {
                bool l = pt.x < border, r = pt.x >= cl.right - border;
                bool t = pt.y < border, b = pt.y >= cl.bottom - border;
                if (t && l) return HTTOPLEFT;
                if (t && r) return HTTOPRIGHT;
                if (b && l) return HTBOTTOMLEFT;
                if (b && r) return HTBOTTOMRIGHT;
                if (l) return HTLEFT;
                if (r) return HTRIGHT;
                if (t) return HTTOP;
                if (b) return HTBOTTOM;
            }

            if (pt.y < S(38) && find_hit(pt.x, pt.y) == HIT_NONE) {
                return HTCAPTION;
            }
            return HTCLIENT;
        }

        case WM_SIZE:
            g_app.is_maximized = (wp == SIZE_MAXIMIZED);
            layout_ui();
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;

        case WM_MOUSEWHEEL: {
            if (g_app.active_view == 1 && g_app.max_scroll > 0) {
                int delta = GET_WHEEL_DELTA_WPARAM(wp);
                float step = (float)S(56) * ((float)delta / 120.0f);
                g_app.scroll_target_y -= step;
                if (g_app.scroll_target_y < 0.0f) g_app.scroll_target_y = 0.0f;
                if (g_app.scroll_target_y > (float)g_app.max_scroll) g_app.scroll_target_y = (float)g_app.max_scroll;
                SetTimer(hwnd, TIMER_ANIM, 16, NULL);
            }
            return 0;
        }

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT:
            paint_window(hwnd);
            return 0;

        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC: {
            HDC hdc = (HDC)wp;
            HWND ctl = (HWND)lp;
            if (ctl == g_app.ed_log) {
                SetTextColor(hdc, COL_TEXT_SEC);
                SetBkColor(hdc, COL_LOG_BG);
                return (LRESULT)g_app.br_log;
            }
            SetTextColor(hdc, COL_WHITE);
            SetBkColor(hdc, COL_INPUT);
            return (LRESULT)g_app.br_input;
        }

        case WM_SETCURSOR: {
            if (LOWORD(lp) == HTCLIENT) {
                POINT pt;
                GetCursorPos(&pt);
                ScreenToClient(hwnd, &pt);
                int hid = find_hit(pt.x, pt.y);
                if (hid != HIT_NONE && hid != HIT_SCROLLBAR) {
                    SetCursor(LoadCursorW(NULL, IDC_HAND));
                    return TRUE;
                }
            }
            return DefWindowProcW(hwnd, msg, wp, lp);
        }

        case WM_MOUSEMOVE: {
            int mx = GET_X_LPARAM(lp);
            int my = GET_Y_LPARAM(lp);

            if (g_app.dragging_scroll && g_app.max_scroll > 0) {
                int track_h = (g_app.rc_viewport.bottom - g_app.rc_viewport.top) - S(20);
                int thumb_h = g_app.rc_scroll_thumb.bottom - g_app.rc_scroll_thumb.top;
                int avail = track_h - thumb_h;
                if (avail > 0) {
                    float dy = (float)(my - g_app.drag_scroll_start_y);
                    g_app.scroll_y = g_app.drag_scroll_start_pos + (dy / (float)avail) * (float)g_app.max_scroll;
                    g_app.scroll_target_y = g_app.scroll_y;
                    clamp_scroll();
                    layout_ui();
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                return 0;
            }

            if (!g_app.tracking_mouse) {
                TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
                TrackMouseEvent(&tme);
                g_app.tracking_mouse = true;
            }
            int hid = find_hit(mx, my);
            if (hid != g_app.hover_id) {
                g_app.hover_id = hid;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }

        case WM_MOUSELEAVE:
            g_app.tracking_mouse = false;
            if (!g_app.dragging_scroll && g_app.hover_id != HIT_NONE) {
                g_app.hover_id = HIT_NONE;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;

        case WM_LBUTTONDOWN: {
            int mx = GET_X_LPARAM(lp);
            int my = GET_Y_LPARAM(lp);
            int hid = find_hit(mx, my);
            g_app.press_id = hid;

            if (hid == HIT_SCROLLBAR) {
                g_app.dragging_scroll = true;
                g_app.drag_scroll_start_y = my;
                g_app.drag_scroll_start_pos = g_app.scroll_y;
                SetCapture(hwnd);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (hid != HIT_NONE) {
                SetCapture(hwnd);
                InvalidateRect(hwnd, NULL, FALSE);
            } else {
                SetFocus(hwnd);
            }
            return 0;
        }

        case WM_LBUTTONUP: {
            if (GetCapture() == hwnd) ReleaseCapture();
            if (g_app.dragging_scroll) {
                g_app.dragging_scroll = false;
                g_app.press_id = HIT_NONE;
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            int hid = find_hit(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            int pressed = g_app.press_id;
            g_app.press_id = HIT_NONE;

            if (hid != HIT_NONE && hid == pressed) {
                switch (hid) {
                    case HIT_WIN_MIN:
                        ShowWindow(hwnd, SW_MINIMIZE);
                        break;
                    case HIT_WIN_MAX:
                        ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
                        break;
                    case HIT_WIN_CLOSE:
                        PostQuitMessage(0);
                        break;
                    case HIT_AUTH_TAB_LOGIN:
                        g_app.auth_tab = 0;
                        g_app.auth_msg[0] = '\0';
                        layout_ui();
                        break;
                    case HIT_AUTH_TAB_REG:
                        g_app.auth_tab = 1;
                        g_app.auth_msg[0] = '\0';
                        layout_ui();
                        break;
                    case HIT_AUTH_REMEMBER:
                        g_app.remember_token = !g_app.remember_token;
                        break;
                    case HIT_AUTH_SUBMIT:
                        if (g_app.auth_tab == 0) start_login(false);
                        else start_register();
                        break;
                    case HIT_NAV_HOME:
                    case HIT_NAV_ACCOUNT:
                    case HIT_NAV_INJECT:
                        g_app.sidebar_tab = (hid == HIT_NAV_HOME) ? 0 : (hid == HIT_NAV_ACCOUNT ? 1 : 2);
                        g_app.scroll_y = g_app.scroll_target_y = 0.0f;
                        layout_ui();
                        SetTimer(hwnd, TIMER_ANIM, 16, NULL);
                        break;
                    case HIT_LOGOUT:
                        g_app.session_token[0] = '\0';
                        g_app.username[0] = '\0';
                        if (g_app.avatar_bmp) {
                            GdipDisposeImage((GpImage *)g_app.avatar_bmp);
                            g_app.avatar_bmp = NULL;
                        }
                        starline_clear_token();
                        g_app.active_view = 0;
                        g_app.sidebar_tab = 0;
                        g_app.scroll_y = g_app.scroll_target_y = 0.0f;
                        g_app.auth_msg[0] = '\0';
                        layout_ui();
                        break;
                    case HIT_CARD_ACTIVATE:
                        start_card_activate();
                        break;
                    case HIT_PWD_SAVE:
                        start_pwd_change();
                        break;
                    case HIT_AUTO_INJECT:
                        g_app.auto_inject = !g_app.auto_inject;
                        break;
                    case HIT_DO_INJECT:
                        start_inject();
                        break;
                }
            }
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }

        case WM_TIMER: {
            if (wp == TIMER_ANIM) {
                bool need_more = false;

                float dy = g_app.nav_ind_target_y - g_app.nav_ind_y;
                if (fabsf(dy) > 0.5f) {
                    g_app.nav_ind_y += dy * 0.28f;
                    need_more = true;
                } else {
                    g_app.nav_ind_y = g_app.nav_ind_target_y;
                }

                float dp = (float)g_app.target_progress - g_app.anim_progress;
                if (fabsf(dp) > 0.5f) {
                    g_app.anim_progress += dp * 0.22f;
                    need_more = true;
                } else {
                    g_app.anim_progress = (float)g_app.target_progress;
                }

                float ds = g_app.scroll_target_y - g_app.scroll_y;
                if (fabsf(ds) > 0.5f) {
                    g_app.scroll_y += ds * 0.30f;
                    layout_ui();
                    need_more = true;
                } else if (g_app.scroll_y != g_app.scroll_target_y) {
                    g_app.scroll_y = g_app.scroll_target_y;
                    layout_ui();
                }

                InvalidateRect(hwnd, NULL, FALSE);
                if (!need_more) KillTimer(hwnd, TIMER_ANIM);
            } else if (wp == TIMER_POLL && g_app.active_view == 1) {
                char pname[128] = {0};
                DWORD pid = starline_native_find_minecraft(pname, sizeof(pname));
                if (pid != g_app.game_pid) {
                    g_app.game_pid = pid;
                    strncpy_s(g_app.game_name, sizeof(g_app.game_name), pname, _TRUNCATE);
                    if (pid != 0) {
                        char lmsg[128];
                        snprintf(lmsg, sizeof(lmsg), "检测到游戏进程 PID: %lu", (unsigned long)pid);
                        append_console_log("进程", lmsg);
                        if (g_app.auto_inject && !g_app.injected && !g_app.is_injecting) {
                            start_inject();
                        }
                    } else {
                        g_app.injected = false;
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                }

                g_app.hb_ticks++;
                if (g_app.hb_ticks >= 30 && g_app.session_token[0]) {
                    g_app.hb_ticks = 0;
                    CreateThread(NULL, 0, th_heartbeat, _strdup(g_app.session_token), 0, NULL);
                }
            }
            return 0;
        }

        case WM_APP_HANDSHAKE_DONE: {
            StarlineHandshakeInfo *info = (StarlineHandshakeInfo *)lp;
            if (info) {
                g_app.hs = *info;
                free(info);
                append_console_log("握手", wp ? "服务器连接正常" : "服务器连接失败");
                layout_ui();
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }

        case WM_APP_AUTH_DONE: {
            StarlineAuthResp *resp = (StarlineAuthResp *)lp;
            g_app.busy_auth = false;
            if (resp) {
                if (resp->ok) {
                    strncpy_s(g_app.session_token, sizeof(g_app.session_token), resp->session_token, _TRUNCATE);
                    strncpy_s(g_app.username, sizeof(g_app.username), resp->username, _TRUNCATE);
                    strncpy_s(g_app.role, sizeof(g_app.role), resp->role, _TRUNCATE);
                    strncpy_s(g_app.expires_at, sizeof(g_app.expires_at), resp->expires_at, _TRUNCATE);
                    refresh_remaining();

                    g_app.active_view = 1;
                    g_app.sidebar_tab = 0;
                    g_app.scroll_y = g_app.scroll_target_y = 0.0f;
                    g_app.auth_msg[0] = '\0';
                    layout_ui();

                    char lmsg[128];
                    snprintf(lmsg, sizeof(lmsg), "登录成功: %s (%s)", g_app.username, g_app.role);
                    append_console_log("登录", lmsg);

                    CreateThread(NULL, 0, th_avatar, _strdup(g_app.username), 0, NULL);
                } else {
                    strncpy_s(g_app.auth_msg, sizeof(g_app.auth_msg), resp->error, _TRUNCATE);
                    g_app.auth_msg_err = true;
                    layout_ui();
                }
                free(resp);
            }
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }

        case WM_APP_AVATAR_DONE: {
            int n = (int)wp;
            unsigned char *png = (unsigned char *)lp;
            if (png && n > 0) {
                HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, (SIZE_T)n);
                if (hg) {
                    void *dst = GlobalLock(hg);
                    if (dst) {
                        memcpy(dst, png, (size_t)n);
                        GlobalUnlock(hg);
                        IStream *stm = NULL;
                        if (SUCCEEDED(CreateStreamOnHGlobal(hg, TRUE, &stm))) {
                            GpBitmap *bmp = NULL;
                            if (GdipCreateBitmapFromStream(stm, &bmp) == 0 && bmp) {
                                if (g_app.avatar_bmp) GdipDisposeImage((GpImage *)g_app.avatar_bmp);
                                g_app.avatar_bmp = bmp;
                            }
                            stm->lpVtbl->Release(stm);
                        } else {
                            GlobalFree(hg);
                        }
                    } else {
                        GlobalFree(hg);
                    }
                }
                free(png);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }

        case WM_APP_REG_DONE: {
            RegThreadResp *resp = (RegThreadResp *)lp;
            g_app.busy_auth = false;
            if (resp) {
                if (resp->ok) {
                    set_edit_utf8(g_app.ed_login_user, resp->user);
                    set_edit_utf8(g_app.ed_login_pass, resp->pass);
                    g_app.auth_tab = 0;
                    strncpy_s(g_app.auth_msg, sizeof(g_app.auth_msg), "注册成功，请登录", _TRUNCATE);
                    g_app.auth_msg_err = false;
                } else {
                    strncpy_s(g_app.auth_msg, sizeof(g_app.auth_msg), resp->err, _TRUNCATE);
                    g_app.auth_msg_err = true;
                }
                free(resp);
                layout_ui();
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }

        case WM_APP_CARD_DONE: {
            CardThreadResp *resp = (CardThreadResp *)lp;
            g_app.busy_card = false;
            if (resp) {
                if (resp->ok) {
                    strncpy_s(g_app.expires_at, sizeof(g_app.expires_at), resp->expires, _TRUNCATE);
                    refresh_remaining();
                    snprintf(g_app.card_msg, sizeof(g_app.card_msg), "激活成功，剩余时长: %s", g_app.remaining_text);
                    g_app.card_msg_err = false;
                    set_edit_utf8(g_app.ed_card_key, "");
                    append_console_log("卡密", g_app.card_msg);
                } else {
                    strncpy_s(g_app.card_msg, sizeof(g_app.card_msg), resp->err, _TRUNCATE);
                    g_app.card_msg_err = true;
                }
                free(resp);
                layout_ui();
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }

        case WM_APP_PWD_DONE: {
            PwdThreadResp *resp = (PwdThreadResp *)lp;
            g_app.busy_pwd = false;
            if (resp) {
                if (resp->ok) {
                    strncpy_s(g_app.pwd_msg, sizeof(g_app.pwd_msg), "密码已更新", _TRUNCATE);
                    g_app.pwd_msg_err = false;
                    set_edit_utf8(g_app.ed_pwd_old, "");
                    set_edit_utf8(g_app.ed_pwd_new, "");
                    set_edit_utf8(g_app.ed_pwd_confirm, "");
                    append_console_log("账号", "密码更改成功");
                } else {
                    strncpy_s(g_app.pwd_msg, sizeof(g_app.pwd_msg), resp->err, _TRUNCATE);
                    g_app.pwd_msg_err = true;
                }
                free(resp);
                layout_ui();
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }

        case WM_APP_INJECT_PROGRESS: {
            g_app.target_progress = (int)wp;
            char *st = (char *)lp;
            if (st) {
                strncpy_s(g_app.inject_status, sizeof(g_app.inject_status), st, _TRUNCATE);
                free(st);
            }
            SetTimer(hwnd, TIMER_ANIM, 16, NULL);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }

        case WM_APP_INJECT_DONE: {
            InjectThreadResp *resp = (InjectThreadResp *)lp;
            g_app.is_injecting = false;
            if (resp) {
                if (resp->ok) {
                    g_app.injected = true;
                    g_app.target_progress = 100;
                    strncpy_s(g_app.inject_status, sizeof(g_app.inject_status), "注入完成", _TRUNCATE);
                    char lmsg[128];
                    snprintf(lmsg, sizeof(lmsg), "DLL 注入成功 (PID: %lu)", (unsigned long)resp->pid);
                    append_console_log("注入", lmsg);
                } else {
                    g_app.target_progress = 0;
                    snprintf(g_app.inject_status, sizeof(g_app.inject_status), "失败: %s", resp->err);
                    append_console_log("错误", resp->err);
                }
                free(resp);
                SetTimer(hwnd, TIMER_ANIM, 16, NULL);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }

        case WM_APP_HEARTBEAT_DONE: {
            char *exp = (char *)lp;
            if (wp && exp && exp[0]) {
                strncpy_s(g_app.expires_at, sizeof(g_app.expires_at), exp, _TRUNCATE);
                refresh_remaining();
                InvalidateRect(hwnd, NULL, FALSE);
            }
            if (exp) free(exp);
            return 0;
        }

        case WM_DESTROY:
            if (g_app.avatar_bmp) GdipDisposeImage((GpImage *)g_app.avatar_bmp);
            if (g_app.br_input) DeleteObject(g_app.br_input);
            if (g_app.br_log) DeleteObject(g_app.br_log);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR lpCmd, int nShow) {
    (void)hPrev;
    (void)lpCmd;

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    GdiplusStartupInput gsi = {1, NULL, FALSE, FALSE};
    GdiplusStartup(&g_app.gdiplus_token, &gsi, NULL);

    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);

    WNDCLASSEXW wc = {0};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = main_wnd_proc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = L"StarlineWin32NativeWindow";
    RegisterClassExW(&wc);

    int init_w = 940, init_h = 620;
    int sx = (GetSystemMetrics(SM_CXSCREEN) - init_w) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - init_h) / 2;

    HWND hwnd = CreateWindowExW(
        0, wc.lpszClassName, L"Starline",
        WS_POPUP | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN,
        sx, sy, init_w, init_h,
        NULL, NULL, hInst, NULL
    );

    ShowWindow(hwnd, nShow);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    GdiplusShutdown(g_app.gdiplus_token);
    CoUninitialize();
    return (int)msg.wParam;
}
