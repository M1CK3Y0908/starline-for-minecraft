// Interactive Live 3D Skin Preview Drawer for ClickGUI (Player ESP & Chams).
// Zero-CRT /NODEFAULTLIB compatible: dynamically loads winhttp.dll, decodes PNG skins
// via NanoVG's bundled stb_image, renders an accurate Minecraft 1.8.9 3D player model
// (Classic 4px arms vs Slim 3px arms + all outer layers) into an offscreen OpenGL FBO,
// and displays live real-time Player ESP and real-shader Chams previews inside ClickGUI.
#include "starline/engine.h"
#include "starline/gui_state.h"
#include "starline/insomnia_ui.h"
#include "starline/gui_preview.h"
#include "starline/gl_slots.h"
#include "starline/jids.h"
#include "starline/win32.h"
#include "starline/cjson.h"

#ifdef true
#undef true
#endif
#ifdef false
#undef false
#endif

// =========================================================================
// External Engine, NanoVG, stb_image, Player ESP, and Chams Symbols
// =========================================================================
struct GWinPrev { void *ig; double t; void *pad10; float w, h, scale; };
struct Color3Prev { float r, g, b; };

extern "C" {
    void   starline_logf(const char *fmt, ...);
    int    libc_snprintf(char *buf, size_t n, const char *fmt, ...);
    size_t libc_strlen(const char *s);
    int    libc_strcmp(const char *a, const char *b);
    void  *libc_malloc(size_t n);
    void   libc_free(void *ptr);
    void  *libc_memcpy(void *dst, const void *src, size_t n);
    float  libc_sinf(float x);
    float  libc_cosf(float x);
    double libc_floor(double x);
    double time_now(void);

    cJSON *cjson_parse(const char *value);
    void   cjson_delete(cJSON *item);
    cJSON *cjson_get_object_item(const cJSON *const object, const char *const string);

    // Bundled inside third_party/nanovg/src/nanovg.c
    unsigned char *stbi_load_from_memory(const unsigned char *buffer, int len, int *x, int *y, int *comp, int req_comp);
    void           stbi_image_free(void *retval_from_stbi_load);

    // JNI accessor already in engine
    void *java_call_entity_get_command_sender_name(Jvm *jvm, void *entity);

    // NanoVG bindings (src/platform/nvg_names.cpp)
    void     nvg_Save(void *nvg);
    void     nvg_Restore(void *nvg);
    void     nvg_GlobalAlpha(void *nvg, float a);
    void     nvg_Scissor(void *nvg, float x, float y, float w, float h);
    void     nvg_IntersectScissor(void *nvg, float x, float y, float w, float h);
    void     nvg_BeginPath(void *nvg);
    void     nvg_ClosePath(void *nvg);
    void     nvg_MoveTo(void *nvg, float x, float y);
    void     nvg_LineTo(void *nvg, float x, float y);
    void     nvg_Rect(void *nvg, float x, float y, float w, float h);
    void     nvg_RoundedRect(void *nvg, float x, float y, float w, float h, float r);
    void     nvg_Circle(void *nvg, float x, float y, float r);
    void     nvg_FillColor(void *nvg, InsCol *c);
    void     nvg_StrokeColor(void *nvg, InsCol *c);
    void     nvg_StrokeWidth(void *nvg, float w);
    void     nvg_Fill(void *nvg);
    void     nvg_Stroke(void *nvg);
    void     nvg_FontSize(void *nvg, float size);
    InsPaint nvg_image_pattern(void *nvg, float ox, float oy, float ex, float ey, float angle, int image, float alpha);
    void     nvg_FillPaint(void *nvg, InsPaint p);
    int      nvg_create_image_from_gl(void *nvg, unsigned int tex, int w, int h, int flags);
    void     nvg_delete_image(void *nvg, int image);
    float    nvg_text_bounds(void *nvg, float x, float y, const char *text, const char *end, const float *bounds);
    float    draw_text(void *window, InsRect r, unsigned align, unsigned font_slot, const char *text);
    bool     popup_is_open(GuiState *gui);
    void     open_colour_picker_colour_c(GuiState *gui, const char *label, Color3Prev *col, const Color3Prev *c, void *cb);
    void     copy_pair12(void *dst, const void *src);
    void     set_profile_dirty(unsigned char v);
    void     draw_module_description(GuiState *gui, void *window, void *cbArg, void *target, int key, unsigned char *hold, const InsRect *r);

    // Module descriptor
    extern char player_esp_module_descriptor[];

    // Player ESP finely-split 2D / 3D / Health / Nametag / Armor / Held / Filter settings
    extern unsigned char esp_2d_enabled_setting[];
    extern unsigned char esp_2d_style_setting[];
    extern unsigned char esp_2d_width_setting[];
    extern unsigned char esp_2d_outline_setting[];
    extern unsigned char esp_2d_team_color_setting[];
    extern unsigned char esp_2d_color_setting[];
    extern unsigned char esp_2d_alpha_setting[];
    extern unsigned char esp_2d_fill_enabled_setting[];
    extern unsigned char esp_2d_fill_color_setting[];
    extern unsigned char esp_2d_fill_alpha_setting[];

    extern unsigned char esp_3d_enabled_setting[];
    extern unsigned char esp_3d_width_setting[];
    extern unsigned char esp_3d_team_color_setting[];
    extern unsigned char esp_3d_color_setting[];
    extern unsigned char esp_3d_alpha_setting[];
    extern unsigned char esp_3d_fill_enabled_setting[];
    extern unsigned char esp_3d_fill_color_setting[];
    extern unsigned char esp_3d_fill_alpha_setting[];

    extern unsigned char player_esp_health_bar;
    extern unsigned char esp_hp_side_setting[];
    extern unsigned char esp_hp_off_x_setting[];
    extern unsigned char esp_hp_off_y_setting[];
    extern unsigned char esp_hp_width_setting[];
    extern unsigned char esp_hp_color_mode_setting[];
    extern unsigned char esp_hp_color_setting[];
    extern unsigned char esp_hp_absorb_setting[];
    extern unsigned char esp_hp_outline_setting[];

    extern unsigned char esp_nt_enabled_setting[];
    extern unsigned char esp_nt_side_setting[];
    extern unsigned char esp_nt_off_x_setting[];
    extern unsigned char esp_nt_off_y_setting[];
    extern unsigned char esp_nt_scale_setting[];
    extern unsigned char esp_nt_dist_scale_setting[];
    extern unsigned char esp_nt_show_name_setting[];
    extern unsigned char esp_nt_display_name_setting[];
    extern unsigned char esp_nt_show_hp_setting[];
    extern unsigned char esp_nt_hp_fmt_setting[];
    extern unsigned char esp_nt_show_absorb_setting[];
    extern unsigned char esp_nt_show_dist_setting[];
    extern unsigned char esp_nt_show_tags_setting[];
    extern unsigned char esp_nt_own_setting[];
    extern unsigned char esp_nt_shadow_setting[];
    extern unsigned char esp_nt_team_color_setting[];
    extern unsigned char esp_nt_color_setting[];
    extern unsigned char esp_nt_bg_setting[];
    extern unsigned char esp_nt_bg_color_setting[];
    extern unsigned char esp_nt_bg_alpha_setting[];
    extern unsigned char esp_nt_border_setting[];
    extern unsigned char esp_nt_border_color_setting[];
    extern unsigned char esp_nt_border_alpha_setting[];

    extern unsigned char esp_armor_enabled_setting[];
    extern unsigned char esp_armor_side_setting[];
    extern unsigned char esp_armor_off_x_setting[];
    extern unsigned char esp_armor_off_y_setting[];
    extern unsigned char esp_armor_scale_setting[];
    extern unsigned char esp_armor_bg_setting[];
    extern unsigned char esp_armor_durability_setting[];
    extern unsigned char esp_armor_enchants_setting[];

    extern unsigned char esp_held_enabled_setting[];
    extern unsigned char esp_held_side_setting[];
    extern unsigned char esp_held_off_x_setting[];
    extern unsigned char esp_held_off_y_setting[];
    extern unsigned char esp_held_scale_setting[];
    extern unsigned char esp_held_bg_setting[];
    extern unsigned char esp_held_overlay_setting[];
    extern unsigned char esp_held_enchants_setting[];

    extern float         player_esp_range;
    extern unsigned char player_esp_hide_friendlies;
    extern unsigned char player_esp_hurt_effect;
    extern unsigned char esp_friendly_color_override_setting[];
    extern Color3Prev    player_esp_friend_other_colour;
    extern unsigned char player_esp_override_target_color;
    extern Color3Prev    player_esp_target_colour;

    // Merged Chams & Glow settings (defined in chams.cpp)
    extern unsigned char esp_chams_enabled_setting[];
    extern unsigned char chams_ignore_self_setting[];
    extern unsigned char chams_through_walls_setting[];
    extern unsigned char chams_colored_setting[];
    extern unsigned char chams_style_setting[];
    extern unsigned char chams_color_setting[];
    extern unsigned char chams_color2_setting[];
    extern unsigned char chams_speed_setting[];
    extern unsigned char chams_opacity_setting[];
    extern unsigned char chams_wall_opacity_setting[];
    extern unsigned char chams_glow_outline_setting[];
    extern unsigned char chams_outline_color_setting[];
    extern unsigned char chams_outline_width_setting[];
    extern unsigned char chams_glow_radius_setting[];
    extern unsigned char chams_glow_strength_setting[];

    // Real Chams GLSL 120 shader helpers (src/logic/visual/chams.cpp)
    bool chams_preview_ensure_shaders(void);
    void chams_preview_bind_body(float dim, float alpha, float t_sec, float speed, int style);
    void chams_preview_bind_mask(float r, float g, float b);
    void chams_preview_draw_glow_quad(unsigned int mask_tex, int w, int h, float ow, float rad, float strength);
}

// =========================================================================
// GL Function Typedefs
// =========================================================================
typedef GLuint    (APIENTRY *pv_glCreateShader)(GLenum);
typedef void      (APIENTRY *pv_glShaderSource)(GLuint, GLsizei, const GLchar *const *, const GLint *);
typedef void      (APIENTRY *pv_glCompileShader)(GLuint);
typedef void      (APIENTRY *pv_glGetShaderiv)(GLuint, GLenum, GLint *);
typedef void      (APIENTRY *pv_glDeleteShader)(GLuint);
typedef GLuint    (APIENTRY *pv_glCreateProgram)(void);
typedef void      (APIENTRY *pv_glAttachShader)(GLuint, GLuint);
typedef void      (APIENTRY *pv_glLinkProgram)(GLuint);
typedef void      (APIENTRY *pv_glGetProgramiv)(GLuint, GLenum, GLint *);
typedef void      (APIENTRY *pv_glDeleteProgram)(GLuint);
typedef void      (APIENTRY *pv_glUseProgram)(GLuint);
typedef GLboolean (APIENTRY *pv_glIsProgram)(GLuint);
typedef GLint     (APIENTRY *pv_glGetUniformLocation)(GLuint, const GLchar *);
typedef void      (APIENTRY *pv_glUniform1i)(GLint, GLint);
typedef void      (APIENTRY *pv_glUniform1f)(GLint, GLfloat);
typedef void      (APIENTRY *pv_glUniform4f)(GLint, GLfloat, GLfloat, GLfloat, GLfloat);

typedef void      (APIENTRY *pv_glGenFramebuffers)(GLsizei, GLuint *);
typedef void      (APIENTRY *pv_glDeleteFramebuffers)(GLsizei, const GLuint *);
typedef void      (APIENTRY *pv_glBindFramebuffer)(GLenum, GLuint);
typedef void      (APIENTRY *pv_glFramebufferTexture2D)(GLenum, GLenum, GLenum, GLuint, GLint);
typedef void      (APIENTRY *pv_glGenRenderbuffers)(GLsizei, GLuint *);
typedef void      (APIENTRY *pv_glDeleteRenderbuffers)(GLsizei, const GLuint *);
typedef void      (APIENTRY *pv_glBindRenderbuffer)(GLenum, GLuint);
typedef void      (APIENTRY *pv_glRenderbufferStorage)(GLenum, GLenum, GLsizei, GLsizei);
typedef void      (APIENTRY *pv_glFramebufferRenderbuffer)(GLenum, GLenum, GLenum, GLuint);
typedef GLenum    (APIENTRY *pv_glCheckFramebufferStatus)(GLenum);

typedef void      (APIENTRY *pv_glGenTextures)(GLsizei, GLuint *);
typedef void      (APIENTRY *pv_glDeleteTextures)(GLsizei, const GLuint *);
typedef void      (APIENTRY *pv_glBindTexture)(GLenum, GLuint);
typedef void      (APIENTRY *pv_glActiveTexture)(GLenum);
typedef void      (APIENTRY *pv_glTexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *);
typedef void      (APIENTRY *pv_glTexParameteri)(GLenum, GLenum, GLint);
typedef void      (APIENTRY *pv_glPixelStorei)(GLenum, GLint);
typedef void      (APIENTRY *pv_glBindVertexArray)(GLuint);
typedef void      (APIENTRY *pv_glBindBuffer)(GLenum, GLuint);

typedef void      (APIENTRY *pv_glEnable)(GLenum);
typedef void      (APIENTRY *pv_glDisable)(GLenum);
typedef GLboolean (APIENTRY *pv_glIsEnabled)(GLenum);
typedef void      (APIENTRY *pv_glPolygonMode)(GLenum, GLenum);
typedef void      (APIENTRY *pv_glDepthFunc)(GLenum);
typedef void      (APIENTRY *pv_glBlendFunc)(GLenum, GLenum);
typedef void      (APIENTRY *pv_glBlendFuncSeparate)(GLenum, GLenum, GLenum, GLenum);
typedef void      (APIENTRY *pv_glDepthMask)(GLboolean);
typedef void      (APIENTRY *pv_glColorMask)(GLboolean, GLboolean, GLboolean, GLboolean);
typedef void      (APIENTRY *pv_glViewport)(GLint, GLint, GLsizei, GLsizei);
typedef void      (APIENTRY *pv_glClearColor)(GLfloat, GLfloat, GLfloat, GLfloat);
typedef void      (APIENTRY *pv_glClear)(GLbitfield);
typedef void      (APIENTRY *pv_glGetIntegerv)(GLenum, GLint *);
typedef void      (APIENTRY *pv_glGetFloatv)(GLenum, GLfloat *);
typedef void      (APIENTRY *pv_glGetBooleanv)(GLenum, GLboolean *);
typedef void      (APIENTRY *pv_glMatrixMode)(GLenum);
typedef void      (APIENTRY *pv_glPushMatrix)(void);
typedef void      (APIENTRY *pv_glPopMatrix)(void);
typedef void      (APIENTRY *pv_glLoadIdentity)(void);
typedef void      (APIENTRY *pv_glLoadMatrixf)(const GLfloat *);
typedef void      (APIENTRY *pv_glLineWidth)(GLfloat);
typedef void      (APIENTRY *pv_glBegin)(GLenum);
typedef void      (APIENTRY *pv_glEnd)(void);
typedef void      (APIENTRY *pv_glColor4f)(GLfloat, GLfloat, GLfloat, GLfloat);
typedef void      (APIENTRY *pv_glNormal3f)(GLfloat, GLfloat, GLfloat);
typedef void      (APIENTRY *pv_glTexCoord2f)(GLfloat, GLfloat);
typedef void      (APIENTRY *pv_glVertex3f)(GLfloat, GLfloat, GLfloat);

// =========================================================================
// Dynamic WinHTTP Loader (Zero-CRT HTTPS/HTTP for Mojang Skin Fetch)
// =========================================================================
typedef void *PV_HINTERNET;
typedef unsigned short PV_PORT;
typedef ULONG_PTR PV_DWORD_PTR;

#define PV_WINHTTP_ACCESS_TYPE_DEFAULT_PROXY 0u
#define PV_WINHTTP_FLAG_SECURE               0x00800000u
#define PV_WINHTTP_QUERY_STATUS_CODE         19u
#define PV_WINHTTP_QUERY_FLAG_NUMBER         0x20000000u

typedef PV_HINTERNET (WINAPI *pv_WinHttpOpen_t)(const wchar_t *, DWORD, const wchar_t *, const wchar_t *, DWORD);
typedef PV_HINTERNET (WINAPI *pv_WinHttpConnect_t)(PV_HINTERNET, const wchar_t *, PV_PORT, DWORD);
typedef PV_HINTERNET (WINAPI *pv_WinHttpOpenRequest_t)(PV_HINTERNET, const wchar_t *, const wchar_t *, const wchar_t *, const wchar_t *, const wchar_t **, DWORD);
typedef BOOL (WINAPI *pv_WinHttpSetTimeouts_t)(PV_HINTERNET, int, int, int, int);
typedef BOOL (WINAPI *pv_WinHttpSendRequest_t)(PV_HINTERNET, const wchar_t *, DWORD, void *, DWORD, DWORD, PV_DWORD_PTR);
typedef BOOL (WINAPI *pv_WinHttpReceiveResponse_t)(PV_HINTERNET, void *);
typedef BOOL (WINAPI *pv_WinHttpQueryHeaders_t)(PV_HINTERNET, DWORD, const wchar_t *, void *, DWORD *, DWORD *);
typedef BOOL (WINAPI *pv_WinHttpQueryDataAvailable_t)(PV_HINTERNET, DWORD *);
typedef BOOL (WINAPI *pv_WinHttpReadData_t)(PV_HINTERNET, void *, DWORD, DWORD *);
typedef BOOL (WINAPI *pv_WinHttpCloseHandle_t)(PV_HINTERNET);

static pv_WinHttpOpen_t               s_WinHttpOpen = 0;
static pv_WinHttpConnect_t            s_WinHttpConnect = 0;
static pv_WinHttpOpenRequest_t        s_WinHttpOpenRequest = 0;
static pv_WinHttpSetTimeouts_t        s_WinHttpSetTimeouts = 0;
static pv_WinHttpSendRequest_t        s_WinHttpSendRequest = 0;
static pv_WinHttpReceiveResponse_t    s_WinHttpReceiveResponse = 0;
static pv_WinHttpQueryHeaders_t       s_WinHttpQueryHeaders = 0;
static pv_WinHttpQueryDataAvailable_t s_WinHttpQueryDataAvailable = 0;
static pv_WinHttpReadData_t           s_WinHttpReadData = 0;
static pv_WinHttpCloseHandle_t        s_WinHttpCloseHandle = 0;

static bool pv_load_winhttp(void) {
    if (s_WinHttpOpen) return true;
    HMODULE h = LoadLibraryA("winhttp.dll");
    if (!h) return false;
    s_WinHttpOpen               = (pv_WinHttpOpen_t)GetProcAddress(h, "WinHttpOpen");
    s_WinHttpConnect            = (pv_WinHttpConnect_t)GetProcAddress(h, "WinHttpConnect");
    s_WinHttpOpenRequest        = (pv_WinHttpOpenRequest_t)GetProcAddress(h, "WinHttpOpenRequest");
    s_WinHttpSetTimeouts        = (pv_WinHttpSetTimeouts_t)GetProcAddress(h, "WinHttpSetTimeouts");
    s_WinHttpSendRequest        = (pv_WinHttpSendRequest_t)GetProcAddress(h, "WinHttpSendRequest");
    s_WinHttpReceiveResponse    = (pv_WinHttpReceiveResponse_t)GetProcAddress(h, "WinHttpReceiveResponse");
    s_WinHttpQueryHeaders       = (pv_WinHttpQueryHeaders_t)GetProcAddress(h, "WinHttpQueryHeaders");
    s_WinHttpQueryDataAvailable = (pv_WinHttpQueryDataAvailable_t)GetProcAddress(h, "WinHttpQueryDataAvailable");
    s_WinHttpReadData           = (pv_WinHttpReadData_t)GetProcAddress(h, "WinHttpReadData");
    s_WinHttpCloseHandle        = (pv_WinHttpCloseHandle_t)GetProcAddress(h, "WinHttpCloseHandle");
    return s_WinHttpOpen && s_WinHttpConnect && s_WinHttpOpenRequest &&
           s_WinHttpSendRequest && s_WinHttpReceiveResponse &&
           s_WinHttpQueryDataAvailable && s_WinHttpReadData && s_WinHttpCloseHandle;
}

// =========================================================================
// Preview State & Synchronization
// =========================================================================
enum {
    PV_MODE_NONE       = 0,
    PV_MODE_PLAYER_ESP = 1,
    PV_MODE_CHAMS      = 2
};

enum {
    SKIN_ST_IDLE     = 0,
    SKIN_ST_LOADING  = 1,
    SKIN_ST_READY    = 2,
    SKIN_ST_FALLBACK = 3
};

static const int PV_FBO_W = 360;
static const int PV_FBO_H = 480;

static unsigned char g_pv_lock = 0;
static inline void pv_lock(void) {
    while (__atomic_exchange_n(&g_pv_lock, 1, __ATOMIC_SEQ_CST)) __builtin_ia32_pause();
}
static inline void pv_unlock(void) {
    __atomic_store_n(&g_pv_lock, 0, __ATOMIC_SEQ_CST);
}

static volatile long g_pv_shutting_down = 0;
static volatile long g_pv_active_workers = 0;
static unsigned char g_pv_http_lock = 0;
static inline void pv_http_lock(void) {
    while (__atomic_exchange_n(&g_pv_http_lock, 1, __ATOMIC_SEQ_CST)) __builtin_ia32_pause();
}
static inline void pv_http_unlock(void) {
    __atomic_store_n(&g_pv_http_lock, 0, __ATOMIC_SEQ_CST);
}
#define PV_MAX_HTTP 8
static PV_HINTERNET g_pv_http_handles[PV_MAX_HTTP] = {};

static int pv_http_track(PV_HINTERNET h) {
    if (!h) return -1;
    pv_http_lock();
    if (__atomic_load_n(&g_pv_shutting_down, __ATOMIC_SEQ_CST)) {
        pv_http_unlock();
        if (s_WinHttpCloseHandle) s_WinHttpCloseHandle(h);
        return -2;
    }
    int slot = -1;
    for (int i = 0; i < PV_MAX_HTTP; i++) {
        if (!g_pv_http_handles[i]) { g_pv_http_handles[i] = h; slot = i; break; }
    }
    pv_http_unlock();
    return slot;
}

static void pv_http_release(int slot, PV_HINTERNET fallback) {
    PV_HINTERNET h = 0;
    if (slot >= 0 && slot < PV_MAX_HTTP) {
        pv_http_lock();
        h = g_pv_http_handles[slot];
        g_pv_http_handles[slot] = 0;
        pv_http_unlock();
    } else if (slot == -1) {
        h = fallback;
    }
    if (h && s_WinHttpCloseHandle) s_WinHttpCloseHandle(h);
}

struct PreviewState {
    // IGN & async skin data (protected by pv_lock)
    char          local_ign[24];
    char          fetched_ign[24];
    int           skin_status;      // SKIN_ST_*
    char          status_note[32];
    bool          is_slim;          // true = Alex 3px arms, false = Steve 4px arms
    unsigned char *pending_rgba;
    int           pending_w;
    int           pending_h;
    bool          pending_is_slim;
    bool          pending_upload;
    double        last_ign_poll;

    // GL resources (render thread only)
    GLuint fbo;
    GLuint color_tex;
    GLuint depth_rbo;
    GLuint mask_fbo;
    GLuint mask_tex;
    GLuint mask_rbo;
    GLuint skin_tex;
    bool   skin_has_custom;
    int    nvg_img;
    void  *nvg_owner;

    GLuint prog_skin;
    GLint  u_skin_tex;
    GLint  u_skin_tint;
    bool   skin_shader_tried;

    // Interactive canvas & floating micro-popover state
    int    pop_kind;           // PopKind
    float  pop_anim;           // 0..1 smooth open animation
    float  pop_ax, pop_ay;     // anchor point in screen coords
    bool   pop_opened_frame;   // prevents same-frame outside-click close
    void  *pop_slider_id;      // active dragged slider inside popover

    // Direct-on-model drag state (supports true continuous 2D dragging for all overlay elements!)
    int    drag_zone;          // HitZone
    bool   drag_moved;
    float  drag_sx, drag_sy;
    float  drag_elem_cx0;
    float  drag_elem_cy0;
    float  drag_start_val;
    int    drag_target_fill;   // 0 = 2D fill, 1 = 3D fill

    // Temporary Chams behind-wall split preview (only while adjusting Wall opacity)
    bool   wall_preview_want;
    float  wall_preview_anim;

    // Last drawn stage bounds (used to keep popovers from obscuring model center)
    InsRect last_stage;
};

static PreviewState g_pv = {
    {}, {}, SKIN_ST_IDLE, {}, false, 0, 0, 0, false, false, 0.0,
    0, 0, 0, 0, 0, 0, 0, false, 0, 0,
    0, -1, -1, false,
    0, 0.0f, 0.0f, 0.0f, false, 0,
    0, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0,
    false, 0.0f,
    {0, 0, 0, 0}
};

// =========================================================================
// String, Base64, and URL Helpers
// =========================================================================
static void pv_copy_str(char *dst, int cap, const char *src) {
    if (!dst || cap <= 0) return;
    if (!src) { dst[0] = 0; return; }
    int i = 0;
    while (src[i] && i + 1 < cap) { dst[i] = src[i]; i++; }
    dst[i] = 0;
}

static bool pv_ieq(const char *a, const char *b) {
    if (!a || !b) return false;
    while (*a && *b) {
        char ca = (*a >= 'A' && *a <= 'Z') ? (char)(*a + 32) : *a;
        char cb = (*b >= 'A' && *b <= 'Z') ? (char)(*b + 32) : *b;
        if (ca != cb) return false;
        a++; b++;
    }
    return *a == 0 && *b == 0;
}

static void pv_ascii_to_wide(const char *src, wchar_t *dst, int cap) {
    if (!dst || cap <= 0) return;
    if (!src) { dst[0] = 0; return; }
    int i = 0;
    while (src[i] && i + 1 < cap) { dst[i] = (wchar_t)(unsigned char)src[i]; i++; }
    dst[i] = 0;
}

static void pv_clean_ign(const char *raw, char out[24]) {
    out[0] = 0;
    if (!raw) return;
    int j = 0;
    for (int i = 0; raw[i] && j < 16; i++) {
        unsigned char c = (unsigned char)raw[i];
        // Strip UTF-8 Minecraft section sign (§ = 0xC2 0xA7) + color code char
        if (c == 0xC2u && (unsigned char)raw[i + 1] == 0xA7u) {
            i++;
            if (raw[i + 1]) i++;
            continue;
        }
        if (c == 0xA7u) {
            if (raw[i + 1]) i++;
            continue;
        }
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_') {
            out[j++] = (char)c;
        }
    }
    out[j] = 0;
}

static int pv_b64_val(unsigned char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

static char *pv_base64_decode(const char *src, size_t *out_len) {
    if (out_len) *out_len = 0;
    if (!src) return 0;
    size_t len = libc_strlen(src);
    if (len == 0 || len > 131072) return 0;
    size_t cap = (len * 3) / 4 + 4;
    char *dst = (char *)libc_malloc(cap);
    if (!dst) return 0;
    size_t out = 0;
    unsigned int buf = 0;
    int bits = 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c == '=') break;
        int v = pv_b64_val(c);
        if (v < 0) continue;
        buf = (buf << 6) | (unsigned int)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (out + 1 < cap) dst[out++] = (char)((buf >> bits) & 0xFFu);
        }
    }
    dst[out] = 0;
    if (out_len) *out_len = out;
    return dst;
}

static const char *pv_json_str(const cJSON *obj, const char *key) {
    if (!obj) return 0;
    cJSON *it = cjson_get_object_item(obj, key);
    if (!it || (it->type & 0xFF) != cJSON_String || !it->valuestring) return 0;
    return it->valuestring;
}

// =========================================================================
// WinHTTP GET Helper (supports HTTP & HTTPS, binary-safe, abortable on unload)
// =========================================================================
static unsigned char *pv_http_get(const wchar_t *host, PV_PORT port, const wchar_t *path,
                                  bool secure, DWORD *out_status, size_t *out_len, size_t max_bytes) {
    if (out_status) *out_status = 0;
    if (out_len) *out_len = 0;
    if (__atomic_load_n(&g_pv_shutting_down, __ATOMIC_SEQ_CST)) return 0;
    if (!pv_load_winhttp()) return 0;

    PV_HINTERNET hSession = s_WinHttpOpen(L"StarlineClient/1.0", PV_WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, 0, 0, 0);
    if (!hSession) return 0;
    int s_slot = pv_http_track(hSession);
    if (s_slot == -2) return 0;
    if (s_WinHttpSetTimeouts) s_WinHttpSetTimeouts(hSession, 4000, 4000, 5000, 7000);

    PV_HINTERNET hConnect = s_WinHttpConnect(hSession, host, port, 0);
    if (!hConnect) { pv_http_release(s_slot, hSession); return 0; }
    int c_slot = pv_http_track(hConnect);
    if (c_slot == -2) { pv_http_release(s_slot, hSession); return 0; }

    DWORD flags = secure ? PV_WINHTTP_FLAG_SECURE : 0u;
    PV_HINTERNET hRequest = s_WinHttpOpenRequest(hConnect, L"GET", path, 0, 0, 0, flags);
    if (!hRequest) {
        pv_http_release(c_slot, hConnect);
        pv_http_release(s_slot, hSession);
        return 0;
    }
    int r_slot = pv_http_track(hRequest);
    if (r_slot == -2) {
        pv_http_release(c_slot, hConnect);
        pv_http_release(s_slot, hSession);
        return 0;
    }

    unsigned char *result = 0;
    if (s_WinHttpSendRequest(hRequest, 0, 0, 0, 0, 0, 0) &&
        s_WinHttpReceiveResponse(hRequest, 0)) {
        DWORD status = 0, slen = sizeof(status);
        if (s_WinHttpQueryHeaders) {
            s_WinHttpQueryHeaders(hRequest, PV_WINHTTP_QUERY_STATUS_CODE | PV_WINHTTP_QUERY_FLAG_NUMBER,
                                  0, &status, &slen, 0);
        }
        if (out_status) *out_status = status;

        size_t cap = 16384;
        size_t used = 0;
        unsigned char *buf = (unsigned char *)libc_malloc(cap);
        bool ok = (buf != 0);
        while (ok && !__atomic_load_n(&g_pv_shutting_down, __ATOMIC_SEQ_CST)) {
            DWORD avail = 0;
            if (!s_WinHttpQueryDataAvailable(hRequest, &avail)) { ok = false; break; }
            if (avail == 0) break;
            if (used + avail + 1 > max_bytes) { ok = false; break; }
            if (used + avail + 1 > cap) {
                size_t ncap = cap * 2;
                while (ncap < used + avail + 1) ncap *= 2;
                unsigned char *nb = (unsigned char *)libc_malloc(ncap);
                if (!nb) { ok = false; break; }
                if (used > 0) libc_memcpy(nb, buf, used);
                libc_free(buf);
                buf = nb;
                cap = ncap;
            }
            DWORD got = 0;
            if (!s_WinHttpReadData(hRequest, buf + used, avail, &got)) { ok = false; break; }
            if (got == 0) break;
            used += got;
        }
        if (ok && buf && !__atomic_load_n(&g_pv_shutting_down, __ATOMIC_SEQ_CST)) {
            buf[used] = 0;
            result = buf;
            if (out_len) *out_len = used;
        } else if (buf) {
            libc_free(buf);
        }
    }

    pv_http_release(r_slot, hRequest);
    pv_http_release(c_slot, hConnect);
    pv_http_release(s_slot, hSession);
    return result;
}

// =========================================================================
// Legacy 64x32 -> Modern 64x64 Skin Converter & Procedural Fallback Steve Skin
// =========================================================================
static void pv_copy_rect_flipx(const unsigned char *src, int sw,
                               unsigned char *dst, int dw,
                               int sx, int sy, int dx, int dy, int w, int h) {
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const unsigned char *sp = src + ((sy + y) * sw + (sx + (w - 1 - x))) * 4;
            unsigned char *dp = dst + ((dy + y) * dw + (dx + x)) * 4;
            dp[0] = sp[0]; dp[1] = sp[1]; dp[2] = sp[2]; dp[3] = 255;
        }
    }
}

static void pv_set_rect_opaque(unsigned char *rgba, int stride, int x0, int y0, int w, int h) {
    for (int y = y0; y < y0 + h; y++) {
        for (int x = x0; x < x0 + w; x++) {
            rgba[(y * stride + x) * 4 + 3] = 255;
        }
    }
}

static unsigned char *pv_normalize_skin_rgba(const unsigned char *src, int w, int h, int *out_w, int *out_h) {
    if (!src || w < 32 || h < 16 || w > 1024 || h > 1024) return 0;

    // Legacy 2:1 skin (e.g. 64x32) -> upscale canvas to square 64x64 (or w x w) mirroring right limb to left
    if (w == h * 2) {
        int nh = w;
        unsigned char *dst = (unsigned char *)libc_malloc((size_t)w * (size_t)nh * 4);
        if (!dst) return 0;
        __builtin_memset(dst, 0, (size_t)w * (size_t)nh * 4);
        libc_memcpy(dst, src, (size_t)w * (size_t)h * 4);

        int s = w / 64;
        if (s < 1) s = 1;
        // Mirror Right Leg (0,16) -> Left Leg (16,48)
        pv_copy_rect_flipx(src, w, dst, w,  4*s, 16*s, 20*s, 48*s, 4*s,  4*s); // top
        pv_copy_rect_flipx(src, w, dst, w,  8*s, 16*s, 24*s, 48*s, 4*s,  4*s); // bottom
        pv_copy_rect_flipx(src, w, dst, w,  8*s, 20*s, 16*s, 52*s, 4*s, 12*s); // right<-left
        pv_copy_rect_flipx(src, w, dst, w,  4*s, 20*s, 20*s, 52*s, 4*s, 12*s); // front
        pv_copy_rect_flipx(src, w, dst, w,  0*s, 20*s, 24*s, 52*s, 4*s, 12*s); // left<-right
        pv_copy_rect_flipx(src, w, dst, w, 12*s, 20*s, 28*s, 52*s, 4*s, 12*s); // back

        // Mirror Right Arm (40,16) -> Left Arm (32,48)
        pv_copy_rect_flipx(src, w, dst, w, 44*s, 16*s, 36*s, 48*s, 4*s,  4*s);
        pv_copy_rect_flipx(src, w, dst, w, 48*s, 16*s, 40*s, 48*s, 4*s,  4*s);
        pv_copy_rect_flipx(src, w, dst, w, 48*s, 20*s, 32*s, 52*s, 4*s, 12*s);
        pv_copy_rect_flipx(src, w, dst, w, 44*s, 20*s, 36*s, 52*s, 4*s, 12*s);
        pv_copy_rect_flipx(src, w, dst, w, 40*s, 20*s, 40*s, 52*s, 4*s, 12*s);
        pv_copy_rect_flipx(src, w, dst, w, 52*s, 20*s, 44*s, 52*s, 4*s, 12*s);

        // Enforce opaque alpha on base-layer regions (matches vanilla MC ImageBufferDownload)
        pv_set_rect_opaque(dst, w,  0,    0,    32*s, 16*s);
        pv_set_rect_opaque(dst, w,  0,    16*s, 64*s, 16*s);
        pv_set_rect_opaque(dst, w, 16*s,  48*s, 32*s, 16*s);
        *out_w = w;
        *out_h = nh;
        return dst;
    }

    unsigned char *dst = (unsigned char *)libc_malloc((size_t)w * (size_t)h * 4);
    if (!dst) return 0;
    libc_memcpy(dst, src, (size_t)w * (size_t)h * 4);
    if (w == h && w >= 64) {
        int s = w / 64;
        pv_set_rect_opaque(dst, w,  0,    0,    32*s, 16*s);
        pv_set_rect_opaque(dst, w,  0,    16*s, 64*s, 16*s);
        pv_set_rect_opaque(dst, w, 16*s,  48*s, 32*s, 16*s);
    }
    *out_w = w;
    *out_h = h;
    return dst;
}

static void pv_fill_px(unsigned char *img, int x0, int y0, int w, int h,
                       unsigned char r, unsigned char g, unsigned char b, unsigned char a) {
    for (int y = y0; y < y0 + h; y++) {
        for (int x = x0; x < x0 + w; x++) {
            if (x < 0 || x >= 64 || y < 0 || y >= 64) continue;
            unsigned char *p = img + (y * 64 + x) * 4;
            p[0] = r; p[1] = g; p[2] = b; p[3] = a;
        }
    }
}

// Built-in crisp classic Steve 64x64 fallback texture (shown instantly while loading or offline)
static void pv_build_fallback_steve(unsigned char out[64 * 64 * 4]) {
    __builtin_memset(out, 0, 64 * 64 * 4);
    // Head base (skin tone)
    pv_fill_px(out,  0,  0, 32, 16, 198, 150, 118, 255);
    // Hair top + sides + back + bangs
    pv_fill_px(out,  8,  0,  8,  8,  52,  36,  22, 255); // top
    pv_fill_px(out,  0,  8,  8,  3,  52,  36,  22, 255); // right hair
    pv_fill_px(out, 16,  8,  8,  3,  52,  36,  22, 255); // left hair
    pv_fill_px(out, 24,  8,  8,  6,  52,  36,  22, 255); // back hair
    pv_fill_px(out,  8,  8,  8,  2,  52,  36,  22, 255); // bangs
    pv_fill_px(out,  8, 10,  1,  1,  52,  36,  22, 255);
    pv_fill_px(out, 15, 10,  1,  1,  52,  36,  22, 255);
    // Eyes (white + indigo pupils) & mouth/beard
    pv_fill_px(out,  9, 12,  1,  1, 248, 248, 252, 255);
    pv_fill_px(out, 10, 12,  1,  1,  68,  64, 158, 255);
    pv_fill_px(out, 13, 12,  1,  1,  68,  64, 158, 255);
    pv_fill_px(out, 14, 12,  1,  1, 248, 248, 252, 255);
    pv_fill_px(out, 11, 13,  2,  1, 160, 110,  84, 255); // nose
    pv_fill_px(out, 10, 14,  4,  2,  92,  58,  38, 255); // beard
    pv_fill_px(out, 11, 14,  2,  1, 174, 118,  94, 255); // mouth
    // Torso (teal shirt + subtle collar shading)
    pv_fill_px(out, 16, 16, 24, 16,  38, 162, 172, 255);
    pv_fill_px(out, 22, 20,  4,  2, 186, 140, 110, 255); // neck V
    pv_fill_px(out, 20, 30,  8,  2,  30, 132, 142, 255); // hem shade
    // Right & Left Arms (sleeve + forearm)
    pv_fill_px(out, 40, 16, 16, 16, 194, 146, 114, 255);
    pv_fill_px(out, 40, 16, 16,  8,  38, 162, 172, 255);
    pv_fill_px(out, 32, 48, 16, 16, 194, 146, 114, 255);
    pv_fill_px(out, 32, 48, 16,  8,  38, 162, 172, 255);
    // Right & Left Legs (denim jeans + dark sneakers)
    pv_fill_px(out,  0, 16, 16, 16,  52,  66, 142, 255);
    pv_fill_px(out,  0, 29, 16,  3,  68,  68,  76, 255);
    pv_fill_px(out, 16, 48, 16, 16,  52,  66, 142, 255);
    pv_fill_px(out, 16, 61, 16,  3,  68,  68,  76, 255);
}

// =========================================================================
// Async Mojang Skin Lookup Worker Thread
// =========================================================================
struct SkinJob {
    char ign[24];
};

static bool pv_parse_url_parts(const char *url, char host_out[128], char path_out[256], bool *secure_out) {
    if (!url || !url[0]) return false;
    bool secure = false;
    const char *p = url;
    if (p[0]=='h' && p[1]=='t' && p[2]=='t' && p[3]=='p' && p[4]=='s' && p[5]==':' && p[6]=='/' && p[7]=='/') {
        secure = true;
        p += 8;
    } else if (p[0]=='h' && p[1]=='t' && p[2]=='t' && p[3]=='p' && p[4]==':' && p[5]=='/' && p[6]=='/') {
        secure = false;
        p += 7;
    } else {
        return false;
    }
    int hi = 0;
    while (*p && *p != '/' && hi < 126) host_out[hi++] = *p++;
    host_out[hi] = 0;
    if (hi == 0) return false;
    if (*p == '/') {
        pv_copy_str(path_out, 256, p);
    } else {
        path_out[0] = '/'; path_out[1] = 0;
    }
    *secure_out = secure;
    return true;
}

static DWORD WINAPI pv_skin_worker(LPVOID param) {
    SkinJob *job = (SkinJob *)param;
    if (!job) {
        __atomic_sub_fetch(&g_pv_active_workers, 1, __ATOMIC_SEQ_CST);
        return 0;
    }

    char ign[24];
    pv_copy_str(ign, sizeof(ign), job->ign);
    libc_free(job);

    char uuid[40] = {};
    char skin_url[256] = {};
    bool is_slim = false;
    bool got_meta = false;
    unsigned char *rgba = 0;
    int img_w = 0, img_h = 0;
    char note[32] = "Offline";

    // 1) IGN -> Mojang UUID
    {
        char path_a[96];
        wchar_t path_w[96];
        libc_snprintf(path_a, sizeof(path_a), "/users/profiles/minecraft/%s", ign);
        pv_ascii_to_wide(path_a, path_w, 96);

        DWORD st = 0; size_t len = 0;
        unsigned char *body = pv_http_get(L"api.mojang.com", 443, path_w, true, &st, &len, 65536);
        if (!body || (st != 200 && st != 204 && st != 404)) {
            if (body) { libc_free(body); body = 0; }
            libc_snprintf(path_a, sizeof(path_a), "/minecraft/profile/lookup/name/%s", ign);
            pv_ascii_to_wide(path_a, path_w, 96);
            body = pv_http_get(L"api.minecraftservices.com", 443, path_w, true, &st, &len, 65536);
        }
        if (body) {
            if (st == 200) {
                cJSON *root = cjson_parse((const char *)body);
                const char *id = pv_json_str(root, "id");
                if (id && libc_strlen(id) >= 32) pv_copy_str(uuid, sizeof(uuid), id);
                if (root) cjson_delete(root);
            } else if (st == 204 || st == 404) {
                pv_copy_str(note, sizeof(note), "Not found");
            }
            libc_free(body);
        }
    }

    // 2) UUID -> SessionServer signed profile -> Base64 textures JSON -> SKIN.url + metadata.model
    if (uuid[0] && !__atomic_load_n(&g_pv_shutting_down, __ATOMIC_SEQ_CST)) {
        char path_a[128];
        wchar_t path_w[128];
        libc_snprintf(path_a, sizeof(path_a), "/session/minecraft/profile/%s", uuid);
        pv_ascii_to_wide(path_a, path_w, 128);

        DWORD st = 0; size_t len = 0;
        unsigned char *body = pv_http_get(L"sessionserver.mojang.com", 443, path_w, true, &st, &len, 131072);
        if (body) {
            if (st == 200) {
                cJSON *root = cjson_parse((const char *)body);
                cJSON *props = root ? cjson_get_object_item(root, "properties") : 0;
                if (props && (props->type & 0xFF) == cJSON_Array) {
                    for (cJSON *it = props->child; it; it = it->next) {
                        const char *pname = pv_json_str(it, "name");
                        const char *pval  = pv_json_str(it, "value");
                        if (pname && pval && libc_strcmp(pname, "textures") == 0) {
                            size_t dlen = 0;
                            char *decoded = pv_base64_decode(pval, &dlen);
                            if (decoded) {
                                cJSON *troot = cjson_parse(decoded);
                                libc_free(decoded);
                                cJSON *textures = troot ? cjson_get_object_item(troot, "textures") : 0;
                                cJSON *skin = textures ? cjson_get_object_item(textures, "SKIN") : 0;
                                if (skin) {
                                    const char *url = pv_json_str(skin, "url");
                                    if (url && url[0]) pv_copy_str(skin_url, sizeof(skin_url), url);
                                    cJSON *meta = cjson_get_object_item(skin, "metadata");
                                    const char *model = pv_json_str(meta, "model");
                                    if (model && pv_ieq(model, "slim")) is_slim = true;
                                    else is_slim = false;
                                    got_meta = true;
                                }
                                if (troot) cjson_delete(troot);
                            }
                            break;
                        }
                    }
                }
                if (root) cjson_delete(root);
            }
            libc_free(body);
        }
    }

    // 3) Download skin PNG & decode to RGBA via stb_image
    if (skin_url[0] && !__atomic_load_n(&g_pv_shutting_down, __ATOMIC_SEQ_CST)) {
        char host_a[128], path_a[256];
        bool secure = false;
        if (pv_parse_url_parts(skin_url, host_a, path_a, &secure)) {
            wchar_t host_w[128], path_w[256];
            pv_ascii_to_wide(host_a, host_w, 128);
            pv_ascii_to_wide(path_a, path_w, 256);

            DWORD st = 0; size_t png_len = 0;
            // Try HTTPS first on textures.minecraft.net, fallback to HTTP if needed
            unsigned char *png = pv_http_get(host_w, 443, path_w, true, &st, &png_len, 2 * 1024 * 1024);
            if (!png || st != 200 || png_len < 16) {
                if (png) { libc_free(png); png = 0; }
                png = pv_http_get(host_w, 80, path_w, false, &st, &png_len, 2 * 1024 * 1024);
            }
            if (png && st == 200 && png_len >= 16) {
                int w = 0, h = 0, comp = 0;
                unsigned char *raw = stbi_load_from_memory(png, (int)png_len, &w, &h, &comp, 4);
                if (raw) {
                    rgba = pv_normalize_skin_rgba(raw, w, h, &img_w, &img_h);
                    stbi_image_free(raw);
                    if (rgba && !got_meta && img_w == 64 && img_h == 64) {
                        // Heuristic fallback only if Mojang metadata was missing
                        is_slim = (rgba[(20 * 64 + 54) * 4 + 3] == 0);
                    }
                }
            }
            if (png) libc_free(png);
        }
    }

    if (!__atomic_load_n(&g_pv_shutting_down, __ATOMIC_SEQ_CST)) {
        pv_lock();
        if (rgba && img_w > 0 && img_h > 0) {
            if (g_pv.pending_rgba) libc_free(g_pv.pending_rgba);
            g_pv.pending_rgba    = rgba;
            g_pv.pending_w       = img_w;
            g_pv.pending_h       = img_h;
            g_pv.pending_is_slim = is_slim;
            g_pv.pending_upload  = true;
            g_pv.is_slim         = is_slim;
            g_pv.skin_status     = SKIN_ST_READY;
            pv_copy_str(g_pv.status_note, sizeof(g_pv.status_note), is_slim ? "Slim (3px)" : "Classic (4px)");
            starline_logf("preview: loaded skin for '%s' (%dx%d, %s)", ign, img_w, img_h, is_slim ? "slim" : "classic");
            rgba = 0;
        } else {
            g_pv.skin_status = SKIN_ST_FALLBACK;
            g_pv.is_slim = false;
            pv_copy_str(g_pv.status_note, sizeof(g_pv.status_note), note[0] ? note : "Classic (Steve)");
            starline_logf("preview: using default Steve skin for '%s' (%s)", ign, g_pv.status_note);
        }
        pv_unlock();
    }
    if (rgba) libc_free(rgba);

    __atomic_sub_fetch(&g_pv_active_workers, 1, __ATOMIC_SEQ_CST);
    return 0;
}

static void pv_trigger_skin_fetch(const char *ign, bool force) {
    if (__atomic_load_n(&g_pv_shutting_down, __ATOMIC_SEQ_CST)) return;
    if (!ign || !ign[0]) return;

    pv_lock();
    bool same = pv_ieq(g_pv.fetched_ign, ign);
    if (!force && same && (g_pv.skin_status == SKIN_ST_LOADING || g_pv.skin_status == SKIN_ST_READY || g_pv.skin_status == SKIN_ST_FALLBACK)) {
        pv_unlock();
        return;
    }
    if (g_pv.skin_status == SKIN_ST_LOADING && same) {
        pv_unlock();
        return;
    }
    pv_copy_str(g_pv.fetched_ign, sizeof(g_pv.fetched_ign), ign);
    g_pv.skin_status = SKIN_ST_LOADING;
    pv_copy_str(g_pv.status_note, sizeof(g_pv.status_note), "Fetching...");
    pv_unlock();

    SkinJob *job = (SkinJob *)libc_malloc(sizeof(SkinJob));
    if (!job) return;
    __builtin_memset(job, 0, sizeof(SkinJob));
    pv_copy_str(job->ign, sizeof(job->ign), ign);

    __atomic_add_fetch(&g_pv_active_workers, 1, __ATOMIC_SEQ_CST);
    HANDLE h = CreateThread(0, 0, pv_skin_worker, job, 0, 0);
    if (h) {
        CloseHandle(h);
    } else {
        __atomic_sub_fetch(&g_pv_active_workers, 1, __ATOMIC_SEQ_CST);
        libc_free(job);
        pv_lock();
        g_pv.skin_status = SKIN_ST_FALLBACK;
        pv_copy_str(g_pv.status_note, sizeof(g_pv.status_note), "Classic (Steve)");
        pv_unlock();
    }
}

// =========================================================================
// Local Player IGN Detection (In-World Entity + Main-Menu Session Fallback)
// =========================================================================
static void pv_read_session_username_jni(Jvm *jvm, void *minecraft, char out[24]) {
    out[0] = 0;
    if (!jvm || !jvm->env || !minecraft) return;
    JNIEnv *env = jvm->env;
    jclass mcCls = (*env)->GetObjectClass(env, (jobject)minecraft);
    if (!mcCls) return;

    static const char *const kGetSessNames[3] = { "getSession", "func_110432_I", "L" };
    static const char *const kGetSessSigs[2]  = { "()Lnet/minecraft/util/Session;", "()Lavm;" };
    jmethodID midSess = 0;
    for (int i = 0; i < 3 && !midSess; i++) {
        for (int j = 0; j < 2 && !midSess; j++) {
            midSess = (*env)->GetMethodID(env, mcCls, kGetSessNames[i], kGetSessSigs[j]);
            if (!midSess) (*env)->ExceptionClear(env);
        }
    }
    (*env)->DeleteLocalRef(env, mcCls);
    if (!midSess) return;

    jobject sess = (*env)->CallObjectMethod(env, (jobject)minecraft, midSess);
    if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); sess = 0; }
    if (!sess) return;

    jclass sCls = (*env)->GetObjectClass(env, sess);
    if (sCls) {
        static const char *const kUserNames[3] = { "getUsername", "func_111285_a", "c" };
        jmethodID midUser = 0;
        for (int i = 0; i < 3 && !midUser; i++) {
            midUser = (*env)->GetMethodID(env, sCls, kUserNames[i], "()Ljava/lang/String;");
            if (!midUser) (*env)->ExceptionClear(env);
        }
        (*env)->DeleteLocalRef(env, sCls);
        if (midUser) {
            jstring js = (jstring)(*env)->CallObjectMethod(env, sess, midUser);
            if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); js = 0; }
            if (js) {
                const char *u = (*env)->GetStringUTFChars(env, js, 0);
                if (u) {
                    pv_clean_ign(u, out);
                    (*env)->ReleaseStringUTFChars(env, js, u);
                }
                (*env)->DeleteLocalRef(env, js);
            }
        }
    }
    (*env)->DeleteLocalRef(env, sess);
}

extern "C" void gui_preview_tick_ign(void *jvm_ptr, void *minecraft, void *local_player) {
    if (!jvm_ptr || __atomic_load_n(&g_pv_shutting_down, __ATOMIC_SEQ_CST)) return;
    double now = time_now();
    if (now - g_pv.last_ign_poll < 1.25 && g_pv.local_ign[0]) return;
    g_pv.last_ign_poll = now;

    Jvm *jvm = (Jvm *)jvm_ptr;
    JNIEnv *env = jvm->env;
    if (!env) return;

    char detected[24] = {};
    if (local_player) {
        jstring js = (jstring)java_call_entity_get_command_sender_name(jvm, local_player);
        if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); js = 0; }
        if (js) {
            const char *u = (*env)->GetStringUTFChars(env, js, 0);
            if (u) {
                pv_clean_ign(u, detected);
                (*env)->ReleaseStringUTFChars(env, js, u);
            }
            (*env)->DeleteLocalRef(env, js);
        }
    }
    if (!detected[0] && minecraft) {
        pv_read_session_username_jni(jvm, minecraft, detected);
    }

    if (detected[0]) {
        bool changed = false;
        pv_lock();
        if (!pv_ieq(g_pv.local_ign, detected)) {
            pv_copy_str(g_pv.local_ign, sizeof(g_pv.local_ign), detected);
            changed = true;
        }
        pv_unlock();
        if (changed) {
            pv_trigger_skin_fetch(detected, false);
        }
    }
}

// =========================================================================
// Studio Skin Shader (GLSL 120: crisp pixel-art skin + soft 3-point lighting)
// =========================================================================
static const char *kPvSkinVert =
    "#version 120\n"
    "varying vec2 vUv;\n"
    "varying vec3 vNorm;\n"
    "varying vec3 vViewPos;\n"
    "void main() {\n"
    "    vUv = gl_MultiTexCoord0.st;\n"
    "    vec4 vp = gl_ModelViewMatrix * gl_Vertex;\n"
    "    vViewPos = vp.xyz;\n"
    "    vNorm = gl_NormalMatrix * gl_Normal;\n"
    "    gl_Position = ftransform();\n"
    "}\n";

static const char *kPvSkinFrag =
    "#version 120\n"
    "uniform sampler2D uTex;\n"
    "uniform vec4 uTint;\n"
    "varying vec2 vUv;\n"
    "varying vec3 vNorm;\n"
    "varying vec3 vViewPos;\n"
    "void main() {\n"
    "    vec4 tex = texture2D(uTex, vUv);\n"
    "    if (tex.a < 0.1) discard;\n"
    "    vec3 n = length(vNorm) > 0.001 ? normalize(vNorm) : vec3(0.0, 1.0, 0.0);\n"
    "    vec3 v = length(vViewPos) > 0.001 ? normalize(-vViewPos) : vec3(0.0, 0.0, 1.0);\n"
    "    float key  = max(dot(n, normalize(vec3(0.38, 0.72, 0.58))), 0.0);\n"
    "    float fill = max(dot(n, normalize(vec3(-0.55, 0.25, 0.40))), 0.0);\n"
    "    float rim  = pow(max(1.0 - abs(dot(n, v)), 0.0001), 2.4);\n"
    "    float shade = 0.58 + 0.44 * key + 0.16 * fill;\n"
    "    vec3 col = tex.rgb * shade + vec3(0.11, 0.11, 0.15) * rim;\n"
    "    col = mix(col, uTint.rgb, clamp(uTint.a, 0.0, 1.0));\n"
    "    gl_FragColor = vec4(clamp(col, 0.0, 1.0), 1.0);\n"
    "}\n";

static bool pv_ensure_gl_resources(void *nvg) {
    if (!pGlGenFramebuffers || !pGlBindFramebuffer || !pGlFramebufferTexture2D ||
        !pGlGenRenderbuffers || !pGlBindRenderbuffer || !pGlRenderbufferStorage ||
        !pGlFramebufferRenderbuffer || !pGlCheckFramebufferStatus || !pGlGenTextures ||
        !pGlBindTexture || !pGlTexImage2D || !pGlTexParameteri || !pGlGetIntegerv) {
        return false;
    }

    // 1) Ensure studio skin shader
    if (!g_pv.skin_shader_tried && pGlCreateShader && pGlShaderSource && pGlCompileShader &&
        pGlGetShaderiv && pGlDeleteShader && pGlCreateProgram && pGlAttachShader &&
        pGlLinkProgram && pGlGetProgramiv && pGlDeleteProgram && pGlGetUniformLocation) {
        g_pv.skin_shader_tried = true;
        GLuint vs = ((pv_glCreateShader)pGlCreateShader)(0x8B31);
        GLuint fs = ((pv_glCreateShader)pGlCreateShader)(0x8B30);
        if (vs && fs) {
            ((pv_glShaderSource)pGlShaderSource)(vs, 1, &kPvSkinVert, 0);
            ((pv_glCompileShader)pGlCompileShader)(vs);
            ((pv_glShaderSource)pGlShaderSource)(fs, 1, &kPvSkinFrag, 0);
            ((pv_glCompileShader)pGlCompileShader)(fs);
            GLint okv = 0, okf = 0;
            ((pv_glGetShaderiv)pGlGetShaderiv)(vs, 0x8B81, &okv);
            ((pv_glGetShaderiv)pGlGetShaderiv)(fs, 0x8B81, &okf);
            if (okv && okf) {
                GLuint prog = ((pv_glCreateProgram)pGlCreateProgram)();
                ((pv_glAttachShader)pGlAttachShader)(prog, vs);
                ((pv_glAttachShader)pGlAttachShader)(prog, fs);
                ((pv_glLinkProgram)pGlLinkProgram)(prog);
                GLint okl = 0;
                ((pv_glGetProgramiv)pGlGetProgramiv)(prog, 0x8B82, &okl);
                if (okl) {
                    g_pv.prog_skin   = prog;
                    g_pv.u_skin_tex  = ((pv_glGetUniformLocation)pGlGetUniformLocation)(prog, "uTex");
                    g_pv.u_skin_tint = ((pv_glGetUniformLocation)pGlGetUniformLocation)(prog, "uTint");
                } else {
                    ((pv_glDeleteProgram)pGlDeleteProgram)(prog);
                }
            }
        }
        if (vs) ((pv_glDeleteShader)pGlDeleteShader)(vs);
        if (fs) ((pv_glDeleteShader)pGlDeleteShader)(fs);
    }

    GLint prev_fbo = 0, prev_rbo = 0, prev_active = 0x84C0, prev_tex0 = 0;
    ((pv_glGetIntegerv)pGlGetIntegerv)(0x8CA6, &prev_fbo);
    ((pv_glGetIntegerv)pGlGetIntegerv)(0x8CA7, &prev_rbo);
    ((pv_glGetIntegerv)pGlGetIntegerv)(0x84E0, &prev_active);
    if (pGlActiveTexture) ((pv_glActiveTexture)pGlActiveTexture)(0x84C0);
    ((pv_glGetIntegerv)pGlGetIntegerv)(0x8069, &prev_tex0);

    // 2) Ensure default Steve skin texture exists immediately
    if (!g_pv.skin_tex) {
        unsigned char steve[64 * 64 * 4];
        pv_build_fallback_steve(steve);
        ((pv_glGenTextures)pGlGenTextures)(1, &g_pv.skin_tex);
        ((pv_glBindTexture)pGlBindTexture)(0x0DE1, g_pv.skin_tex);
        if (pGlPixelStorei) ((pv_glPixelStorei)pGlPixelStorei)(0x0CF5 /* GL_UNPACK_ALIGNMENT */, 1);
        ((pv_glTexImage2D)pGlTexImage2D)(0x0DE1, 0, 0x8058, 64, 64, 0, 0x1908, 0x1401, steve);
        ((pv_glTexParameteri)pGlTexParameteri)(0x0DE1, 0x2801, 0x2600 /* GL_NEAREST */);
        ((pv_glTexParameteri)pGlTexParameteri)(0x0DE1, 0x2800, 0x2600 /* GL_NEAREST */);
        ((pv_glTexParameteri)pGlTexParameteri)(0x0DE1, 0x2802, 0x812F);
        ((pv_glTexParameteri)pGlTexParameteri)(0x0DE1, 0x2803, 0x812F);
    }

    // 3) Upload freshly downloaded skin if pending
    unsigned char *up_px = 0;
    int up_w = 0, up_h = 0;
    pv_lock();
    if (g_pv.pending_upload && g_pv.pending_rgba) {
        up_px = g_pv.pending_rgba;
        up_w  = g_pv.pending_w;
        up_h  = g_pv.pending_h;
        g_pv.pending_rgba   = 0;
        g_pv.pending_upload = false;
    }
    pv_unlock();
    if (up_px) {
        ((pv_glBindTexture)pGlBindTexture)(0x0DE1, g_pv.skin_tex);
        if (pGlPixelStorei) ((pv_glPixelStorei)pGlPixelStorei)(0x0CF5, 1);
        ((pv_glTexImage2D)pGlTexImage2D)(0x0DE1, 0, 0x8058, up_w, up_h, 0, 0x1908, 0x1401, up_px);
        ((pv_glTexParameteri)pGlTexParameteri)(0x0DE1, 0x2801, 0x2600);
        ((pv_glTexParameteri)pGlTexParameteri)(0x0DE1, 0x2800, 0x2600);
        ((pv_glTexParameteri)pGlTexParameteri)(0x0DE1, 0x2802, 0x812F);
        ((pv_glTexParameteri)pGlTexParameteri)(0x0DE1, 0x2803, 0x812F);
        g_pv.skin_has_custom = true;
        libc_free(up_px);
    }

    auto build_fbo = [](GLuint *fbo, GLuint *tex, GLuint *rbo) -> bool {
        if (*fbo && *tex) return true;
        ((pv_glGenTextures)pGlGenTextures)(1, tex);
        ((pv_glBindTexture)pGlBindTexture)(0x0DE1, *tex);
        ((pv_glTexImage2D)pGlTexImage2D)(0x0DE1, 0, 0x8058, PV_FBO_W, PV_FBO_H, 0, 0x1908, 0x1401, 0);
        ((pv_glTexParameteri)pGlTexParameteri)(0x0DE1, 0x2801, 0x2601 /* GL_LINEAR */);
        ((pv_glTexParameteri)pGlTexParameteri)(0x0DE1, 0x2800, 0x2601 /* GL_LINEAR */);
        ((pv_glTexParameteri)pGlTexParameteri)(0x0DE1, 0x2802, 0x812F);
        ((pv_glTexParameteri)pGlTexParameteri)(0x0DE1, 0x2803, 0x812F);

        ((pv_glGenFramebuffers)pGlGenFramebuffers)(1, fbo);
        ((pv_glBindFramebuffer)pGlBindFramebuffer)(0x8D40, *fbo);
        ((pv_glFramebufferTexture2D)pGlFramebufferTexture2D)(0x8D40, 0x8CE0, 0x0DE1, *tex, 0);

        ((pv_glGenRenderbuffers)pGlGenRenderbuffers)(1, rbo);
        ((pv_glBindRenderbuffer)pGlBindRenderbuffer)(0x8D41, *rbo);
        ((pv_glRenderbufferStorage)pGlRenderbufferStorage)(0x8D41, 0x88F0, PV_FBO_W, PV_FBO_H);
        ((pv_glFramebufferRenderbuffer)pGlFramebufferRenderbuffer)(0x8D40, 0x821A, 0x8D41, *rbo);
        GLenum st = ((pv_glCheckFramebufferStatus)pGlCheckFramebufferStatus)(0x8D40);
        if (st != 0x8CD5) {
            ((pv_glRenderbufferStorage)pGlRenderbufferStorage)(0x8D41, 0x81A6, PV_FBO_W, PV_FBO_H);
            ((pv_glFramebufferRenderbuffer)pGlFramebufferRenderbuffer)(0x8D40, 0x8D00, 0x8D41, *rbo);
            st = ((pv_glCheckFramebufferStatus)pGlCheckFramebufferStatus)(0x8D40);
        }
        return st == 0x8CD5;
    };

    bool ok1 = build_fbo(&g_pv.fbo, &g_pv.color_tex, &g_pv.depth_rbo);
    bool ok2 = build_fbo(&g_pv.mask_fbo, &g_pv.mask_tex, &g_pv.mask_rbo);

    ((pv_glBindFramebuffer)pGlBindFramebuffer)(0x8D40, (GLuint)prev_fbo);
    ((pv_glBindRenderbuffer)pGlBindRenderbuffer)(0x8D41, (GLuint)prev_rbo);
    ((pv_glBindTexture)pGlBindTexture)(0x0DE1, (GLuint)prev_tex0);
    if (pGlActiveTexture) ((pv_glActiveTexture)pGlActiveTexture)((GLenum)prev_active);

    if (!ok1 || !ok2) return false;

    if (nvg && (g_pv.nvg_img <= 0 || g_pv.nvg_owner != nvg)) {
        if (g_pv.nvg_img > 0 && g_pv.nvg_owner == nvg) {
            nvg_delete_image(nvg, g_pv.nvg_img);
        }
        // NVG_IMAGE_FLIPY (1<<3) | NVG_IMAGE_NODELETE (1<<16)
        g_pv.nvg_img = nvg_create_image_from_gl(nvg, g_pv.color_tex, PV_FBO_W, PV_FBO_H, (1 << 3) | (1 << 16));
        g_pv.nvg_owner = nvg;
    }
    return g_pv.nvg_img > 0;
}

// =========================================================================
// 3D Matrix & Minecraft 1.8.9 Player Model Geometry (Classic 4px / Slim 3px)
// =========================================================================
static void pv_mat_mul(float out[16], const float a[16], const float b[16]) {
    float r[16];
    for (int col = 0; col < 4; col++) {
        for (int row = 0; row < 4; row++) {
            r[col * 4 + row] =
                a[0 * 4 + row] * b[col * 4 + 0] +
                a[1 * 4 + row] * b[col * 4 + 1] +
                a[2 * 4 + row] * b[col * 4 + 2] +
                a[3 * 4 + row] * b[col * 4 + 3];
        }
    }
    libc_memcpy(out, r, sizeof(r));
}

static void pv_mat_perspective(float m[16], float fovy_deg, float aspect, float znear, float zfar) {
    __builtin_memset(m, 0, 16 * sizeof(float));
    float rad = fovy_deg * 0.5f * (3.14159265f / 180.0f);
    float f = libc_cosf(rad) / libc_sinf(rad);
    m[0]  = f / aspect;
    m[5]  = f;
    m[10] = (zfar + znear) / (znear - zfar);
    m[11] = -1.0f;
    m[14] = (2.0f * zfar * znear) / (znear - zfar);
}

static void pv_mat_camera(float m[16], float yaw_deg, float pitch_deg, float dist, float y_off) {
    const float d2r = 3.14159265f / 180.0f;
    float cy = libc_cosf(yaw_deg * d2r),   sy = libc_sinf(yaw_deg * d2r);
    float cp = libc_cosf(pitch_deg * d2r), sp = libc_sinf(pitch_deg * d2r);

    float tr[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,y_off,-dist,1 };
    float rx[16] = { 1,0,0,0, 0,cp,sp,0, 0,-sp,cp,0, 0,0,0,1 };
    float ry[16] = { cy,0,-sy,0, 0,1,0,0, sy,0,cy,0, 0,0,0,1 };
    float tmp[16];
    pv_mat_mul(tmp, tr, rx);
    pv_mat_mul(m, tmp, ry);
}

static bool pv_project_pt(const float mv[16], const float proj[16],
                          float x, float y, float z,
                          float sx0, float sy0, float sw, float sh,
                          float *ox, float *oy) {
    float ex = mv[0]*x + mv[4]*y + mv[8]*z  + mv[12];
    float ey = mv[1]*x + mv[5]*y + mv[9]*z  + mv[13];
    float ez = mv[2]*x + mv[6]*y + mv[10]*z + mv[14];
    float ew = mv[3]*x + mv[7]*y + mv[11]*z + mv[15];

    float cx = proj[0]*ex + proj[4]*ey + proj[8]*ez  + proj[12]*ew;
    float cy = proj[1]*ex + proj[5]*ey + proj[9]*ez  + proj[13]*ew;
    float cw = proj[3]*ex + proj[7]*ey + proj[11]*ez + proj[15]*ew;
    if (cw <= 1e-4f) return false;
    float nx = (cx / cw) * 0.5f + 0.5f;
    float ny = 1.0f - ((cy / cw) * 0.5f + 0.5f);
    *ox = sx0 + nx * sw;
    *oy = sy0 + ny * sh;
    return true;
}

// Emit one Minecraft-UV-mapped textured cuboid centered at (cx, cy, cz) in pixel units (16 px = 1.0 unit),
// with optional local X-axis swing around pivot (px, py, pz) for subtle lifelike idle arm/head motion.
struct BoxPart {
    float cx, cy, cz;      // center in MC texture pixels (y in [-16..+16])
    float w, h, d;         // dimensions in MC pixels
    float inflate;         // +0.25..+0.50 for 2nd layer overlays
    float tex_u, tex_v;    // top-left of UV net on 64x64 texture
    float rot_x_deg;       // subtle idle swing around X
    float rot_y_deg;       // subtle head turn around Y
    float piv_x, piv_y, piv_z;
};

static inline void pv_emit_v(float x, float y, float z,
                             float nx, float ny, float nz,
                             float u, float v,
                             const BoxPart &bp, float sx, float cx, float sy, float cy) {
    // Rotate around pivot (X then Y)
    float lx = x - bp.piv_x, ly = y - bp.piv_y, lz = z - bp.piv_z;
    // X rotation
    float y1 = ly * cx - lz * sx;
    float z1 = ly * sx + lz * cx;
    float x1 = lx;
    // Y rotation
    float x2 = x1 * cy + z1 * sy;
    float z2 = -x1 * sy + z1 * cy;
    float y2 = y1;

    float ny1 = ny * cx - nz * sx;
    float nz1 = ny * sx + nz * cx;
    float nx2 = nx * cy + nz1 * sy;
    float nz2 = -nx * sy + nz1 * cy;

    const float kS = 1.0f / 16.0f;
    ((pv_glNormal3f)pGlNormal3f)(nx2, ny1, nz2);
    ((pv_glTexCoord2f)pGlTexCoord2f)(u, v);
    ((pv_glVertex3f)pGlVertex3f)((x2 + bp.piv_x) * kS, (y2 + bp.piv_y) * kS, (z2 + bp.piv_z) * kS);
}

static void pv_draw_mc_box(const BoxPart &bp) {
    const float inv = 1.0f / 64.0f;
    float hx = bp.w * 0.5f + bp.inflate;
    float hy = bp.h * 0.5f + bp.inflate;
    float hz = bp.d * 0.5f + bp.inflate;
    float x0 = bp.cx - hx, x1 = bp.cx + hx;
    float y0 = bp.cy - hy, y1 = bp.cy + hy;
    float z0 = bp.cz - hz, z1 = bp.cz + hz;

    float u = bp.tex_u, v = bp.tex_v;
    float w = bp.w, h = bp.h, d = bp.d;

    const float d2r = 3.14159265f / 180.0f;
    float sx = libc_sinf(bp.rot_x_deg * d2r), cx = libc_cosf(bp.rot_x_deg * d2r);
    float sy = libc_sinf(bp.rot_y_deg * d2r), cy = libc_cosf(bp.rot_y_deg * d2r);

    ((pv_glBegin)pGlBegin)(0x0007 /* GL_QUADS */);

    // Front (+Z): UV (u + d, v + d) size (w, h)
    {
        float u0 = (u + d) * inv, u1 = (u + d + w) * inv;
        float v0 = (v + d) * inv, v1 = (v + d + h) * inv;
        pv_emit_v(x0, y1, z1,  0,  0,  1, u0, v0, bp, sx, cx, sy, cy);
        pv_emit_v(x0, y0, z1,  0,  0,  1, u0, v1, bp, sx, cx, sy, cy);
        pv_emit_v(x1, y0, z1,  0,  0,  1, u1, v1, bp, sx, cx, sy, cy);
        pv_emit_v(x1, y1, z1,  0,  0,  1, u1, v0, bp, sx, cx, sy, cy);
    }
    // Back (-Z): UV (u + d + w + d, v + d) size (w, h)
    {
        float u0 = (u + d + w + d) * inv, u1 = (u + d + w + d + w) * inv;
        float v0 = (v + d) * inv, v1 = (v + d + h) * inv;
        pv_emit_v(x1, y1, z0,  0,  0, -1, u0, v0, bp, sx, cx, sy, cy);
        pv_emit_v(x1, y0, z0,  0,  0, -1, u0, v1, bp, sx, cx, sy, cy);
        pv_emit_v(x0, y0, z0,  0,  0, -1, u1, v1, bp, sx, cx, sy, cy);
        pv_emit_v(x0, y1, z0,  0,  0, -1, u1, v0, bp, sx, cx, sy, cy);
    }
    // Right (-X, character's right side): UV (u, v + d) size (d, h)
    {
        float u0 = u * inv, u1 = (u + d) * inv;
        float v0 = (v + d) * inv, v1 = (v + d + h) * inv;
        pv_emit_v(x0, y1, z0, -1,  0,  0, u0, v0, bp, sx, cx, sy, cy);
        pv_emit_v(x0, y0, z0, -1,  0,  0, u0, v1, bp, sx, cx, sy, cy);
        pv_emit_v(x0, y0, z1, -1,  0,  0, u1, v1, bp, sx, cx, sy, cy);
        pv_emit_v(x0, y1, z1, -1,  0,  0, u1, v0, bp, sx, cx, sy, cy);
    }
    // Left (+X, character's left side): UV (u + d + w, v + d) size (d, h)
    {
        float u0 = (u + d + w) * inv, u1 = (u + d + w + d) * inv;
        float v0 = (v + d) * inv, v1 = (v + d + h) * inv;
        pv_emit_v(x1, y1, z1,  1,  0,  0, u0, v0, bp, sx, cx, sy, cy);
        pv_emit_v(x1, y0, z1,  1,  0,  0, u0, v1, bp, sx, cx, sy, cy);
        pv_emit_v(x1, y0, z0,  1,  0,  0, u1, v1, bp, sx, cx, sy, cy);
        pv_emit_v(x1, y1, z0,  1,  0,  0, u1, v0, bp, sx, cx, sy, cy);
    }
    // Top (+Y): UV (u + d, v) size (w, d)
    {
        float u0 = (u + d) * inv, u1 = (u + d + w) * inv;
        float v0 = v * inv, v1 = (v + d) * inv;
        pv_emit_v(x0, y1, z0,  0,  1,  0, u0, v0, bp, sx, cx, sy, cy);
        pv_emit_v(x0, y1, z1,  0,  1,  0, u0, v1, bp, sx, cx, sy, cy);
        pv_emit_v(x1, y1, z1,  0,  1,  0, u1, v1, bp, sx, cx, sy, cy);
        pv_emit_v(x1, y1, z0,  0,  1,  0, u1, v0, bp, sx, cx, sy, cy);
    }
    // Bottom (-Y): UV (u + d + w, v) size (w, d)
    {
        float u0 = (u + d + w) * inv, u1 = (u + d + w + w) * inv;
        float v0 = v * inv, v1 = (v + d) * inv;
        pv_emit_v(x0, y0, z1,  0, -1,  0, u0, v0, bp, sx, cx, sy, cy);
        pv_emit_v(x0, y0, z0,  0, -1,  0, u0, v1, bp, sx, cx, sy, cy);
        pv_emit_v(x1, y0, z0,  0, -1,  0, u1, v1, bp, sx, cx, sy, cy);
        pv_emit_v(x1, y0, z1,  0, -1,  0, u1, v0, bp, sx, cx, sy, cy);
    }

    ((pv_glEnd)pGlEnd)();
}

static void pv_draw_player_model(bool is_slim, bool draw_outer_layers) {
    float arm_w = is_slim ? 3.0f : 4.0f;
    float arm_x = 4.0f + arm_w * 0.5f;

    // Base layer (opaque body — strictly static front-facing upright pose)
    BoxPart base[6] = {
        {  0.0f,  12.0f, 0.0f, 8.0f,  8.0f, 8.0f, 0.0f,  0.0f,  0.0f, 0.0f, 0.0f,  0.0f,  8.0f, 0.0f }, // Head
        {  0.0f,   2.0f, 0.0f, 8.0f, 12.0f, 4.0f, 0.0f, 16.0f, 16.0f, 0.0f, 0.0f,  0.0f,  2.0f, 0.0f }, // Torso
        { -arm_x,  2.0f, 0.0f, arm_w,12.0f, 4.0f, 0.0f, 40.0f, 16.0f, 0.0f, 0.0f, -arm_x,  6.0f, 0.0f }, // Right Arm
        {  arm_x,  2.0f, 0.0f, arm_w,12.0f, 4.0f, 0.0f, 32.0f, 48.0f, 0.0f, 0.0f,  arm_x,  6.0f, 0.0f }, // Left Arm
        { -2.0f, -10.0f, 0.0f, 4.0f, 12.0f, 4.0f, 0.0f,  0.0f, 16.0f, 0.0f, 0.0f, -2.0f, -4.0f, 0.0f }, // Right Leg
        {  2.0f, -10.0f, 0.0f, 4.0f, 12.0f, 4.0f, 0.0f, 16.0f, 48.0f, 0.0f, 0.0f,  2.0f, -4.0f, 0.0f }  // Left Leg
    };
    for (int i = 0; i < 6; i++) pv_draw_mc_box(base[i]);

    if (!draw_outer_layers) return;

    // 2nd layer overlays (Hat, Jacket, Right/Left Sleeves, Right/Left Pants)
    BoxPart over[6] = {
        {  0.0f,  12.0f, 0.0f, 8.0f,  8.0f, 8.0f, 0.50f, 32.0f,  0.0f, 0.0f, 0.0f,  0.0f,  8.0f, 0.0f }, // Hat
        {  0.0f,   2.0f, 0.0f, 8.0f, 12.0f, 4.0f, 0.25f, 16.0f, 32.0f, 0.0f, 0.0f,  0.0f,  2.0f, 0.0f }, // Jacket
        { -arm_x,  2.0f, 0.0f, arm_w,12.0f, 4.0f, 0.25f, 40.0f, 32.0f, 0.0f, 0.0f, -arm_x,  6.0f, 0.0f }, // R Sleeve
        {  arm_x,  2.0f, 0.0f, arm_w,12.0f, 4.0f, 0.25f, 48.0f, 48.0f, 0.0f, 0.0f,  arm_x,  6.0f, 0.0f }, // L Sleeve
        { -2.0f, -10.0f, 0.0f, 4.0f, 12.0f, 4.0f, 0.25f,  0.0f, 32.0f, 0.0f, 0.0f, -2.0f, -4.0f, 0.0f }, // R Pants
        {  2.0f, -10.0f, 0.0f, 4.0f, 12.0f, 4.0f, 0.25f,  0.0f, 48.0f, 0.0f, 0.0f,  2.0f, -4.0f, 0.0f }  // L Pants
    };
    for (int i = 0; i < 6; i++) pv_draw_mc_box(over[i]);
}

// ---- ABI Mirror Structs for Native Keybind Chip in Embedded Top Strip ----
struct PvReg { void **list; unsigned long long n; };
struct PvMgr { void *mods; unsigned long long count; PvReg cat[5]; char padding_60[0x308 - 0x60]; void *set308; };
struct PvMod {
    const char *name; const char *desc; char padding_10[4]; unsigned char enabled; char padding_15[3]; unsigned flags;
    int bind; unsigned char hold;
};
static_assert(__builtin_offsetof(PvMgr, set308) == 0x308, "PvMgr::set308");
static_assert(__builtin_offsetof(PvMod, bind)   == 0x1c,  "PvMod::bind");
static_assert(__builtin_offsetof(PvMod, hold)   == 0x20,  "PvMod::hold");

enum HitZone {
    ZONE_NONE       = 0,
    ZONE_ESP_NT     = 1,
    ZONE_ESP_ARMOR  = 2,
    ZONE_ESP_HELD   = 3,
    ZONE_ESP_HP     = 4,
    ZONE_ESP_2D     = 5,
    ZONE_ESP_3D     = 6,
    ZONE_CHAMS_BODY = 7,
    ZONE_CHAMS_GLOW = 8
};

enum PopKind {
    POP_NONE        = 0,
    POP_ESP_2D      = 1,
    POP_ESP_3D      = 2,
    POP_ESP_HP      = 3,
    POP_ESP_NT      = 4,
    POP_ESP_ARMOR   = 5,
    POP_ESP_HELD    = 6,
    POP_CHAMS_BODY  = 7,
    POP_CHAMS_GLOW  = 8,
    POP_ESP_FILTERS = 9
};

static inline float pv_absf(float x) { return x < 0.0f ? -x : x; }
static inline float pv_snap_step(float v, float step, float lo, float hi) {
    if (step > 0.0001f) {
        float n = ins_floorf(v / step + 0.5f);
        v = n * step;
    }
    return ins_clampf(v, lo, hi);
}

static inline void pv_setting_color(const unsigned char *setting, float *r, float *g, float *b) {
    const Color3Prev *c = (const Color3Prev *)(setting + 8);
    *r = ins_clampf(c->r, 0.0f, 1.0f);
    *g = ins_clampf(c->g, 0.0f, 1.0f);
    *b = ins_clampf(c->b, 0.0f, 1.0f);
}

static inline void pv_resolve_esp_layer(const unsigned char *col_setting, bool follow_team,
                                        float *r, float *g, float *b) {
    if (follow_team) {
        // Representative team color (vibrant red enemy) when previewing Team color mode
        *r = 1.00f; *g = 0.33f; *b = 0.33f;
    } else {
        pv_setting_color(col_setting, r, g, b);
    }
}

// Temporary architectural half-wall in camera space (ONLY faded in while hovering/dragging Wall opacity)
static void pv_draw_chams_temp_wall(bool depth_only, float alpha_k) {
    ((pv_glMatrixMode)pGlMatrixMode)(0x1700 /* GL_MODELVIEW */);
    ((pv_glPushMatrix)pGlPushMatrix)();
    ((pv_glLoadIdentity)pGlLoadIdentity)();

    const float x0 = -1.35f, x1 = 0.0f, y0 = -1.25f, y1 = 1.25f, wz = -2.45f;
    if (depth_only) {
        ((pv_glColorMask)pGlColorMask)(0, 0, 0, 0);
        ((pv_glDepthMask)pGlDepthMask)(1);
        ((pv_glEnable)pGlEnable)(0x0B71);
        if (pGlDepthFunc) ((pv_glDepthFunc)pGlDepthFunc)(0x0203);
        ((pv_glBegin)pGlBegin)(0x0007);
        ((pv_glVertex3f)pGlVertex3f)(x0, y0, wz);
        ((pv_glVertex3f)pGlVertex3f)(x1, y0, wz);
        ((pv_glVertex3f)pGlVertex3f)(x1, y1, wz);
        ((pv_glVertex3f)pGlVertex3f)(x0, y1, wz);
        ((pv_glEnd)pGlEnd)();
        ((pv_glColorMask)pGlColorMask)(1, 1, 1, 1);
    } else {
        ((pv_glEnable)pGlEnable)(0x0BE2);
        ((pv_glDepthMask)pGlDepthMask)(0);
        ((pv_glColor4f)pGlColor4f)(0.09f, 0.09f, 0.12f, 0.72f * alpha_k);
        ((pv_glBegin)pGlBegin)(0x0007);
        ((pv_glVertex3f)pGlVertex3f)(x0, y0, wz);
        ((pv_glVertex3f)pGlVertex3f)(x1, y0, wz);
        ((pv_glVertex3f)pGlVertex3f)(x1, y1, wz);
        ((pv_glVertex3f)pGlVertex3f)(x0, y1, wz);
        ((pv_glEnd)pGlEnd)();
        if (pGlLineWidth) ((pv_glLineWidth)pGlLineWidth)(1.0f);
        ((pv_glColor4f)pGlColor4f)(0.68f, 0.68f, 0.82f, 0.58f * alpha_k);
        ((pv_glBegin)pGlBegin)(0x0001);
        ((pv_glVertex3f)pGlVertex3f)(x1, y0, wz + 0.002f);
        ((pv_glVertex3f)pGlVertex3f)(x1, y1, wz + 0.002f);
        ((pv_glEnd)pGlEnd)();
    }

    ((pv_glPopMatrix)pGlPopMatrix)();
}

static void pv_draw_3d_esp_box(float lr, float lg, float lb, float la,
                               bool filled, float fr, float fg, float fb, float fa, float lw) {
    const float hx = 0.44f, y0 = -1.02f, y1 = 1.04f, hz = 0.44f;
    if (filled) {
        ((pv_glColor4f)pGlColor4f)(fr, fg, fb, fa);
        ((pv_glBegin)pGlBegin)(0x0007 /* GL_QUADS */);
        ((pv_glVertex3f)pGlVertex3f)(-hx, y0,  hz); ((pv_glVertex3f)pGlVertex3f)( hx, y0,  hz);
        ((pv_glVertex3f)pGlVertex3f)( hx, y1,  hz); ((pv_glVertex3f)pGlVertex3f)(-hx, y1,  hz);
        ((pv_glVertex3f)pGlVertex3f)( hx, y0, -hz); ((pv_glVertex3f)pGlVertex3f)(-hx, y0, -hz);
        ((pv_glVertex3f)pGlVertex3f)(-hx, y1, -hz); ((pv_glVertex3f)pGlVertex3f)( hx, y1, -hz);
        ((pv_glVertex3f)pGlVertex3f)(-hx, y0, -hz); ((pv_glVertex3f)pGlVertex3f)(-hx, y0,  hz);
        ((pv_glVertex3f)pGlVertex3f)(-hx, y1,  hz); ((pv_glVertex3f)pGlVertex3f)(-hx, y1, -hz);
        ((pv_glVertex3f)pGlVertex3f)( hx, y0,  hz); ((pv_glVertex3f)pGlVertex3f)( hx, y0, -hz);
        ((pv_glVertex3f)pGlVertex3f)( hx, y1, -hz); ((pv_glVertex3f)pGlVertex3f)( hx, y1,  hz);
        ((pv_glVertex3f)pGlVertex3f)(-hx, y1,  hz); ((pv_glVertex3f)pGlVertex3f)( hx, y1,  hz);
        ((pv_glVertex3f)pGlVertex3f)( hx, y1, -hz); ((pv_glVertex3f)pGlVertex3f)(-hx, y1, -hz);
        ((pv_glVertex3f)pGlVertex3f)(-hx, y0, -hz); ((pv_glVertex3f)pGlVertex3f)( hx, y0, -hz);
        ((pv_glVertex3f)pGlVertex3f)( hx, y0,  hz); ((pv_glVertex3f)pGlVertex3f)(-hx, y0,  hz);
        ((pv_glEnd)pGlEnd)();
    }

    if (pGlLineWidth) ((pv_glLineWidth)pGlLineWidth)(ins_clampf(lw, 1.0f, 5.0f));
    ((pv_glColor4f)pGlColor4f)(lr, lg, lb, la);
    ((pv_glBegin)pGlBegin)(0x0001 /* GL_LINES */);
    // Bottom ring
    ((pv_glVertex3f)pGlVertex3f)(-hx,y0,-hz); ((pv_glVertex3f)pGlVertex3f)( hx,y0,-hz);
    ((pv_glVertex3f)pGlVertex3f)( hx,y0,-hz); ((pv_glVertex3f)pGlVertex3f)( hx,y0, hz);
    ((pv_glVertex3f)pGlVertex3f)( hx,y0, hz); ((pv_glVertex3f)pGlVertex3f)(-hx,y0, hz);
    ((pv_glVertex3f)pGlVertex3f)(-hx,y0, hz); ((pv_glVertex3f)pGlVertex3f)(-hx,y0,-hz);
    // Top ring
    ((pv_glVertex3f)pGlVertex3f)(-hx,y1,-hz); ((pv_glVertex3f)pGlVertex3f)( hx,y1,-hz);
    ((pv_glVertex3f)pGlVertex3f)( hx,y1,-hz); ((pv_glVertex3f)pGlVertex3f)( hx,y1, hz);
    ((pv_glVertex3f)pGlVertex3f)( hx,y1, hz); ((pv_glVertex3f)pGlVertex3f)(-hx,y1, hz);
    ((pv_glVertex3f)pGlVertex3f)(-hx,y1, hz); ((pv_glVertex3f)pGlVertex3f)(-hx,y1,-hz);
    // Vertical pillars
    ((pv_glVertex3f)pGlVertex3f)(-hx,y0,-hz); ((pv_glVertex3f)pGlVertex3f)(-hx,y1,-hz);
    ((pv_glVertex3f)pGlVertex3f)( hx,y0,-hz); ((pv_glVertex3f)pGlVertex3f)( hx,y1,-hz);
    ((pv_glVertex3f)pGlVertex3f)( hx,y0, hz); ((pv_glVertex3f)pGlVertex3f)( hx,y1, hz);
    ((pv_glVertex3f)pGlVertex3f)(-hx,y0, hz); ((pv_glVertex3f)pGlVertex3f)(-hx,y1, hz);
    ((pv_glEnd)pGlEnd)();
}

// =========================================================================
// Offscreen 3D FBO Render Pass (Full GL State Save/Restore around NanoVG)
// =========================================================================
static void pv_render_3d_fbo(int mode, float t_sec, const float mv[16], const float proj[16]) {
    if (!g_pv.fbo || !g_pv.skin_tex) return;

    GLint prev_fbo = 0, prev_rbo = 0, prev_prog = 0, prev_active = 0x84C0, prev_tex0 = 0;
    GLint prev_vao = 0, prev_vbo = 0, prev_ebo = 0, prev_matmode = 0x1700;
    GLint prev_vp[4] = {};
    GLint prev_depth_func = 0x0203;
    GLint prev_srgb = 0x0302, prev_drgb = 0x0303, prev_sa = 1, prev_da = 0x0303;
    GLfloat prev_clear[4] = {};
    GLboolean prev_cmask[4] = {1, 1, 1, 1};
    GLboolean prev_dmask = 1;

    ((pv_glGetIntegerv)pGlGetIntegerv)(0x8CA6, &prev_fbo);
    ((pv_glGetIntegerv)pGlGetIntegerv)(0x8CA7, &prev_rbo);
    ((pv_glGetIntegerv)pGlGetIntegerv)(0x8B8D, &prev_prog);
    ((pv_glGetIntegerv)pGlGetIntegerv)(0x84E0, &prev_active);
    ((pv_glGetIntegerv)pGlGetIntegerv)(0x0BA2, prev_vp);
    ((pv_glGetIntegerv)pGlGetIntegerv)(0x85B5, &prev_vao);
    ((pv_glGetIntegerv)pGlGetIntegerv)(0x8894, &prev_vbo);
    ((pv_glGetIntegerv)pGlGetIntegerv)(0x8895, &prev_ebo);
    ((pv_glGetIntegerv)pGlGetIntegerv)(0x0BA0, &prev_matmode);
    ((pv_glGetIntegerv)pGlGetIntegerv)(0x0B74, &prev_depth_func);
    ((pv_glGetIntegerv)pGlGetIntegerv)(0x80C9, &prev_srgb);
    ((pv_glGetIntegerv)pGlGetIntegerv)(0x80C8, &prev_drgb);
    ((pv_glGetIntegerv)pGlGetIntegerv)(0x80CB, &prev_sa);
    ((pv_glGetIntegerv)pGlGetIntegerv)(0x80CA, &prev_da);
    ((pv_glGetFloatv)pGlGetFloatv)(0x0C22, prev_clear);
    ((pv_glGetBooleanv)pGlGetBooleanv)(0x0C23, prev_cmask);
    ((pv_glGetBooleanv)pGlGetBooleanv)(0x0B72, &prev_dmask);

    if (pGlActiveTexture) ((pv_glActiveTexture)pGlActiveTexture)(0x84C0);
    ((pv_glGetIntegerv)pGlGetIntegerv)(0x8069, &prev_tex0);

    GLboolean prev_scissor = ((pv_glIsEnabled)pGlIsEnabled)(0x0C11);
    GLboolean prev_stencil = ((pv_glIsEnabled)pGlIsEnabled)(0x0B90);
    GLboolean prev_depth   = ((pv_glIsEnabled)pGlIsEnabled)(0x0B71);
    GLboolean prev_cull    = ((pv_glIsEnabled)pGlIsEnabled)(0x0B44);
    GLboolean prev_blend   = ((pv_glIsEnabled)pGlIsEnabled)(0x0BE2);
    GLboolean prev_alpha   = ((pv_glIsEnabled)pGlIsEnabled)(0x0BC0);
    GLboolean prev_light   = ((pv_glIsEnabled)pGlIsEnabled)(0x0B50);
    GLboolean prev_fog     = ((pv_glIsEnabled)pGlIsEnabled)(0x0B60);
    GLboolean prev_tex2d   = ((pv_glIsEnabled)pGlIsEnabled)(0x0DE1);

    if (pGlBindVertexArray) ((pv_glBindVertexArray)pGlBindVertexArray)(0);
    if (pGlBindBuffer) {
        ((pv_glBindBuffer)pGlBindBuffer)(0x8892, 0);
        ((pv_glBindBuffer)pGlBindBuffer)(0x8893, 0);
    }

    ((pv_glMatrixMode)pGlMatrixMode)(0x1702); ((pv_glPushMatrix)pGlPushMatrix)(); ((pv_glLoadIdentity)pGlLoadIdentity)();
    ((pv_glMatrixMode)pGlMatrixMode)(0x1701); ((pv_glPushMatrix)pGlPushMatrix)(); ((pv_glLoadMatrixf)pGlLoadMatrixf)(proj);
    ((pv_glMatrixMode)pGlMatrixMode)(0x1700); ((pv_glPushMatrix)pGlPushMatrix)(); ((pv_glLoadMatrixf)pGlLoadMatrixf)(mv);

    ((pv_glDisable)pGlDisable)(0x0C11);
    ((pv_glDisable)pGlDisable)(0x0B90);
    ((pv_glDisable)pGlDisable)(0x0B44);
    ((pv_glDisable)pGlDisable)(0x0BC0);
    ((pv_glDisable)pGlDisable)(0x0B50);
    ((pv_glDisable)pGlDisable)(0x0B60);
    if (pGlPolygonMode) ((pv_glPolygonMode)pGlPolygonMode)(0x0408, 0x1B02);

    bool is_slim = false;
    pv_lock();
    is_slim = g_pv.is_slim;
    pv_unlock();

    auto draw_studio_skin = [&](float tint_r, float tint_g, float tint_b, float tint_a) {
        if (pGlActiveTexture) ((pv_glActiveTexture)pGlActiveTexture)(0x84C0);
        ((pv_glBindTexture)pGlBindTexture)(0x0DE1, g_pv.skin_tex);
        if (g_pv.prog_skin && pGlUseProgram) {
            ((pv_glUseProgram)pGlUseProgram)(g_pv.prog_skin);
            if (g_pv.u_skin_tex >= 0)  ((pv_glUniform1i)pGlUniform1i)(g_pv.u_skin_tex, 0);
            if (g_pv.u_skin_tint >= 0) ((pv_glUniform4f)pGlUniform4f)(g_pv.u_skin_tint, tint_r, tint_g, tint_b, tint_a);
            pv_draw_player_model(is_slim, true);
            ((pv_glUseProgram)pGlUseProgram)(0);
        } else {
            ((pv_glEnable)pGlEnable)(0x0DE1);
            ((pv_glColor4f)pGlColor4f)(1.0f, 1.0f, 1.0f, 1.0f);
            pv_draw_player_model(is_slim, true);
            ((pv_glDisable)pGlDisable)(0x0DE1);
        }
    };

    ((pv_glBindFramebuffer)pGlBindFramebuffer)(0x8D40, g_pv.fbo);
    ((pv_glViewport)pGlViewport)(0, 0, PV_FBO_W, PV_FBO_H);
    ((pv_glColorMask)pGlColorMask)(1, 1, 1, 1);
    ((pv_glDepthMask)pGlDepthMask)(1);
    ((pv_glEnable)pGlEnable)(0x0B71);
    if (pGlDepthFunc) ((pv_glDepthFunc)pGlDepthFunc)(0x0203);
    ((pv_glDisable)pGlDisable)(0x0BE2);
    ((pv_glClearColor)pGlClearColor)(0.0f, 0.0f, 0.0f, 0.0f);
    ((pv_glClear)pGlClear)(0x4100);

    // Unified 3D pass: Chams Body (or clean studio skin) + Chams Glow Outline + 3D ESP Box!
    (void)mode;
    bool chams_on      = (esp_chams_enabled_setting[0x18] == 1);
    bool through_walls = chams_on && (chams_through_walls_setting[0x18] == 1);
    bool colored       = chams_on && (chams_colored_setting[0x18] == 1) && chams_preview_ensure_shaders();
    bool glow_on       = (chams_glow_outline_setting[0x18] == 1) && chams_preview_ensure_shaders();
    int  style         = (int)(*(const unsigned *)(chams_style_setting + 0x30));
    if (style < 0 || style >= 8) style = 0;

    float vis_alpha  = ins_clampf((*(const float *)(chams_opacity_setting + 0x30)) * 0.01f, 0.05f, 1.0f);
    float wall_alpha = ins_clampf((*(const float *)(chams_wall_opacity_setting + 0x30)) * 0.01f, 0.05f, 1.0f);
    float speed      = ins_clampf(*(const float *)(chams_speed_setting + 0x30), 0.2f, 3.0f);
    bool  temp_wall  = through_walls && (g_pv.wall_preview_anim > 0.02f);

    if (temp_wall) {
        if (pGlUseProgram) ((pv_glUseProgram)pGlUseProgram)(0);
        ((pv_glDisable)pGlDisable)(0x0DE1);
        pv_draw_chams_temp_wall(true, g_pv.wall_preview_anim);
        if (pGlBlendFuncSeparate) ((pv_glBlendFuncSeparate)pGlBlendFuncSeparate)(0x0302, 0x0303, 1, 0x0303);
        pv_draw_chams_temp_wall(false, g_pv.wall_preview_anim);
        ((pv_glDisable)pGlDisable)(0x0BE2);
        ((pv_glDepthMask)pGlDepthMask)(1);
    }

    if (pGlActiveTexture) ((pv_glActiveTexture)pGlActiveTexture)(0x84C0);
    ((pv_glBindTexture)pGlBindTexture)(0x0DE1, g_pv.skin_tex);

    if (colored) {
        bool is_holo    = (style == 6);
        bool vis_blend  = (vis_alpha < 0.99f) || is_holo;
        bool wall_blend = (wall_alpha < 0.99f) || is_holo;

        if (vis_blend) {
            ((pv_glEnable)pGlEnable)(0x0B71);
            if (pGlDepthFunc) ((pv_glDepthFunc)pGlDepthFunc)(0x0203);
            ((pv_glDepthMask)pGlDepthMask)(1);
            ((pv_glDisable)pGlDisable)(0x0BE2);
            draw_studio_skin(0.0f, 0.0f, 0.0f, 0.0f);
        }

        if (temp_wall) {
            ((pv_glEnable)pGlEnable)(0x0B71);
            if (pGlDepthFunc) ((pv_glDepthFunc)pGlDepthFunc)(0x0204 /* GL_GREATER */);
            ((pv_glDepthMask)pGlDepthMask)(0);
            if (wall_blend) {
                ((pv_glEnable)pGlEnable)(0x0BE2);
                if (pGlBlendFuncSeparate) ((pv_glBlendFuncSeparate)pGlBlendFuncSeparate)(0x0302, 0x0303, 1, 0x0303);
            } else {
                ((pv_glDisable)pGlDisable)(0x0BE2);
            }
            ((pv_glBindTexture)pGlBindTexture)(0x0DE1, g_pv.skin_tex);
            chams_preview_bind_body(0.84f, wall_alpha, t_sec, speed, style);
            pv_draw_player_model(is_slim, true);
        }

        ((pv_glEnable)pGlEnable)(0x0B71);
        if (vis_blend) {
            ((pv_glColorMask)pGlColorMask)(0, 0, 0, 0);
            if (pGlDepthFunc) ((pv_glDepthFunc)pGlDepthFunc)(0x0203);
            ((pv_glDepthMask)pGlDepthMask)(1);
            ((pv_glDisable)pGlDisable)(0x0BE2);
            ((pv_glBindTexture)pGlBindTexture)(0x0DE1, g_pv.skin_tex);
            chams_preview_bind_body(1.0f, 1.0f, t_sec, speed, style);
            pv_draw_player_model(is_slim, true);

            ((pv_glColorMask)pGlColorMask)(1, 1, 1, 1);
            if (pGlDepthFunc) ((pv_glDepthFunc)pGlDepthFunc)(0x0203);
            ((pv_glDepthMask)pGlDepthMask)(0);
            ((pv_glEnable)pGlEnable)(0x0BE2);
            if (pGlBlendFuncSeparate) ((pv_glBlendFuncSeparate)pGlBlendFuncSeparate)(0x0302, 0x0303, 1, 0x0303);
        } else {
            if (pGlDepthFunc) ((pv_glDepthFunc)pGlDepthFunc)(0x0203);
            ((pv_glDepthMask)pGlDepthMask)(1);
            ((pv_glDisable)pGlDisable)(0x0BE2);
        }
        ((pv_glBindTexture)pGlBindTexture)(0x0DE1, g_pv.skin_tex);
        chams_preview_bind_body(1.0f, vis_alpha, t_sec, speed, style);
        pv_draw_player_model(is_slim, true);
        if (pGlUseProgram) ((pv_glUseProgram)pGlUseProgram)(0);
    } else {
        if (temp_wall) {
            ((pv_glEnable)pGlEnable)(0x0B71);
            if (pGlDepthFunc) ((pv_glDepthFunc)pGlDepthFunc)(0x0204);
            ((pv_glDepthMask)pGlDepthMask)(0);
            draw_studio_skin(0.0f, 0.0f, 0.0f, 0.25f);
        }
        ((pv_glEnable)pGlEnable)(0x0B71);
        if (pGlDepthFunc) ((pv_glDepthFunc)pGlDepthFunc)(0x0203);
        ((pv_glDepthMask)pGlDepthMask)(1);
        draw_studio_skin(0.0f, 0.0f, 0.0f, 0.0f);
    }

    // 2. Chams Glow Outline pass (works independently of Chams Body!)
    if (glow_on && g_pv.mask_fbo && g_pv.mask_tex) {
        const float *oc = (const float *)(chams_outline_color_setting + 8);
        float ow  = *(const float *)(chams_outline_width_setting + 0x30);
        float rad = *(const float *)(chams_glow_radius_setting + 0x30);
        float str = *(const float *)(chams_glow_strength_setting + 0x30);

        ((pv_glBindFramebuffer)pGlBindFramebuffer)(0x8D40, g_pv.mask_fbo);
        ((pv_glViewport)pGlViewport)(0, 0, PV_FBO_W, PV_FBO_H);
        ((pv_glColorMask)pGlColorMask)(1, 1, 1, 1);
        ((pv_glDepthMask)pGlDepthMask)(1);
        ((pv_glEnable)pGlEnable)(0x0B71);
        if (pGlDepthFunc) ((pv_glDepthFunc)pGlDepthFunc)(0x0203);
        ((pv_glDisable)pGlDisable)(0x0BE2);
        ((pv_glClearColor)pGlClearColor)(0.0f, 0.0f, 0.0f, 0.0f);
        ((pv_glClear)pGlClear)(0x4100);
        ((pv_glBindTexture)pGlBindTexture)(0x0DE1, g_pv.skin_tex);
        chams_preview_bind_mask(oc[0], oc[1], oc[2]);
        pv_draw_player_model(is_slim, true);

        ((pv_glBindFramebuffer)pGlBindFramebuffer)(0x8D40, g_pv.fbo);
        ((pv_glViewport)pGlViewport)(0, 0, PV_FBO_W, PV_FBO_H);
        ((pv_glDisable)pGlDisable)(0x0B71);
        ((pv_glDepthMask)pGlDepthMask)(0);
        ((pv_glEnable)pGlEnable)(0x0BE2);
        if (pGlBlendFuncSeparate) ((pv_glBlendFuncSeparate)pGlBlendFuncSeparate)(0x0302, 0x0303, 1, 0x0303);
        chams_preview_draw_glow_quad(g_pv.mask_tex, PV_FBO_W, PV_FBO_H, ow, rad, str);
        if (pGlUseProgram) ((pv_glUseProgram)pGlUseProgram)(0);
    }

    // 3. Independent 3D ESP Box pass
    if (esp_3d_enabled_setting[0x18] == 1) {
        bool team3 = (esp_3d_team_color_setting[0x18] == 1);
        float lr, lg, lb, fr, fg, fb;
        pv_resolve_esp_layer(esp_3d_color_setting, team3, &lr, &lg, &lb);
        pv_resolve_esp_layer(esp_3d_fill_color_setting, team3, &fr, &fg, &fb);
        float la = ins_clampf((*(const float *)(esp_3d_alpha_setting + 0x30)) * 0.01f, 0.05f, 1.0f);
        float fa = ins_clampf((*(const float *)(esp_3d_fill_alpha_setting + 0x30)) * 0.01f, 0.02f, 0.90f);
        float lw = *(const float *)(esp_3d_width_setting + 0x30);
        bool fill3 = (esp_3d_fill_enabled_setting[0x18] == 1);

        if (pGlUseProgram) ((pv_glUseProgram)pGlUseProgram)(0);
        ((pv_glDisable)pGlDisable)(0x0DE1);
        ((pv_glEnable)pGlEnable)(0x0BE2);
        if (pGlBlendFuncSeparate) ((pv_glBlendFuncSeparate)pGlBlendFuncSeparate)(0x0302, 0x0303, 1, 0x0303);
        else if (pGlBlendFunc)    ((pv_glBlendFunc)pGlBlendFunc)(0x0302, 0x0303);
        ((pv_glDepthMask)pGlDepthMask)(0);
        ((pv_glDisable)pGlDisable)(0x0B71);
        pv_draw_3d_esp_box(lr, lg, lb, la, fill3, fr, fg, fb, fa, lw);
        ((pv_glEnable)pGlEnable)(0x0B71);
        ((pv_glDepthMask)pGlDepthMask)(1);
    }

    ((pv_glMatrixMode)pGlMatrixMode)(0x1700); ((pv_glPopMatrix)pGlPopMatrix)();
    ((pv_glMatrixMode)pGlMatrixMode)(0x1701); ((pv_glPopMatrix)pGlPopMatrix)();
    ((pv_glMatrixMode)pGlMatrixMode)(0x1702); ((pv_glPopMatrix)pGlPopMatrix)();
    ((pv_glMatrixMode)pGlMatrixMode)((GLenum)prev_matmode);

    if (pGlUseProgram) {
        if (prev_prog == 0 || (pGlIsProgram && ((pv_glIsProgram)pGlIsProgram)((GLuint)prev_prog))) {
            ((pv_glUseProgram)pGlUseProgram)((GLuint)prev_prog);
        } else {
            ((pv_glUseProgram)pGlUseProgram)(0);
        }
    }
    ((pv_glBindFramebuffer)pGlBindFramebuffer)(0x8D40, (GLuint)prev_fbo);
    ((pv_glBindRenderbuffer)pGlBindRenderbuffer)(0x8D41, (GLuint)prev_rbo);
    ((pv_glViewport)pGlViewport)(prev_vp[0], prev_vp[1], prev_vp[2], prev_vp[3]);
    ((pv_glClearColor)pGlClearColor)(prev_clear[0], prev_clear[1], prev_clear[2], prev_clear[3]);
    ((pv_glColorMask)pGlColorMask)(prev_cmask[0], prev_cmask[1], prev_cmask[2], prev_cmask[3]);
    ((pv_glDepthMask)pGlDepthMask)(prev_dmask);
    if (pGlDepthFunc) ((pv_glDepthFunc)pGlDepthFunc)((GLenum)prev_depth_func);
    if (pGlBlendFuncSeparate) {
        ((pv_glBlendFuncSeparate)pGlBlendFuncSeparate)((GLenum)prev_srgb, (GLenum)prev_drgb, (GLenum)prev_sa, (GLenum)prev_da);
    }
    if (prev_scissor) ((pv_glEnable)pGlEnable)(0x0C11); else ((pv_glDisable)pGlDisable)(0x0C11);
    if (prev_stencil) ((pv_glEnable)pGlEnable)(0x0B90); else ((pv_glDisable)pGlDisable)(0x0B90);
    if (prev_depth)   ((pv_glEnable)pGlEnable)(0x0B71); else ((pv_glDisable)pGlDisable)(0x0B71);
    if (prev_cull)    ((pv_glEnable)pGlEnable)(0x0B44); else ((pv_glDisable)pGlDisable)(0x0B44);
    if (prev_blend)   ((pv_glEnable)pGlEnable)(0x0BE2); else ((pv_glDisable)pGlDisable)(0x0BE2);
    if (prev_alpha)   ((pv_glEnable)pGlEnable)(0x0BC0); else ((pv_glDisable)pGlDisable)(0x0BC0);
    if (prev_light)   ((pv_glEnable)pGlEnable)(0x0B50); else ((pv_glDisable)pGlDisable)(0x0B50);
    if (prev_fog)     ((pv_glEnable)pGlEnable)(0x0B60); else ((pv_glDisable)pGlDisable)(0x0B60);
    if (prev_tex2d)   ((pv_glEnable)pGlEnable)(0x0DE1); else ((pv_glDisable)pGlDisable)(0x0DE1);

    if (pGlActiveTexture) ((pv_glActiveTexture)pGlActiveTexture)(0x84C0);
    ((pv_glBindTexture)pGlBindTexture)(0x0DE1, (GLuint)prev_tex0);
    if (pGlActiveTexture) ((pv_glActiveTexture)pGlActiveTexture)((GLenum)prev_active);
    if (pGlBindVertexArray) ((pv_glBindVertexArray)pGlBindVertexArray)((GLuint)prev_vao);
    if (pGlBindBuffer) {
        ((pv_glBindBuffer)pGlBindBuffer)(0x8892, (GLuint)prev_vbo);
        ((pv_glBindBuffer)pGlBindBuffer)(0x8893, (GLuint)prev_ebo);
    }
}

// =========================================================================
// NanoVG Dashed Ghost & 2D Corner Box Helpers
// =========================================================================
static inline float pv_sqrtf(float x) {
    if (x <= 0.0f) return 0.0f;
    float r;
    __asm__("sqrtss %1, %0" : "=x"(r) : "x"(x));
    return r;
}

static void pv_dashed_line(void *nvg, float x0, float y0, float x1, float y1, float dash, float gap, InsCol col, float lw) {
    float dx = x1 - x0, dy = y1 - y0;
    float len = pv_sqrtf(dx * dx + dy * dy);
    if (len < 1.0f) return;
    float ux = dx / len, uy = dy / len;
    nvg_BeginPath(nvg);
    for (float t = 0.0f; t < len; t += dash + gap) {
        float t2 = ins_minf(t + dash, len);
        nvg_MoveTo(nvg, x0 + ux * t,  y0 + uy * t);
        nvg_LineTo(nvg, x0 + ux * t2, y0 + uy * t2);
    }
    nvg_StrokeColor(nvg, &col);
    nvg_StrokeWidth(nvg, lw);
    nvg_Stroke(nvg);
}

static void pv_dashed_rect(void *nvg, float x, float y, float w, float h, float dash, float gap, InsCol col, float lw) {
    pv_dashed_line(nvg, x,     y,     x + w, y,     dash, gap, col, lw);
    pv_dashed_line(nvg, x + w, y,     x + w, y + h, dash, gap, col, lw);
    pv_dashed_line(nvg, x + w, y + h, x,     y + h, dash, gap, col, lw);
    pv_dashed_line(nvg, x,     y + h, x,     y,     dash, gap, col, lw);
}

static void pv_draw_nvg_corners(void *nvg, float x0, float y0, float x1, float y1,
                                float lw, InsCol col, float pad) {
    float bw = x1 - x0, bh = y1 - y0;
    float lx = ins_clampf(bw * 0.26f, lw + 4.0f, bw * 0.44f);
    float ly = ins_clampf(bh * 0.22f, lw + 4.0f, bh * 0.44f);
    float t  = lw + pad * 2.0f;
    // Top-left
    ins_fill_rect(nvg, x0 - pad, y0 - pad, lx + pad * 2.0f, t, col, 0.0f);
    ins_fill_rect(nvg, x0 - pad, y0 - pad, t, ly + pad * 2.0f, col, 0.0f);
    // Top-right
    ins_fill_rect(nvg, x1 - lx - pad, y0 - pad, lx + pad * 2.0f, t, col, 0.0f);
    ins_fill_rect(nvg, x1 + pad - t,  y0 - pad, t, ly + pad * 2.0f, col, 0.0f);
    // Bottom-left
    ins_fill_rect(nvg, x0 - pad, y1 + pad - t, lx + pad * 2.0f, t, col, 0.0f);
    ins_fill_rect(nvg, x0 - pad, y1 - ly - pad, t, ly + pad * 2.0f, col, 0.0f);
    // Bottom-right
    ins_fill_rect(nvg, x1 - lx - pad, y1 + pad - t, lx + pad * 2.0f, t, col, 0.0f);
    ins_fill_rect(nvg, x1 + pad - t,  y1 - ly - pad, t, ly + pad * 2.0f, col, 0.0f);
}

static void pv_open_popover(int kind, float ax, float ay) {
    if (g_pv.pop_kind == kind) {
        g_pv.pop_kind = POP_NONE;
        g_pv.pop_slider_id = 0;
        return;
    }
    g_pv.pop_kind = kind;
    g_pv.pop_anim = 0.0f;
    g_pv.pop_ax = ax;
    g_pv.pop_ay = ay;
    g_pv.pop_opened_frame = true;
    g_pv.pop_slider_id = 0;
}

extern "C" void gui_preview_close_popover(void) {
    g_pv.pop_kind = POP_NONE;
    g_pv.pop_slider_id = 0;
    g_pv.drag_zone = ZONE_NONE;
    g_pv.drag_moved = false;
    g_pv.wall_preview_want = false;
}

extern "C" bool gui_preview_popover_blocking(void) {
    return g_pv.pop_kind != POP_NONE;
}

extern "C" bool gui_preview_is_embedded_module(unsigned cat, void *mod) {
    return cat == 2 && mod == (void *)player_esp_module_descriptor;
}

// Crisp Minecraft Diamond Armor & Sword Vector Preview Icons (zero texture dependencies)
static void pv_draw_armor_icon(void *nvg, float x, float y, float sz, int piece) {
    float u = sz / 12.0f;
    InsCol hi  = ins_col(132, 246, 240, 255);
    InsCol mid = ins_col(58, 212, 212, 255);
    InsCol dk  = ins_col(26, 132, 146, 255);
    InsCol brd = ins_col(14, 34, 42, 235);
    auto px = [&](float gx, float gy, float gw, float gh, InsCol c) {
        ins_fill_rect(nvg, x + gx * u, y + gy * u, gw * u, gh * u, c, 0.5f);
    };
    if (piece == 0) { // Helmet
        px(2.0f, 2.0f, 8.0f, 7.0f, brd);
        px(2.5f, 2.5f, 7.0f, 2.2f, hi);
        px(2.5f, 4.5f, 7.0f, 1.5f, mid);
        px(2.5f, 5.8f, 2.0f, 2.7f, dk);
        px(7.5f, 5.8f, 2.0f, 2.7f, dk);
        px(4.5f, 5.8f, 3.0f, 2.7f, ins_col(18, 22, 28, 210));
    } else if (piece == 1) { // Chestplate
        px(1.5f, 2.0f, 9.0f, 3.2f, brd);
        px(2.8f, 4.2f, 6.4f, 6.0f, brd);
        px(2.0f, 2.4f, 2.6f, 2.2f, hi);
        px(7.4f, 2.4f, 2.6f, 2.2f, hi);
        px(3.2f, 3.6f, 5.6f, 3.2f, mid);
        px(3.4f, 6.8f, 5.2f, 2.9f, dk);
        px(4.6f, 2.4f, 2.8f, 1.5f, ins_col(16, 18, 24, 220));
    } else if (piece == 2) { // Leggings
        px(2.5f, 2.0f, 7.0f, 2.6f, brd);
        px(2.5f, 4.2f, 3.0f, 6.0f, brd);
        px(6.5f, 4.2f, 3.0f, 6.0f, brd);
        px(3.0f, 2.4f, 6.0f, 1.8f, hi);
        px(3.0f, 4.2f, 2.1f, 5.4f, mid);
        px(6.9f, 4.2f, 2.1f, 5.4f, dk);
    } else { // Boots
        px(2.0f, 5.0f, 3.2f, 4.8f, brd);
        px(6.8f, 5.0f, 3.2f, 4.8f, brd);
        px(2.4f, 5.4f, 2.4f, 2.2f, hi);
        px(2.4f, 7.6f, 2.4f, 1.8f, dk);
        px(7.2f, 5.4f, 2.4f, 2.2f, mid);
        px(7.2f, 7.6f, 2.4f, 1.8f, dk);
    }
}

static void pv_draw_sword_icon(void *nvg, float x, float y, float sz) {
    float u = sz / 12.0f;
    // Diagonal diamond blade (top-right -> bottom-left)
    InsCol blade_hi  = ins_col(142, 250, 244, 255);
    InsCol blade_mid = ins_col(52, 212, 214, 255);
    InsCol guard_c   = ins_col(32, 118, 128, 255);
    InsCol hilt_c    = ins_col(122, 82, 46, 255);
    InsCol edge_c    = ins_col(14, 34, 42, 240);

    nvg_BeginPath(nvg);
    nvg_MoveTo(nvg, x + 9.8f * u, y + 2.2f * u);
    nvg_LineTo(nvg, x + 4.3f * u, y + 7.7f * u);
    nvg_StrokeColor(nvg, &edge_c);
    nvg_StrokeWidth(nvg, 3.2f * u);
    nvg_Stroke(nvg);

    nvg_BeginPath(nvg);
    nvg_MoveTo(nvg, x + 9.6f * u, y + 2.4f * u);
    nvg_LineTo(nvg, x + 4.5f * u, y + 7.5f * u);
    nvg_StrokeColor(nvg, &blade_mid);
    nvg_StrokeWidth(nvg, 2.1f * u);
    nvg_Stroke(nvg);

    nvg_BeginPath(nvg);
    nvg_MoveTo(nvg, x + 9.5f * u, y + 2.5f * u);
    nvg_LineTo(nvg, x + 5.2f * u, y + 6.8f * u);
    nvg_StrokeColor(nvg, &blade_hi);
    nvg_StrokeWidth(nvg, 0.9f * u);
    nvg_Stroke(nvg);

    // Crossguard
    nvg_BeginPath(nvg);
    nvg_MoveTo(nvg, x + 3.0f * u, y + 5.8f * u);
    nvg_LineTo(nvg, x + 6.2f * u, y + 9.0f * u);
    nvg_StrokeColor(nvg, &guard_c);
    nvg_StrokeWidth(nvg, 1.5f * u);
    nvg_Stroke(nvg);

    // Handle + pommel
    nvg_BeginPath(nvg);
    nvg_MoveTo(nvg, x + 4.2f * u, y + 7.8f * u);
    nvg_LineTo(nvg, x + 2.2f * u, y + 9.8f * u);
    nvg_StrokeColor(nvg, &hilt_c);
    nvg_StrokeWidth(nvg, 1.4f * u);
    nvg_Stroke(nvg);
}

// Compute anchored preview rect for any freely-draggable overlay around 2D box (x0,y0,x1,y1)
static InsRect pv_anchor_rect(unsigned side, float x0, float y0, float x1, float y1,
                              float ew, float eh, float gap, float ox, float oy, const InsRect &stage) {
    float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f;
    float ax, ay;
    if (side == 0)      { ax = x0 - gap - ew;   ay = cy - eh * 0.5f; }
    else if (side == 1) { ax = x1 + gap;        ay = cy - eh * 0.5f; }
    else if (side == 2) { ax = cx - ew * 0.5f;  ay = y1 + gap;       }
    else                { ax = cx - ew * 0.5f;  ay = y0 - gap - eh;  }
    ax += ox;
    ay += oy;
    ax = ins_clampf(ax, stage.x + 3.0f, ins_maxf(stage.x + 3.0f, stage.x + stage.w - ew - 3.0f));
    ay = ins_clampf(ay, stage.y + 3.0f, ins_maxf(stage.y + 3.0f, stage.y + stage.h - eh - 3.0f));
    return InsRect{ins_floorf(ax), ins_floorf(ay), ew, eh};
}

static InsRect pv_hp_rect_calc(unsigned side, float x0, float y0, float x1, float y1,
                               float hp_w, float gap, float ox, float oy, const InsRect &stage) {
    float bw = x1 - x0, bh = y1 - y0;
    float rx, ry, rw, rh;
    if (side == 0)      { rx = x0 - gap - hp_w; ry = y0;             rw = hp_w; rh = bh; }
    else if (side == 1) { rx = x1 + gap;        ry = y0;             rw = hp_w; rh = bh; }
    else if (side == 2) { rx = x0;              ry = y1 + gap;       rw = bw;   rh = hp_w; }
    else                { rx = x0;              ry = y0 - gap - hp_w;rw = bw;   rh = hp_w; }
    rx = ins_clampf(rx + ox, stage.x + 3.0f, ins_maxf(stage.x + 3.0f, stage.x + stage.w - rw - 3.0f));
    ry = ins_clampf(ry + oy, stage.y + 3.0f, ins_maxf(stage.y + 3.0f, stage.y + stage.h - rh - 3.0f));
    return InsRect{ins_floorf(rx), ins_floorf(ry), rw, rh};
}

// Smooth 1:1 continuous free-drag update (computes nearest side + exact offset with gentle 4px zero-snap!)
static void pv_apply_free_drag(float target_cx, float target_cy,
                               float x0, float y0, float x1, float y1,
                               float gap, float w_vert, float h_vert, float w_horiz, float h_horiz,
                               unsigned *side_ptr, float *ox_ptr, float *oy_ptr) {
    float pcx = (x0 + x1) * 0.5f, pcy = (y0 + y1) * 0.5f;
    float bw = ins_maxf(1.0f, x1 - x0), bh = ins_maxf(1.0f, y1 - y0);
    float rx = (target_cx - pcx) / (bw * 0.5f);
    float ry = (target_cy - pcy) / (bh * 0.5f);
    unsigned ns = (pv_absf(rx) >= pv_absf(ry)) ? (rx < 0.0f ? 0u : 1u) : (ry > 0.0f ? 2u : 3u);

    float ew = (ns == 0 || ns == 1) ? w_vert : w_horiz;
    float eh = (ns == 0 || ns == 1) ? h_vert : h_horiz;
    float def_cx, def_cy;
    if (ns == 0)      { def_cx = x0 - gap - ew * 0.5f; def_cy = pcy; }
    else if (ns == 1) { def_cx = x1 + gap + ew * 0.5f; def_cy = pcy; }
    else if (ns == 2) { def_cx = pcx;                  def_cy = y1 + gap + eh * 0.5f; }
    else              { def_cx = pcx;                  def_cy = y0 - gap - eh * 0.5f; }

    float nx = ins_clampf(ins_floorf((target_cx - def_cx) + 0.5f), -90.0f, 90.0f);
    float ny = ins_clampf(ins_floorf((target_cy - def_cy) + 0.5f), -90.0f, 90.0f);
    if (pv_absf(nx) <= 4.0f) nx = 0.0f;
    if (pv_absf(ny) <= 4.0f) ny = 0.0f;

    *side_ptr = ns;
    *ox_ptr   = nx;
    *oy_ptr   = ny;
    set_profile_dirty(1);
}

// Helper: compact bottom layer pill (left-click opens popover, right-click toggles layer)
static void pv_layer_pill(GuiState *gui, void *window, const char *label, InsRect r,
                          bool enabled, bool selected_pop, bool allow,
                          int *out_lclick, int *out_rclick) {
    *out_lclick = 0;
    *out_rclick = 0;
    void *nvg = ((GWinPrev *)window)->ig;
    bool hov = allow && ins_pt_in(gui->mouse_scene.x, gui->mouse_scene.y, r);
    if (hov && gui->click_capture == 1 && gui->click_consumed == 0) {
        gui->click_consumed = 1;
        *out_lclick = 1;
    }
    if (allow && ins_rclicked_in(gui, r)) {
        *out_rclick = 1;
    }

    InsCol acc = ins_accent_at(gui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    if (selected_pop) {
        ins_fill_rect(nvg, r.x, r.y, r.w, r.h, InsCol{acc.r, acc.g, acc.b, 0.22f}, 3.0f);
        ins_stroke_rect(nvg, r.x, r.y, r.w, r.h, InsCol{acc.r, acc.g, acc.b, 0.92f}, 1.0f, 3.0f);
    } else if (enabled) {
        ins_fill_rect(nvg, r.x, r.y, r.w, r.h, hov ? ins_col(26, 26, 32, 245) : ins_col(18, 18, 22, 240), 3.0f);
        ins_stroke_rect(nvg, r.x, r.y, r.w, r.h, hov ? InsCol{acc.r, acc.g, acc.b, 0.72f} : ins_col(44, 44, 52, 255), 1.0f, 3.0f);
    } else {
        ins_fill_rect(nvg, r.x, r.y, r.w, r.h, hov ? ins_col(22, 22, 26, 235) : ins_col(13, 13, 16, 230), 3.0f);
        ins_stroke_rect(nvg, r.x, r.y, r.w, r.h, hov ? ins_col(52, 52, 60, 255) : ins_col(28, 28, 34, 255), 1.0f, 3.0f);
    }

    float dx = r.x + 6.5f;
    float dy = r.y + r.h * 0.5f;
    InsCol dot_c = enabled ? acc : ins_col(68, 68, 76, 255);
    nvg_BeginPath(nvg);
    nvg_Circle(nvg, dx, dy, 2.0f);
    nvg_FillColor(nvg, &dot_c);
    nvg_Fill(nvg);

    nvg_FontSize(nvg, 12.5f);
    InsCol tc = (enabled || selected_pop) ? ins_pal::text_active() : (hov ? ins_pal::text_hover() : ins_pal::text_dim());
    nvg_FillColor(nvg, &tc);
    draw_text(window, InsRect{r.x + 10.0f, r.y - 0.5f, r.w - 11.0f, r.h}, 1, selected_pop ? 1 : 0, label);
}

// =========================================================================
// Unified Main-Panel Interactive Visual Editor (Player ESP + Chams + Nametags + Armor + Held)
// =========================================================================
extern "C" void gui_preview_draw_embedded(GuiState *gui, void *window, void *mgr, void *mod,
                                          float x, float y, float w, float h, float dt, float wheel) {
    if (!gui || !window || !mod || mod != (void *)player_esp_module_descriptor) return;
    if (dt < 0.001f || dt > 0.2f) dt = 0.016f;

    GWinPrev *win = (GWinPrev *)window;
    void *nvg = win->ig;
    if (!nvg) return;

    // Smoothly animate temporary wall split preview ONLY while hovering/dragging Chams Wall opacity
    float wall_target = (esp_chams_enabled_setting[0x18] == 1 && chams_through_walls_setting[0x18] == 1 && g_pv.wall_preview_want) ? 1.0f : 0.0f;
    float wall_step   = dt / (wall_target > 0.5f ? 0.14f : 0.18f);
    if (g_pv.wall_preview_anim < wall_target) g_pv.wall_preview_anim = ins_minf(wall_target, g_pv.wall_preview_anim + wall_step);
    else if (g_pv.wall_preview_anim > wall_target) g_pv.wall_preview_anim = ins_maxf(wall_target, g_pv.wall_preview_anim - wall_step);

    const float pad   = 6.0f;
    const float top_h = 20.0f;
    const float pill_h = 18.0f;
    const float bot_h = pill_h * 2.0f + 4.0f; // 2 compact rows of 4 layer pills
    const float ix    = x + pad;
    const float iw    = w - pad * 2.0f;

    bool allow_canvas = !popup_is_open(gui) && !g_ins.combo_blocking && !g_ins.dragging &&
                        (gui->input_mode == 0 || gui->input_mode == 3);

    // ---- 1. Minimal Top Bar: Keybind Chip + Filters Gear Pill ----
    float ty = y + 4.0f;
    PvMod *pmod = (PvMod *)mod;
    PvMgr *pmgr = (PvMgr *)mgr;
    if (!(pmod->flags & 1)) {
        nvg_FontSize(nvg, 13.5f);
        InsCol kc = ins_pal::text_dim();
        nvg_FillColor(nvg, &kc);
        draw_text(window, InsRect{ix + 2.0f, ty, 32.0f, top_h}, 0, 0, "bind");
        InsRect kb_area = {ix + 34.0f, ty + 1.0f, ins_maxf(60.0f, iw - 96.0f), top_h - 2.0f};
        draw_module_description(gui, window, pmgr ? pmgr->set308 : 0, pmod, pmod->bind,
                                (pmod->flags & 8) ? 0 : &pmod->hold, &kb_area);
    }

    InsRect flt_r = {ix + iw - 56.0f, ty + 1.0f, 56.0f, top_h - 2.0f};
    bool flt_open = (g_pv.pop_kind == POP_ESP_FILTERS);
    bool flt_hov  = allow_canvas && ins_pt_in(gui->mouse_scene.x, gui->mouse_scene.y, flt_r);
    InsCol facc   = ins_accent_at(gui, flt_r.x + flt_r.w * 0.5f, flt_r.y + flt_r.h * 0.5f);
    if (flt_open) {
        ins_fill_rect(nvg, flt_r.x, flt_r.y, flt_r.w, flt_r.h, InsCol{facc.r, facc.g, facc.b, 0.22f}, 3.0f);
        ins_stroke_rect(nvg, flt_r.x, flt_r.y, flt_r.w, flt_r.h, InsCol{facc.r, facc.g, facc.b, 0.90f}, 1.0f, 3.0f);
    } else {
        ins_fill_rect(nvg, flt_r.x, flt_r.y, flt_r.w, flt_r.h, flt_hov ? ins_col(26, 26, 32, 240) : ins_col(16, 16, 20, 235), 3.0f);
        ins_stroke_rect(nvg, flt_r.x, flt_r.y, flt_r.w, flt_r.h, flt_hov ? ins_col(58, 58, 68, 255) : ins_col(34, 34, 42, 255), 1.0f, 3.0f);
    }
    ins_gear_icon(nvg, flt_r.x + 2.0f, flt_r.y + 1.0f, flt_open, flt_hov, facc);
    nvg_FontSize(nvg, 12.5f);
    InsCol ftc = flt_open ? ins_pal::text_active() : (flt_hov ? ins_pal::text_hover() : ins_pal::text_dim());
    nvg_FillColor(nvg, &ftc);
    draw_text(window, InsRect{flt_r.x + 16.0f, flt_r.y - 0.5f, flt_r.w - 18.0f, flt_r.h}, 1, flt_open ? 1 : 0, "filter");
    if (flt_hov && gui->click_capture == 1 && gui->click_consumed == 0) {
        gui->click_consumed = 1;
        pv_open_popover(POP_ESP_FILTERS, flt_r.x + flt_r.w, flt_r.y + flt_r.h + 4.0f);
    }

    // ---- 2. Main Interactive 3D Studio Stage ----
    InsRect stage = {
        ix,
        ty + top_h + 4.0f,
        iw,
        ins_maxf(140.0f, h - (top_h + bot_h + 18.0f))
    };
    g_pv.last_stage = stage;

    double now = win->t;
    float t_sec = (float)(now - libc_floor(now / 3600.0) * 3600.0);

    // Fixed front-facing camera with generous breathing room around all 4 sides for draggable widgets
    float proj[16], mv[16];
    pv_mat_perspective(proj, 35.0f, (float)PV_FBO_W / (float)PV_FBO_H, 0.1f, 20.0f);
    pv_mat_camera(mv, 0.0f, 0.0f, 4.90f, -0.02f);

    bool gl_ready = pv_ensure_gl_resources(nvg);
    if (gl_ready) {
        pv_render_3d_fbo(PV_MODE_PLAYER_ESP, t_sec, mv, proj);
    }

    ins_ring(nvg, stage.x, stage.y, stage.w, stage.h, 4.0f,
             ins_pal::group_dark(), ins_pal::group_light(), ins_col(10, 10, 13, 255));

    nvg_Save(nvg);
    nvg_IntersectScissor(nvg, stage.x + 2.0f, stage.y + 2.0f, stage.w - 4.0f, stage.h - 4.0f);

    ins_vgrad(nvg, stage.x + 2.0f, stage.y + 2.0f, stage.w - 4.0f, stage.h - 4.0f,
              ins_col(16, 16, 22, 255), ins_col(9, 9, 12, 255), 2.0f);

    float floor_y = stage.y + stage.h * 0.82f;
    float scx = stage.x + stage.w * 0.5f;
    ins_fill_rect(nvg, stage.x + 14.0f, floor_y, stage.w - 28.0f, 1.0f, ins_col(34, 34, 44, 120), 0.0f);
    InsCol sh_c = ins_col(0, 0, 0, 105);
    nvg_BeginPath(nvg);
    nvg_RoundedRect(nvg, scx - 30.0f, floor_y - 3.0f, 60.0f, 8.0f, 4.0f);
    nvg_FillColor(nvg, &sh_c);
    nvg_Fill(nvg);

    float img_aspect = (float)PV_FBO_W / (float)PV_FBO_H;
    float vw = stage.w - 6.0f;
    float vh = vw / img_aspect;
    if (vh > stage.h - 6.0f) {
        vh = stage.h - 6.0f;
        vw = vh * img_aspect;
    }
    float vx = ins_floorf(stage.x + (stage.w - vw) * 0.5f);
    float vy = ins_floorf(stage.y + (stage.h - vh) * 0.5f);

    if (gl_ready && g_pv.nvg_img > 0) {
        InsPaint ip = nvg_image_pattern(nvg, vx, vy, vw, vh, 0.0f, g_pv.nvg_img, 1.0f);
        nvg_BeginPath(nvg);
        nvg_Rect(nvg, vx, vy, vw, vh);
        nvg_FillPaint(nvg, ip);
        nvg_Fill(nvg);
    }

    // Project 3D player AABB into stage coords
    static const float kBox[8][3] = {
        {-0.44f, -1.02f, -0.44f}, { 0.44f, -1.02f, -0.44f},
        {-0.44f, -1.02f,  0.44f}, { 0.44f, -1.02f,  0.44f},
        {-0.44f,  1.04f, -0.44f}, { 0.44f,  1.04f, -0.44f},
        {-0.44f,  1.04f,  0.44f}, { 0.44f,  1.04f,  0.44f}
    };
    float bx3_0 = 1e9f, by3_0 = 1e9f, bx3_1 = -1e9f, by3_1 = -1e9f;
    int valid_pts = 0;
    for (int k = 0; k < 8; k++) {
        float sx, sy;
        if (pv_project_pt(mv, proj, kBox[k][0], kBox[k][1], kBox[k][2], vx, vy, vw, vh, &sx, &sy)) {
            if (sx < bx3_0) bx3_0 = sx;
            if (sx > bx3_1) bx3_1 = sx;
            if (sy < by3_0) by3_0 = sy;
            if (sy > by3_1) by3_1 = sy;
            valid_pts++;
        }
    }
    if (valid_pts < 8) {
        bx3_0 = scx - 36.0f; bx3_1 = scx + 36.0f;
        by3_0 = stage.y + 42.0f; by3_1 = stage.y + stage.h - 44.0f;
    }
    bx3_0 = ins_floorf(bx3_0); by3_0 = ins_floorf(by3_0);
    bx3_1 = ins_floorf(bx3_1); by3_1 = ins_floorf(by3_1);

    float bx2_0 = bx3_0 - 5.0f, by2_0 = by3_0 - 5.0f;
    float bx2_1 = bx3_1 + 5.0f, by2_1 = by3_1 + 5.0f;
    float bw2 = bx2_1 - bx2_0, bh2 = by2_1 - by2_0;

    // ---- Build Live Preview Nametag Text & Measure Exact Width ----
    char nt_preview[64] = {};
    {
        char *dst = nt_preview;
        int rem = (int)sizeof(nt_preview) - 1;
        auto app = [&](const char *s) {
            while (*s && rem > 0) { *dst++ = *s++; rem--; }
            *dst = 0;
        };
        if (esp_nt_show_hp_setting[0x18] == 1) {
            bool hearts = (*(const unsigned *)(esp_nt_hp_fmt_setting + 0x30) == 1);
            app(hearts ? "9.0" : "18");
            if (esp_nt_show_absorb_setting[0x18] == 1) app(hearts ? "+2" : "+4");
            if (hearts) app("H");
        }
        if (esp_nt_show_name_setting[0x18] == 1) {
            if (nt_preview[0]) app(" ");
            app(esp_nt_display_name_setting[0x18] == 1 ? "[MVP] Player" : "Player");
        }
        if (esp_nt_show_dist_setting[0x18] == 1) {
            if (nt_preview[0]) app(" ");
            app("12m");
        }
        if (!nt_preview[0]) app("Nametag");
    }
    float nt_sc = ins_clampf(*(const float *)(esp_nt_scale_setting + 0x30), 0.55f, 1.80f);
    float nt_font = ins_clampf(10.5f * nt_sc, 7.5f, 16.0f);
    nvg_FontSize(nvg, nt_font);
    float nt_tw = nvg_text_bounds(nvg, 0.0f, 0.0f, nt_preview, 0, 0);
    float nt_w  = ins_clampf(nt_tw + 10.0f, 34.0f, stage.w - 16.0f);
    float nt_h  = ins_floorf(nt_font + 5.0f);

    // Armor & Held preview dimensions
    float ar_sc   = ins_clampf(*(const float *)(esp_armor_scale_setting + 0x30), 0.50f, 1.60f);
    float ar_slot = ins_floorf(ins_clampf(18.0f * ar_sc, 11.0f, 26.0f));
    const float ar_sp = 2.0f;
    float ar_long = ar_slot * 4.0f + ar_sp * 3.0f;

    float hl_sc   = ins_clampf(*(const float *)(esp_held_scale_setting + 0x30), 0.50f, 1.60f);
    float hl_slot = ins_floorf(ins_clampf(20.0f * hl_sc, 12.0f, 28.0f));

    // Compute live screen rects for all 4 freely-draggable widgets
    unsigned hp_side = (*(const unsigned *)(esp_hp_side_setting + 0x30)) & 3u;
    float    hp_w    = ins_clampf(*(const float *)(esp_hp_width_setting + 0x30), 1.5f, 8.0f);
    InsRect hp_rect = pv_hp_rect_calc(hp_side, bx2_0, by2_0, bx2_1, by2_1, hp_w, 6.0f,
                                      *(const float *)(esp_hp_off_x_setting + 0x30),
                                      *(const float *)(esp_hp_off_y_setting + 0x30), stage);

    unsigned nt_side = (*(const unsigned *)(esp_nt_side_setting + 0x30)) & 3u;
    InsRect nt_rect = pv_anchor_rect(nt_side, bx2_0, by2_0, bx2_1, by2_1, nt_w, nt_h, 6.0f,
                                     *(const float *)(esp_nt_off_x_setting + 0x30),
                                     *(const float *)(esp_nt_off_y_setting + 0x30), stage);

    unsigned ar_side = (*(const unsigned *)(esp_armor_side_setting + 0x30)) & 3u;
    bool ar_vert = (ar_side == 0 || ar_side == 1);
    InsRect ar_rect = pv_anchor_rect(ar_side, bx2_0, by2_0, bx2_1, by2_1,
                                     ar_vert ? ar_slot : ar_long, ar_vert ? ar_long : ar_slot, 7.0f,
                                     *(const float *)(esp_armor_off_x_setting + 0x30),
                                     *(const float *)(esp_armor_off_y_setting + 0x30), stage);

    unsigned hl_side = (*(const unsigned *)(esp_held_side_setting + 0x30)) & 3u;
    InsRect hl_rect = pv_anchor_rect(hl_side, bx2_0, by2_0, bx2_1, by2_1, hl_slot, hl_slot, 6.0f,
                                     *(const float *)(esp_held_off_x_setting + 0x30),
                                     *(const float *)(esp_held_off_y_setting + 0x30), stage);

    InsRect body_rect = {bx3_0 + 10.0f, by3_0 + 12.0f, ins_maxf(16.0f, (bx3_1 - bx3_0) - 20.0f), ins_maxf(24.0f, (by3_1 - by3_0) - 24.0f)};
    InsRect glow_rect = {bx2_0 - 14.0f, by2_0 - 12.0f, bw2 + 28.0f, bh2 + 24.0f};

    float mx = gui->mouse_scene.x;
    float my = gui->mouse_scene.y;
    bool in_stage = allow_canvas && ins_pt_in(mx, my, stage);
    InsCol acc = ins_accent(gui);

    // ---- 3. Hit-Testing + True Free Dragging / Click / Right-Click / Wheel ----
    int hov_zone = ZONE_NONE;
    char drag_badge[40] = {};

    if (in_stage && g_pv.drag_zone == ZONE_NONE) {
        auto pad_r = [](InsRect r, float p) { return InsRect{r.x - p, r.y - p, r.w + p * 2.0f, r.h + p * 2.0f}; };
        InsRect r2_out = {bx2_0 - 5.0f, by2_0 - 5.0f, bw2 + 10.0f, bh2 + 10.0f};
        InsRect r2_in  = {bx2_0 + 4.0f, by2_0 + 4.0f, bw2 - 8.0f,  bh2 - 8.0f};
        InsRect r3_out = {bx3_0 - 3.0f, by3_0 - 3.0f, (bx3_1 - bx3_0) + 6.0f, (by3_1 - by3_0) + 6.0f};

        if (ins_pt_in(mx, my, pad_r(nt_rect, 4.0f)))          hov_zone = ZONE_ESP_NT;
        else if (ins_pt_in(mx, my, pad_r(ar_rect, 4.0f)))     hov_zone = ZONE_ESP_ARMOR;
        else if (ins_pt_in(mx, my, pad_r(hl_rect, 4.0f)))     hov_zone = ZONE_ESP_HELD;
        else if (ins_pt_in(mx, my, pad_r(hp_rect, 5.0f)))     hov_zone = ZONE_ESP_HP;
        else if (ins_pt_in(mx, my, r2_out) && !ins_pt_in(mx, my, r2_in)) hov_zone = ZONE_ESP_2D;
        else if (ins_pt_in(mx, my, body_rect))                hov_zone = ZONE_CHAMS_BODY;
        else if (ins_pt_in(mx, my, r3_out))                   hov_zone = ZONE_ESP_3D;
        else if (ins_pt_in(mx, my, glow_rect))                hov_zone = ZONE_CHAMS_GLOW;
    }

    if (g_pv.drag_zone != ZONE_NONE) {
        if (gui->click_capture == 0) {
            if (!g_pv.drag_moved) {
                int target_pop = POP_NONE;
                switch (g_pv.drag_zone) {
                case ZONE_ESP_NT:     target_pop = POP_ESP_NT; break;
                case ZONE_ESP_ARMOR:  target_pop = POP_ESP_ARMOR; break;
                case ZONE_ESP_HELD:   target_pop = POP_ESP_HELD; break;
                case ZONE_ESP_HP:     target_pop = POP_ESP_HP; break;
                case ZONE_ESP_2D:     target_pop = POP_ESP_2D; break;
                case ZONE_ESP_3D:     target_pop = POP_ESP_3D; break;
                case ZONE_CHAMS_BODY: target_pop = POP_CHAMS_BODY; break;
                case ZONE_CHAMS_GLOW: target_pop = POP_CHAMS_GLOW; break;
                }
                if (target_pop != POP_NONE) pv_open_popover(target_pop, g_pv.drag_sx, g_pv.drag_sy);
            }
            g_pv.drag_zone = ZONE_NONE;
            g_pv.drag_moved = false;
        } else {
            float d = pv_absf(mx - g_pv.drag_sx) + pv_absf(my - g_pv.drag_sy);
            if (!g_pv.drag_moved && d > 5.0f) {
                g_pv.drag_moved = true;
                g_pv.pop_kind = POP_NONE;
            }
            if (g_pv.drag_moved) {
                float dx = mx - g_pv.drag_sx;
                float dy = g_pv.drag_sy - my;
                float tcx = g_pv.drag_elem_cx0 + dx;
                float tcy = g_pv.drag_elem_cy0 + (my - g_pv.drag_sy);
                static const char *const kSN[4] = {"Left", "Right", "Bottom", "Top"};

                if (g_pv.drag_zone == ZONE_ESP_NT) {
                    pv_apply_free_drag(tcx, tcy, bx2_0, by2_0, bx2_1, by2_1, 6.0f, nt_w, nt_h, nt_w, nt_h,
                                       (unsigned *)(esp_nt_side_setting + 0x30),
                                       (float *)(esp_nt_off_x_setting + 0x30),
                                       (float *)(esp_nt_off_y_setting + 0x30));
                    esp_nt_enabled_setting[0x18] = 1;
                    nt_side = (*(const unsigned *)(esp_nt_side_setting + 0x30)) & 3u;
                    libc_snprintf(drag_badge, sizeof(drag_badge), "Name: %s (%.0f, %.0f)", kSN[nt_side],
                                  *(const float *)(esp_nt_off_x_setting + 0x30),
                                  *(const float *)(esp_nt_off_y_setting + 0x30));
                } else if (g_pv.drag_zone == ZONE_ESP_ARMOR) {
                    pv_apply_free_drag(tcx, tcy, bx2_0, by2_0, bx2_1, by2_1, 7.0f, ar_slot, ar_long, ar_long, ar_slot,
                                       (unsigned *)(esp_armor_side_setting + 0x30),
                                       (float *)(esp_armor_off_x_setting + 0x30),
                                       (float *)(esp_armor_off_y_setting + 0x30));
                    esp_armor_enabled_setting[0x18] = 1;
                    ar_side = (*(const unsigned *)(esp_armor_side_setting + 0x30)) & 3u;
                    libc_snprintf(drag_badge, sizeof(drag_badge), "Armor: %s (%.0f, %.0f)", kSN[ar_side],
                                  *(const float *)(esp_armor_off_x_setting + 0x30),
                                  *(const float *)(esp_armor_off_y_setting + 0x30));
                } else if (g_pv.drag_zone == ZONE_ESP_HELD) {
                    pv_apply_free_drag(tcx, tcy, bx2_0, by2_0, bx2_1, by2_1, 6.0f, hl_slot, hl_slot, hl_slot, hl_slot,
                                       (unsigned *)(esp_held_side_setting + 0x30),
                                       (float *)(esp_held_off_x_setting + 0x30),
                                       (float *)(esp_held_off_y_setting + 0x30));
                    esp_held_enabled_setting[0x18] = 1;
                    hl_side = (*(const unsigned *)(esp_held_side_setting + 0x30)) & 3u;
                    libc_snprintf(drag_badge, sizeof(drag_badge), "Held: %s (%.0f, %.0f)", kSN[hl_side],
                                  *(const float *)(esp_held_off_x_setting + 0x30),
                                  *(const float *)(esp_held_off_y_setting + 0x30));
                } else if (g_pv.drag_zone == ZONE_ESP_HP) {
                    pv_apply_free_drag(tcx, tcy, bx2_0, by2_0, bx2_1, by2_1, 6.0f, hp_w, bh2, bw2, hp_w,
                                       (unsigned *)(esp_hp_side_setting + 0x30),
                                       (float *)(esp_hp_off_x_setting + 0x30),
                                       (float *)(esp_hp_off_y_setting + 0x30));
                    player_esp_health_bar = 1;
                    hp_side = (*(const unsigned *)(esp_hp_side_setting + 0x30)) & 3u;
                    libc_snprintf(drag_badge, sizeof(drag_badge), "HP: %s (%.0f, %.0f)", kSN[hp_side],
                                  *(const float *)(esp_hp_off_x_setting + 0x30),
                                  *(const float *)(esp_hp_off_y_setting + 0x30));
                } else if (g_pv.drag_zone == ZONE_ESP_2D) {
                    float nv = pv_snap_step(g_pv.drag_start_val + dx * 0.035f, 0.5f, 1.0f, 6.0f);
                    *(float *)(esp_2d_width_setting + 0x30) = nv;
                    esp_2d_enabled_setting[0x18] = 1;
                    set_profile_dirty(1);
                    libc_snprintf(drag_badge, sizeof(drag_badge), "2D Width: %.1fpx", nv);
                } else if (g_pv.drag_zone == ZONE_ESP_3D) {
                    float nv = pv_snap_step(g_pv.drag_start_val + dx * 0.035f, 0.5f, 1.0f, 5.0f);
                    *(float *)(esp_3d_width_setting + 0x30) = nv;
                    esp_3d_enabled_setting[0x18] = 1;
                    set_profile_dirty(1);
                    libc_snprintf(drag_badge, sizeof(drag_badge), "3D Width: %.1fpx", nv);
                } else if (g_pv.drag_zone == ZONE_CHAMS_BODY) {
                    if (esp_chams_enabled_setting[0x18] == 1) {
                        float nv = pv_snap_step(g_pv.drag_start_val + dy * 0.55f, 5.0f, 5.0f, 100.0f);
                        *(float *)(chams_opacity_setting + 0x30) = nv;
                        chams_colored_setting[0x18] = 1;
                        libc_snprintf(drag_badge, sizeof(drag_badge), "Chams Opacity: %.0f%%", nv);
                    } else {
                        float nv = pv_snap_step(g_pv.drag_start_val + dy * 0.45f, 2.0f, 5.0f, 85.0f);
                        if (g_pv.drag_target_fill == 0) {
                            *(float *)(esp_2d_fill_alpha_setting + 0x30) = nv;
                            esp_2d_fill_enabled_setting[0x18] = 1;
                            libc_snprintf(drag_badge, sizeof(drag_badge), "2D Fill: %.0f%%", nv);
                        } else {
                            *(float *)(esp_3d_fill_alpha_setting + 0x30) = nv;
                            esp_3d_fill_enabled_setting[0x18] = 1;
                            libc_snprintf(drag_badge, sizeof(drag_badge), "3D Fill: %.0f%%", nv);
                        }
                    }
                    set_profile_dirty(1);
                } else if (g_pv.drag_zone == ZONE_CHAMS_GLOW) {
                    float nv = pv_snap_step(g_pv.drag_start_val + dx * 0.08f, 1.0f, 2.0f, 12.0f);
                    *(float *)(chams_glow_radius_setting + 0x30) = nv;
                    chams_glow_outline_setting[0x18] = 1;
                    set_profile_dirty(1);
                    libc_snprintf(drag_badge, sizeof(drag_badge), "Glow Radius: %.0fpx", nv);
                }
            }
        }
    } else if (hov_zone != ZONE_NONE) {
        if (gui->click_capture == 1 && gui->click_consumed == 0) {
            gui->click_consumed = 1;
            g_pv.drag_zone = hov_zone;
            g_pv.drag_moved = false;
            g_pv.drag_sx = mx;
            g_pv.drag_sy = my;
            if (hov_zone == ZONE_ESP_NT)         { g_pv.drag_elem_cx0 = nt_rect.x + nt_rect.w * 0.5f; g_pv.drag_elem_cy0 = nt_rect.y + nt_rect.h * 0.5f; }
            else if (hov_zone == ZONE_ESP_ARMOR) { g_pv.drag_elem_cx0 = ar_rect.x + ar_rect.w * 0.5f; g_pv.drag_elem_cy0 = ar_rect.y + ar_rect.h * 0.5f; }
            else if (hov_zone == ZONE_ESP_HELD)  { g_pv.drag_elem_cx0 = hl_rect.x + hl_rect.w * 0.5f; g_pv.drag_elem_cy0 = hl_rect.y + hl_rect.h * 0.5f; }
            else if (hov_zone == ZONE_ESP_HP)    { g_pv.drag_elem_cx0 = hp_rect.x + hp_rect.w * 0.5f; g_pv.drag_elem_cy0 = hp_rect.y + hp_rect.h * 0.5f; }
            else if (hov_zone == ZONE_ESP_2D)    g_pv.drag_start_val = *(const float *)(esp_2d_width_setting + 0x30);
            else if (hov_zone == ZONE_ESP_3D)    g_pv.drag_start_val = *(const float *)(esp_3d_width_setting + 0x30);
            else if (hov_zone == ZONE_CHAMS_BODY) {
                if (esp_chams_enabled_setting[0x18] == 1) {
                    g_pv.drag_start_val = *(const float *)(chams_opacity_setting + 0x30);
                } else {
                    g_pv.drag_target_fill = (esp_2d_enabled_setting[0x18] == 1) ? 0 : 1;
                    g_pv.drag_start_val = (g_pv.drag_target_fill == 0)
                                              ? *(const float *)(esp_2d_fill_alpha_setting + 0x30)
                                              : *(const float *)(esp_3d_fill_alpha_setting + 0x30);
                }
            } else if (hov_zone == ZONE_CHAMS_GLOW) g_pv.drag_start_val = *(const float *)(chams_glow_radius_setting + 0x30);
        }
        if (ins_rclicked_in(gui, stage)) {
            if (hov_zone == ZONE_ESP_NT)          esp_nt_enabled_setting[0x18] ^= 1;
            else if (hov_zone == ZONE_ESP_ARMOR)  esp_armor_enabled_setting[0x18] ^= 1;
            else if (hov_zone == ZONE_ESP_HELD)   esp_held_enabled_setting[0x18] ^= 1;
            else if (hov_zone == ZONE_ESP_HP)     player_esp_health_bar ^= 1;
            else if (hov_zone == ZONE_ESP_2D)     esp_2d_enabled_setting[0x18] ^= 1;
            else if (hov_zone == ZONE_ESP_3D)     esp_3d_enabled_setting[0x18] ^= 1;
            else if (hov_zone == ZONE_CHAMS_BODY) esp_chams_enabled_setting[0x18] ^= 1;
            else if (hov_zone == ZONE_CHAMS_GLOW) chams_glow_outline_setting[0x18] ^= 1;
            set_profile_dirty(1);
        }
        if (wheel != 0.0f) {
            float dir = (wheel < 0.0f) ? 1.0f : -1.0f;
            if (hov_zone == ZONE_ESP_NT) {
                float &v = *(float *)(esp_nt_scale_setting + 0x30);
                v = pv_snap_step(v + dir * 0.05f, 0.05f, 0.55f, 1.80f);
            } else if (hov_zone == ZONE_ESP_ARMOR) {
                float &v = *(float *)(esp_armor_scale_setting + 0x30);
                v = pv_snap_step(v + dir * 0.05f, 0.05f, 0.50f, 1.60f);
            } else if (hov_zone == ZONE_ESP_HELD) {
                float &v = *(float *)(esp_held_scale_setting + 0x30);
                v = pv_snap_step(v + dir * 0.05f, 0.05f, 0.50f, 1.60f);
            } else if (hov_zone == ZONE_ESP_HP) {
                float &v = *(float *)(esp_hp_width_setting + 0x30);
                v = pv_snap_step(v + dir * 0.5f, 0.5f, 1.5f, 8.0f);
            } else if (hov_zone == ZONE_ESP_2D) {
                float &v = *(float *)(esp_2d_width_setting + 0x30);
                v = pv_snap_step(v + dir * 0.5f, 0.5f, 1.0f, 6.0f);
            } else if (hov_zone == ZONE_ESP_3D) {
                float &v = *(float *)(esp_3d_width_setting + 0x30);
                v = pv_snap_step(v + dir * 0.5f, 0.5f, 1.0f, 5.0f);
            } else if (hov_zone == ZONE_CHAMS_BODY) {
                if (esp_chams_enabled_setting[0x18] == 1) {
                    float &v = *(float *)(chams_opacity_setting + 0x30);
                    v = pv_snap_step(v + dir * 5.0f, 5.0f, 5.0f, 100.0f);
                } else {
                    float &v = (esp_2d_enabled_setting[0x18] == 1)
                                   ? *(float *)(esp_2d_fill_alpha_setting + 0x30)
                                   : *(float *)(esp_3d_fill_alpha_setting + 0x30);
                    v = pv_snap_step(v + dir * 4.0f, 2.0f, 5.0f, 85.0f);
                }
            } else if (hov_zone == ZONE_CHAMS_GLOW) {
                float &v = *(float *)(chams_glow_radius_setting + 0x30);
                v = pv_snap_step(v + dir * 1.0f, 1.0f, 2.0f, 12.0f);
            }
            set_profile_dirty(1);
        }
    }

    // Recompute live rects after any drag update so rendering responds on the exact same frame!
    hp_w = ins_clampf(*(const float *)(esp_hp_width_setting + 0x30), 1.5f, 8.0f);
    hp_rect = pv_hp_rect_calc(hp_side, bx2_0, by2_0, bx2_1, by2_1, hp_w, 6.0f,
                              *(const float *)(esp_hp_off_x_setting + 0x30),
                              *(const float *)(esp_hp_off_y_setting + 0x30), stage);
    nt_rect = pv_anchor_rect(nt_side, bx2_0, by2_0, bx2_1, by2_1, nt_w, nt_h, 6.0f,
                             *(const float *)(esp_nt_off_x_setting + 0x30),
                             *(const float *)(esp_nt_off_y_setting + 0x30), stage);
    ar_vert = (ar_side == 0 || ar_side == 1);
    ar_rect = pv_anchor_rect(ar_side, bx2_0, by2_0, bx2_1, by2_1,
                             ar_vert ? ar_slot : ar_long, ar_vert ? ar_long : ar_slot, 7.0f,
                             *(const float *)(esp_armor_off_x_setting + 0x30),
                             *(const float *)(esp_armor_off_y_setting + 0x30), stage);
    hl_rect = pv_anchor_rect(hl_side, bx2_0, by2_0, bx2_1, by2_1, hl_slot, hl_slot, 6.0f,
                             *(const float *)(esp_held_off_x_setting + 0x30),
                             *(const float *)(esp_held_off_y_setting + 0x30), stage);

    // ---- 4. Draw Live Interactive Overlays + Ghost Hotspots on Stage ----
    int active_hov = (g_pv.drag_zone != ZONE_NONE) ? g_pv.drag_zone : hov_zone;

    // 4A. Chams Glow & 3D Box ghost / hover indicators
    if (active_hov == ZONE_CHAMS_GLOW || g_pv.pop_kind == POP_CHAMS_GLOW) {
        pv_dashed_rect(nvg, glow_rect.x + 2.0f, glow_rect.y + 2.0f, glow_rect.w - 4.0f, glow_rect.h - 4.0f,
                       5.0f, 4.0f, InsCol{acc.r, acc.g, acc.b, 0.72f}, 1.0f);
    }
    if (esp_3d_enabled_setting[0x18] != 1) {
        InsCol gc3 = (active_hov == ZONE_ESP_3D || g_pv.pop_kind == POP_ESP_3D)
                         ? InsCol{acc.r, acc.g, acc.b, 0.62f} : ins_col(130, 145, 175, 36);
        pv_dashed_rect(nvg, bx3_0, by3_0, bx3_1 - bx3_0, by3_1 - by3_0, 4.0f, 4.0f, gc3, 1.0f);
    } else if (active_hov == ZONE_ESP_3D || g_pv.pop_kind == POP_ESP_3D) {
        pv_dashed_rect(nvg, bx3_0 - 1.5f, by3_0 - 1.5f, (bx3_1 - bx3_0) + 3.0f, (by3_1 - by3_0) + 3.0f,
                       4.0f, 3.0f, InsCol{acc.r, acc.g, acc.b, 0.72f}, 1.0f);
    }

    // 4B. 2D Box (live or ghost)
    if (esp_2d_enabled_setting[0x18] == 1) {
        bool team2 = (esp_2d_team_color_setting[0x18] == 1);
        float r2, g2, b2, fr2, fg2, fb2;
        pv_resolve_esp_layer(esp_2d_color_setting, team2, &r2, &g2, &b2);
        pv_resolve_esp_layer(esp_2d_fill_color_setting, team2, &fr2, &fg2, &fb2);
        float a2   = ins_clampf((*(const float *)(esp_2d_alpha_setting + 0x30)) * 0.01f, 0.05f, 1.0f);
        float fa2  = ins_clampf((*(const float *)(esp_2d_fill_alpha_setting + 0x30)) * 0.01f, 0.02f, 0.90f);
        float lw2  = ins_clampf(*(const float *)(esp_2d_width_setting + 0x30), 1.0f, 6.0f);
        bool fill2 = (esp_2d_fill_enabled_setting[0x18] == 1);
        bool out2  = (esp_2d_outline_setting[0x18] == 1);
        bool cor2  = (*(const unsigned *)(esp_2d_style_setting + 0x30) == 1);

        if (fill2) ins_fill_rect(nvg, bx2_0, by2_0, bw2, bh2, InsCol{fr2, fg2, fb2, fa2}, 0.0f);
        if (cor2) {
            if (out2) pv_draw_nvg_corners(nvg, bx2_0, by2_0, bx2_1, by2_1, lw2, InsCol{0, 0, 0, 0.72f * a2}, 1.0f);
            pv_draw_nvg_corners(nvg, bx2_0, by2_0, bx2_1, by2_1, lw2, InsCol{r2, g2, b2, a2}, 0.0f);
        } else {
            if (out2) ins_stroke_rect(nvg, bx2_0 - 0.5f, by2_0 - 0.5f, bw2 + 1.0f, bh2 + 1.0f, InsCol{0, 0, 0, 0.72f * a2}, lw2 + 2.0f, 0.0f);
            ins_stroke_rect(nvg, bx2_0, by2_0, bw2, bh2, InsCol{r2, g2, b2, a2}, lw2, 0.0f);
        }
        if (active_hov == ZONE_ESP_2D || g_pv.pop_kind == POP_ESP_2D) {
            InsCol hc = InsCol{acc.r, acc.g, acc.b, 0.92f};
            ins_fill_rect(nvg, bx2_0 - 2.0f, by2_0 - 2.0f, 4.0f, 4.0f, hc, 1.0f);
            ins_fill_rect(nvg, bx2_1 - 2.0f, by2_0 - 2.0f, 4.0f, 4.0f, hc, 1.0f);
            ins_fill_rect(nvg, bx2_0 - 2.0f, by2_1 - 2.0f, 4.0f, 4.0f, hc, 1.0f);
            ins_fill_rect(nvg, bx2_1 - 2.0f, by2_1 - 2.0f, 4.0f, 4.0f, hc, 1.0f);
        }
    } else {
        InsCol gc2 = (active_hov == ZONE_ESP_2D || g_pv.pop_kind == POP_ESP_2D)
                         ? InsCol{acc.r, acc.g, acc.b, 0.65f} : ins_col(160, 160, 180, 40);
        pv_dashed_rect(nvg, bx2_0, by2_0, bw2, bh2, 5.0f, 4.0f, gc2, 1.0f);
    }

    // 4C. Chams body hover brackets & temporary wall split labels
    if (active_hov == ZONE_CHAMS_BODY || g_pv.pop_kind == POP_CHAMS_BODY) {
        pv_draw_nvg_corners(nvg, body_rect.x - 2.0f, body_rect.y - 2.0f,
                            body_rect.x + body_rect.w + 2.0f, body_rect.y + body_rect.h + 2.0f,
                            1.5f, InsCol{acc.r, acc.g, acc.b, 0.72f}, 0.0f);
    }
    if (g_pv.wall_preview_anim > 0.05f) {
        nvg_FontSize(nvg, 9.0f);
        InsCol lc = InsCol{0.72f, 0.72f, 0.82f, 0.85f * g_pv.wall_preview_anim};
        nvg_FillColor(nvg, &lc);
        draw_text(window, InsRect{stage.x + 6.0f, stage.y + 4.0f, stage.w * 0.5f - 8.0f, 12.0f}, 0, 0, "behind wall");
        draw_text(window, InsRect{stage.x + stage.w * 0.5f, stage.y + 4.0f, stage.w * 0.5f - 6.0f, 12.0f}, 2, 0, "visible");
    }

    // 4D. Health Bar (live or dashed ghost)
    if (player_esp_health_bar == 1) {
        const float hp = 0.82f;
        bool hp_custom  = (*(const unsigned *)(esp_hp_color_mode_setting + 0x30) == 1);
        bool hp_absorb  = (esp_hp_absorb_setting[0x18] == 1);
        bool hp_outline = (esp_hp_outline_setting[0x18] == 1);
        float hr, hg, hb;
        if (hp_custom) pv_setting_color(esp_hp_color_setting, &hr, &hg, &hb);
        else { hr = 1.0f - (hp - 0.5f) * 2.0f; hg = 1.0f; hb = 0.12f; }

        if (hp_outline) {
            ins_fill_rect(nvg, hp_rect.x - 1.0f, hp_rect.y - 1.0f, hp_rect.w + 2.0f, hp_rect.h + 2.0f, InsCol{0, 0, 0, 0.82f}, 0.0f);
            ins_fill_rect(nvg, hp_rect.x, hp_rect.y, hp_rect.w, hp_rect.h, InsCol{0.12f, 0.12f, 0.14f, 0.90f}, 0.0f);
        }
        if (hp_side == 0 || hp_side == 1) {
            float fh = hp_rect.h * hp;
            float fy = hp_rect.y + hp_rect.h - fh;
            ins_fill_rect(nvg, hp_rect.x, fy, hp_rect.w, fh, InsCol{hr, hg, hb, 1.0f}, 0.0f);
            if (hp_absorb) {
                float ah = ins_minf(hp_rect.h * 0.11f, fh * 0.25f);
                if (ah > 2.0f) ins_fill_rect(nvg, hp_rect.x, fy, hp_rect.w, ah, InsCol{1.0f, 0.82f, 0.12f, 1.0f}, 0.0f);
            }
        } else {
            float fw = hp_rect.w * hp;
            ins_fill_rect(nvg, hp_rect.x, hp_rect.y, fw, hp_rect.h, InsCol{hr, hg, hb, 1.0f}, 0.0f);
            if (hp_absorb) {
                float aw = ins_minf(hp_rect.w * 0.12f, fw * 0.25f);
                if (aw > 2.0f) ins_fill_rect(nvg, hp_rect.x + fw - aw, hp_rect.y, aw, hp_rect.h, InsCol{1.0f, 0.82f, 0.12f, 1.0f}, 0.0f);
            }
        }
        if (active_hov == ZONE_ESP_HP || g_pv.pop_kind == POP_ESP_HP) {
            ins_stroke_rect(nvg, hp_rect.x - 2.5f, hp_rect.y - 2.5f, hp_rect.w + 5.0f, hp_rect.h + 5.0f, InsCol{acc.r, acc.g, acc.b, 0.85f}, 1.0f, 1.5f);
        }
    } else {
        InsCol ghc = (active_hov == ZONE_ESP_HP || g_pv.pop_kind == POP_ESP_HP) ? InsCol{acc.r, acc.g, acc.b, 0.68f} : ins_col(140, 210, 150, 44);
        pv_dashed_rect(nvg, hp_rect.x, hp_rect.y, hp_rect.w, hp_rect.h, 3.0f, 3.0f, ghc, 1.0f);
    }

    // 4E. Nametag (live finely-split preview OR dashed ghost pill)
    if (esp_nt_enabled_setting[0x18] == 1) {
        if (esp_nt_bg_setting[0x18] == 1) {
            float br, bg, bb;
            pv_setting_color(esp_nt_bg_color_setting, &br, &bg, &bb);
            float ba = ins_clampf((*(const float *)(esp_nt_bg_alpha_setting + 0x30)) * 0.01f, 0.0f, 0.95f);
            ins_fill_rect(nvg, nt_rect.x, nt_rect.y, nt_rect.w, nt_rect.h, InsCol{br, bg, bb, ba}, 2.0f);
        }
        if (esp_nt_border_setting[0x18] == 1) {
            float dr, dg, db;
            pv_setting_color(esp_nt_border_color_setting, &dr, &dg, &db);
            float da = ins_clampf((*(const float *)(esp_nt_border_alpha_setting + 0x30)) * 0.01f, 0.05f, 1.0f);
            ins_stroke_rect(nvg, nt_rect.x, nt_rect.y, nt_rect.w, nt_rect.h, InsCol{dr, dg, db, da}, 1.0f, 2.0f);
        }
        float tr, tg, tb;
        pv_resolve_esp_layer(esp_nt_color_setting, esp_nt_team_color_setting[0x18] == 1, &tr, &tg, &tb);
        nvg_FontSize(nvg, nt_font);
        if (esp_nt_shadow_setting[0x18] == 1) {
            InsCol sc = ins_col(0, 0, 0, 200);
            nvg_FillColor(nvg, &sc);
            draw_text(window, InsRect{nt_rect.x + 1.0f, nt_rect.y + 0.5f, nt_rect.w, nt_rect.h}, 1, 0, nt_preview);
        }
        InsCol ntc = InsCol{tr, tg, tb, 1.0f};
        nvg_FillColor(nvg, &ntc);
        draw_text(window, InsRect{nt_rect.x, nt_rect.y - 0.5f, nt_rect.w, nt_rect.h}, 1, 0, nt_preview);
        if (active_hov == ZONE_ESP_NT || g_pv.pop_kind == POP_ESP_NT) {
            ins_stroke_rect(nvg, nt_rect.x - 2.0f, nt_rect.y - 2.0f, nt_rect.w + 4.0f, nt_rect.h + 4.0f, InsCol{acc.r, acc.g, acc.b, 0.88f}, 1.0f, 2.5f);
        }
    } else {
        InsCol gnc = (active_hov == ZONE_ESP_NT || g_pv.pop_kind == POP_ESP_NT) ? InsCol{acc.r, acc.g, acc.b, 0.68f} : ins_col(180, 180, 205, 42);
        pv_dashed_rect(nvg, nt_rect.x, nt_rect.y, nt_rect.w, nt_rect.h, 4.0f, 3.0f, gnc, 1.0f);
    }

    // 4F. Armor Bar (4 Diamond Armor Vector Slots + Durability + Enchants OR dashed ghost)
    if (esp_armor_enabled_setting[0x18] == 1) {
        static const float kDur[4] = {0.92f, 0.78f, 0.85f, 0.62f};
        bool abg   = (esp_armor_bg_setting[0x18] == 1);
        bool adur  = (esp_armor_durability_setting[0x18] == 1);
        bool aench = (esp_armor_enchants_setting[0x18] == 1);
        for (int p_i = 0; p_i < 4; p_i++) {
            float sx0 = ar_vert ? ar_rect.x : (ar_rect.x + (float)p_i * (ar_slot + ar_sp));
            float sy0 = ar_vert ? (ar_rect.y + (float)p_i * (ar_slot + ar_sp)) : ar_rect.y;
            if (abg) {
                ins_fill_rect(nvg, sx0, sy0, ar_slot, ar_slot, ins_col(12, 12, 16, 175), 2.0f);
                ins_stroke_rect(nvg, sx0, sy0, ar_slot, ar_slot, ins_col(52, 52, 66, 190), 1.0f, 2.0f);
            }
            pv_draw_armor_icon(nvg, sx0 + 1.0f, sy0 + 1.0f, ar_slot - 2.0f, p_i);
            if (adur) {
                float dw = (ar_slot - 4.0f) * kDur[p_i];
                ins_fill_rect(nvg, sx0 + 2.0f, sy0 + ar_slot - 3.0f, ar_slot - 4.0f, 1.6f, ins_col(0, 0, 0, 210), 0.0f);
                ins_fill_rect(nvg, sx0 + 2.0f, sy0 + ar_slot - 3.0f, dw, 1.6f, p_i == 3 ? ins_col(230, 220, 52, 255) : ins_col(84, 232, 92, 255), 0.0f);
            }
            if (aench && ar_slot >= 13.0f) {
                nvg_FontSize(nvg, ins_clampf(ar_slot * 0.42f, 6.5f, 9.0f));
                InsCol ec = ins_col(224, 178, 255, 245);
                nvg_FillColor(nvg, &ec);
                draw_text(window, InsRect{sx0 + 1.0f, sy0, ar_slot - 2.0f, ar_slot * 0.55f}, 0, 1, "P4");
            }
        }
        if (active_hov == ZONE_ESP_ARMOR || g_pv.pop_kind == POP_ESP_ARMOR) {
            ins_stroke_rect(nvg, ar_rect.x - 2.0f, ar_rect.y - 2.0f, ar_rect.w + 4.0f, ar_rect.h + 4.0f, InsCol{acc.r, acc.g, acc.b, 0.88f}, 1.0f, 2.5f);
        }
    } else {
        InsCol gac = (active_hov == ZONE_ESP_ARMOR || g_pv.pop_kind == POP_ESP_ARMOR) ? InsCol{acc.r, acc.g, acc.b, 0.68f} : ins_col(110, 210, 220, 42);
        pv_dashed_rect(nvg, ar_rect.x, ar_rect.y, ar_rect.w, ar_rect.h, 3.0f, 3.0f, gac, 1.0f);
    }

    // 4G. Held Item (Diamond Sword Vector Slot + Durability + Enchants OR dashed ghost)
    if (esp_held_enabled_setting[0x18] == 1) {
        if (esp_held_bg_setting[0x18] == 1) {
            ins_fill_rect(nvg, hl_rect.x, hl_rect.y, hl_rect.w, hl_rect.h, ins_col(12, 12, 16, 175), 2.5f);
            ins_stroke_rect(nvg, hl_rect.x, hl_rect.y, hl_rect.w, hl_rect.h, ins_col(58, 58, 74, 195), 1.0f, 2.5f);
        }
        pv_draw_sword_icon(nvg, hl_rect.x + 1.0f, hl_rect.y + 1.0f, hl_rect.w - 2.0f);
        if (esp_held_overlay_setting[0x18] == 1) {
            ins_fill_rect(nvg, hl_rect.x + 2.0f, hl_rect.y + hl_rect.h - 3.0f, hl_rect.w - 4.0f, 1.6f, ins_col(0, 0, 0, 210), 0.0f);
            ins_fill_rect(nvg, hl_rect.x + 2.0f, hl_rect.y + hl_rect.h - 3.0f, (hl_rect.w - 4.0f) * 0.86f, 1.6f, ins_col(84, 232, 92, 255), 0.0f);
        }
        if (esp_held_enchants_setting[0x18] == 1 && hl_rect.w >= 13.0f) {
            nvg_FontSize(nvg, ins_clampf(hl_rect.w * 0.40f, 6.5f, 9.0f));
            InsCol ec = ins_col(224, 178, 255, 245);
            nvg_FillColor(nvg, &ec);
            draw_text(window, InsRect{hl_rect.x + 1.5f, hl_rect.y, hl_rect.w - 2.0f, hl_rect.h * 0.55f}, 0, 1, "S5");
        }
        if (active_hov == ZONE_ESP_HELD || g_pv.pop_kind == POP_ESP_HELD) {
            ins_stroke_rect(nvg, hl_rect.x - 2.0f, hl_rect.y - 2.0f, hl_rect.w + 4.0f, hl_rect.h + 4.0f, InsCol{acc.r, acc.g, acc.b, 0.88f}, 1.0f, 2.5f);
        }
    } else {
        InsCol glc = (active_hov == ZONE_ESP_HELD || g_pv.pop_kind == POP_ESP_HELD) ? InsCol{acc.r, acc.g, acc.b, 0.68f} : ins_col(120, 215, 225, 42);
        pv_dashed_rect(nvg, hl_rect.x, hl_rect.y, hl_rect.w, hl_rect.h, 3.0f, 3.0f, glc, 1.0f);
    }

    // Minimal contextual micro-hint ONLY while actively hovering or dragging
    if (drag_badge[0]) {
        InsRect br = {scx - 66.0f, stage.y + 6.0f, 132.0f, 17.0f};
        ins_fill_rect(nvg, br.x, br.y, br.w, br.h, ins_col(12, 12, 16, 232), 3.0f);
        ins_stroke_rect(nvg, br.x, br.y, br.w, br.h, InsCol{acc.r, acc.g, acc.b, 0.78f}, 1.0f, 3.0f);
        nvg_FontSize(nvg, 12.0f);
        InsCol bc = ins_pal::text_active();
        nvg_FillColor(nvg, &bc);
        draw_text(window, InsRect{br.x, br.y - 0.5f, br.w, br.h}, 1, 1, drag_badge);
    } else if (hov_zone != ZONE_NONE && g_pv.pop_kind == POP_NONE) {
        const char *hint = "";
        if (hov_zone == ZONE_ESP_NT)          hint = "nametag  |  drag anywhere  |  scroll scale";
        else if (hov_zone == ZONE_ESP_ARMOR)  hint = "armor  |  drag anywhere  |  scroll scale";
        else if (hov_zone == ZONE_ESP_HELD)   hint = "held item  |  drag anywhere  |  scroll scale";
        else if (hov_zone == ZONE_ESP_HP)     hint = "health  |  drag anywhere  |  scroll width";
        else if (hov_zone == ZONE_ESP_2D)     hint = "2d box  |  drag/scroll width  |  click edit";
        else if (hov_zone == ZONE_ESP_3D)     hint = "3d box  |  drag/scroll width  |  click edit";
        else if (hov_zone == ZONE_CHAMS_BODY) hint = "chams  |  drag/scroll opacity  |  click edit";
        else if (hov_zone == ZONE_CHAMS_GLOW) hint = "glow  |  drag/scroll radius  |  click edit";
        if (hint[0]) {
            nvg_FontSize(nvg, 9.0f);
            InsCol hc = ins_col(168, 168, 184, 210);
            nvg_FillColor(nvg, &hc);
            draw_text(window, InsRect{stage.x + 2.0f, stage.y + stage.h - 14.0f, stage.w - 4.0f, 12.0f}, 1, 0, hint);
        }
    }

    nvg_Restore(nvg);

    // ---- 5. Compact 2-Row Bottom Layer Bar (All 8 Independent Layers!) ----
    float by1 = stage.y + stage.h + 5.0f;
    float by2 = by1 + pill_h + 4.0f;
    float gap4 = 4.0f;
    float pw4 = ins_floorf((iw - gap4 * 3.0f) * 0.25f);
    int lc = 0, rc = 0;

    auto draw_pill_slot = [&](int col_i, float row_y, const char *lbl, bool on, int pop_id, unsigned char *toggle_ptr) {
        float px0 = ix + (float)col_i * (pw4 + gap4);
        float ww  = (col_i == 3) ? (ix + iw - px0) : pw4;
        InsRect rr = {px0, row_y, ww, pill_h};
        pv_layer_pill(gui, window, lbl, rr, on, g_pv.pop_kind == pop_id, allow_canvas, &lc, &rc);
        if (lc) pv_open_popover(pop_id, rr.x + rr.w * 0.5f, by1 - 4.0f);
        if (rc) { *toggle_ptr ^= 1; set_profile_dirty(1); }
    };

    // Row 1: 2D | 3D | HP | Name
    draw_pill_slot(0, by1, "2D",    esp_2d_enabled_setting[0x18] == 1,    POP_ESP_2D,     &esp_2d_enabled_setting[0x18]);
    draw_pill_slot(1, by1, "3D",    esp_3d_enabled_setting[0x18] == 1,    POP_ESP_3D,     &esp_3d_enabled_setting[0x18]);
    draw_pill_slot(2, by1, "HP",    player_esp_health_bar == 1,           POP_ESP_HP,     &player_esp_health_bar);
    draw_pill_slot(3, by1, "Name",  esp_nt_enabled_setting[0x18] == 1,    POP_ESP_NT,     &esp_nt_enabled_setting[0x18]);

    // Row 2: Armor | Held | Chams | Glow
    draw_pill_slot(0, by2, "Armor", esp_armor_enabled_setting[0x18] == 1, POP_ESP_ARMOR,  &esp_armor_enabled_setting[0x18]);
    draw_pill_slot(1, by2, "Held",  esp_held_enabled_setting[0x18] == 1,  POP_ESP_HELD,   &esp_held_enabled_setting[0x18]);
    draw_pill_slot(2, by2, "Chams", esp_chams_enabled_setting[0x18] == 1, POP_CHAMS_BODY, &esp_chams_enabled_setting[0x18]);
    draw_pill_slot(3, by2, "Glow",  chams_glow_outline_setting[0x18] == 1,POP_CHAMS_GLOW, &chams_glow_outline_setting[0x18]);
}

// =========================================================================
// Anchored Floating Micro-Popover Engine (Rendered Outside Groupbox Clips)
// =========================================================================
struct PopCtx {
    GuiState *gui;
    void     *window;
    void     *nvg;
    float     x, w;
    float     y;
    bool      interactive; // false while ColorPicker4 modal is active on top
    bool      fresh_click;
    float     mx, my;
    InsCol    acc;
};

static bool pv_pop_toggle(PopCtx &p, const char *label, unsigned char *val) {
    InsRect r = {p.x, p.y, p.w, 18.0f};
    bool hov = p.interactive && ins_pt_in(p.mx, p.my, r);
    bool on  = (*val != 0);
    bool changed = false;
    if (hov && p.fresh_click) {
        *val = on ? 0 : 1;
        on = !on;
        p.gui->click_consumed = 1;
        set_profile_dirty(1);
        changed = true;
    }
    nvg_FontSize(p.nvg, 13.5f);
    InsCol tc = on ? ins_pal::text_active() : (hov ? ins_pal::text_hover() : ins_pal::text_dim());
    nvg_FillColor(p.nvg, &tc);
    draw_text(p.window, InsRect{r.x, r.y, r.w - 30.0f, r.h}, 0, 0, label);

    // Sleek compact toggle switch on right
    float sw = 24.0f, sh = 12.0f;
    float sx = r.x + r.w - sw;
    float sy = r.y + 3.0f;
    InsCol track = on ? InsCol{p.acc.r, p.acc.g, p.acc.b, 0.35f} : ins_col(22, 22, 26, 255);
    InsCol edge  = on ? InsCol{p.acc.r, p.acc.g, p.acc.b, 0.90f} : (hov ? ins_col(64, 64, 74, 255) : ins_col(40, 40, 48, 255));
    ins_fill_rect(p.nvg, sx, sy, sw, sh, track, 6.0f);
    ins_stroke_rect(p.nvg, sx, sy, sw, sh, edge, 1.0f, 6.0f);
    float kx = on ? (sx + sw - 6.0f) : (sx + 6.0f);
    InsCol kc = on ? ins_pal::text_active() : ins_col(136, 136, 146, 255);
    nvg_BeginPath(p.nvg);
    nvg_Circle(p.nvg, kx, sy + sh * 0.5f, 3.8f);
    nvg_FillColor(p.nvg, &kc);
    nvg_Fill(p.nvg);

    p.y += 21.0f;
    return changed;
}

static bool pv_pop_color(PopCtx &p, const char *label, Color3Prev *col, bool dim = false) {
    InsRect r = {p.x, p.y, p.w, 18.0f};
    InsRect sw = {r.x + r.w - 26.0f, r.y + 3.0f, 26.0f, 12.0f};
    bool hov = p.interactive && !dim && ins_pt_in(p.mx, p.my, r);
    bool clicked = false;

    nvg_FontSize(p.nvg, 13.5f);
    InsCol tc = dim ? ins_col(84, 84, 92, 255) : (hov ? ins_pal::text_hover() : ins_pal::text());
    nvg_FillColor(p.nvg, &tc);
    draw_text(p.window, InsRect{r.x, r.y, r.w - 32.0f, r.h}, 0, 0, label);

    InsCol base = {ins_clampf(col->r, 0.0f, 1.0f), ins_clampf(col->g, 0.0f, 1.0f), ins_clampf(col->b, 0.0f, 1.0f), dim ? 0.35f : 1.0f};
    InsCol edge = hov ? ins_pal::text_hover() : ins_scale_col(base, 0.72f, dim ? 0.35f : 1.0f);
    ins_fill_rect(p.nvg, sw.x, sw.y, sw.w, sw.h, edge, 2.5f);
    ins_fill_rect(p.nvg, sw.x + 1.0f, sw.y + 1.0f, sw.w - 2.0f, sw.h - 2.0f, base, 1.5f);

    if (hov && p.fresh_click) {
        p.gui->click_consumed = 1;
        ins_combo_close();
        ins_set_picker_anchor(sw.x + sw.w + 8.0f, sw.y);
        Color3Prev c = *col;
        open_colour_picker_colour_c(p.gui, label, col, &c, (void *)copy_pair12);
        set_profile_dirty(1);
        clicked = true;
    }

    p.y += 21.0f;
    return clicked;
}

static bool pv_pop_slider(PopCtx &p, const char *label, float *val, float lo, float hi, float step,
                          const char *fmt, bool *out_active = 0) {
    InsRect lbl_r = {p.x, p.y, p.w, 13.0f};
    InsRect bar_r = {p.x, p.y + 14.0f, p.w, 7.0f};
    InsRect hit_r = {p.x - 2.0f, p.y + 10.0f, p.w + 4.0f, 15.0f};
    bool hov = p.interactive && (ins_pt_in(p.mx, p.my, hit_r) || ins_pt_in(p.mx, p.my, lbl_r));
    bool dragging = p.interactive && (g_pv.pop_slider_id == (void *)val);

    if (p.interactive && p.fresh_click && ins_pt_in(p.mx, p.my, hit_r)) {
        g_pv.pop_slider_id = (void *)val;
        dragging = true;
        p.gui->click_consumed = 1;
    }
    bool changed = false;
    if (dragging) {
        if (p.gui->click_capture == 0) {
            g_pv.pop_slider_id = 0;
            dragging = false;
        } else {
            float t = ins_clampf((p.mx - bar_r.x) / ins_maxf(1.0f, bar_r.w), 0.0f, 1.0f);
            float nv = pv_snap_step(lo + t * (hi - lo), step, lo, hi);
            if (nv != *val) {
                *val = nv;
                set_profile_dirty(1);
                changed = true;
            }
        }
    }
    if (out_active) *out_active = (hov || dragging);

    char vbuf[24];
    libc_snprintf(vbuf, sizeof(vbuf), fmt, *val);
    nvg_FontSize(p.nvg, 13.0f);
    InsCol lc = (hov || dragging) ? ins_pal::text_active() : ins_pal::text();
    nvg_FillColor(p.nvg, &lc);
    draw_text(p.window, InsRect{lbl_r.x, lbl_r.y, lbl_r.w - 42.0f, lbl_r.h}, 0, 0, label);
    InsCol vc = dragging ? p.acc : ins_pal::text_dim();
    nvg_FillColor(p.nvg, &vc);
    draw_text(p.window, InsRect{lbl_r.x + lbl_r.w - 46.0f, lbl_r.y, 46.0f, lbl_r.h}, 2, 0, vbuf);

    ins_fill_rect(p.nvg, bar_r.x, bar_r.y, bar_r.w, bar_r.h, ins_col(18, 18, 22, 255), 2.5f);
    ins_stroke_rect(p.nvg, bar_r.x, bar_r.y, bar_r.w, bar_r.h,
                    (hov || dragging) ? ins_col(54, 54, 64, 255) : ins_col(32, 32, 38, 255), 1.0f, 2.5f);
    float norm = ins_clampf((*val - lo) / ins_maxf(0.0001f, hi - lo), 0.0f, 1.0f);
    float fw = ins_maxf(3.0f, (bar_r.w - 2.0f) * norm);
    ins_accent_fill_rect(p.nvg, bar_r.x + 1.0f, bar_r.y + 1.0f, fw, bar_r.h - 2.0f, 2.0f, (hov || dragging) ? 1.08f : 0.96f, 1.0f);

    p.y += 26.0f;
    return changed;
}

static bool pv_pop_seg(PopCtx &p, const char *label, unsigned *val, const char *const *items, unsigned count) {
    if (label && label[0]) {
        nvg_FontSize(p.nvg, 13.0f);
        InsCol lc = ins_pal::text_dim();
        nvg_FillColor(p.nvg, &lc);
        draw_text(p.window, InsRect{p.x, p.y, p.w, 12.0f}, 0, 0, label);
        p.y += 14.0f;
    }
    bool changed = false;
    float gap = 3.0f;
    float bw = ins_floorf((p.w - gap * (float)(count - 1)) / (float)count);
    for (unsigned i = 0; i < count; i++) {
        float bx = p.x + (float)i * (bw + gap);
        float w_i = (i + 1 == count) ? (p.x + p.w - bx) : bw;
        InsRect br = {bx, p.y, w_i, 17.0f};
        bool sel = (*val == i);
        bool hov = p.interactive && ins_pt_in(p.mx, p.my, br);
        if (hov && p.fresh_click) {
            *val = i;
            sel = true;
            p.gui->click_consumed = 1;
            set_profile_dirty(1);
            changed = true;
        }
        if (sel) {
            ins_fill_rect(p.nvg, br.x, br.y, br.w, br.h, InsCol{p.acc.r, p.acc.g, p.acc.b, 0.24f}, 2.5f);
            ins_stroke_rect(p.nvg, br.x, br.y, br.w, br.h, InsCol{p.acc.r, p.acc.g, p.acc.b, 0.90f}, 1.0f, 2.5f);
        } else {
            ins_fill_rect(p.nvg, br.x, br.y, br.w, br.h, hov ? ins_col(28, 28, 34, 240) : ins_col(16, 16, 20, 240), 2.5f);
            ins_stroke_rect(p.nvg, br.x, br.y, br.w, br.h, hov ? ins_col(58, 58, 68, 255) : ins_col(32, 32, 40, 255), 1.0f, 2.5f);
        }
        nvg_FontSize(p.nvg, 12.5f);
        InsCol tc = sel ? ins_pal::text_active() : (hov ? ins_pal::text_hover() : ins_pal::text_dim());
        nvg_FillColor(p.nvg, &tc);
        draw_text(p.window, InsRect{br.x, br.y - 0.5f, br.w, br.h}, 1, sel ? 1 : 0, items[i]);
    }
    p.y += 22.0f;
    return changed;
}

static void pv_pop_divider(PopCtx &p) {
    ins_fill_rect(p.nvg, p.x, p.y + 1.0f, p.w, 1.0f, ins_col(34, 34, 42, 220), 0.0f);
    p.y += 6.0f;
}

static bool pv_pop_button(PopCtx &p, const char *label) {
    InsRect br = {p.x, p.y, p.w, 18.0f};
    bool hov = p.interactive && ins_pt_in(p.mx, p.my, br);
    bool clicked = false;
    if (hov && p.fresh_click) {
        p.gui->click_consumed = 1;
        set_profile_dirty(1);
        clicked = true;
    }
    ins_fill_rect(p.nvg, br.x, br.y, br.w, br.h, hov ? ins_col(30, 30, 38, 245) : ins_col(18, 18, 22, 240), 3.0f);
    ins_stroke_rect(p.nvg, br.x, br.y, br.w, br.h, hov ? InsCol{p.acc.r, p.acc.g, p.acc.b, 0.80f} : ins_col(38, 38, 46, 255), 1.0f, 3.0f);
    nvg_FontSize(p.nvg, 12.5f);
    InsCol tc = hov ? ins_pal::text_hover() : ins_pal::text();
    nvg_FillColor(p.nvg, &tc);
    draw_text(p.window, InsRect{br.x, br.y - 0.5f, br.w, br.h}, 1, 0, label);
    p.y += 22.0f;
    return clicked;
}

static void pv_pop_toggle_pair(PopCtx &p, const char *l1, unsigned char *v1, const char *l2, unsigned char *v2) {
    float gap = 4.0f;
    float bw = ins_floorf((p.w - gap) * 0.5f);
    const char *lbls[2] = {l1, l2};
    unsigned char *vals[2] = {v1, v2};
    for (int i = 0; i < 2; i++) {
        float bx = p.x + (i ? (bw + gap) : 0.0f);
        float ww = i ? (p.w - bw - gap) : bw;
        InsRect br = {bx, p.y, ww, 17.0f};
        bool on  = (*vals[i] != 0);
        bool hov = p.interactive && ins_pt_in(p.mx, p.my, br);
        if (hov && p.fresh_click) {
            *vals[i] = on ? 0 : 1;
            on = !on;
            p.gui->click_consumed = 1;
            set_profile_dirty(1);
        }
        if (on) {
            ins_fill_rect(p.nvg, br.x, br.y, br.w, br.h, InsCol{p.acc.r, p.acc.g, p.acc.b, 0.22f}, 2.5f);
            ins_stroke_rect(p.nvg, br.x, br.y, br.w, br.h, InsCol{p.acc.r, p.acc.g, p.acc.b, 0.85f}, 1.0f, 2.5f);
        } else {
            ins_fill_rect(p.nvg, br.x, br.y, br.w, br.h, hov ? ins_col(26, 26, 32, 240) : ins_col(16, 16, 20, 240), 2.5f);
            ins_stroke_rect(p.nvg, br.x, br.y, br.w, br.h, hov ? ins_col(54, 54, 64, 255) : ins_col(32, 32, 40, 255), 1.0f, 2.5f);
        }
        nvg_FontSize(p.nvg, 12.0f);
        InsCol tc = on ? ins_pal::text_active() : (hov ? ins_pal::text_hover() : ins_pal::text_dim());
        nvg_FillColor(p.nvg, &tc);
        draw_text(p.window, InsRect{br.x, br.y - 0.5f, br.w, br.h}, 1, on ? 1 : 0, lbls[i]);
    }
    p.y += 20.0f;
}

static void pv_pop_toggle_color(PopCtx &p, const char *label, unsigned char *val, Color3Prev *col) {
    InsRect sw = {p.x + p.w - 54.0f, p.y + 3.0f, 22.0f, 12.0f};
    InsRect tr = {p.x, p.y, p.w - 58.0f, 18.0f};
    InsRect sw_hit = {sw.x - 2.0f, p.y, sw.w + 4.0f, 18.0f};
    InsRect tg_hit = {p.x + p.w - 28.0f, p.y, 28.0f, 18.0f};
    bool on = (*val != 0);
    bool hov_sw = p.interactive && on && ins_pt_in(p.mx, p.my, sw_hit);
    bool hov_tg = p.interactive && (ins_pt_in(p.mx, p.my, tr) || ins_pt_in(p.mx, p.my, tg_hit));

    if (hov_sw && p.fresh_click) {
        p.gui->click_consumed = 1;
        ins_combo_close();
        ins_set_picker_anchor(sw.x + sw.w + 8.0f, sw.y);
        Color3Prev c = *col;
        open_colour_picker_colour_c(p.gui, label, col, &c, (void *)copy_pair12);
        set_profile_dirty(1);
    } else if (hov_tg && p.fresh_click) {
        *val = on ? 0 : 1;
        on = !on;
        p.gui->click_consumed = 1;
        set_profile_dirty(1);
    }

    nvg_FontSize(p.nvg, 13.5f);
    InsCol tc = on ? ins_pal::text_active() : (hov_tg ? ins_pal::text() : ins_pal::text_dim());
    nvg_FillColor(p.nvg, &tc);
    draw_text(p.window, tr, 0, 0, label);

    InsCol base = {ins_clampf(col->r, 0.0f, 1.0f), ins_clampf(col->g, 0.0f, 1.0f), ins_clampf(col->b, 0.0f, 1.0f), on ? 1.0f : 0.25f};
    InsCol cedge = hov_sw ? ins_pal::text_hover() : ins_scale_col(base, 0.72f, on ? 1.0f : 0.25f);
    ins_fill_rect(p.nvg, sw.x, sw.y, sw.w, sw.h, cedge, 2.0f);
    ins_fill_rect(p.nvg, sw.x + 1.0f, sw.y + 1.0f, sw.w - 2.0f, sw.h - 2.0f, base, 1.5f);

    float tx = p.x + p.w - 24.0f, ty = p.y + 3.0f;
    InsCol track = on ? InsCol{p.acc.r, p.acc.g, p.acc.b, 0.35f} : ins_col(22, 22, 26, 255);
    InsCol tedge = on ? InsCol{p.acc.r, p.acc.g, p.acc.b, 0.90f} : (hov_tg ? ins_col(64, 64, 74, 255) : ins_col(40, 40, 48, 255));
    ins_fill_rect(p.nvg, tx, ty, 24.0f, 12.0f, track, 6.0f);
    ins_stroke_rect(p.nvg, tx, ty, 24.0f, 12.0f, tedge, 1.0f, 6.0f);
    InsCol kc = on ? ins_pal::text_active() : ins_col(136, 136, 146, 255);
    nvg_BeginPath(p.nvg);
    nvg_Circle(p.nvg, on ? (tx + 18.0f) : (tx + 6.0f), ty + 6.0f, 3.8f);
    nvg_FillColor(p.nvg, &kc);
    nvg_Fill(p.nvg);

    p.y += 21.0f;
}

static float pv_estimate_pop_height(int kind) {
    switch (kind) {
    case POP_ESP_2D: {
        bool fill = (esp_2d_fill_enabled_setting[0x18] == 1);
        return 30.0f + 21.0f + 36.0f + 26.0f + 21.0f + 21.0f + 26.0f + 21.0f + 6.0f + 21.0f + (fill ? (21.0f + 26.0f) : 0.0f) + 6.0f;
    }
    case POP_ESP_3D: {
        bool fill = (esp_3d_fill_enabled_setting[0x18] == 1);
        return 30.0f + 21.0f + 26.0f + 21.0f + 21.0f + 26.0f + 6.0f + 21.0f + (fill ? (21.0f + 26.0f) : 0.0f) + 6.0f;
    }
    case POP_ESP_HP: {
        bool custom = (*(const unsigned *)(esp_hp_color_mode_setting + 0x30) == 1);
        return 30.0f + 21.0f + 36.0f + 26.0f + 36.0f + (custom ? 21.0f : 0.0f) + 21.0f + 21.0f + 22.0f + 6.0f;
    }
    case POP_ESP_NT: {
        bool hp = (esp_nt_show_hp_setting[0x18] == 1);
        bool bg = (esp_nt_bg_setting[0x18] == 1);
        bool bd = (esp_nt_border_setting[0x18] == 1);
        return 30.0f + 21.0f + 26.0f + 20.0f * 5.0f + (hp ? 22.0f : 0.0f) + 21.0f + 6.0f +
               21.0f + (bg ? 26.0f : 0.0f) + 21.0f + (bd ? 26.0f : 0.0f) + 22.0f + 6.0f;
    }
    case POP_ESP_ARMOR:
        return 30.0f + 21.0f + 36.0f + 26.0f + 21.0f + 21.0f + 21.0f + 22.0f + 6.0f;
    case POP_ESP_HELD:
        return 30.0f + 21.0f + 36.0f + 26.0f + 21.0f + 21.0f + 21.0f + 22.0f + 6.0f;
    case POP_CHAMS_BODY: {
        unsigned st = *(const unsigned *)(chams_style_setting + 0x30);
        bool c2  = (st == 3 || st == 4 || st == 6 || st == 7);
        bool spd = (st >= 3);
        bool tw  = (chams_through_walls_setting[0x18] == 1);
        return 30.0f + 21.0f + 20.0f + 56.0f + 21.0f + (c2 ? 21.0f : 0.0f) + (spd ? 26.0f : 0.0f) + 26.0f + (tw ? 26.0f : 0.0f) + 6.0f;
    }
    case POP_CHAMS_GLOW:
        return 30.0f + 21.0f + 21.0f + 26.0f + 26.0f + 26.0f + 6.0f;
    case POP_ESP_FILTERS: {
        bool fo = (esp_friendly_color_override_setting[0x18] == 1);
        bool to = (player_esp_override_target_color == 1);
        return 30.0f + 26.0f + 21.0f + 21.0f + 21.0f + 6.0f + 21.0f + (fo ? 21.0f : 0.0f) + 21.0f + (to ? 21.0f : 0.0f) + 6.0f + 22.0f + 6.0f;
    }
    default:
        return 0.0f;
    }
}

extern "C" void gui_preview_render_overlay(GuiState *gui, void *window, float screen_w, float screen_h) {
    g_pv.wall_preview_want = false;
    if (!gui || !window || g_pv.pop_kind == POP_NONE) return;

    void *nvg = ((GWinPrev *)window)->ig;
    if (!nvg) return;

    float dt = g_ins.last_dt > 0.001f ? g_ins.last_dt : 0.016f;
    g_pv.pop_anim = ins_clampf(g_pv.pop_anim + dt / 0.12f, 0.0f, 1.0f);
    float ease = ins_ease_out_cubic(g_pv.pop_anim);

    const float pw = (g_pv.pop_kind == POP_CHAMS_BODY || g_pv.pop_kind == POP_ESP_NT) ? 204.0f : 188.0f;
    const float ph = pv_estimate_pop_height(g_pv.pop_kind);

    float px = g_ins.win_x + g_ins.win_w + 8.0f;
    if (px + pw > screen_w - 6.0f) px = g_pv.last_stage.x - pw - 8.0f;
    if (px < 6.0f) px = ins_clampf(g_pv.pop_ax - pw * 0.5f, 6.0f, ins_maxf(6.0f, screen_w - pw - 6.0f));
    float py = ins_clampf(g_pv.pop_ay - 22.0f, 6.0f, ins_maxf(6.0f, screen_h - ph - 6.0f));
    px = ins_floorf(px);
    py = ins_floorf(py + (1.0f - ease) * 5.0f);

    InsRect panel = {px, py, pw, ph};
    bool modal_open  = popup_is_open(gui);
    bool interactive = !modal_open;
    float mx = gui->mouse_scene.x;
    float my = gui->mouse_scene.y;
    bool fresh_click = interactive && (gui->click_capture == 1 && gui->click_consumed == 0);
    bool hov_panel   = ins_pt_in(mx, my, panel);

    nvg_Save(nvg);
    nvg_GlobalAlpha(nvg, ease);

    ins_drop_shadow(nvg, px, py, pw, ph, 4.0f, 16.0f, 0.58f * ease);
    ins_fill_rect(nvg, px, py, pw, ph, ins_pal::frame_border(), 4.0f);
    ins_fill_rect(nvg, px + 1.0f, py + 1.0f, pw - 2.0f, ph - 2.0f, ins_pal::popup_bg(), 3.0f);
    ins_stroke_rect(nvg, px + 1.0f, py + 1.0f, pw - 2.0f, ph - 2.0f, ins_pal::popup_border(), 1.0f, 3.0f);
    ins_accent_line(nvg, px + 4.0f, py + 1.5f, pw - 8.0f, 1.5f, 0.95f);

    const char *title = "";
    switch (g_pv.pop_kind) {
    case POP_ESP_2D:      title = "2d box"; break;
    case POP_ESP_3D:      title = "3d box"; break;
    case POP_ESP_HP:      title = "health bar"; break;
    case POP_ESP_NT:      title = "nametag"; break;
    case POP_ESP_ARMOR:   title = "armor"; break;
    case POP_ESP_HELD:    title = "held item"; break;
    case POP_CHAMS_BODY:  title = "chams"; break;
    case POP_CHAMS_GLOW:  title = "glow outline"; break;
    case POP_ESP_FILTERS: title = "global filters"; break;
    }

    nvg_FontSize(nvg, 13.5f);
    InsCol tc = ins_pal::text_active();
    nvg_FillColor(nvg, &tc);
    draw_text(window, InsRect{px + 10.0f, py + 6.0f, pw - 32.0f, 16.0f}, 0, 1, title);

    InsRect xr = {px + pw - 22.0f, py + 6.0f, 16.0f, 16.0f};
    bool xhov = interactive && ins_pt_in(mx, my, xr);
    InsCol xc = xhov ? ins_pal::text_hover() : ins_pal::text_dim();
    nvg_FontSize(nvg, 13.0f);
    nvg_FillColor(nvg, &xc);
    draw_text(window, xr, 1, 1, "x");
    if (xhov && fresh_click) {
        gui->click_consumed = 1;
        gui_preview_close_popover();
        nvg_Restore(nvg);
        return;
    }

    ins_fill_rect(nvg, px + 8.0f, py + 24.0f, pw - 16.0f, 1.0f, ins_col(32, 32, 40, 230), 0.0f);

    PopCtx p = {gui, window, nvg, px + 10.0f, pw - 20.0f, py + 30.0f, interactive, fresh_click, mx, my, ins_accent(gui)};
    static const char *const kSide[4] = {"L", "R", "B", "T"};

    if (g_pv.pop_kind == POP_ESP_2D) {
        static const char *const kSty[2] = {"Full", "Corners"};
        pv_pop_toggle(p, "Enabled", &esp_2d_enabled_setting[0x18]);
        pv_pop_seg(p, "Style", (unsigned *)(esp_2d_style_setting + 0x30), kSty, 2);
        pv_pop_slider(p, "Width", (float *)(esp_2d_width_setting + 0x30), 1.0f, 6.0f, 0.5f, "%.1fpx");
        pv_pop_toggle(p, "Team color", &esp_2d_team_color_setting[0x18]);
        pv_pop_color(p, "Box color", (Color3Prev *)(esp_2d_color_setting + 8), esp_2d_team_color_setting[0x18] == 1);
        pv_pop_slider(p, "Opacity", (float *)(esp_2d_alpha_setting + 0x30), 10.0f, 100.0f, 5.0f, "%.0f%%");
        pv_pop_toggle(p, "Contrast outline", &esp_2d_outline_setting[0x18]);
        pv_pop_divider(p);
        pv_pop_toggle(p, "2D Fill", &esp_2d_fill_enabled_setting[0x18]);
        if (esp_2d_fill_enabled_setting[0x18] == 1) {
            pv_pop_color(p, "Fill color", (Color3Prev *)(esp_2d_fill_color_setting + 8), esp_2d_team_color_setting[0x18] == 1);
            pv_pop_slider(p, "Fill opacity", (float *)(esp_2d_fill_alpha_setting + 0x30), 5.0f, 85.0f, 2.0f, "%.0f%%");
        }
    } else if (g_pv.pop_kind == POP_ESP_3D) {
        pv_pop_toggle(p, "Enabled", &esp_3d_enabled_setting[0x18]);
        pv_pop_slider(p, "Line width", (float *)(esp_3d_width_setting + 0x30), 1.0f, 5.0f, 0.5f, "%.1fpx");
        pv_pop_toggle(p, "Team color", &esp_3d_team_color_setting[0x18]);
        pv_pop_color(p, "Line color", (Color3Prev *)(esp_3d_color_setting + 8), esp_3d_team_color_setting[0x18] == 1);
        pv_pop_slider(p, "Line opacity", (float *)(esp_3d_alpha_setting + 0x30), 10.0f, 100.0f, 5.0f, "%.0f%%");
        pv_pop_divider(p);
        pv_pop_toggle(p, "3D Fill", &esp_3d_fill_enabled_setting[0x18]);
        if (esp_3d_fill_enabled_setting[0x18] == 1) {
            pv_pop_color(p, "Fill color", (Color3Prev *)(esp_3d_fill_color_setting + 8), esp_3d_team_color_setting[0x18] == 1);
            pv_pop_slider(p, "Fill opacity", (float *)(esp_3d_fill_alpha_setting + 0x30), 5.0f, 85.0f, 2.0f, "%.0f%%");
        }
    } else if (g_pv.pop_kind == POP_ESP_HP) {
        static const char *const kColM[2] = {"Auto", "Custom"};
        pv_pop_toggle(p, "Enabled", &player_esp_health_bar);
        if (pv_pop_seg(p, "Dock side (or drag)", (unsigned *)(esp_hp_side_setting + 0x30), kSide, 4)) {
            *(float *)(esp_hp_off_x_setting + 0x30) = 0.0f;
            *(float *)(esp_hp_off_y_setting + 0x30) = 0.0f;
        }
        pv_pop_slider(p, "Thickness", (float *)(esp_hp_width_setting + 0x30), 1.5f, 8.0f, 0.5f, "%.1fpx");
        pv_pop_seg(p, "Color mode", (unsigned *)(esp_hp_color_mode_setting + 0x30), kColM, 2);
        if (*(const unsigned *)(esp_hp_color_mode_setting + 0x30) == 1) {
            pv_pop_color(p, "Bar color", (Color3Prev *)(esp_hp_color_setting + 8));
        }
        pv_pop_toggle(p, "Absorption gold", &esp_hp_absorb_setting[0x18]);
        pv_pop_toggle(p, "Dark outline", &esp_hp_outline_setting[0x18]);
        if (pv_pop_button(p, "reset position")) {
            *(unsigned *)(esp_hp_side_setting + 0x30) = 0;
            *(float *)(esp_hp_off_x_setting + 0x30) = 0.0f;
            *(float *)(esp_hp_off_y_setting + 0x30) = 0.0f;
        }
    } else if (g_pv.pop_kind == POP_ESP_NT) {
        static const char *const kHpFmt[2] = {"HP (20)", "Hearts (10)"};
        pv_pop_toggle(p, "Enabled", &esp_nt_enabled_setting[0x18]);
        pv_pop_slider(p, "Scale", (float *)(esp_nt_scale_setting + 0x30), 0.55f, 1.80f, 0.05f, "%.2fx");
        pv_pop_toggle_pair(p, "Name", &esp_nt_show_name_setting[0x18], "Display", &esp_nt_display_name_setting[0x18]);
        pv_pop_toggle_pair(p, "Health", &esp_nt_show_hp_setting[0x18], "Absorb", &esp_nt_show_absorb_setting[0x18]);
        if (esp_nt_show_hp_setting[0x18] == 1) {
            pv_pop_seg(p, 0, (unsigned *)(esp_nt_hp_fmt_setting + 0x30), kHpFmt, 2);
        }
        pv_pop_toggle_pair(p, "Distance", &esp_nt_show_dist_setting[0x18], "Tags/IRC", &esp_nt_show_tags_setting[0x18]);
        pv_pop_toggle_pair(p, "Shadow", &esp_nt_shadow_setting[0x18], "Own (F5)", &esp_nt_own_setting[0x18]);
        pv_pop_toggle_pair(p, "Dist scale", &esp_nt_dist_scale_setting[0x18], "Team col", &esp_nt_team_color_setting[0x18]);
        pv_pop_color(p, "Text color", (Color3Prev *)(esp_nt_color_setting + 8), esp_nt_team_color_setting[0x18] == 1);
        pv_pop_divider(p);
        pv_pop_toggle_color(p, "Background", &esp_nt_bg_setting[0x18], (Color3Prev *)(esp_nt_bg_color_setting + 8));
        if (esp_nt_bg_setting[0x18] == 1) {
            pv_pop_slider(p, "BG opacity", (float *)(esp_nt_bg_alpha_setting + 0x30), 0.0f, 95.0f, 5.0f, "%.0f%%");
        }
        pv_pop_toggle_color(p, "Border", &esp_nt_border_setting[0x18], (Color3Prev *)(esp_nt_border_color_setting + 8));
        if (esp_nt_border_setting[0x18] == 1) {
            pv_pop_slider(p, "Border opacity", (float *)(esp_nt_border_alpha_setting + 0x30), 10.0f, 100.0f, 5.0f, "%.0f%%");
        }
        if (pv_pop_button(p, "reset position")) {
            *(unsigned *)(esp_nt_side_setting + 0x30) = 3;
            *(float *)(esp_nt_off_x_setting + 0x30) = 0.0f;
            *(float *)(esp_nt_off_y_setting + 0x30) = 0.0f;
        }
    } else if (g_pv.pop_kind == POP_ESP_ARMOR) {
        pv_pop_toggle(p, "Enabled", &esp_armor_enabled_setting[0x18]);
        if (pv_pop_seg(p, "Dock side (auto H/V)", (unsigned *)(esp_armor_side_setting + 0x30), kSide, 4)) {
            *(float *)(esp_armor_off_x_setting + 0x30) = 0.0f;
            *(float *)(esp_armor_off_y_setting + 0x30) = 0.0f;
        }
        pv_pop_slider(p, "Icon scale", (float *)(esp_armor_scale_setting + 0x30), 0.50f, 1.60f, 0.05f, "%.2fx");
        pv_pop_toggle(p, "Slot background", &esp_armor_bg_setting[0x18]);
        pv_pop_toggle(p, "Durability bar", &esp_armor_durability_setting[0x18]);
        pv_pop_toggle(p, "Enchantments", &esp_armor_enchants_setting[0x18]);
        if (pv_pop_button(p, "reset position")) {
            *(unsigned *)(esp_armor_side_setting + 0x30) = 1;
            *(float *)(esp_armor_off_x_setting + 0x30) = 0.0f;
            *(float *)(esp_armor_off_y_setting + 0x30) = 0.0f;
        }
    } else if (g_pv.pop_kind == POP_ESP_HELD) {
        pv_pop_toggle(p, "Enabled", &esp_held_enabled_setting[0x18]);
        if (pv_pop_seg(p, "Dock side (or drag)", (unsigned *)(esp_held_side_setting + 0x30), kSide, 4)) {
            *(float *)(esp_held_off_x_setting + 0x30) = 0.0f;
            *(float *)(esp_held_off_y_setting + 0x30) = 0.0f;
        }
        pv_pop_slider(p, "Icon scale", (float *)(esp_held_scale_setting + 0x30), 0.50f, 1.60f, 0.05f, "%.2fx");
        pv_pop_toggle(p, "Slot background", &esp_held_bg_setting[0x18]);
        pv_pop_toggle(p, "Durability / stack", &esp_held_overlay_setting[0x18]);
        pv_pop_toggle(p, "Enchantments", &esp_held_enchants_setting[0x18]);
        if (pv_pop_button(p, "reset position")) {
            *(unsigned *)(esp_held_side_setting + 0x30) = 2;
            *(float *)(esp_held_off_x_setting + 0x30) = 0.0f;
            *(float *)(esp_held_off_y_setting + 0x30) = 0.0f;
        }
    } else if (g_pv.pop_kind == POP_CHAMS_BODY) {
        static const char *const kSty1[4] = {"Material", "Flat", "Tinted", "Fluid"};
        static const char *const kSty2[4] = {"Pulse", "Rainbow", "Holo", "Galaxy"};
        pv_pop_toggle(p, "Chams enabled", &esp_chams_enabled_setting[0x18]);
        pv_pop_toggle_pair(p, "Colored", &chams_colored_setting[0x18], "Walls", &chams_through_walls_setting[0x18]);

        unsigned *st_ptr = (unsigned *)(chams_style_setting + 0x30);
        nvg_FontSize(nvg, 12.5f);
        InsCol slc = ins_pal::text_dim();
        nvg_FillColor(nvg, &slc);
        draw_text(window, InsRect{p.x, p.y, p.w, 12.0f}, 0, 0, "Shader style");
        p.y += 14.0f;
        for (int row = 0; row < 2; row++) {
            float gap = 3.0f;
            float cw = ins_floorf((p.w - gap * 3.0f) * 0.25f);
            for (int col = 0; col < 4; col++) {
                unsigned idx = (unsigned)(row * 4 + col);
                const char *lbl = (row == 0) ? kSty1[col] : kSty2[col];
                float bx = p.x + (float)col * (cw + gap);
                float w_c = (col == 3) ? (p.x + p.w - bx) : cw;
                InsRect br = {bx, p.y, w_c, 17.0f};
                bool sel = (*st_ptr == idx);
                bool hov = interactive && ins_pt_in(mx, my, br);
                if (hov && fresh_click) {
                    *st_ptr = idx;
                    esp_chams_enabled_setting[0x18] = 1;
                    chams_colored_setting[0x18] = 1;
                    gui->click_consumed = 1;
                    set_profile_dirty(1);
                    sel = true;
                }
                if (sel) {
                    ins_fill_rect(nvg, br.x, br.y, br.w, br.h, InsCol{p.acc.r, p.acc.g, p.acc.b, 0.24f}, 2.5f);
                    ins_stroke_rect(nvg, br.x, br.y, br.w, br.h, InsCol{p.acc.r, p.acc.g, p.acc.b, 0.90f}, 1.0f, 2.5f);
                } else {
                    ins_fill_rect(nvg, br.x, br.y, br.w, br.h, hov ? ins_col(28, 28, 34, 240) : ins_col(16, 16, 20, 240), 2.5f);
                    ins_stroke_rect(nvg, br.x, br.y, br.w, br.h, hov ? ins_col(58, 58, 68, 255) : ins_col(32, 32, 40, 255), 1.0f, 2.5f);
                }
                nvg_FontSize(nvg, 9.5f);
                InsCol btc = sel ? ins_pal::text_active() : (hov ? ins_pal::text_hover() : ins_pal::text_dim());
                nvg_FillColor(nvg, &btc);
                draw_text(window, InsRect{br.x, br.y - 0.5f, br.w, br.h}, 1, sel ? 1 : 0, lbl);
            }
            p.y += 20.0f;
        }
        p.y += 2.0f;

        unsigned st = *st_ptr;
        pv_pop_color(p, "Color", (Color3Prev *)(chams_color_setting + 8));
        if (st == 3 || st == 4 || st == 6 || st == 7) {
            pv_pop_color(p, "Color 2", (Color3Prev *)(chams_color2_setting + 8));
        }
        if (st >= 3) {
            pv_pop_slider(p, "Effect speed", (float *)(chams_speed_setting + 0x30), 0.2f, 3.0f, 0.1f, "%.1fx");
        }
        pv_pop_slider(p, "Opacity", (float *)(chams_opacity_setting + 0x30), 5.0f, 100.0f, 5.0f, "%.0f%%");
        if (chams_through_walls_setting[0x18] == 1) {
            bool wall_active = false;
            pv_pop_slider(p, "Wall opacity", (float *)(chams_wall_opacity_setting + 0x30), 5.0f, 100.0f, 5.0f, "%.0f%%", &wall_active);
            if (wall_active) g_pv.wall_preview_want = true;
        }
    } else if (g_pv.pop_kind == POP_CHAMS_GLOW) {
        pv_pop_toggle(p, "Glow outline", &chams_glow_outline_setting[0x18]);
        pv_pop_color(p, "Outline color", (Color3Prev *)(chams_outline_color_setting + 8));
        pv_pop_slider(p, "Outline width", (float *)(chams_outline_width_setting + 0x30), 1.0f, 5.0f, 0.5f, "%.1fpx");
        pv_pop_slider(p, "Glow radius", (float *)(chams_glow_radius_setting + 0x30), 2.0f, 12.0f, 1.0f, "%.0fpx");
        pv_pop_slider(p, "Glow strength", (float *)(chams_glow_strength_setting + 0x30), 0.2f, 2.0f, 0.1f, "%.1fx");
    } else if (g_pv.pop_kind == POP_ESP_FILTERS) {
        pv_pop_slider(p, "Range", &player_esp_range, 5.0f, 300.0f, 5.0f, "%.0fm");
        pv_pop_toggle(p, "Hide friendlies", &player_esp_hide_friendlies);
        pv_pop_toggle(p, "Hurt flash", &player_esp_hurt_effect);
        pv_pop_toggle(p, "Ignore self (Chams)", &chams_ignore_self_setting[0x18]);
        pv_pop_divider(p);
        pv_pop_toggle(p, "Friendly color", &esp_friendly_color_override_setting[0x18]);
        if (esp_friendly_color_override_setting[0x18] == 1) {
            pv_pop_color(p, "Ally RGB", &player_esp_friend_other_colour);
        }
        pv_pop_toggle(p, "Target highlight", &player_esp_override_target_color);
        if (player_esp_override_target_color == 1) {
            pv_pop_color(p, "Target RGB", &player_esp_target_colour);
        }
        pv_pop_divider(p);
        if (pv_pop_button(p, "reset all positions")) {
            *(unsigned *)(esp_hp_side_setting + 0x30) = 0;    *(float *)(esp_hp_off_x_setting + 0x30) = 0.0f;    *(float *)(esp_hp_off_y_setting + 0x30) = 0.0f;
            *(unsigned *)(esp_nt_side_setting + 0x30) = 3;    *(float *)(esp_nt_off_x_setting + 0x30) = 0.0f;    *(float *)(esp_nt_off_y_setting + 0x30) = 0.0f;
            *(unsigned *)(esp_armor_side_setting + 0x30) = 1; *(float *)(esp_armor_off_x_setting + 0x30) = 0.0f; *(float *)(esp_armor_off_y_setting + 0x30) = 0.0f;
            *(unsigned *)(esp_held_side_setting + 0x30) = 2;  *(float *)(esp_held_off_x_setting + 0x30) = 0.0f;  *(float *)(esp_held_off_y_setting + 0x30) = 0.0f;
        }
    }

    nvg_Restore(nvg);

    if (interactive && !g_pv.pop_opened_frame && g_pv.pop_slider_id == 0 && fresh_click && !hov_panel) {
        gui_preview_close_popover();
        gui->click_consumed = 1;
    }
    if (hov_panel && fresh_click) {
        gui->click_consumed = 1;
    }
    g_pv.pop_opened_frame = false;
}

// =========================================================================
// Clean Zero-Residual Teardown (GL Thread + Unload Worker Thread)
// =========================================================================
extern "C" void gui_preview_gl_shutdown(void *nvg) {
    if (nvg && g_pv.nvg_img > 0 && g_pv.nvg_owner == nvg) {
        nvg_delete_image(nvg, g_pv.nvg_img);
    }
    g_pv.nvg_img = 0;
    g_pv.nvg_owner = 0;

    if (g_pv.prog_skin && pGlDeleteProgram) ((pv_glDeleteProgram)pGlDeleteProgram)(g_pv.prog_skin);
    g_pv.prog_skin = 0;
    g_pv.skin_shader_tried = false;

    if (g_pv.fbo && pGlDeleteFramebuffers)        ((pv_glDeleteFramebuffers)pGlDeleteFramebuffers)(1, &g_pv.fbo);
    if (g_pv.depth_rbo && pGlDeleteRenderbuffers) ((pv_glDeleteRenderbuffers)pGlDeleteRenderbuffers)(1, &g_pv.depth_rbo);
    if (g_pv.color_tex && pGlDeleteTextures)      ((pv_glDeleteTextures)pGlDeleteTextures)(1, &g_pv.color_tex);
    if (g_pv.mask_fbo && pGlDeleteFramebuffers)   ((pv_glDeleteFramebuffers)pGlDeleteFramebuffers)(1, &g_pv.mask_fbo);
    if (g_pv.mask_rbo && pGlDeleteRenderbuffers)  ((pv_glDeleteRenderbuffers)pGlDeleteRenderbuffers)(1, &g_pv.mask_rbo);
    if (g_pv.mask_tex && pGlDeleteTextures)       ((pv_glDeleteTextures)pGlDeleteTextures)(1, &g_pv.mask_tex);
    if (g_pv.skin_tex && pGlDeleteTextures)       ((pv_glDeleteTextures)pGlDeleteTextures)(1, &g_pv.skin_tex);

    g_pv.fbo = g_pv.depth_rbo = g_pv.color_tex = 0;
    g_pv.mask_fbo = g_pv.mask_rbo = g_pv.mask_tex = 0;
    g_pv.skin_tex = 0;
    g_pv.skin_has_custom = false;
}

extern "C" void gui_preview_worker_shutdown(void) {
    __atomic_store_n(&g_pv_shutting_down, 1, __ATOMIC_SEQ_CST);
    pv_http_lock();
    PV_HINTERNET to_close[PV_MAX_HTTP];
    for (int i = 0; i < PV_MAX_HTTP; i++) {
        to_close[i] = g_pv_http_handles[i];
        g_pv_http_handles[i] = 0;
    }
    pv_http_unlock();
    if (s_WinHttpCloseHandle) {
        for (int i = 0; i < PV_MAX_HTTP; i++) {
            if (to_close[i]) s_WinHttpCloseHandle(to_close[i]);
        }
    }
    for (int waited = 0; waited < 3500 && __atomic_load_n(&g_pv_active_workers, __ATOMIC_SEQ_CST) > 0; waited += 25) {
        Sleep(25);
    }
    pv_lock();
    if (g_pv.pending_rgba) {
        libc_free(g_pv.pending_rgba);
        g_pv.pending_rgba = 0;
    }
    g_pv.pending_upload = false;
    pv_unlock();
}
