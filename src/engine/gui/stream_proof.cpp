// Stream Proof (OBS Bypass) engine implementation.
// Zero-CRT /NODEFAULTLIB compatible: dynamically resolves Win32/DWM/GDI/OpenGL1.1/WGL APIs
// and reuses the client's GL extension slots from starline/gl_slots.h.
#include "starline/stream_proof.h"
#include "starline/gl_slots.h"

extern "C" void starline_logf(const char *fmt, ...);
extern "C" void Starline_PushNotification(int kind, const char *title, const char *body, float duration_sec);
extern "C" void *init_our_module_handle;

// ---- Persistent Settings (registered in gui_register, rendered in config -> menu settings) ----
extern "C" ToggleSetting stream_proof_enabled_setting    = { {}, "Stream proof", 0, 0, {} };
extern "C" ToggleSetting stream_proof_mute_audio_setting = { {}, "Mute alerts", 1, 1, {} };
extern "C" ToggleSetting stream_proof_borderless_setting = { {}, "Borderless fullscreen", 1, 1, {} };

// ---- Minimal Win32 / DWM / GDI / WGL Types (no <windows.h>) ----
typedef void *HDC;
typedef void *HGLRC;
typedef void *HRGN;
typedef void *HMONITOR;
typedef void *HBRUSH;
typedef void *HCURSOR;
typedef void *HICON;
typedef void *HMENU;
typedef unsigned short ATOM;
typedef unsigned char BYTE;
typedef unsigned short WORD;
typedef long LONG;

struct SP_POINT { LONG x, y; };
struct SP_RECT  { LONG left, top, right, bottom; };

struct SP_MONITORINFO {
    DWORD cbSize;
    SP_RECT rcMonitor;
    SP_RECT rcWork;
    DWORD dwFlags;
};

struct SP_MSG {
    HWND hwnd;
    UINT message;
    WPARAM wParam;
    LPARAM lParam;
    DWORD time;
    SP_POINT pt;
    DWORD lPrivate;
};

struct SP_WNDCLASSEXW {
    UINT cbSize;
    UINT style;
    WNDPROC lpfnWndProc;
    int cbClsExtra;
    int cbWndExtra;
    HINSTANCE hInstance;
    HICON hIcon;
    HCURSOR hCursor;
    HBRUSH hbrBackground;
    const wchar_t *lpszMenuName;
    const wchar_t *lpszClassName;
    HICON hIconSm;
};

struct SP_PIXELFORMATDESCRIPTOR {
    WORD  nSize;
    WORD  nVersion;
    DWORD dwFlags;
    BYTE  iPixelType;
    BYTE  cColorBits;
    BYTE  cRedBits;
    BYTE  cRedShift;
    BYTE  cGreenBits;
    BYTE  cGreenShift;
    BYTE  cBlueBits;
    BYTE  cBlueShift;
    BYTE  cAlphaBits;
    BYTE  cAlphaShift;
    BYTE  cAccumBits;
    BYTE  cAccumRedBits;
    BYTE  cAccumGreenBits;
    BYTE  cAccumBlueBits;
    BYTE  cAccumAlphaBits;
    BYTE  cDepthBits;
    BYTE  cStencilBits;
    BYTE  cAuxBuffers;
    BYTE  iLayerType;
    BYTE  bReserved;
    DWORD dwLayerMask;
    DWORD dwVisibleMask;
    DWORD dwDamageMask;
};

struct SP_MARGINS {
    int cxLeftWidth;
    int cxRightWidth;
    int cyTopHeight;
    int cyBottomHeight;
};

#pragma pack(push, 1)
struct SP_DWM_BLURBEHIND {
    DWORD dwFlags;
    BOOL  fEnable;
    HRGN  hRgnBlur;
    BOOL  fTransitionOnMaximized;
};
#pragma pack(pop)

// ---- Win32 / DWM / WGL Constants ----
enum : unsigned int {
    SP_CS_OWNDC               = 0x0020u,
    SP_WS_POPUP               = 0x80000000u,
    SP_WS_VISIBLE             = 0x10000000u,
    SP_WS_CAPTION             = 0x00C00000u,
    SP_WS_THICKFRAME          = 0x00040000u,
    SP_WS_MINIMIZEBOX         = 0x00020000u,
    SP_WS_MAXIMIZEBOX         = 0x00010000u,
    SP_WS_SYSMENU             = 0x00080000u,
    SP_WS_EX_TOPMOST          = 0x00000008u,
    SP_WS_EX_TRANSPARENT      = 0x00000020u,
    SP_WS_EX_TOOLWINDOW       = 0x00000080u,
    SP_WS_EX_LAYERED          = 0x00080000u,
    SP_WS_EX_NOACTIVATE       = 0x08000000u,
    SP_LWA_ALPHA              = 0x00000002u,
    SP_WDA_EXCLUDEFROMCAPTURE = 0x00000011u,
    SP_DWM_BB_ENABLE          = 0x00000001u,
    SP_DWM_BB_BLURREGION      = 0x00000002u,
    SP_SW_HIDE                = 0u,
    SP_SW_SHOWNOACTIVATE      = 4u,
    SP_SWP_NOSIZE             = 0x0001u,
    SP_SWP_NOMOVE             = 0x0002u,
    SP_SWP_NOZORDER           = 0x0004u,
    SP_SWP_NOACTIVATE         = 0x0010u,
    SP_SWP_FRAMECHANGED       = 0x0020u,
    SP_SWP_SHOWWINDOW         = 0x0040u,
    SP_SWP_NOOWNERZORDER      = 0x0200u,
    SP_PM_REMOVE              = 0x0001u,
    SP_MONITOR_DEFAULTTONEAR  = 2u,
    SP_WM_DESTROY             = 0x0002u,
    SP_WM_ERASEBKGND          = 0x0014u,
    SP_WM_MOUSEACTIVATE       = 0x0021u,
    SP_WM_NCHITTEST           = 0x0084u,
    SP_MA_NOACTIVATE          = 3u,
    SP_PFD_DOUBLEBUFFER       = 0x00000001u,
    SP_PFD_DRAW_TO_WINDOW     = 0x00000004u,
    SP_PFD_SUPPORT_OPENGL     = 0x00000020u,
    SP_PFD_GENERIC_FORMAT     = 0x00000040u,
    SP_PFD_SUPPORT_COMPOSITION = 0x00008000u,
    SP_ERROR_CLASS_EXISTS     = 1410u
};

static const int SP_GWL_STYLE   = -16;
static const int SP_GWL_EXSTYLE = -20;

// ---- Dynamic Function Table ----
typedef ATOM     (WINAPI *pfn_RegisterClassExW)(const SP_WNDCLASSEXW *);
typedef BOOL     (WINAPI *pfn_UnregisterClassW)(const wchar_t *, HINSTANCE);
typedef HWND     (WINAPI *pfn_CreateWindowExW)(DWORD, const wchar_t *, const wchar_t *, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
typedef BOOL     (WINAPI *pfn_DestroyWindow)(HWND);
typedef LRESULT  (WINAPI *pfn_DefWindowProcW)(HWND, UINT, WPARAM, LPARAM);
typedef BOOL     (WINAPI *pfn_PeekMessageW)(SP_MSG *, HWND, UINT, UINT, UINT);
typedef BOOL     (WINAPI *pfn_TranslateMessage)(const SP_MSG *);
typedef LRESULT  (WINAPI *pfn_DispatchMessageW)(const SP_MSG *);
typedef BOOL     (WINAPI *pfn_ShowWindow)(HWND, int);
typedef BOOL     (WINAPI *pfn_IsWindow)(HWND);
typedef BOOL     (WINAPI *pfn_IsWindowVisible)(HWND);
typedef BOOL     (WINAPI *pfn_IsIconic)(HWND);
typedef BOOL     (WINAPI *pfn_GetClientRect)(HWND, SP_RECT *);
typedef BOOL     (WINAPI *pfn_GetWindowRect)(HWND, SP_RECT *);
typedef BOOL     (WINAPI *pfn_ClientToScreen)(HWND, SP_POINT *);
typedef BOOL     (WINAPI *pfn_SetWindowPos)(HWND, HWND, int, int, int, int, UINT);
typedef LONG_PTR (WINAPI *pfn_GetWindowLongPtrW)(HWND, int);
typedef LONG_PTR (WINAPI *pfn_SetWindowLongPtrW)(HWND, int, LONG_PTR);
typedef BOOL     (WINAPI *pfn_SetLayeredWindowAttributes)(HWND, DWORD, BYTE, DWORD);
typedef BOOL     (WINAPI *pfn_SetWindowDisplayAffinity)(HWND, DWORD);
typedef HDC      (WINAPI *pfn_GetDC)(HWND);
typedef int      (WINAPI *pfn_ReleaseDC)(HWND, HDC);
typedef HWND     (WINAPI *pfn_WindowFromDC)(HDC);
typedef HMONITOR (WINAPI *pfn_MonitorFromWindow)(HWND, DWORD);
typedef BOOL     (WINAPI *pfn_GetMonitorInfoW)(HMONITOR, SP_MONITORINFO *);

typedef int      (WINAPI *pfn_ChoosePixelFormat)(HDC, const SP_PIXELFORMATDESCRIPTOR *);
typedef int      (WINAPI *pfn_GetPixelFormat)(HDC);
typedef int      (WINAPI *pfn_DescribePixelFormat)(HDC, int, UINT, SP_PIXELFORMATDESCRIPTOR *);
typedef BOOL     (WINAPI *pfn_SetPixelFormat)(HDC, int, const SP_PIXELFORMATDESCRIPTOR *);
typedef BOOL     (WINAPI *pfn_SwapBuffers)(HDC);
typedef HRGN     (WINAPI *pfn_CreateRectRgn)(int, int, int, int);
typedef BOOL     (WINAPI *pfn_DeleteObject)(void *);

typedef long     (WINAPI *pfn_DwmExtendFrameIntoClientArea)(HWND, const SP_MARGINS *);
typedef long     (WINAPI *pfn_DwmEnableBlurBehindWindow)(HWND, const SP_DWM_BLURBEHIND *);

typedef HGLRC    (WINAPI *pfn_wglCreateContext)(HDC);
typedef BOOL     (WINAPI *pfn_wglDeleteContext)(HGLRC);
typedef BOOL     (WINAPI *pfn_wglMakeCurrent)(HDC, HGLRC);
typedef HGLRC    (WINAPI *pfn_wglGetCurrentContext)(void);
typedef HDC      (WINAPI *pfn_wglGetCurrentDC)(void);
typedef BOOL     (WINAPI *pfn_wglShareLists)(HGLRC, HGLRC);
typedef void *   (WINAPI *pfn_wglGetProcAddress)(const char *);
typedef BOOL     (WINAPI *pfn_wglSwapIntervalEXT)(int);

// OpenGL 1.1 direct exports from opengl32.dll (context-independent)
typedef void (APIENTRY *pfn_glViewport)(GLint, GLint, GLsizei, GLsizei);
typedef void (APIENTRY *pfn_glClearColor)(GLfloat, GLfloat, GLfloat, GLfloat);
typedef void (APIENTRY *pfn_glClear)(GLbitfield);
typedef void (APIENTRY *pfn_glEnable)(GLenum);
typedef void (APIENTRY *pfn_glDisable)(GLenum);
typedef void (APIENTRY *pfn_glBlendFunc)(GLenum, GLenum);
typedef void (APIENTRY *pfn_glMatrixMode)(GLenum);
typedef void (APIENTRY *pfn_glLoadIdentity)(void);
typedef void (APIENTRY *pfn_glBindTexture)(GLenum, GLuint);
typedef void (APIENTRY *pfn_glColor4f)(GLfloat, GLfloat, GLfloat, GLfloat);
typedef void (APIENTRY *pfn_glColorMask)(GLboolean, GLboolean, GLboolean, GLboolean);
typedef void (APIENTRY *pfn_glDepthMask)(GLboolean);
typedef void (APIENTRY *pfn_glBegin)(GLenum);
typedef void (APIENTRY *pfn_glTexCoord2f)(GLfloat, GLfloat);
typedef void (APIENTRY *pfn_glVertex2f)(GLfloat, GLfloat);
typedef void (APIENTRY *pfn_glEnd)(void);
typedef void (APIENTRY *pfn_glFlush)(void);
typedef void (APIENTRY *pfn_glGenTextures)(GLsizei, GLuint *);
typedef void (APIENTRY *pfn_glDeleteTextures)(GLsizei, const GLuint *);
typedef void (APIENTRY *pfn_glTexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *);
typedef void (APIENTRY *pfn_glTexParameteri)(GLenum, GLenum, GLint);
typedef void (APIENTRY *pfn_glGetIntegerv)(GLenum, GLint *);
typedef void (APIENTRY *pfn_glGetFloatv)(GLenum, GLfloat *);
typedef void (APIENTRY *pfn_glGetBooleanv)(GLenum, GLboolean *);
typedef GLboolean (APIENTRY *pfn_glIsEnabled)(GLenum);

// FBO / BlendSeparate function pointers (from gl_slots.h)
typedef void   (APIENTRY *pfn_glGenFramebuffers)(GLsizei, GLuint *);
typedef void   (APIENTRY *pfn_glDeleteFramebuffers)(GLsizei, const GLuint *);
typedef void   (APIENTRY *pfn_glBindFramebuffer)(GLenum, GLuint);
typedef void   (APIENTRY *pfn_glFramebufferTexture2D)(GLenum, GLenum, GLenum, GLuint, GLint);
typedef void   (APIENTRY *pfn_glGenRenderbuffers)(GLsizei, GLuint *);
typedef void   (APIENTRY *pfn_glDeleteRenderbuffers)(GLsizei, const GLuint *);
typedef void   (APIENTRY *pfn_glBindRenderbuffer)(GLenum, GLuint);
typedef void   (APIENTRY *pfn_glRenderbufferStorage)(GLenum, GLenum, GLsizei, GLsizei);
typedef void   (APIENTRY *pfn_glFramebufferRenderbuffer)(GLenum, GLenum, GLenum, GLuint);
typedef GLenum (APIENTRY *pfn_glCheckFramebufferStatus)(GLenum);
typedef void   (APIENTRY *pfn_glBlendFuncSeparate)(GLenum, GLenum, GLenum, GLenum);
typedef void   (APIENTRY *pfn_glActiveTexture)(GLenum);
typedef void   (APIENTRY *pfn_glUseProgram)(GLuint);

struct SpApi {
    bool loaded;
    bool ok;

    // user32
    pfn_RegisterClassExW           RegisterClassExW;
    pfn_UnregisterClassW           UnregisterClassW;
    pfn_CreateWindowExW            CreateWindowExW;
    pfn_DestroyWindow              DestroyWindow;
    pfn_DefWindowProcW             DefWindowProcW;
    pfn_PeekMessageW               PeekMessageW;
    pfn_TranslateMessage           TranslateMessage;
    pfn_DispatchMessageW           DispatchMessageW;
    pfn_ShowWindow                 ShowWindow;
    pfn_IsWindow                   IsWindow;
    pfn_IsWindowVisible            IsWindowVisible;
    pfn_IsIconic                   IsIconic;
    pfn_GetClientRect              GetClientRect;
    pfn_GetWindowRect              GetWindowRect;
    pfn_ClientToScreen             ClientToScreen;
    pfn_SetWindowPos               SetWindowPos;
    pfn_GetWindowLongPtrW          GetWindowLongPtrW;
    pfn_SetWindowLongPtrW          SetWindowLongPtrW;
    pfn_SetLayeredWindowAttributes SetLayeredWindowAttributes;
    pfn_SetWindowDisplayAffinity   SetWindowDisplayAffinity;
    pfn_GetDC                      GetDC;
    pfn_ReleaseDC                  ReleaseDC;
    pfn_WindowFromDC               WindowFromDC;
    pfn_MonitorFromWindow          MonitorFromWindow;
    pfn_GetMonitorInfoW            GetMonitorInfoW;

    // gdi32
    pfn_ChoosePixelFormat   ChoosePixelFormat;
    pfn_GetPixelFormat      GetPixelFormat;
    pfn_DescribePixelFormat DescribePixelFormat;
    pfn_SetPixelFormat      SetPixelFormat;
    pfn_SwapBuffers         SwapBuffers;
    pfn_CreateRectRgn       CreateRectRgn;
    pfn_DeleteObject        DeleteObject;

    // dwmapi
    pfn_DwmExtendFrameIntoClientArea DwmExtendFrameIntoClientArea;
    pfn_DwmEnableBlurBehindWindow    DwmEnableBlurBehindWindow;

    // opengl32 (WGL + GL 1.1)
    pfn_wglCreateContext     wglCreateContext;
    pfn_wglDeleteContext     wglDeleteContext;
    pfn_wglMakeCurrent       wglMakeCurrent;
    pfn_wglGetCurrentContext wglGetCurrentContext;
    pfn_wglGetCurrentDC      wglGetCurrentDC;
    pfn_wglShareLists        wglShareLists;
    pfn_wglGetProcAddress    wglGetProcAddress;

    pfn_glViewport       glViewport;
    pfn_glClearColor     glClearColor;
    pfn_glClear          glClear;
    pfn_glEnable         glEnable;
    pfn_glDisable        glDisable;
    pfn_glBlendFunc      glBlendFunc;
    pfn_glMatrixMode     glMatrixMode;
    pfn_glLoadIdentity   glLoadIdentity;
    pfn_glBindTexture    glBindTexture;
    pfn_glColor4f        glColor4f;
    pfn_glColorMask      glColorMask;
    pfn_glDepthMask      glDepthMask;
    pfn_glBegin          glBegin;
    pfn_glTexCoord2f     glTexCoord2f;
    pfn_glVertex2f       glVertex2f;
    pfn_glEnd            glEnd;
    pfn_glFlush          glFlush;
    pfn_glGenTextures    glGenTextures;
    pfn_glDeleteTextures glDeleteTextures;
    pfn_glTexImage2D     glTexImage2D;
    pfn_glTexParameteri  glTexParameteri;
    pfn_glGetIntegerv    glGetIntegerv;
    pfn_glGetFloatv      glGetFloatv;
    pfn_glGetBooleanv    glGetBooleanv;
    pfn_glIsEnabled      glIsEnabled;
};

static SpApi g_api;

struct SpWorldSavedState {
    bool active;
    GLint prev_fbo;
    GLint prev_rbo;
    GLint prev_viewport[4];
    GLint prev_active_tex;
    GLint prev_tex2d;
    GLint prev_program;
    GLint prev_src_rgb;
    GLint prev_dst_rgb;
    GLint prev_src_a;
    GLint prev_dst_a;
    GLfloat prev_clear[4];
    GLboolean prev_color_mask[4];
    GLboolean prev_depth_mask;
    GLboolean prev_scissor;
    GLboolean prev_fog;
    GLboolean prev_cull;
    void *saved_pGlBlendFunc;
};

struct SpState {
    bool class_registered;
    HINSTANCE hinst;

    // Overlay window + shared GL context
    HWND  hwnd;
    HDC   hdc;
    HGLRC glrc;
    bool  ready;
    bool  visible;
    int   last_x, last_y, last_w, last_h;

    // Tracked MC context/window (for automatic recovery on F11 / Display recreate)
    HWND  mc_hwnd;
    HGLRC mc_glrc;

    // Offscreen 3D/2D ESP FBO (allocated in MC's GL context, shared with overlayGLRC)
    GLuint esp_fbo;
    GLuint esp_tex;
    GLuint esp_depth_rbo;
    int    esp_w;
    int    esp_h;
    bool   world_rendered;

    // Borderless fullscreen state
    bool     borderless_active;
    HWND     borderless_hwnd;
    LONG_PTR saved_style;
    LONG_PTR saved_exstyle;
    SP_RECT  saved_rect;

    SpWorldSavedState world_save;
};

static SpState g_sp;
static const wchar_t kSpOverlayClassName[] = L"StarlineStreamProofOverlayClass";

// ---- Zero-CRT API Loader ----
static bool sp_load_apis(void) {
    if (g_api.loaded) return g_api.ok;
    g_api.loaded = true;

    HMODULE u32  = GetModuleHandleA("user32.dll");
    if (!u32)  u32  = LoadLibraryA("user32.dll");
    HMODULE g32  = GetModuleHandleA("gdi32.dll");
    if (!g32)  g32  = LoadLibraryA("gdi32.dll");
    HMODULE ogl  = GetModuleHandleA("opengl32.dll");
    if (!ogl)  ogl  = LoadLibraryA("opengl32.dll");
    HMODULE dwm  = LoadLibraryA("dwmapi.dll");

    if (!u32 || !g32 || !ogl) {
        starline_logf("sp: failed to load core modules u32=%p g32=%p ogl=%p", u32, g32, ogl);
        return false;
    }

#define LOAD_SYM(mod, field) g_api.field = (pfn_##field)GetProcAddress(mod, #field)
    LOAD_SYM(u32, RegisterClassExW);
    LOAD_SYM(u32, UnregisterClassW);
    LOAD_SYM(u32, CreateWindowExW);
    LOAD_SYM(u32, DestroyWindow);
    LOAD_SYM(u32, DefWindowProcW);
    LOAD_SYM(u32, PeekMessageW);
    LOAD_SYM(u32, TranslateMessage);
    LOAD_SYM(u32, DispatchMessageW);
    LOAD_SYM(u32, ShowWindow);
    LOAD_SYM(u32, IsWindow);
    LOAD_SYM(u32, IsWindowVisible);
    LOAD_SYM(u32, IsIconic);
    LOAD_SYM(u32, GetClientRect);
    LOAD_SYM(u32, GetWindowRect);
    LOAD_SYM(u32, ClientToScreen);
    LOAD_SYM(u32, SetWindowPos);
    LOAD_SYM(u32, GetWindowLongPtrW);
    LOAD_SYM(u32, SetWindowLongPtrW);
    LOAD_SYM(u32, SetLayeredWindowAttributes);
    LOAD_SYM(u32, SetWindowDisplayAffinity);
    LOAD_SYM(u32, GetDC);
    LOAD_SYM(u32, ReleaseDC);
    LOAD_SYM(u32, WindowFromDC);
    LOAD_SYM(u32, MonitorFromWindow);
    LOAD_SYM(u32, GetMonitorInfoW);

    LOAD_SYM(g32, ChoosePixelFormat);
    LOAD_SYM(g32, GetPixelFormat);
    LOAD_SYM(g32, DescribePixelFormat);
    LOAD_SYM(g32, SetPixelFormat);
    LOAD_SYM(g32, SwapBuffers);
    LOAD_SYM(g32, CreateRectRgn);
    LOAD_SYM(g32, DeleteObject);

    if (dwm) {
        LOAD_SYM(dwm, DwmExtendFrameIntoClientArea);
        LOAD_SYM(dwm, DwmEnableBlurBehindWindow);
    }

    LOAD_SYM(ogl, wglCreateContext);
    LOAD_SYM(ogl, wglDeleteContext);
    LOAD_SYM(ogl, wglMakeCurrent);
    LOAD_SYM(ogl, wglGetCurrentContext);
    LOAD_SYM(ogl, wglGetCurrentDC);
    LOAD_SYM(ogl, wglShareLists);
    LOAD_SYM(ogl, wglGetProcAddress);

    LOAD_SYM(ogl, glViewport);
    LOAD_SYM(ogl, glClearColor);
    LOAD_SYM(ogl, glClear);
    LOAD_SYM(ogl, glEnable);
    LOAD_SYM(ogl, glDisable);
    LOAD_SYM(ogl, glBlendFunc);
    LOAD_SYM(ogl, glMatrixMode);
    LOAD_SYM(ogl, glLoadIdentity);
    LOAD_SYM(ogl, glBindTexture);
    LOAD_SYM(ogl, glColor4f);
    LOAD_SYM(ogl, glColorMask);
    LOAD_SYM(ogl, glDepthMask);
    LOAD_SYM(ogl, glBegin);
    LOAD_SYM(ogl, glTexCoord2f);
    LOAD_SYM(ogl, glVertex2f);
    LOAD_SYM(ogl, glEnd);
    LOAD_SYM(ogl, glFlush);
    LOAD_SYM(ogl, glGenTextures);
    LOAD_SYM(ogl, glDeleteTextures);
    LOAD_SYM(ogl, glTexImage2D);
    LOAD_SYM(ogl, glTexParameteri);
    LOAD_SYM(ogl, glGetIntegerv);
    LOAD_SYM(ogl, glGetFloatv);
    LOAD_SYM(ogl, glGetBooleanv);
    LOAD_SYM(ogl, glIsEnabled);
#undef LOAD_SYM

    g_api.ok = g_api.RegisterClassExW && g_api.CreateWindowExW && g_api.DestroyWindow &&
               g_api.DefWindowProcW && g_api.PeekMessageW && g_api.ShowWindow &&
               g_api.IsWindow && g_api.IsWindowVisible && g_api.IsIconic &&
               g_api.GetClientRect && g_api.ClientToScreen && g_api.SetWindowPos &&
               g_api.SetLayeredWindowAttributes && g_api.SetWindowDisplayAffinity &&
               g_api.GetDC && g_api.ReleaseDC &&
               g_api.ChoosePixelFormat && g_api.SetPixelFormat && g_api.SwapBuffers &&
               g_api.wglCreateContext && g_api.wglDeleteContext && g_api.wglMakeCurrent &&
               g_api.wglGetCurrentContext && g_api.wglGetCurrentDC && g_api.wglShareLists &&
               g_api.glViewport && g_api.glClearColor && g_api.glClear &&
               g_api.glEnable && g_api.glDisable && g_api.glBlendFunc &&
               g_api.glMatrixMode && g_api.glLoadIdentity && g_api.glBindTexture &&
               g_api.glColor4f && g_api.glBegin && g_api.glTexCoord2f &&
               g_api.glVertex2f && g_api.glEnd && g_api.glFlush &&
               g_api.glGenTextures && g_api.glDeleteTextures && g_api.glTexImage2D &&
               g_api.glTexParameteri && g_api.glGetIntegerv && g_api.glGetFloatv &&
               g_api.glGetBooleanv && g_api.glIsEnabled;

    if (!g_api.ok) {
        starline_logf("sp: missing required Win32/WGL/GL symbols");
    }
    return g_api.ok;
}

// ---- Overlay Window Procedure (100% click-through, non-activating, no GDI background erase) ----
static LRESULT sp_overlay_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case SP_WM_ERASEBKGND:
        return 1;
    case SP_WM_MOUSEACTIVATE:
        return (LRESULT)SP_MA_NOACTIVATE;
    case SP_WM_NCHITTEST:
        return (LRESULT)-1; // HTTRANSPARENT
    case SP_WM_DESTROY:
        if (hwnd == g_sp.hwnd) {
            g_sp.hwnd = 0;
            g_sp.ready = false;
            g_sp.visible = false;
        }
        return 0;
    default:
        break;
    }
    return g_api.DefWindowProcW ? g_api.DefWindowProcW(hwnd, msg, wp, lp) : 0;
}

static void sp_pump_messages(void) {
    if (!g_sp.hwnd || !g_api.PeekMessageW) return;
    SP_MSG msg = {};
    int guard = 0;
    while (guard++ < 32 && g_api.PeekMessageW(&msg, g_sp.hwnd, 0, 0, SP_PM_REMOVE)) {
        if (g_api.TranslateMessage) g_api.TranslateMessage(&msg);
        if (g_api.DispatchMessageW) g_api.DispatchMessageW(&msg);
    }
}

// ---- Offscreen 3D/2D ESP FBO Management (allocated in MC's OpenGL context) ----
static void sp_destroy_esp_fbo(void) {
    if (g_sp.esp_fbo && pGlDeleteFramebuffers) {
        ((pfn_glDeleteFramebuffers)pGlDeleteFramebuffers)(1, &g_sp.esp_fbo);
    }
    if (g_sp.esp_depth_rbo && pGlDeleteRenderbuffers) {
        ((pfn_glDeleteRenderbuffers)pGlDeleteRenderbuffers)(1, &g_sp.esp_depth_rbo);
    }
    if (g_sp.esp_tex && g_api.glDeleteTextures) {
        g_api.glDeleteTextures(1, &g_sp.esp_tex);
    }
    g_sp.esp_fbo = 0;
    g_sp.esp_depth_rbo = 0;
    g_sp.esp_tex = 0;
    g_sp.esp_w = 0;
    g_sp.esp_h = 0;
    g_sp.world_rendered = false;
}

static bool sp_ensure_esp_fbo(int w, int h) {
    if (w <= 0 || h <= 0) return false;
    if (g_sp.esp_fbo && g_sp.esp_tex && g_sp.esp_w == w && g_sp.esp_h == h) return true;

    if (!pGlGenFramebuffers || !pGlBindFramebuffer || !pGlFramebufferTexture2D ||
        !pGlGenRenderbuffers || !pGlBindRenderbuffer || !pGlRenderbufferStorage ||
        !pGlFramebufferRenderbuffer || !pGlCheckFramebufferStatus) {
        return false;
    }

    GLint prev_fbo = 0, prev_rbo = 0, prev_tex = 0;
    g_api.glGetIntegerv(0x8CA6 /* GL_FRAMEBUFFER_BINDING */, &prev_fbo);
    g_api.glGetIntegerv(0x8CA7 /* GL_RENDERBUFFER_BINDING */, &prev_rbo);
    g_api.glGetIntegerv(0x8069 /* GL_TEXTURE_BINDING_2D */, &prev_tex);

    sp_destroy_esp_fbo();

    g_api.glGenTextures(1, &g_sp.esp_tex);
    g_api.glBindTexture(0x0DE1 /* GL_TEXTURE_2D */, g_sp.esp_tex);
    g_api.glTexImage2D(0x0DE1, 0, 0x8058 /* GL_RGBA8 */, w, h, 0, 0x1908 /* GL_RGBA */, 0x1401 /* GL_UNSIGNED_BYTE */, 0);
    g_api.glTexParameteri(0x0DE1, 0x2801 /* GL_TEXTURE_MIN_FILTER */, 0x2600 /* GL_NEAREST */);
    g_api.glTexParameteri(0x0DE1, 0x2800 /* GL_TEXTURE_MAG_FILTER */, 0x2600 /* GL_NEAREST */);
    g_api.glTexParameteri(0x0DE1, 0x2802 /* GL_TEXTURE_WRAP_S */, 0x812F /* GL_CLAMP_TO_EDGE */);
    g_api.glTexParameteri(0x0DE1, 0x2803 /* GL_TEXTURE_WRAP_T */, 0x812F /* GL_CLAMP_TO_EDGE */);

    ((pfn_glGenFramebuffers)pGlGenFramebuffers)(1, &g_sp.esp_fbo);
    ((pfn_glBindFramebuffer)pGlBindFramebuffer)(0x8D40 /* GL_FRAMEBUFFER */, g_sp.esp_fbo);
    ((pfn_glFramebufferTexture2D)pGlFramebufferTexture2D)(0x8D40, 0x8CE0 /* GL_COLOR_ATTACHMENT0 */, 0x0DE1, g_sp.esp_tex, 0);

    ((pfn_glGenRenderbuffers)pGlGenRenderbuffers)(1, &g_sp.esp_depth_rbo);
    ((pfn_glBindRenderbuffer)pGlBindRenderbuffer)(0x8D41 /* GL_RENDERBUFFER */, g_sp.esp_depth_rbo);
    ((pfn_glRenderbufferStorage)pGlRenderbufferStorage)(0x8D41, 0x88F0 /* GL_DEPTH24_STENCIL8 */, w, h);
    ((pfn_glFramebufferRenderbuffer)pGlFramebufferRenderbuffer)(0x8D40, 0x821A /* GL_DEPTH_STENCIL_ATTACHMENT */, 0x8D41, g_sp.esp_depth_rbo);

    GLenum status = ((pfn_glCheckFramebufferStatus)pGlCheckFramebufferStatus)(0x8D40);
    if (status != 0x8CD5 /* GL_FRAMEBUFFER_COMPLETE */) {
        // Fallback to GL_DEPTH_COMPONENT24 if DEPTH24_STENCIL8 is unsupported
        ((pfn_glRenderbufferStorage)pGlRenderbufferStorage)(0x8D41, 0x81A6 /* GL_DEPTH_COMPONENT24 */, w, h);
        ((pfn_glFramebufferRenderbuffer)pGlFramebufferRenderbuffer)(0x8D40, 0x8D00 /* GL_DEPTH_ATTACHMENT */, 0x8D41, g_sp.esp_depth_rbo);
        status = ((pfn_glCheckFramebufferStatus)pGlCheckFramebufferStatus)(0x8D40);
    }

    ((pfn_glBindFramebuffer)pGlBindFramebuffer)(0x8D40, (GLuint)prev_fbo);
    ((pfn_glBindRenderbuffer)pGlBindRenderbuffer)(0x8D41, (GLuint)prev_rbo);
    g_api.glBindTexture(0x0DE1, (GLuint)prev_tex);

    if (status != 0x8CD5) {
        starline_logf("sp: esp FBO incomplete status=0x%x (%dx%d)", (unsigned)status, w, h);
        sp_destroy_esp_fbo();
        return false;
    }

    g_sp.esp_w = w;
    g_sp.esp_h = h;
    starline_logf("sp: esp FBO ready fbo=%u tex=%u (%dx%d)", g_sp.esp_fbo, g_sp.esp_tex, w, h);
    return true;
}

// ---- Overlay Window + Shared WGL Context Lifecycle ----
static void sp_destroy_overlay(void) {
    sp_destroy_esp_fbo();

    if (g_sp.glrc && g_api.wglDeleteContext) {
        if (g_api.wglGetCurrentContext && g_api.wglGetCurrentContext() == g_sp.glrc) {
            g_api.wglMakeCurrent(0, 0);
        }
        g_api.wglDeleteContext(g_sp.glrc);
    }
    g_sp.glrc = 0;

    if (g_sp.hdc && g_sp.hwnd && g_api.ReleaseDC) {
        g_api.ReleaseDC(g_sp.hwnd, g_sp.hdc);
    }
    g_sp.hdc = 0;

    if (g_sp.hwnd && g_api.DestroyWindow) {
        g_api.DestroyWindow(g_sp.hwnd);
    }
    g_sp.hwnd = 0;

    g_sp.ready = false;
    g_sp.visible = false;
    g_sp.last_x = g_sp.last_y = g_sp.last_w = g_sp.last_h = 0;
    g_sp.mc_hwnd = 0;
    g_sp.mc_glrc = 0;
}

static HWND sp_resolve_mc_hwnd(HDC mc_dc) {
    HWND h = 0;
    if (mc_dc && g_api.WindowFromDC) {
        h = g_api.WindowFromDC(mc_dc);
        if (h && g_api.IsWindow && g_api.IsWindow(h)) return h;
    }
    h = starline_get_game_hwnd();
    if (h && g_api.IsWindow && g_api.IsWindow(h)) return h;
    return 0;
}

static void sp_disable_with_error(const char *reason, DWORD err) {
    starline_logf("sp: init failed (%s, err=%lu) - reverting stream_proof=0", reason, (unsigned long)err);
    sp_destroy_overlay();
    stream_proof_enabled_setting.value = 0;
    Starline_PushNotification(2, "STREAM PROOF", reason, 5.0f);
}

static bool sp_init_overlay(HWND mc_hwnd, HDC mc_dc, HGLRC mc_glrc) {
    if (!sp_load_apis()) return false;
    if (!mc_hwnd || !mc_dc || !mc_glrc) return false;

    g_sp.hinst = (HINSTANCE)(init_our_module_handle ? init_our_module_handle : GetModuleHandleA(0));

    if (!g_sp.class_registered) {
        SP_WNDCLASSEXW wc = {};
        wc.cbSize        = sizeof(SP_WNDCLASSEXW);
        wc.style         = SP_CS_OWNDC;
        wc.lpfnWndProc   = sp_overlay_wndproc;
        wc.hInstance     = g_sp.hinst;
        wc.lpszClassName = kSpOverlayClassName;

        ATOM a = g_api.RegisterClassExW(&wc);
        if (!a) {
            DWORD err = GetLastError();
            if (err != SP_ERROR_CLASS_EXISTS) {
                sp_disable_with_error("Failed to register overlay class", err);
                return false;
            }
        }
        g_sp.class_registered = true;
    }

    SP_RECT cr = {};
    SP_POINT pt = { 0, 0 };
    g_api.GetClientRect(mc_hwnd, &cr);
    g_api.ClientToScreen(mc_hwnd, &pt);
    int w = (int)(cr.right - cr.left);
    int h = (int)(cr.bottom - cr.top);
    if (w < 16) w = 16;
    if (h < 16) h = 16;

    // Owned WS_POPUP window: stays strictly above MC (including borderless fullscreen)
    // and naturally yields behind other apps when Alt-Tabbing!
    DWORD ex_style = SP_WS_EX_LAYERED | SP_WS_EX_TRANSPARENT | SP_WS_EX_TOOLWINDOW | SP_WS_EX_NOACTIVATE;
    HWND ov = g_api.CreateWindowExW(
        ex_style,
        kSpOverlayClassName,
        L"",
        SP_WS_POPUP,
        (int)pt.x, (int)pt.y, w, h,
        mc_hwnd,
        0,
        g_sp.hinst,
        0);

    if (!ov) {
        sp_disable_with_error("Failed to create overlay window", GetLastError());
        return false;
    }
    g_sp.hwnd = ov;

    // Required when WS_EX_LAYERED is set so the window renders at full alpha
    g_api.SetLayeredWindowAttributes(ov, 0, 255, SP_LWA_ALPHA);

    // Enable per-pixel GPU alpha compositing via DWM (GLFW 3.4 formula: empty blur region + full glass margins)
    if (g_api.DwmEnableBlurBehindWindow && g_api.CreateRectRgn && g_api.DeleteObject) {
        HRGN rgn = g_api.CreateRectRgn(0, 0, -1, -1);
        if (rgn) {
            SP_DWM_BLURBEHIND bb = {};
            bb.dwFlags  = SP_DWM_BB_ENABLE | SP_DWM_BB_BLURREGION;
            bb.fEnable  = 1;
            bb.hRgnBlur = rgn;
            g_api.DwmEnableBlurBehindWindow(ov, &bb);
            g_api.DeleteObject(rgn);
        }
    }
    if (g_api.DwmExtendFrameIntoClientArea) {
        SP_MARGINS margins = { -1, -1, -1, -1 };
        g_api.DwmExtendFrameIntoClientArea(ov, &margins);
    }

    // Mark window completely invisible to OBS / Discord / WGC / BitBlt capture (Win10 2004+)
    if (!g_api.SetWindowDisplayAffinity(ov, SP_WDA_EXCLUDEFROMCAPTURE)) {
        sp_disable_with_error("WDA_EXCLUDEFROMCAPTURE unsupported (need Win10 2004+)", GetLastError());
        return false;
    }

    HDC ov_dc = g_api.GetDC(ov);
    if (!ov_dc) {
        sp_disable_with_error("Failed to get overlay DC", GetLastError());
        return false;
    }
    g_sp.hdc = ov_dc;

    // Choose a 32-bit RGBA DWM-composited pixel format matching MC's depth/stencil for maximum wglShareLists compatibility
    SP_PIXELFORMATDESCRIPTOR pfd = {};
    if (g_api.GetPixelFormat && g_api.DescribePixelFormat) {
        int mc_pf = g_api.GetPixelFormat(mc_dc);
        if (mc_pf > 0) {
            g_api.DescribePixelFormat(mc_dc, mc_pf, sizeof(pfd), &pfd);
        }
    }
    pfd.nSize      = sizeof(SP_PIXELFORMATDESCRIPTOR);
    pfd.nVersion   = 1;
    pfd.dwFlags    = SP_PFD_DRAW_TO_WINDOW | SP_PFD_SUPPORT_OPENGL | SP_PFD_DOUBLEBUFFER | SP_PFD_SUPPORT_COMPOSITION;
    pfd.iPixelType = 0; // PFD_TYPE_RGBA
    pfd.cColorBits = 32;
    pfd.cAlphaBits = 8;
    pfd.iLayerType = 0; // PFD_MAIN_PLANE

    int pf = g_api.ChoosePixelFormat(ov_dc, &pfd);
    if (!pf) {
        pfd.dwFlags = SP_PFD_DRAW_TO_WINDOW | SP_PFD_SUPPORT_OPENGL | SP_PFD_DOUBLEBUFFER;
        pf = g_api.ChoosePixelFormat(ov_dc, &pfd);
    }
    if (!pf) {
        sp_disable_with_error("ChoosePixelFormat failed for overlay", GetLastError());
        return false;
    }

    SP_PIXELFORMATDESCRIPTOR chosen = {};
    if (g_api.DescribePixelFormat) {
        g_api.DescribePixelFormat(ov_dc, pf, sizeof(chosen), &chosen);
    }
    if (!g_api.SetPixelFormat(ov_dc, pf, &pfd)) {
        sp_disable_with_error("SetPixelFormat failed for overlay", GetLastError());
        return false;
    }

    HGLRC ov_glrc = g_api.wglCreateContext(ov_dc);
    if (!ov_glrc) {
        sp_disable_with_error("wglCreateContext failed for overlay", GetLastError());
        return false;
    }
    g_sp.glrc = ov_glrc;

    // Unbind MC context momentarily before wglShareLists (required by AMD/Intel ICDs to avoid ERROR_BUSY)
    g_api.wglMakeCurrent(0, 0);
    BOOL shared = g_api.wglShareLists(mc_glrc, ov_glrc);
    DWORD share_err = shared ? 0 : GetLastError();
    if (!shared) {
        // Retry with opposite argument order in case driver prefers it (no objects yet in ov_glrc)
        shared = g_api.wglShareLists(ov_glrc, mc_glrc);
        if (!shared) share_err = GetLastError();
    }

    if (!shared) {
        g_api.wglMakeCurrent(mc_dc, mc_glrc);
        sp_disable_with_error("wglShareLists failed between MC and overlay", share_err);
        return false;
    }

    // Disable VSync on overlay context so SwapBuffers(ov_dc) never caps Minecraft FPS!
    if (g_api.wglMakeCurrent(ov_dc, ov_glrc)) {
        if (g_api.wglGetProcAddress) {
            pfn_wglSwapIntervalEXT swap_interval = (pfn_wglSwapIntervalEXT)g_api.wglGetProcAddress("wglSwapIntervalEXT");
            if (swap_interval) swap_interval(0);
        }
        g_api.glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        g_api.glClear(0x4000 /* GL_COLOR_BUFFER_BIT */);
        g_api.SwapBuffers(ov_dc);
    }

    // Always restore Minecraft's OpenGL context
    g_api.wglMakeCurrent(mc_dc, mc_glrc);

    g_sp.mc_hwnd = mc_hwnd;
    g_sp.mc_glrc = mc_glrc;
    g_sp.ready   = true;
    g_sp.visible = false;
    g_sp.last_x  = (int)pt.x;
    g_sp.last_y  = (int)pt.y;
    g_sp.last_w  = w;
    g_sp.last_h  = h;

    starline_logf("sp: overlay active hwnd=%p mc=%p pf=%d alpha=%u generic=%d",
                ov, mc_hwnd, pf, (unsigned)chosen.cAlphaBits,
                (int)((chosen.dwFlags & SP_PFD_GENERIC_FORMAT) != 0));
    return true;
}

static void sp_sync_window_geometry(HWND mc_hwnd) {
    if (!g_sp.hwnd || !mc_hwnd) return;
    sp_pump_messages();
    if (!g_sp.hwnd) return;

    bool should_show = g_api.IsWindowVisible(mc_hwnd) && !g_api.IsIconic(mc_hwnd);
    SP_RECT cr = {};
    SP_POINT pt = { 0, 0 };
    if (should_show) {
        g_api.GetClientRect(mc_hwnd, &cr);
        g_api.ClientToScreen(mc_hwnd, &pt);
    }
    int w = (int)(cr.right - cr.left);
    int h = (int)(cr.bottom - cr.top);
    if (w <= 0 || h <= 0) should_show = false;

    if (!should_show) {
        if (g_sp.visible) {
            g_api.ShowWindow(g_sp.hwnd, (int)SP_SW_HIDE);
            g_sp.visible = false;
        }
        return;
    }

    int x = (int)pt.x;
    int y = (int)pt.y;
    if (!g_sp.visible || x != g_sp.last_x || y != g_sp.last_y || w != g_sp.last_w || h != g_sp.last_h) {
        g_api.SetWindowPos(
            g_sp.hwnd,
            (HWND)0 /* HWND_TOP */,
            x, y, w, h,
            SP_SWP_NOACTIVATE | SP_SWP_NOZORDER | (g_sp.visible ? 0u : SP_SWP_SHOWWINDOW));
        if (!g_sp.visible) {
            g_api.ShowWindow(g_sp.hwnd, (int)SP_SW_SHOWNOACTIVATE);
            g_sp.visible = true;
        }
        g_sp.last_x = x;
        g_sp.last_y = y;
        g_sp.last_w = w;
        g_sp.last_h = h;
    }
}

// ---- Premultiplied-Alpha-Preserving glBlendFunc Wrapper (active ONLY inside BeginWorldPass..EndWorldPass) ----
static void APIENTRY sp_glBlendFunc_override(GLenum sfactor, GLenum dfactor) {
    if (sfactor == 0x0302 /* GL_SRC_ALPHA */ && dfactor == 0x0303 /* GL_ONE_MINUS_SRC_ALPHA */ && pGlBlendFuncSeparate) {
        ((pfn_glBlendFuncSeparate)pGlBlendFuncSeparate)(0x0302, 0x0303, 1 /* GL_ONE */, 0x0303);
        return;
    }
    if (g_sp.world_save.saved_pGlBlendFunc) {
        ((pfn_glBlendFunc)g_sp.world_save.saved_pGlBlendFunc)(sfactor, dfactor);
    }
}

// ---- Public API ----
extern "C" bool StreamProof_IsEnabled(void) {
    return stream_proof_enabled_setting.value == 1;
}

extern "C" bool StreamProof_IsActive(void) {
    return stream_proof_enabled_setting.value == 1 && g_sp.ready && g_sp.hwnd != 0 && g_sp.glrc != 0;
}

extern "C" bool StreamProof_ShouldMuteAudio(void) {
    return StreamProof_IsActive() && stream_proof_mute_audio_setting.value == 1;
}

extern "C" bool StreamProof_ShouldInterceptF11(void) {
    return StreamProof_IsActive() && stream_proof_borderless_setting.value == 1;
}

extern "C" void StreamProof_ToggleBorderless(HWND mc_hwnd) {
    if (!sp_load_apis()) return;
    if (!mc_hwnd || !g_api.IsWindow || !g_api.IsWindow(mc_hwnd)) return;
    if (!g_api.GetWindowLongPtrW || !g_api.SetWindowLongPtrW || !g_api.GetWindowRect ||
        !g_api.MonitorFromWindow || !g_api.GetMonitorInfoW) return;

    if (!g_sp.borderless_active || g_sp.borderless_hwnd != mc_hwnd) {
        g_sp.saved_style   = g_api.GetWindowLongPtrW(mc_hwnd, SP_GWL_STYLE);
        g_sp.saved_exstyle = g_api.GetWindowLongPtrW(mc_hwnd, SP_GWL_EXSTYLE);
        g_api.GetWindowRect(mc_hwnd, &g_sp.saved_rect);

        HMONITOR mon = g_api.MonitorFromWindow(mc_hwnd, SP_MONITOR_DEFAULTTONEAR);
        SP_MONITORINFO mi = {};
        mi.cbSize = sizeof(SP_MONITORINFO);
        if (!mon || !g_api.GetMonitorInfoW(mon, &mi)) return;

        LONG_PTR new_style = g_sp.saved_style &
            ~(LONG_PTR)(SP_WS_CAPTION | SP_WS_THICKFRAME | SP_WS_MINIMIZEBOX | SP_WS_MAXIMIZEBOX | SP_WS_SYSMENU);
        new_style |= (LONG_PTR)(SP_WS_POPUP | SP_WS_VISIBLE);
        g_api.SetWindowLongPtrW(mc_hwnd, SP_GWL_STYLE, new_style);

        int mw = (int)(mi.rcMonitor.right - mi.rcMonitor.left);
        int mh = (int)(mi.rcMonitor.bottom - mi.rcMonitor.top);
        g_api.SetWindowPos(
            mc_hwnd,
            (HWND)0 /* HWND_TOP */,
            (int)mi.rcMonitor.left, (int)mi.rcMonitor.top, mw, mh,
            SP_SWP_FRAMECHANGED | SP_SWP_NOOWNERZORDER);

        g_sp.borderless_active = true;
        g_sp.borderless_hwnd   = mc_hwnd;
        starline_logf("sp: borderless fullscreen ON (%dx%d)", mw, mh);
    } else {
        g_api.SetWindowLongPtrW(mc_hwnd, SP_GWL_STYLE, g_sp.saved_style);
        g_api.SetWindowLongPtrW(mc_hwnd, SP_GWL_EXSTYLE, g_sp.saved_exstyle);
        int rw = (int)(g_sp.saved_rect.right - g_sp.saved_rect.left);
        int rh = (int)(g_sp.saved_rect.bottom - g_sp.saved_rect.top);
        if (rw < 320) rw = 854;
        if (rh < 240) rh = 480;
        g_api.SetWindowPos(
            mc_hwnd,
            (HWND)(LONG_PTR)-2 /* HWND_NOTOPMOST */,
            (int)g_sp.saved_rect.left, (int)g_sp.saved_rect.top, rw, rh,
            SP_SWP_FRAMECHANGED | SP_SWP_NOOWNERZORDER);

        g_sp.borderless_active = false;
        g_sp.borderless_hwnd   = 0;
        starline_logf("sp: borderless fullscreen OFF (%dx%d)", rw, rh);
    }
}

extern "C" void StreamProof_SyncAndEnsureReady(int display_w, int display_h) {
    (void)display_w;
    (void)display_h;

    if (!StreamProof_IsEnabled()) {
        if (g_sp.hwnd || g_sp.glrc || g_sp.esp_fbo) {
            sp_destroy_overlay();
        }
        return;
    }

    if (!sp_load_apis()) return;

    HDC   mc_dc   = g_api.wglGetCurrentDC();
    HGLRC mc_glrc = g_api.wglGetCurrentContext();
    HWND  mc_hwnd = sp_resolve_mc_hwnd(mc_dc);
    if (!mc_dc || !mc_glrc || !mc_hwnd) return;

    // Self-heal if LWJGL recreated the game window or OpenGL context (e.g. native fullscreen toggle)
    if (g_sp.ready && (g_sp.mc_glrc != mc_glrc || g_sp.mc_hwnd != mc_hwnd || !g_sp.hwnd || !g_api.IsWindow(g_sp.hwnd))) {
        starline_logf("sp: MC context/window changed - rebuilding overlay");
        sp_destroy_overlay();
    }

    if (!g_sp.ready) {
        if (!sp_init_overlay(mc_hwnd, mc_dc, mc_glrc)) {
            return;
        }
    }

    sp_sync_window_geometry(mc_hwnd);
}

extern "C" bool StreamProof_BeginWorldPass(int width, int height) {
    if (!StreamProof_IsActive() || !sp_load_apis()) return false;
    if (g_sp.world_save.active) return false;

    SpWorldSavedState &s = g_sp.world_save;
    g_api.glGetIntegerv(0x8CA6 /* GL_FRAMEBUFFER_BINDING */, &s.prev_fbo);
    g_api.glGetIntegerv(0x8CA7 /* GL_RENDERBUFFER_BINDING */, &s.prev_rbo);
    g_api.glGetIntegerv(0x0BA2 /* GL_VIEWPORT */, s.prev_viewport);
    g_api.glGetIntegerv(0x84E0 /* GL_ACTIVE_TEXTURE */, &s.prev_active_tex);
    g_api.glGetIntegerv(0x8069 /* GL_TEXTURE_BINDING_2D */, &s.prev_tex2d);
    g_api.glGetIntegerv(0x8B8D /* GL_CURRENT_PROGRAM */, &s.prev_program);
    g_api.glGetIntegerv(0x80C9 /* GL_BLEND_SRC_RGB */, &s.prev_src_rgb);
    g_api.glGetIntegerv(0x80C8 /* GL_BLEND_DST_RGB */, &s.prev_dst_rgb);
    g_api.glGetIntegerv(0x80CB /* GL_BLEND_SRC_ALPHA */, &s.prev_src_a);
    g_api.glGetIntegerv(0x80CA /* GL_BLEND_DST_ALPHA */, &s.prev_dst_a);
    g_api.glGetFloatv(0x0C22 /* GL_COLOR_CLEAR_VALUE */, s.prev_clear);
    g_api.glGetBooleanv(0x0C23 /* GL_COLOR_WRITEMASK */, s.prev_color_mask);
    g_api.glGetBooleanv(0x0B72 /* GL_DEPTH_WRITEMASK */, &s.prev_depth_mask);
    s.prev_scissor = g_api.glIsEnabled(0x0C11 /* GL_SCISSOR_TEST */);
    s.prev_fog     = g_api.glIsEnabled(0x0B60 /* GL_FOG */);
    s.prev_cull    = g_api.glIsEnabled(0x0B44 /* GL_CULL_FACE */);

    int w = width  > 0 ? width  : s.prev_viewport[2];
    int h = height > 0 ? height : s.prev_viewport[3];
    if (!sp_ensure_esp_fbo(w, h)) return false;

    ((pfn_glBindFramebuffer)pGlBindFramebuffer)(0x8D40 /* GL_FRAMEBUFFER */, g_sp.esp_fbo);
    g_api.glViewport(0, 0, w, h);

    if (pGlUseProgram && s.prev_program != 0) {
        ((pfn_glUseProgram)pGlUseProgram)(0);
    }
    if (s.prev_scissor) g_api.glDisable(0x0C11 /* GL_SCISSOR_TEST */);
    g_api.glColorMask(1, 1, 1, 1);
    g_api.glDepthMask(1);
    g_api.glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    g_api.glClear(0x4100 /* GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT */);

    // Re-assert standard ESP render state cleanly (in case env 3D pass changed depth/texture/fog/cull)
    g_api.glDisable(0x0B71 /* GL_DEPTH_TEST */);
    g_api.glDisable(0x0DE1 /* GL_TEXTURE_2D */);
    g_api.glDisable(0x0B50 /* GL_LIGHTING */);
    g_api.glDisable(0x0B60 /* GL_FOG */);
    g_api.glDisable(0x0B44 /* GL_CULL_FACE */);
    g_api.glEnable(0x0BE2 /* GL_BLEND */);
    g_api.glEnable(0x0B20 /* GL_LINE_SMOOTH */);
    g_api.glColor4f(1.0f, 1.0f, 1.0f, 1.0f);

    if (pGlBlendFuncSeparate) {
        ((pfn_glBlendFuncSeparate)pGlBlendFuncSeparate)(0x0302, 0x0303, 1 /* GL_ONE */, 0x0303);
    } else {
        g_api.glBlendFunc(0x0302, 0x0303);
    }

    // Temporarily redirect pGlBlendFunc so all ESP modules preserve true premultiplied alpha
    s.saved_pGlBlendFunc = pGlBlendFunc;
    if (pGlBlendFunc && pGlBlendFuncSeparate) {
        pGlBlendFunc = (void *)&sp_glBlendFunc_override;
    }

    s.active = true;
    return true;
}

extern "C" void StreamProof_EndWorldPass(void) {
    if (!g_sp.world_save.active) return;
    SpWorldSavedState &s = g_sp.world_save;

    // Restore original glBlendFunc slot first
    if (s.saved_pGlBlendFunc) {
        pGlBlendFunc = s.saved_pGlBlendFunc;
        s.saved_pGlBlendFunc = 0;
    }

    if (pGlBindFramebuffer) {
        ((pfn_glBindFramebuffer)pGlBindFramebuffer)(0x8D40 /* GL_FRAMEBUFFER */, (GLuint)s.prev_fbo);
    }
    if (pGlBindRenderbuffer) {
        ((pfn_glBindRenderbuffer)pGlBindRenderbuffer)(0x8D41 /* GL_RENDERBUFFER */, (GLuint)s.prev_rbo);
    }
    if (pGlActiveTexture && s.prev_active_tex) {
        ((pfn_glActiveTexture)pGlActiveTexture)((GLenum)s.prev_active_tex);
    }
    g_api.glBindTexture(0x0DE1, (GLuint)s.prev_tex2d);
    if (pGlUseProgram && s.prev_program != 0) {
        ((pfn_glUseProgram)pGlUseProgram)((GLuint)s.prev_program);
    }
    g_api.glViewport(s.prev_viewport[0], s.prev_viewport[1], s.prev_viewport[2], s.prev_viewport[3]);
    g_api.glClearColor(s.prev_clear[0], s.prev_clear[1], s.prev_clear[2], s.prev_clear[3]);
    g_api.glColorMask(s.prev_color_mask[0], s.prev_color_mask[1], s.prev_color_mask[2], s.prev_color_mask[3]);
    g_api.glDepthMask(s.prev_depth_mask);
    if (s.prev_scissor) g_api.glEnable(0x0C11 /* GL_SCISSOR_TEST */);
    if (s.prev_fog)     g_api.glEnable(0x0B60 /* GL_FOG */);
    if (s.prev_cull)    g_api.glEnable(0x0B44 /* GL_CULL_FACE */);

    if (pGlBlendFuncSeparate) {
        ((pfn_glBlendFuncSeparate)pGlBlendFuncSeparate)(
            (GLenum)s.prev_src_rgb, (GLenum)s.prev_dst_rgb,
            (GLenum)s.prev_src_a,   (GLenum)s.prev_dst_a);
    }

    s.active = false;
    g_sp.world_rendered = true;
}

static void sp_draw_fullscreen_quad(GLuint tex) {
    if (!tex) return;
    g_api.glBindTexture(0x0DE1 /* GL_TEXTURE_2D */, tex);
    g_api.glBegin(0x0007 /* GL_QUADS */);
    g_api.glTexCoord2f(0.0f, 0.0f); g_api.glVertex2f(-1.0f, -1.0f);
    g_api.glTexCoord2f(1.0f, 0.0f); g_api.glVertex2f( 1.0f, -1.0f);
    g_api.glTexCoord2f(1.0f, 1.0f); g_api.glVertex2f( 1.0f,  1.0f);
    g_api.glTexCoord2f(0.0f, 1.0f); g_api.glVertex2f(-1.0f,  1.0f);
    g_api.glEnd();
}

extern "C" void StreamProof_Present(unsigned int hud_gl_tex, int display_w, int display_h) {
    (void)display_w;
    (void)display_h;

    if (!StreamProof_IsActive()) {
        g_sp.world_rendered = false;
        return;
    }

    if (!g_sp.visible || !g_sp.hdc || !g_sp.glrc || !g_sp.hwnd) {
        g_sp.world_rendered = false;
        return;
    }

    HDC   mc_dc   = g_api.wglGetCurrentDC();
    HGLRC mc_glrc = g_api.wglGetCurrentContext();
    if (!mc_dc || !mc_glrc) {
        g_sp.world_rendered = false;
        return;
    }

    // Flush MC's pending FBO writes so shared textures are coherent in overlayGLRC
    g_api.glFlush();

    bool has_esp = g_sp.world_rendered && g_sp.esp_tex != 0;
    g_sp.world_rendered = false;

    if (!g_api.wglMakeCurrent(g_sp.hdc, g_sp.glrc)) {
        g_api.wglMakeCurrent(mc_dc, mc_glrc);
        return;
    }

    SP_RECT ocr = {};
    g_api.GetClientRect(g_sp.hwnd, &ocr);
    int ow = (int)(ocr.right - ocr.left);
    int oh = (int)(ocr.bottom - ocr.top);
    if (ow > 0 && oh > 0) {
        g_api.glViewport(0, 0, ow, oh);
        g_api.glDisable(0x0B71 /* GL_DEPTH_TEST */);
        g_api.glDisable(0x0B90 /* GL_STENCIL_TEST */);
        g_api.glDisable(0x0C11 /* GL_SCISSOR_TEST */);
        g_api.glDisable(0x0B44 /* GL_CULL_FACE */);
        g_api.glDisable(0x0B50 /* GL_LIGHTING */);
        g_api.glDisable(0x0BC0 /* GL_ALPHA_TEST */);
        g_api.glDisable(0x0B60 /* GL_FOG */);

        g_api.glColorMask(1, 1, 1, 1);
        g_api.glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        g_api.glClear(0x4000 /* GL_COLOR_BUFFER_BIT */);

        if (has_esp || hud_gl_tex != 0) {
            g_api.glMatrixMode(0x1701 /* GL_PROJECTION */);
            g_api.glLoadIdentity();
            g_api.glMatrixMode(0x1700 /* GL_MODELVIEW */);
            g_api.glLoadIdentity();

            g_api.glEnable(0x0DE1 /* GL_TEXTURE_2D */);
            g_api.glEnable(0x0BE2 /* GL_BLEND */);
            // Both esp_tex and NanoVG hud_gl_tex store premultiplied RGBA;
            // Windows DWM also expects premultiplied RGBA on the overlay surface.
            g_api.glBlendFunc(1 /* GL_ONE */, 0x0303 /* GL_ONE_MINUS_SRC_ALPHA */);
            g_api.glColor4f(1.0f, 1.0f, 1.0f, 1.0f);

            if (has_esp) {
                sp_draw_fullscreen_quad(g_sp.esp_tex);
            }
            if (hud_gl_tex != 0) {
                sp_draw_fullscreen_quad((GLuint)hud_gl_tex);
            }

            g_api.glBindTexture(0x0DE1, 0);
        }

        g_api.SwapBuffers(g_sp.hdc);
    }

    // Always restore Minecraft's OpenGL context before returning
    g_api.wglMakeCurrent(mc_dc, mc_glrc);
}

extern "C" void StreamProof_Shutdown(void) {
    if (g_sp.world_save.active) {
        StreamProof_EndWorldPass();
    }
    if (g_sp.borderless_active && g_sp.borderless_hwnd && g_api.IsWindow && g_api.IsWindow(g_sp.borderless_hwnd)) {
        StreamProof_ToggleBorderless(g_sp.borderless_hwnd);
    }
    sp_destroy_overlay();
    if (g_sp.class_registered && g_api.UnregisterClassW) {
        g_api.UnregisterClassW(kSpOverlayClassName, g_sp.hinst);
        g_sp.class_registered = false;
    }
    starline_logf("sp: shutdown complete");
}
