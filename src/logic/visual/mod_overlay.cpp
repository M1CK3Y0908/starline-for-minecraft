// Mod Overlay - the list of enabled modules in the top right corner of the screen.
//
// Each enabled module (of the categories ticked in the settings, optionally only ones with a
// keybind) gets an entry: its name, and with "show_details" a short status ("suffix").
// Entries slide in and out, and are sorted longest first.
//
// Functions:
//   mod_overlay_on_hud_tick          HUD hook: ask for redraws while animating
//   mod_overlay_on_profile_event     a profile was loaded: rebuild
//   mod_overlay_on_overlay_unload    rebuild (keybinds may have changed)
//   mod_overlay_rebuild_visibility   show / hide entries after a settings change
//   mod_overlay_tick                 every tick: refresh names and suffixes
//   mod_overlay_module_toggled       a module was switched on / off: add / show / hide its entry
//   mod_overlay_render               every frame: animate, measure, sort and draw
//   mod_overlay_append_entry         add an entry (lowercasing is done inline here)
#include "starline/engine.h"
#include "starline/gl_slots.h"

struct Module {
    const char *name;
    char padding_08[8];
    int category;                   // 0 combat, 1 move, 2 visual, 3 block, 4 utility
    unsigned char enabled;
    char padding_15[3];
    int flags;                      // 4: hidden from the overlay
    int key;
    char padding_20[0x1e8];
    void (*suffix)(char *out);
};
struct ModList { Module **mods; unsigned long long count; };
struct Entry {                      // 0x50 bytes at 0x2fb000
    Module *mod;
    char text[0x14];
    char suffix[0x20];
    float w, h;
    float anim;
    unsigned char alive;
    char padding_49[7];
};
struct ToggleEvt { char padding_00[8]; Ctx *ctx; Module *mod; unsigned char on; };
struct Ui { void *dl; double t; int px_w, px_h; float width, height, scale; };
struct RenderEvt { char padding_00[0x10]; Ui *ui; float dt; };
struct Color { float r, g, b, a; };
struct Measure { char padding_00[8]; float w, h; };

struct OverlayPaint { float v[19]; };

struct OverlayToggleSetting {
    char padding_00[0x10];
    const char *label;
    unsigned char value;
    unsigned char saved;
    char padding_1a[6];
};
static_assert(__builtin_offsetof(OverlayToggleSetting, value) == 0x18, "OverlayToggleSetting::value");

struct OverlaySliderSetting {
    char padding_00[0x10];
    const char *label;
    const char *format;
    float step;
    float scale;
    float min;
    float max;
    float value;
    float saved;
    char padding_38[8];
};

struct OverlayEnumSetting {
    char padding_00[0x18];
    const char *label;
    unsigned count;
    int padding_24;
    const char *const *items;
    unsigned value;
    unsigned saved;
    unsigned char opt;
    char padding_39[7];
};
static_assert(__builtin_offsetof(OverlayEnumSetting, label) == 0x18, "OverlayEnumSetting::label");
static_assert(__builtin_offsetof(OverlayEnumSetting, count) == 0x20, "OverlayEnumSetting::count");
static_assert(__builtin_offsetof(OverlayEnumSetting, items) == 0x28, "OverlayEnumSetting::items");
static_assert(__builtin_offsetof(OverlayEnumSetting, value) == 0x30, "OverlayEnumSetting::value");

struct OverlayColorSetting {
    const char *label;
    float r, g, b;
    float sr, sg, sb;
};

static const char *const kModOverlayOutlineModes[4] = {
    "None", "Left", "Right", "Full"
};
static const char *const kModOverlayColorModes[6] = {
    "Static", "Top to Bottom", "Bottom to Top", "Left to Right", "Right to Left", "Diagonal"
};

extern "C" OverlaySliderSetting mod_overlay_scale_setting = {
    {}, "Scale", "%.2fx", 0.05f, 1.0f, 0.50f, 2.50f, 1.00f, 1.00f, {}
};
extern "C" OverlayEnumSetting mod_overlay_outline_mode_setting = {
    {}, "Outline", 4, 0, kModOverlayOutlineModes, 0, 0, 0, {}
};
extern "C" OverlaySliderSetting mod_overlay_outline_width_setting = {
    {}, "Outline width", "%.1fpx", 0.5f, 1.0f, 1.0f, 4.0f, 1.5f, 1.5f, {}
};
extern "C" OverlayColorSetting mod_overlay_outline_color_setting = {
    "Outline color", 180.0f / 255.0f, 180.0f / 255.0f, 208.0f / 255.0f,
    180.0f / 255.0f, 180.0f / 255.0f, 208.0f / 255.0f
};
extern "C" OverlayToggleSetting mod_overlay_blur_setting = {
    {}, "Background blur", 1, 1, {}
};
extern "C" OverlaySliderSetting mod_overlay_blur_radius_setting = {
    {}, "Blur radius", "%.0fpx", 1.0f, 1.0f, 1.0f, 20.0f, 10.0f, 10.0f, {}
};
extern "C" OverlaySliderSetting mod_overlay_bg_opacity_setting = {
    {}, "Background opacity", "%.0f%%", 5.0f, 1.0f, 0.0f, 95.0f, 35.0f, 35.0f, {}
};
extern "C" OverlayEnumSetting mod_overlay_color_mode_setting = {
    {}, "Color mode", 6, 0, kModOverlayColorModes, 0, 0, 0, {}
};
extern "C" OverlayColorSetting mod_overlay_color2_setting = {
    "Color 2", 110.0f / 255.0f, 158.0f / 255.0f, 242.0f / 255.0f,
    110.0f / 255.0f, 158.0f / 255.0f, 242.0f / 255.0f
};
extern "C" OverlayToggleSetting mod_overlay_color3_enable_setting = {
    {}, "Use 3rd color", 0, 0, {}
};
extern "C" OverlayColorSetting mod_overlay_color3_setting = {
    "Color 3", 224.0f / 255.0f, 148.0f / 255.0f, 204.0f / 255.0f,
    224.0f / 255.0f, 148.0f / 255.0f, 204.0f / 255.0f
};
extern "C" OverlaySliderSetting mod_overlay_gradient_speed_setting = {
    {}, "Gradient speed", "%.1fx", 0.1f, 1.0f, 0.0f, 3.0f, 0.0f, 0.0f, {}
};
extern "C" OverlayToggleSetting mod_overlay_gradient_outline_setting = {
    {}, "Gradient outline", 1, 1, {}
};

struct FlagHook { char padding_00[0x10]; unsigned flags; };

extern "C" unsigned char mod_overlay_require_bound_value;
extern "C" unsigned char mod_overlay_dirty;
extern "C" unsigned char mod_overlay_animating;    // animating
extern "C" float mod_overlay_fade;            // fade
extern "C" unsigned mod_overlay_filter_settings_last_applied;         // filter settings last applied
extern "C" unsigned long long mod_overlay_entry_count;   // entry count
extern "C" Entry mod_overlay_entries[];
extern "C" char mod_overlay_module_descriptor[];           // Mod Overlay module descriptor
extern "C" unsigned char mod_overlay_show_per_category, mod_overlay_show_per_category_second, mod_overlay_show_per_category_third, mod_overlay_show_per_category_fourth, mod_overlay_show_per_category_fifth;   // show per category
extern "C" unsigned char mod_overlay_lowercase;    // lowercase
extern "C" unsigned char mod_overlay_show_details;    // show details
extern "C" float mod_overlay_font_scale;            // font scale
extern "C" float mod_overlay_name_colour, mod_overlay_name_colour_second, mod_overlay_name_colour_third;   // name colour
extern "C" float mod_overlay_suffix_colour, mod_overlay_suffix_colour_second, mod_overlay_suffix_colour_third;   // suffix colour
extern "C" float mod_overlay_corner_rounding;            // corner rounding
extern "C" float mod_overlay_horizontal_padding;            // horizontal padding
extern "C" float mod_overlay_vertical_padding;            // vertical padding
static const double FADE_SPEED = 5.0;     // entries fade in / out in 0.2 s
static const float FULLY_SHOWN = 1.0f;
static const float SUFFIX_GAP = 4.0f;      // pixels between the name and the suffix
S(str_s_in_mod_overlay);   // "%s"

FN(void, mod_overlay_rebuild_visibility_entry, (void *ctx));
FN(void, mod_overlay_append_entry_entry, (Module *module));
FN(unsigned long long, libc_strlen, (const char *str));
FN(void, libc_memmove, (void *dst, const void *src, unsigned long long n));
FN(void, libc_qsort, (void *base, unsigned long long n, unsigned long long size, int (*cmp)(const void *, const void *)));
FN(int, compare_overlay_entries_by_height_desc, (const void *left, const void *right));
FN(void, nvg_FontSize, (void *nvg, float scale));
FN(void, nvg_TextAlign, (void *nvg, int font));
FN(void, set_draw_color, (Ui *ui, int flags));
FN(void, nvg_text_bounds, (void *nvg, float size, float wrap, const char *text, void *end, Measure *out));
FN(Color, nvg_rgba_f, (float r, float g, float b, float a));
FN(Color, nvg_rgb_f, (float r, float g, float b));
FN(float, ease_curve, (float t));
FN(void, nvg_GlobalAlpha, (void *nvg, float alpha));
FN(void, nvg_Save, (void *nvg));
FN(void, nvg_Restore, (void *nvg));
FN(void, nvg_Scale, (void *nvg, float x, float y));
FN(void, nvg_FillColor, (void *nvg, Color c));
FN(void, nvg_FillPaint, (void *nvg, OverlayPaint p));
FN(void, nvg_StrokePaint, (void *nvg, OverlayPaint p));
FN(OverlayPaint, nvg_linear_gradient, (void *nvg, float sx, float sy, float ex, float ey, Color i, Color o));
FN(OverlayPaint, nvg_image_pattern, (void *nvg, float ox, float oy, float ex, float ey, float angle, int image, float alpha));
FN(int, nvg_create_image_from_gl, (void *nvg, unsigned int tex, int w, int h, int flags));
FN(void, nvg_delete_image, (void *nvg, int image));
FN(void, nvg_StrokeColor, (void *nvg, Color c));
FN(void, nvg_StrokeWidth, (void *nvg, float w));
FN(void, nvg_LineCap, (void *nvg, int cap));
FN(void, nvg_LineJoin, (void *nvg, int join));
FN(void, nvg_BeginPath, (void *nvg));
FN(void, nvg_MoveTo, (void *nvg, float x, float y));
FN(void, nvg_LineTo, (void *nvg, float x, float y));
FN(void, nvg_QuadTo, (void *nvg, float cx, float cy, float x, float y));
FN(void, nvg_Rect, (void *nvg, float x, float y, float w, float h));
FN(void, nvg_Fill, (void *nvg));
FN(void, nvg_Stroke, (void *nvg));
FN(void, nvg_RoundedRectVarying, (void *nvg, float x, float y, float w, float h, float tl, float tr, float br, float bl));
FN(float, nvg_text, (void *nvg, float x, float y, const char *text, const char *end));
FN(double, time_now, ());
extern "C" void starline_logf(const char *fmt, ...);
extern "C" bool StreamProof_IsActive(void);

// ---- Real-Time Separable Gaussian Blur Backdrop for Mod Overlay ----
typedef GLuint    (APIENTRY *ov_fn_glCreateShader)(GLenum);
typedef void      (APIENTRY *ov_fn_glShaderSource)(GLuint, GLsizei, const GLchar *const *, const GLint *);
typedef void      (APIENTRY *ov_fn_glCompileShader)(GLuint);
typedef void      (APIENTRY *ov_fn_glGetShaderiv)(GLuint, GLenum, GLint *);
typedef void      (APIENTRY *ov_fn_glDeleteShader)(GLuint);
typedef GLuint    (APIENTRY *ov_fn_glCreateProgram)(void);
typedef void      (APIENTRY *ov_fn_glAttachShader)(GLuint, GLuint);
typedef void      (APIENTRY *ov_fn_glLinkProgram)(GLuint);
typedef void      (APIENTRY *ov_fn_glGetProgramiv)(GLuint, GLenum, GLint *);
typedef void      (APIENTRY *ov_fn_glDeleteProgram)(GLuint);
typedef void      (APIENTRY *ov_fn_glUseProgram)(GLuint);
typedef GLboolean (APIENTRY *ov_fn_glIsProgram)(GLuint);
typedef GLint     (APIENTRY *ov_fn_glGetUniformLocation)(GLuint, const GLchar *);
typedef void      (APIENTRY *ov_fn_glUniform1i)(GLint, GLint);
typedef void      (APIENTRY *ov_fn_glUniform1f)(GLint, GLfloat);
typedef void      (APIENTRY *ov_fn_glUniform2f)(GLint, GLfloat, GLfloat);
typedef void      (APIENTRY *ov_fn_glGenFramebuffers)(GLsizei, GLuint *);
typedef void      (APIENTRY *ov_fn_glDeleteFramebuffers)(GLsizei, const GLuint *);
typedef void      (APIENTRY *ov_fn_glBindFramebuffer)(GLenum, GLuint);
typedef void      (APIENTRY *ov_fn_glFramebufferTexture2D)(GLenum, GLenum, GLenum, GLuint, GLint);
typedef GLenum    (APIENTRY *ov_fn_glCheckFramebufferStatus)(GLenum);
typedef void      (APIENTRY *ov_fn_glBlitFramebuffer)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);
typedef void      (APIENTRY *ov_fn_glGenTextures)(GLsizei, GLuint *);
typedef void      (APIENTRY *ov_fn_glDeleteTextures)(GLsizei, const GLuint *);
typedef void      (APIENTRY *ov_fn_glBindTexture)(GLenum, GLuint);
typedef void      (APIENTRY *ov_fn_glActiveTexture)(GLenum);
typedef void      (APIENTRY *ov_fn_glTexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *);
typedef void      (APIENTRY *ov_fn_glTexParameteri)(GLenum, GLenum, GLint);
typedef void      (APIENTRY *ov_fn_glBindVertexArray)(GLuint);
typedef void      (APIENTRY *ov_fn_glBindBuffer)(GLenum, GLuint);
typedef void      (APIENTRY *ov_fn_glEnable)(GLenum);
typedef void      (APIENTRY *ov_fn_glDisable)(GLenum);
typedef GLboolean (APIENTRY *ov_fn_glIsEnabled)(GLenum);
typedef void      (APIENTRY *ov_fn_glViewport)(GLint, GLint, GLsizei, GLsizei);
typedef void      (APIENTRY *ov_fn_glScissor)(GLint, GLint, GLsizei, GLsizei);
typedef void      (APIENTRY *ov_fn_glColorMask)(GLboolean, GLboolean, GLboolean, GLboolean);
typedef void      (APIENTRY *ov_fn_glDepthMask)(GLboolean);
typedef void      (APIENTRY *ov_fn_glPolygonMode)(GLenum, GLenum);
typedef void      (APIENTRY *ov_fn_glGetIntegerv)(GLenum, GLint *);
typedef void      (APIENTRY *ov_fn_glGetBooleanv)(GLenum, GLboolean *);
typedef GLenum    (APIENTRY *ov_fn_glGetError)(void);
typedef void      (APIENTRY *ov_fn_glBegin)(GLenum);
typedef void      (APIENTRY *ov_fn_glEnd)(void);
typedef void      (APIENTRY *ov_fn_glTexCoord2f)(GLfloat, GLfloat);
typedef void      (APIENTRY *ov_fn_glVertex2f)(GLfloat, GLfloat);

static const char *kOvBlurVertSrc =
    "#version 120\n"
    "varying vec2 vUv;\n"
    "void main() {\n"
    "    vUv = gl_MultiTexCoord0.st;\n"
    "    gl_Position = gl_Vertex;\n"
    "}\n";

// 13-tap separable true Gaussian blur (dynamic sigma + linear-filtered half-res source)
static const char *kOvBlurFragSrc =
    "#version 120\n"
    "uniform sampler2D uTex;\n"
    "uniform vec2 uDir;\n"
    "uniform float uStep;\n"
    "varying vec2 vUv;\n"
    "void main() {\n"
    "    float sigma = 2.6;\n"
    "    float inv2s2 = 1.0 / (2.0 * sigma * sigma);\n"
    "    vec3 sum = texture2D(uTex, vUv).rgb;\n"
    "    float wSum = 1.0;\n"
    "    for (int i = 1; i <= 6; i++) {\n"
    "        float fi = float(i);\n"
    "        float w = exp(-(fi * fi) * inv2s2);\n"
    "        vec2 off = uDir * (fi * uStep);\n"
    "        sum += (texture2D(uTex, clamp(vUv + off, 0.001, 0.999)).rgb\n"
    "              + texture2D(uTex, clamp(vUv - off, 0.001, 0.999)).rgb) * w;\n"
    "        wSum += 2.0 * w;\n"
    "    }\n"
    "    gl_FragColor = vec4(sum / wSum, 1.0);\n"
    "}\n";

struct OvBlurLayout {
    int   count;
    float ov_scale;
    float screen_w;
    float screen_h;
    float min_x;
    float max_y;
    float row_x[50];
    float row_y[50];
    float row_w[50];
    float row_h[50];
    float row_r[50];
    float row_a[50];
};

struct OvBlurState {
    bool   shader_tried;
    bool   shader_ok;
    GLuint prog;
    GLint  u_tex;
    GLint  u_dir;
    GLint  u_step;

    GLuint fbo_a;
    GLuint tex_a;
    GLuint fbo_b;
    GLuint tex_b;
    int    bw;
    int    bh;
    int    nvg_img;
    void  *nvg_ctx;
    bool   frame_ready;

    OvBlurLayout layout;
};

static OvBlurState g_ov_blur;

// The overlay blur is disabled: the first time the overlay had a row, the game crashed right after
// the blur's first pass. The plain translucent background still renders, so the overlay stays usable.
#define OV_BLUR_ENABLED 0

static inline GLenum ov_gl_err(void) {
    return pGlGetError ? ((ov_fn_glGetError)pGlGetError)() : 0;
}

static inline void ov_safe_use_program(GLint prog) {
    if (!pGlUseProgram) return;
    if (prog == 0) {
        ((ov_fn_glUseProgram)pGlUseProgram)(0);
        return;
    }
    if (pGlIsProgram && !((ov_fn_glIsProgram)pGlIsProgram)((GLuint)prog)) {
        ((ov_fn_glUseProgram)pGlUseProgram)(0);
        return;
    }
    ((ov_fn_glUseProgram)pGlUseProgram)((GLuint)prog);
}

static inline void ov_safe_active_texture(GLint unit) {
    if (!pGlActiveTexture) return;
    if (unit >= 0x84C0 && unit <= 0x84DF) ((ov_fn_glActiveTexture)pGlActiveTexture)((GLenum)unit);
    else ((ov_fn_glActiveTexture)pGlActiveTexture)(0x84C0);
}

static bool ov_blur_ensure_shader(void) {
    if (g_ov_blur.shader_tried) return g_ov_blur.shader_ok;
    g_ov_blur.shader_tried = true;
    if (!pGlCreateShader || !pGlShaderSource || !pGlCompileShader || !pGlGetShaderiv ||
        !pGlDeleteShader || !pGlCreateProgram || !pGlAttachShader || !pGlLinkProgram ||
        !pGlGetProgramiv || !pGlDeleteProgram || !pGlUseProgram || !pGlGetUniformLocation ||
        !pGlUniform1i || !pGlUniform1f || !pGlUniform2f) {
        return false;
    }
    GLuint vs = ((ov_fn_glCreateShader)pGlCreateShader)(0x8B31);
    GLuint fs = ((ov_fn_glCreateShader)pGlCreateShader)(0x8B30);
    if (!vs || !fs) {
        if (vs) ((ov_fn_glDeleteShader)pGlDeleteShader)(vs);
        if (fs) ((ov_fn_glDeleteShader)pGlDeleteShader)(fs);
        return false;
    }
    ((ov_fn_glShaderSource)pGlShaderSource)(vs, 1, &kOvBlurVertSrc, 0);
    ((ov_fn_glCompileShader)pGlCompileShader)(vs);
    ((ov_fn_glShaderSource)pGlShaderSource)(fs, 1, &kOvBlurFragSrc, 0);
    ((ov_fn_glCompileShader)pGlCompileShader)(fs);
    GLint okv = 0, okf = 0;
    ((ov_fn_glGetShaderiv)pGlGetShaderiv)(vs, 0x8B81, &okv);
    ((ov_fn_glGetShaderiv)pGlGetShaderiv)(fs, 0x8B81, &okf);
    if (!okv || !okf) {
        ((ov_fn_glDeleteShader)pGlDeleteShader)(vs);
        ((ov_fn_glDeleteShader)pGlDeleteShader)(fs);
        return false;
    }
    GLuint prog = ((ov_fn_glCreateProgram)pGlCreateProgram)();
    ((ov_fn_glAttachShader)pGlAttachShader)(prog, vs);
    ((ov_fn_glAttachShader)pGlAttachShader)(prog, fs);
    ((ov_fn_glLinkProgram)pGlLinkProgram)(prog);
    ((ov_fn_glDeleteShader)pGlDeleteShader)(vs);
    ((ov_fn_glDeleteShader)pGlDeleteShader)(fs);
    GLint okl = 0;
    ((ov_fn_glGetProgramiv)pGlGetProgramiv)(prog, 0x8B82, &okl);
    if (!okl) {
        ((ov_fn_glDeleteProgram)pGlDeleteProgram)(prog);
        return false;
    }
    g_ov_blur.prog = prog;
    g_ov_blur.u_tex  = ((ov_fn_glGetUniformLocation)pGlGetUniformLocation)(prog, "uTex");
    g_ov_blur.u_dir  = ((ov_fn_glGetUniformLocation)pGlGetUniformLocation)(prog, "uDir");
    g_ov_blur.u_step = ((ov_fn_glGetUniformLocation)pGlGetUniformLocation)(prog, "uStep");
    g_ov_blur.shader_ok = true;
    return true;
}

static void ov_blur_destroy_fbos(void) {
    if (g_ov_blur.nvg_img > 0 && g_ov_blur.nvg_ctx) {
        nvg_delete_image(g_ov_blur.nvg_ctx, g_ov_blur.nvg_img);
    }
    g_ov_blur.nvg_img = 0;
    g_ov_blur.nvg_ctx = nullptr;
    if (g_ov_blur.fbo_a && pGlDeleteFramebuffers) ((ov_fn_glDeleteFramebuffers)pGlDeleteFramebuffers)(1, &g_ov_blur.fbo_a);
    if (g_ov_blur.fbo_b && pGlDeleteFramebuffers) ((ov_fn_glDeleteFramebuffers)pGlDeleteFramebuffers)(1, &g_ov_blur.fbo_b);
    if (g_ov_blur.tex_a && pGlDeleteTextures) ((ov_fn_glDeleteTextures)pGlDeleteTextures)(1, &g_ov_blur.tex_a);
    if (g_ov_blur.tex_b && pGlDeleteTextures) ((ov_fn_glDeleteTextures)pGlDeleteTextures)(1, &g_ov_blur.tex_b);
    g_ov_blur.fbo_a = g_ov_blur.fbo_b = 0;
    g_ov_blur.tex_a = g_ov_blur.tex_b = 0;
    g_ov_blur.bw = g_ov_blur.bh = 0;
    g_ov_blur.frame_ready = false;
}

static bool ov_blur_ensure_fbos(void *nvg, int full_w, int full_h) {
    int bw = full_w / 2;
    int bh = full_h / 2;
    if (bw < 64) bw = full_w;
    if (bh < 64) bh = full_h;
    if (bw <= 0 || bh <= 0) return false;
    if (g_ov_blur.fbo_a && g_ov_blur.fbo_b && g_ov_blur.tex_a && g_ov_blur.tex_b &&
        g_ov_blur.bw == bw && g_ov_blur.bh == bh && g_ov_blur.nvg_img > 0 && g_ov_blur.nvg_ctx == nvg) {
        return true;
    }
    if (!pGlGenFramebuffers || !pGlBindFramebuffer || !pGlFramebufferTexture2D ||
        !pGlCheckFramebufferStatus || !pGlGenTextures || !pGlBindTexture ||
        !pGlTexImage2D || !pGlTexParameteri || !pGlGetIntegerv) {
        return false;
    }

    GLint prev_fbo = 0, prev_active = 0x84C0, prev_tex0 = 0;
    ov_gl_err(); // drain any pre-existing GL error before creating FBOs
    ((ov_fn_glGetIntegerv)pGlGetIntegerv)(0x8CA6, &prev_fbo);
    ((ov_fn_glGetIntegerv)pGlGetIntegerv)(0x84E0, &prev_active);
    ov_safe_active_texture(0x84C0);
    ((ov_fn_glGetIntegerv)pGlGetIntegerv)(0x8069, &prev_tex0);

    ov_blur_destroy_fbos();

    GLuint *fbos[2] = { &g_ov_blur.fbo_a, &g_ov_blur.fbo_b };
    GLuint *texs[2] = { &g_ov_blur.tex_a, &g_ov_blur.tex_b };
    bool ok = true;
    for (int k = 0; k < 2; k++) {
        ((ov_fn_glGenTextures)pGlGenTextures)(1, texs[k]);
        ((ov_fn_glBindTexture)pGlBindTexture)(0x0DE1, *texs[k]);
        ((ov_fn_glTexImage2D)pGlTexImage2D)(0x0DE1, 0, 0x8058 /* GL_RGBA8 */, bw, bh, 0, 0x1908 /* GL_RGBA */, 0x1401, 0);
        ((ov_fn_glTexParameteri)pGlTexParameteri)(0x0DE1, 0x2801 /* MIN_FILTER */, 0x2601 /* GL_LINEAR */);
        ((ov_fn_glTexParameteri)pGlTexParameteri)(0x0DE1, 0x2800 /* MAG_FILTER */, 0x2601 /* GL_LINEAR */);
        ((ov_fn_glTexParameteri)pGlTexParameteri)(0x0DE1, 0x2802 /* WRAP_S */, 0x812F /* CLAMP_TO_EDGE */);
        ((ov_fn_glTexParameteri)pGlTexParameteri)(0x0DE1, 0x2803 /* WRAP_T */, 0x812F /* CLAMP_TO_EDGE */);

        ((ov_fn_glGenFramebuffers)pGlGenFramebuffers)(1, fbos[k]);
        ((ov_fn_glBindFramebuffer)pGlBindFramebuffer)(0x8D40, *fbos[k]);
        ((ov_fn_glFramebufferTexture2D)pGlFramebufferTexture2D)(0x8D40, 0x8CE0, 0x0DE1, *texs[k], 0);
        if (((ov_fn_glCheckFramebufferStatus)pGlCheckFramebufferStatus)(0x8D40) != 0x8CD5) {
            ok = false;
            break;
        }
    }

    ((ov_fn_glBindFramebuffer)pGlBindFramebuffer)(0x8D40, (GLuint)prev_fbo);
    ((ov_fn_glBindTexture)pGlBindTexture)(0x0DE1, (GLuint)prev_tex0);
    ov_safe_active_texture(prev_active);

    if (!ok) {
        ov_blur_destroy_fbos();
        return false;
    }

    // Wrap final ping-pong output texture (tex_a) as a NanoVG image handle:
    // NVG_IMAGE_FLIPY (1<<3) | NVG_IMAGE_PREMULTIPLIED (1<<4) | NVG_IMAGE_NODELETE (1<<16)
    g_ov_blur.nvg_img = nvg_create_image_from_gl(nvg, g_ov_blur.tex_a, bw, bh, (1 << 3) | (1 << 4) | (1 << 16));
    if (g_ov_blur.nvg_img <= 0) {
        ov_blur_destroy_fbos();
        return false;
    }
    g_ov_blur.nvg_ctx = nvg;
    g_ov_blur.bw = bw;
    g_ov_blur.bh = bh;
    starline_logf("ov_blur: FBO ready %dx%d texA=%u texB=%u nvg=%d err=%u",
                bw, bh, g_ov_blur.tex_a, g_ov_blur.tex_b, g_ov_blur.nvg_img, (unsigned)ov_gl_err());
    return true;
}

static void ov_blur_draw_quad(void) {
    ((ov_fn_glBegin)pGlBegin)(0x0007 /* GL_QUADS */);
    ((ov_fn_glTexCoord2f)pGlTexCoord2f)(0.0f, 0.0f); ((ov_fn_glVertex2f)pGlVertex2f)(-1.0f, -1.0f);
    ((ov_fn_glTexCoord2f)pGlTexCoord2f)(1.0f, 0.0f); ((ov_fn_glVertex2f)pGlVertex2f)( 1.0f, -1.0f);
    ((ov_fn_glTexCoord2f)pGlTexCoord2f)(1.0f, 1.0f); ((ov_fn_glVertex2f)pGlVertex2f)( 1.0f,  1.0f);
    ((ov_fn_glTexCoord2f)pGlTexCoord2f)(0.0f, 1.0f); ((ov_fn_glVertex2f)pGlVertex2f)(-1.0f,  1.0f);
    ((ov_fn_glEnd)pGlEnd)();
}

// Captures the live screen region behind the Mod Overlay and runs 1 or 2 iterations of
// separable 13-tap Gaussian blur (half-res ping-pong FBO -> tex_a) right before HUD composite.
extern "C" void mod_overlay_prepare_blur(void *ui_ptr, int full_w, int full_h) {
    g_ov_blur.frame_ready = false;
    if (!OV_BLUR_ENABLED) return;
    if (!ui_ptr || full_w <= 0 || full_h <= 0) return;
    if (((const Module *)mod_overlay_module_descriptor)->enabled != 1) return;
    if (StreamProof_IsActive()) return;
    if (mod_overlay_blur_setting.value != 1) return;
    if (g_ov_blur.layout.count <= 0) return;

    float radius = mod_overlay_blur_radius_setting.value;
    if (radius < 0.5f) return;

    Ui *window = (Ui *)ui_ptr;
    void *nvg = window->dl;
    if (!nvg) return;
    if (!ov_blur_ensure_shader()) return;
    if (!ov_blur_ensure_fbos(nvg, full_w, full_h)) return;
    if (!pGlBlitFramebuffer || !pGlGetIntegerv || !pGlViewport || !pGlScissor) return;

    GLenum err_pre = ov_gl_err();
    GLint prev_read_fbo = 0, prev_draw_fbo = 0, prev_prog = 0, prev_active = 0x84C0, prev_tex0 = 0;
    GLint prev_vao = 0, prev_vbo = 0, prev_vp[4] = {}, prev_sc[4] = {};
    GLboolean prev_scissor = 0, prev_blend = 0, prev_depth = 0, prev_cull = 0, prev_stencil = 0, prev_alpha = 0;
    GLboolean prev_cmask[4] = {1, 1, 1, 1}, prev_dmask = 1;

    ((ov_fn_glGetIntegerv)pGlGetIntegerv)(0x8CAA /* GL_READ_FRAMEBUFFER_BINDING */, &prev_read_fbo);
    ((ov_fn_glGetIntegerv)pGlGetIntegerv)(0x8CA6 /* GL_DRAW_FRAMEBUFFER_BINDING */, &prev_draw_fbo);
    ((ov_fn_glGetIntegerv)pGlGetIntegerv)(0x8B8D /* GL_CURRENT_PROGRAM */, &prev_prog);
    ((ov_fn_glGetIntegerv)pGlGetIntegerv)(0x84E0 /* GL_ACTIVE_TEXTURE */, &prev_active);
    ov_safe_active_texture(0x84C0);
    ((ov_fn_glGetIntegerv)pGlGetIntegerv)(0x8069 /* GL_TEXTURE_BINDING_2D */, &prev_tex0);
    ((ov_fn_glGetIntegerv)pGlGetIntegerv)(0x85B5 /* GL_VERTEX_ARRAY_BINDING */, &prev_vao);
    ((ov_fn_glGetIntegerv)pGlGetIntegerv)(0x8894 /* GL_ARRAY_BUFFER_BINDING */, &prev_vbo);
    ((ov_fn_glGetIntegerv)pGlGetIntegerv)(0x0BA2 /* GL_VIEWPORT */, prev_vp);
    ((ov_fn_glGetIntegerv)pGlGetIntegerv)(0x0C10 /* GL_SCISSOR_BOX */, prev_sc);
    prev_scissor = ((ov_fn_glIsEnabled)pGlIsEnabled)(0x0C11);
    prev_blend   = ((ov_fn_glIsEnabled)pGlIsEnabled)(0x0BE2);
    prev_depth   = ((ov_fn_glIsEnabled)pGlIsEnabled)(0x0B71);
    prev_cull    = ((ov_fn_glIsEnabled)pGlIsEnabled)(0x0B44);
    prev_stencil = ((ov_fn_glIsEnabled)pGlIsEnabled)(0x0B90);
    prev_alpha   = ((ov_fn_glIsEnabled)pGlIsEnabled)(0x0BC0);
    ((ov_fn_glGetBooleanv)pGlGetBooleanv)(0x0C23, prev_cmask);
    ((ov_fn_glGetBooleanv)pGlGetBooleanv)(0x0B72, &prev_dmask);

    int bw = g_ov_blur.bw;
    int bh = g_ov_blur.bh;

    // Compute padded half-res scissor box around the Mod Overlay silhouette so we only
    // blit & blur the top-right corner instead of the full framebuffer.
    float ov_sc = g_ov_blur.layout.ov_scale > 0.01f ? g_ov_blur.layout.ov_scale : 1.0f;
    float left_px = g_ov_blur.layout.min_x * ov_sc;
    float bot_px  = g_ov_blur.layout.max_y * ov_sc;
    int pad = (int)(radius * 2.5f) + 28;
    int sx0 = (int)(left_px * (float)bw / (float)full_w) - pad;
    int sy0 = bh - (int)(bot_px * (float)bh / (float)full_h) - pad;
    if (sx0 < 0) sx0 = 0;
    if (sy0 < 0) sy0 = 0;
    int sw = bw - sx0;
    int sh = bh - sy0;
    if (sw < 1) sw = 1;
    if (sh < 1) sh = 1;

    // 1. Capture live screen framebuffer into half-res tex_a (respecting scissor)
    ((ov_fn_glEnable)pGlEnable)(0x0C11 /* GL_SCISSOR_TEST */);
    ((ov_fn_glScissor)pGlScissor)(sx0, sy0, sw, sh);
    ((ov_fn_glColorMask)pGlColorMask)(1, 1, 1, 1);
    ((ov_fn_glBindFramebuffer)pGlBindFramebuffer)(0x8CA8 /* GL_READ_FRAMEBUFFER */, (GLuint)prev_draw_fbo);
    ((ov_fn_glBindFramebuffer)pGlBindFramebuffer)(0x8CA9 /* GL_DRAW_FRAMEBUFFER */, g_ov_blur.fbo_a);
    ((ov_fn_glBlitFramebuffer)pGlBlitFramebuffer)(0, 0, full_w, full_h, 0, 0, bw, bh, 0x4000 /* GL_COLOR_BUFFER_BIT */, 0x2601 /* GL_LINEAR */);

    // 2. Separable Gaussian blur passes: tex_a -> tex_b (H) -> tex_a (V)
    if (pGlBindVertexArray) ((ov_fn_glBindVertexArray)pGlBindVertexArray)(0);
    if (pGlBindBuffer) ((ov_fn_glBindBuffer)pGlBindBuffer)(0x8892 /* GL_ARRAY_BUFFER */, 0);
    ((ov_fn_glDisable)pGlDisable)(0x0BE2 /* GL_BLEND */);
    ((ov_fn_glDisable)pGlDisable)(0x0B71 /* GL_DEPTH_TEST */);
    ((ov_fn_glDisable)pGlDisable)(0x0B44 /* GL_CULL_FACE */);
    ((ov_fn_glDisable)pGlDisable)(0x0B90 /* GL_STENCIL_TEST */);
    ((ov_fn_glDisable)pGlDisable)(0x0BC0 /* GL_ALPHA_TEST */);
    ((ov_fn_glDepthMask)pGlDepthMask)(0);
    if (pGlPolygonMode) ((ov_fn_glPolygonMode)pGlPolygonMode)(0x0408, 0x1B02);
    ((ov_fn_glViewport)pGlViewport)(0, 0, bw, bh);

    ((ov_fn_glUseProgram)pGlUseProgram)(g_ov_blur.prog);
    if (g_ov_blur.u_tex >= 0) ((ov_fn_glUniform1i)pGlUniform1i)(g_ov_blur.u_tex, 0);

    // Use 2 ping-pong passes for wide radii (> 8px) so the Gaussian stays silky smooth with zero ringing.
    int iters = (radius > 8.0f) ? 2 : 1;
    float eff_r = (iters == 2) ? (radius * 0.62f) : radius;
    float step = eff_r / 4.2f;
    if (step < 0.35f) step = 0.35f;
    float inv_w = 1.0f / (float)bw;
    float inv_h = 1.0f / (float)bh;

    for (int it = 0; it < iters; it++) {
        float iter_step = (iters == 2 && it == 1) ? (step * 1.18f) : step;
        if (g_ov_blur.u_step >= 0) ((ov_fn_glUniform1f)pGlUniform1f)(g_ov_blur.u_step, iter_step);

        // Horizontal: tex_a -> fbo_b
        ((ov_fn_glBindFramebuffer)pGlBindFramebuffer)(0x8D40, g_ov_blur.fbo_b);
        ((ov_fn_glBindTexture)pGlBindTexture)(0x0DE1, g_ov_blur.tex_a);
        if (g_ov_blur.u_dir >= 0) ((ov_fn_glUniform2f)pGlUniform2f)(g_ov_blur.u_dir, inv_w, 0.0f);
        ov_blur_draw_quad();

        // Vertical: tex_b -> fbo_a
        ((ov_fn_glBindFramebuffer)pGlBindFramebuffer)(0x8D40, g_ov_blur.fbo_a);
        ((ov_fn_glBindTexture)pGlBindTexture)(0x0DE1, g_ov_blur.tex_b);
        if (g_ov_blur.u_dir >= 0) ((ov_fn_glUniform2f)pGlUniform2f)(g_ov_blur.u_dir, 0.0f, inv_h);
        ov_blur_draw_quad();
    }

    // Restore all GL state cleanly
    ov_safe_use_program(prev_prog);
    ((ov_fn_glBindFramebuffer)pGlBindFramebuffer)(0x8CA8, (GLuint)prev_read_fbo);
    ((ov_fn_glBindFramebuffer)pGlBindFramebuffer)(0x8CA9, (GLuint)prev_draw_fbo);
    if (pGlBindVertexArray) ((ov_fn_glBindVertexArray)pGlBindVertexArray)((GLuint)prev_vao);
    if (pGlBindBuffer) ((ov_fn_glBindBuffer)pGlBindBuffer)(0x8892, (GLuint)prev_vbo);
    ((ov_fn_glViewport)pGlViewport)(prev_vp[0], prev_vp[1], prev_vp[2], prev_vp[3]);
    ((ov_fn_glScissor)pGlScissor)(prev_sc[0], prev_sc[1], prev_sc[2], prev_sc[3]);
    if (!prev_scissor) ((ov_fn_glDisable)pGlDisable)(0x0C11);
    if (prev_blend) ((ov_fn_glEnable)pGlEnable)(0x0BE2);
    if (prev_depth) ((ov_fn_glEnable)pGlEnable)(0x0B71);
    if (prev_cull) ((ov_fn_glEnable)pGlEnable)(0x0B44);
    if (prev_stencil) ((ov_fn_glEnable)pGlEnable)(0x0B90);
    if (prev_alpha) ((ov_fn_glEnable)pGlEnable)(0x0BC0);
    ((ov_fn_glColorMask)pGlColorMask)(prev_cmask[0], prev_cmask[1], prev_cmask[2], prev_cmask[3]);
    ((ov_fn_glDepthMask)pGlDepthMask)(prev_dmask);
    ov_safe_active_texture(0x84C0);
    ((ov_fn_glBindTexture)pGlBindTexture)(0x0DE1, (GLuint)prev_tex0);
    ov_safe_active_texture(prev_active);

    g_ov_blur.frame_ready = true;
    static int blur_logged;
    if (!blur_logged) {
        blur_logged = 1;
        starline_logf("ov_blur: first pass full=%dx%d half=%dx%d sc=(%d,%d,%d,%d) r=%.0f err=%u/%u",
                    full_w, full_h, bw, bh, sx0, sy0, sw, sh, radius,
                    (unsigned)err_pre, (unsigned)ov_gl_err());
    }
}

// Draws the hardware-antialiased rounded Gaussian blur glass behind every Mod Overlay row
// directly on the live screen pass right before the HUD FBO (text + outlines) is composited.
extern "C" void mod_overlay_draw_blur_pass(void *ui_ptr) {
    if (!g_ov_blur.frame_ready || g_ov_blur.nvg_img <= 0 || g_ov_blur.layout.count <= 0) return;
    if (!ui_ptr) return;
    if (((const Module *)mod_overlay_module_descriptor)->enabled != 1) return;

    Ui *window = (Ui *)ui_ptr;
    void *nvg = window->dl;
    if (!nvg) return;

    const OvBlurLayout &L = g_ov_blur.layout;
    float gui_scale = window->scale > 0.01f ? window->scale : 1.0f;
    float rel = L.ov_scale / gui_scale;

    float tint_a = mod_overlay_bg_opacity_setting.value * 0.01f;
    if (tint_a < 0.0f) tint_a = 0.0f;
    if (tint_a > 0.95f) tint_a = 0.95f;
    Color glass_tint = nvg_rgba_f(10.0f / 255.0f, 10.0f / 255.0f, 14.0f / 255.0f, tint_a);

    nvg_Save(nvg);
    nvg_Scale(nvg, rel, rel);

    OverlayPaint blur_paint = nvg_image_pattern(nvg, 0.0f, 0.0f, L.screen_w, L.screen_h, 0.0f, g_ov_blur.nvg_img, 1.0f);

    for (int i = 0; i < L.count; i++) {
        nvg_GlobalAlpha(nvg, L.row_a[i]);
        nvg_BeginPath(nvg);
        nvg_RoundedRectVarying(nvg, L.row_x[i], L.row_y[i], L.row_w[i], L.row_h[i], 0.0f, 0.0f, 0.0f, L.row_r[i]);
        nvg_FillPaint(nvg, blur_paint);
        nvg_Fill(nvg);
        if (tint_a > 0.005f) {
            nvg_FillColor(nvg, glass_tint);
            nvg_Fill(nvg);
        }
    }

    nvg_GlobalAlpha(nvg, FULLY_SHOWN);
    nvg_Restore(nvg);
}

extern "C" void mod_overlay_blur_shutdown(void) {
    ov_blur_destroy_fbos();
    if (g_ov_blur.prog && pGlDeleteProgram) ((ov_fn_glDeleteProgram)pGlDeleteProgram)(g_ov_blur.prog);
    g_ov_blur.prog = 0;
    g_ov_blur.shader_tried = false;
    g_ov_blur.shader_ok = false;
    g_ov_blur.layout.count = 0;
}

static inline __attribute__((always_inline)) char lower(char ch) {
    return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch;
}

extern "C" char chams_module_descriptor[];
extern "C" char name_tags_module_descriptor[];

static bool shown(Module *module) {
    if ((void *)module == (void *)chams_module_descriptor ||
        (void *)module == (void *)name_tags_module_descriptor)
        return false;
    if (module->flags & 4)
        return false;
    if (module->flags & 0x20)
        return false;
    if (mod_overlay_require_bound_value == 1 && !module->key)
        return false;
    return true;
}

static Entry *find(Module *module) {
    for (unsigned long long i = 0; i < mod_overlay_entry_count; i++)
        if (mod_overlay_entries[i].mod == module)
            return &mod_overlay_entries[i];
    return nullptr;
}

extern "C" void mod_overlay_on_hud_tick(FlagHook *hook) {
    // Bit 0 asks the frame code to composite the HUD layer at all; bit 1 asks for a
    // repaint of that layer. The overlay always needs both: it is the module list, and
    // it has to keep redrawing while rows animate and fade. It used to rely on the GUI
    // module's own hud tick for bit 1, but that tick only runs while the GUI module is
    // enabled, so the whole HUD stopped repainting outside a world (where a pending
    // repass happened to cover for it) the moment the window was shut. Ask for both here.
    hook->flags |= 3;
}

extern "C" void mod_overlay_on_profile_event(FlagHook *hook) {
    // Rebuild on every profile event, not only when the field read here is zero. Event 0xb carries
    // a kind at the same offset (ProfEvent: type, padding, name, kind), so the value seen here is
    // 1..3 for save / open-folder / delete instead of 0 for load. A load is the only one that
    // changes which modules are on, and it is the one that reads as 0, but reading a foreign field
    // to decide that is fragile: a reload from anywhere else would be silently skipped.
    (void)hook;
    mod_overlay_dirty = 1;
}

extern "C" void mod_overlay_on_overlay_unload(Hook *hook) {
    if (mod_overlay_require_bound_value == 1) {
        mod_overlay_rebuild_visibility_entry(hook->ctx);
        mod_overlay_animating = 1;
    }
}

extern "C" void mod_overlay_rebuild_visibility(ModList *list) {
    // Both conditions matter. This used to clear only the entries the filter rejects, so a module
    // that was switched off by a profile load kept its entry alive: nothing else ever turns it off,
    // because the per-module toggle handler that does is not called for a whole-profile swap. The
    // stale rows then showed modules as on that were off. The second pass below re-lights or adds
    // whatever is enabled, so clearing on enabled != 1 here is enough to resync the list.
    for (unsigned long long i = 0; i < mod_overlay_entry_count; i++)
        if (!shown(mod_overlay_entries[i].mod) || mod_overlay_entries[i].mod->enabled != 1)
            mod_overlay_entries[i].alive = 0;
    for (unsigned long long i = 0; i < list->count; i++) {
        Module *module = list->mods[i];
        if (module->enabled != 1 || !shown(module))
            continue;
        if (Entry *entry = find(module))
            entry->alive = 1;
        else
            mod_overlay_append_entry_entry(module);
    }
}

extern "C" void mod_overlay_refresh_visibility(void *mgr) {
    mod_overlay_dirty = 1;
    if (mgr && ((Module *)mod_overlay_module_descriptor)->enabled == 1) {
        mod_overlay_rebuild_visibility((ModList *)mgr);
        mod_overlay_animating = 1;
    }
}

extern "C" void mod_overlay_tick(Hook *hook) {
    Ctx *ctx = hook->ctx;
    unsigned mask = mod_overlay_require_bound_value;
    unsigned char dirty = mod_overlay_dirty;
    if (mod_overlay_filter_settings_last_applied != mask || (dirty & 1)) {
        mod_overlay_rebuild_visibility_entry(ctx->module_manager);
        mod_overlay_filter_settings_last_applied = mask;
        mod_overlay_animating = 1;
        mod_overlay_dirty = 0;
    }
    if (!(dirty & 1) && ctx->in_game)
        return;
    for (unsigned long long i = 0; i < mod_overlay_entry_count; i++) {
        Entry *entry = &mod_overlay_entries[i];
        Module *module = entry->mod;
        if (mod_overlay_lowercase & 1) {
            unsigned long long n = libc_strlen(module->name);
            for (unsigned long long j = 0; j < n; j++)
                entry->text[j] = lower(module->name[j]);
            entry->text[n] = 0;
        } else {
            log_fmt(entry->text, 0x14, str_s_in_mod_overlay, module->name);
        }
        if (!module->suffix || !mod_overlay_show_details) {
            entry->suffix[0] = 0;
            continue;
        }
        module->suffix(entry->suffix);
        if (mod_overlay_lowercase == 1)
            for (unsigned long long j = 0; j < libc_strlen(entry->suffix); j++)
                entry->suffix[j] = lower(entry->suffix[j]);
    }
    mod_overlay_animating = 1;
}

extern "C" void mod_overlay_module_toggled(ToggleEvt *h) {
    Module *module = h->mod;
    mod_overlay_fade = 0.2f;
    if ((void *)module == mod_overlay_module_descriptor) {             // the overlay itself: rebuild from scratch
        ModList *list = (ModList *)h->ctx->module_manager;
        mod_overlay_entry_count = 0;
        if (h->on != 1)
            return;
        for (unsigned long long i = 0; i < list->count; i++) {
            Module *o = list->mods[i];
            if (o->enabled == 1 && shown(o))
                mod_overlay_append_entry_entry(o);
        }
        mod_overlay_animating = 1;
        return;
    }
    if (Entry *entry = find(module)) {
        if (!h->on)
            entry->alive = 0;
        else if (shown(module))
            entry->alive = 1;
        return;
    }
    if (h->on != 1 || !shown(module))
        return;
    mod_overlay_append_entry_entry(module);
    mod_overlay_animating = 1;
}

static inline float ov_clamp01(float v) {
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

static inline Color ov_lerp_color(Color a, Color b, float t) {
    t = ov_clamp01(t);
    return Color{
        a.r + (b.r - a.r) * t,
        a.g + (b.g - a.g) * t,
        a.b + (b.b - a.b) * t,
        a.a + (b.a - a.a) * t
    };
}

static Color ov_eval_gradient(float u, Color c1, Color c2, Color c3, bool use3, float speed, double now) {
    u = ov_clamp01(u);
    if (speed > 0.01f) {
        double shift = now * (double)speed * 0.35;
        shift -= (double)(long long)shift;
        float ph = u - (float)shift;
        while (ph < 0.0f) ph += 1.0f;
        while (ph >= 1.0f) ph -= 1.0f;
        if (use3) {
            float p3 = ph * 3.0f;
            if (p3 < 1.0f) return ov_lerp_color(c1, c2, p3);
            if (p3 < 2.0f) return ov_lerp_color(c2, c3, p3 - 1.0f);
            return ov_lerp_color(c3, c1, p3 - 2.0f);
        }
        float p2 = (ph < 0.5f) ? (ph * 2.0f) : ((1.0f - ph) * 2.0f);
        return ov_lerp_color(c1, c2, p2);
    }
    if (use3) {
        if (u <= 0.5f) return ov_lerp_color(c1, c2, u * 2.0f);
        return ov_lerp_color(c2, c3, (u - 0.5f) * 2.0f);
    }
    return ov_lerp_color(c1, c2, u);
}

static float ov_dir_u(unsigned mode, float nx, float ny) {
    nx = ov_clamp01(nx);
    ny = ov_clamp01(ny);
    switch (mode) {
        case 1: return ny;                 // Top to Bottom
        case 2: return 1.0f - ny;          // Bottom to Top
        case 3: return nx;                 // Left to Right
        case 4: return 1.0f - nx;          // Right to Left
        case 5: return 0.5f * (nx + ny);   // Diagonal
        default: return 0.0f;
    }
}

static Color ov_sample_at(float px, float py, float bx, float by, float bw, float bh,
                          unsigned mode, Color c1, Color c2, Color c3, bool use3, float speed, double now) {
    if (mode == 0) return c1;
    float nx = (bw > 1.0f) ? ((px - bx) / bw) : 0.0f;
    float ny = (bh > 1.0f) ? ((py - by) / bh) : 0.0f;
    return ov_eval_gradient(ov_dir_u(mode, nx, ny), c1, c2, c3, use3, speed, now);
}

// Draws text with smooth per-glyph directional gradient (NanoVG's text shader only uses FillColor).
static float ov_draw_gradient_text(void *nvg, float x, float y, const char *text, float text_w,
                                   float box_x, float box_y, float box_w, float box_h,
                                   unsigned mode, Color c1, Color c2, Color c3, bool use3, float speed, double now) {
    if (!text || !text[0]) return x;
    if (mode == 0) {
        nvg_FillColor(nvg, c1);
        return nvg_text(nvg, x, y, text, nullptr);
    }
    if (mode == 1 || mode == 2) {
        // Pure vertical gradient: uniform across a single horizontal line
        Color c = ov_sample_at(x + text_w * 0.5f, y, box_x, box_y, box_w, box_h, mode, c1, c2, c3, use3, speed, now);
        nvg_FillColor(nvg, c);
        return nvg_text(nvg, x, y, text, nullptr);
    }
    // Horizontal (Left->Right / Right->Left) uses each row's text width so even short names
    // show the full color transition; Diagonal spans the entire overlay bounding box.
    float gx = (mode == 5) ? box_x : x;
    float gw = (mode == 5) ? box_w : (text_w > 1.0f ? text_w : 1.0f);
    float cx = x;
    const char *p = text;
    while (*p) {
        unsigned char b = (unsigned char)*p;
        int seq = 1;
        if ((b & 0xE0u) == 0xC0u && p[1]) seq = 2;
        else if ((b & 0xF0u) == 0xE0u && p[1] && p[2]) seq = 3;
        else if ((b & 0xF8u) == 0xF0u && p[1] && p[2] && p[3]) seq = 4;
        Color c = ov_sample_at(cx + 3.0f, y, gx, box_y, gw, box_h, mode, c1, c2, c3, use3, speed, now);
        nvg_FillColor(nvg, c);
        cx = nvg_text(nvg, cx, y, p, p + seq);
        p += seq;
    }
    return cx;
}

static void ov_stroke_grad_seg(void *nvg, float x0, float y0, float x1, float y1,
                               float bx, float by, float bw, float bh,
                               unsigned mode, Color c1, Color c2, Color c3, bool use3, float speed, double now) {
    Color a = ov_sample_at(x0, y0, bx, by, bw, bh, mode, c1, c2, c3, use3, speed, now);
    Color b = ov_sample_at(x1, y1, bx, by, bw, bh, mode, c1, c2, c3, use3, speed, now);
    nvg_BeginPath(nvg);
    nvg_MoveTo(nvg, x0, y0);
    nvg_LineTo(nvg, x1, y1);
    float dx = x1 - x0, dy = y1 - y0;
    if (dx * dx + dy * dy > 0.25f) {
        nvg_StrokePaint(nvg, nvg_linear_gradient(nvg, x0, y0, x1, y1, a, b));
    } else {
        nvg_StrokeColor(nvg, a);
    }
    nvg_Stroke(nvg);
}

static void ov_stroke_grad_quad(void *nvg, float x0, float y0, float cx, float cy, float x1, float y1,
                                float bx, float by, float bw, float bh,
                                unsigned mode, Color c1, Color c2, Color c3, bool use3, float speed, double now) {
    Color a = ov_sample_at(x0, y0, bx, by, bw, bh, mode, c1, c2, c3, use3, speed, now);
    Color b = ov_sample_at(x1, y1, bx, by, bw, bh, mode, c1, c2, c3, use3, speed, now);
    nvg_BeginPath(nvg);
    nvg_MoveTo(nvg, x0, y0);
    nvg_QuadTo(nvg, cx, cy, x1, y1);
    nvg_StrokePaint(nvg, nvg_linear_gradient(nvg, x0, y0, x1, y1, a, b));
    nvg_Stroke(nvg);
}

extern "C" void mod_overlay_render(RenderEvt *h) {
    Ui *window = h->ui;
    void *nvg = window->dl;

    // Decouple Mod Overlay scale from the global ClickGUI menu scale.
    float gui_scale = window->scale > 0.01f ? window->scale : 1.0f;
    float ov_scale = mod_overlay_scale_setting.value;
    if (ov_scale < 0.25f) ov_scale = 0.25f;
    if (ov_scale > 4.0f) ov_scale = 4.0f;

    nvg_Save(nvg);
    float rel = ov_scale / gui_scale;
    nvg_Scale(nvg, rel, rel);

    nvg_FontSize(nvg, mod_overlay_font_scale);
    set_draw_color(window, 0);
    if (mod_overlay_fade > 0.0f)
        mod_overlay_fade -= h->dt;
    double up = (double)h->dt * FADE_SPEED;
    double down = -(double)h->dt * FADE_SPEED;
    unsigned long long n = mod_overlay_entry_count;
    for (unsigned long long i = 0; i < n; i++) {
        Entry *entry = &mod_overlay_entries[i];
        if (entry->alive == 1) {
            if (entry->anim != FULLY_SHOWN) {
                float a = (float)(entry->anim + up);
                entry->anim = FULLY_SHOWN < a ? FULLY_SHOWN : a;
            }
            continue;
        }
        float a = (float)(entry->anim + down);

        entry->anim = a;
        if (a > 0.0f)
            continue;
        mod_overlay_entry_count = n - 1;                    // faded out: drop the entry
        libc_memmove(entry, entry + 1, (n - 1 - i) * sizeof(Entry));
        n -= 1;
    }
    if (mod_overlay_animating == 1) {
        nvg_TextAlign(nvg, 9);
        Measure m;
        for (unsigned long long i = 0; i < mod_overlay_entry_count; i++) {
            Entry *e = &mod_overlay_entries[i];
            nvg_text_bounds(nvg, 0.0f, 0.0f, e->text, nullptr, &m);
            e->w = m.w;
            e->h = m.h;
            if (!e->suffix[0])
                continue;
            nvg_text_bounds(nvg, 0.0f, 0.0f, e->suffix, nullptr, &m);
            e->w = m.w + SUFFIX_GAP + e->w;
        }
        libc_qsort(mod_overlay_entries, mod_overlay_entry_count, sizeof(Entry), compare_overlay_entries_by_height_desc);
        mod_overlay_animating = 0;
    }
    nvg_TextAlign(nvg, 9);
    float bg_op = mod_overlay_bg_opacity_setting.value * 0.01f;
    if (bg_op < 0.0f) bg_op = 0.0f;
    if (bg_op > 0.95f) bg_op = 0.95f;
    bool use_blur = OV_BLUR_ENABLED && (mod_overlay_blur_setting.value == 1) && (mod_overlay_blur_radius_setting.value >= 0.5f) && !StreamProof_IsActive();
    Color bg = nvg_rgba_f(10.0f / 255.0f, 10.0f / 255.0f, 14.0f / 255.0f, bg_op);
    Color name_c1 = nvg_rgb_f(mod_overlay_name_colour, mod_overlay_name_colour_second, mod_overlay_name_colour_third);
    Color name_c2 = nvg_rgb_f(mod_overlay_color2_setting.r, mod_overlay_color2_setting.g, mod_overlay_color2_setting.b);
    Color name_c3 = nvg_rgb_f(mod_overlay_color3_setting.r, mod_overlay_color3_setting.g, mod_overlay_color3_setting.b);
    unsigned color_mode = mod_overlay_color_mode_setting.value;
    if (color_mode > 5) color_mode = 0;
    bool use_c3 = (mod_overlay_color3_enable_setting.value == 1);
    float grad_speed = mod_overlay_gradient_speed_setting.value;
    double now = window->t;
    bool grad_outline = (color_mode != 0 && mod_overlay_gradient_outline_setting.value == 1);

    Color detail = nvg_rgb_f(mod_overlay_suffix_colour, mod_overlay_suffix_colour_second, mod_overlay_suffix_colour_third);
    Color out_col = nvg_rgb_f(mod_overlay_outline_color_setting.r, mod_overlay_outline_color_setting.g, mod_overlay_outline_color_setting.b);
    unsigned out_mode = mod_overlay_outline_mode_setting.value; // 0=None, 1=Left, 2=Right, 3=Full
    float ow = mod_overlay_outline_width_setting.value;
    if (ow < 0.5f) ow = 0.5f;
    float half_ow = ow * 0.5f;
    float right_inset = (out_mode == 2 || out_mode == 3) ? ow : 0.0f;
    float top_inset = (out_mode == 3) ? ow : 0.0f;

    float screen_w = window->px_w > 0 ? ((float)window->px_w / ov_scale) : (window->width * gui_scale / ov_scale);
    float screen_h = window->px_h > 0 ? ((float)window->px_h / ov_scale) : (window->height * gui_scale / ov_scale);
    float width = screen_w - right_inset;
    float pad = mod_overlay_horizontal_padding + mod_overlay_horizontal_padding;

    // Pass 1: Precompute complete layout & bounding box so directional gradients (Top->Bottom,
    // Bottom->Top, Left->Right, Right->Left, Diagonal), Full outline, and Gaussian blur share exact bounds.
    float row_x[50], row_y[50], row_w[50], row_h[50], row_r[50], row_a[50];
    unsigned long long count = mod_overlay_entry_count;
    if (count > 50) count = 50;

    float y = top_inset;
    float min_x = width;
    for (unsigned long long i = 0; i < count; i++) {
        Entry *e = &mod_overlay_entries[i];
        float alpha = e->anim == FULLY_SHOWN ? FULLY_SHOWN : ease_curve(e->anim);
        float round = mod_overlay_corner_rounding;
        if (i + 1 < count) {
            float d = e->w - mod_overlay_entries[i + 1].w;
            if (d < 0.0f) d = 0.0f;
            round = d < round ? d : round;
        }
        float bh = mod_overlay_vertical_padding + mod_overlay_vertical_padding + e->h;
        float bw = pad + e->w;
        float x0 = width - pad - e->w * alpha;

        row_x[i] = x0;
        row_y[i] = y;
        row_w[i] = bw;
        row_h[i] = bh;
        row_r[i] = round;
        row_a[i] = alpha;
        if (x0 < min_x) min_x = x0;

        y += alpha * bh;
    }

    float box_x = min_x;
    float box_y = top_inset;
    float box_w = width - min_x;
    float box_h = y - top_inset;
    if (box_w < 1.0f) box_w = 1.0f;
    if (box_h < 1.0f) box_h = 1.0f;

    g_ov_blur.layout.count    = (int)count;
    g_ov_blur.layout.ov_scale = ov_scale;
    g_ov_blur.layout.screen_w = screen_w;
    g_ov_blur.layout.screen_h = screen_h;
    g_ov_blur.layout.min_x    = min_x;
    g_ov_blur.layout.max_y    = y + ow;
    for (unsigned long long i = 0; i < count; i++) {
        g_ov_blur.layout.row_x[i] = row_x[i];
        g_ov_blur.layout.row_y[i] = row_y[i];
        g_ov_blur.layout.row_w[i] = row_w[i];
        g_ov_blur.layout.row_h[i] = row_h[i];
        g_ov_blur.layout.row_r[i] = row_r[i];
        g_ov_blur.layout.row_a[i] = row_a[i];
    }

    // Pass 2: Draw backgrounds, multi-color gradient module names, suffixes, and Left/Right bars
    for (unsigned long long i = 0; i < count; i++) {
        Entry *e = &mod_overlay_entries[i];
        float x0 = row_x[i], ry = row_y[i], bw = row_w[i], bh = row_h[i], round = row_r[i], alpha = row_a[i];

        nvg_GlobalAlpha(nvg, alpha);
        if (!use_blur && bg_op > 0.005f) {
            nvg_FillColor(nvg, bg);
            nvg_BeginPath(nvg);
            nvg_RoundedRectVarying(nvg, x0, ry, bw, bh, 0.0f, 0.0f, 0.0f, round);
            nvg_Fill(nvg);
        }

        float tx = width - mod_overlay_horizontal_padding - e->w * alpha;
        float ty = mod_overlay_vertical_padding + ry;
        float name_w = e->w;
        if (e->suffix[0] && (color_mode == 3 || color_mode == 4)) {
            Measure nm = {};
            nvg_text_bounds(nvg, 0.0f, 0.0f, e->text, nullptr, &nm);
            if (nm.w > 1.0f) name_w = nm.w;
        }
        float end = ov_draw_gradient_text(nvg, tx, ty, e->text, name_w,
                                          box_x, box_y, box_w, box_h,
                                          color_mode, name_c1, name_c2, name_c3, use_c3, grad_speed, now);
        if (e->suffix[0]) {
            nvg_FillColor(nvg, detail);
            nvg_text(nvg, end + SUFFIX_GAP, ty, e->suffix, nullptr);
        }

        // Mode 1: Left edge bar | Mode 2: Right edge bar
        if (out_mode == 1) {
            nvg_BeginPath(nvg);
            float lr = round > ow ? ow : round;
            nvg_RoundedRectVarying(nvg, x0 - ow, ry, ow, bh, 0.0f, 0.0f, 0.0f, lr);
            if (grad_outline) {
                Color ca = ov_sample_at(x0 - half_ow, ry, box_x, box_y, box_w, box_h, color_mode, name_c1, name_c2, name_c3, use_c3, grad_speed, now);
                Color cb = ov_sample_at(x0 - half_ow, ry + bh, box_x, box_y, box_w, box_h, color_mode, name_c1, name_c2, name_c3, use_c3, grad_speed, now);
                nvg_FillPaint(nvg, nvg_linear_gradient(nvg, x0 - half_ow, ry, x0 - half_ow, ry + bh, ca, cb));
            } else {
                nvg_FillColor(nvg, out_col);
            }
            nvg_Fill(nvg);
        } else if (out_mode == 2) {
            nvg_BeginPath(nvg);
            nvg_Rect(nvg, width, ry, ow, bh);
            if (grad_outline) {
                Color ca = ov_sample_at(width + half_ow, ry, box_x, box_y, box_w, box_h, color_mode, name_c1, name_c2, name_c3, use_c3, grad_speed, now);
                Color cb = ov_sample_at(width + half_ow, ry + bh, box_x, box_y, box_w, box_h, color_mode, name_c1, name_c2, name_c3, use_c3, grad_speed, now);
                nvg_FillPaint(nvg, nvg_linear_gradient(nvg, width + half_ow, ry, width + half_ow, ry + bh, ca, cb));
            } else {
                nvg_FillColor(nvg, out_col);
            }
            nvg_Fill(nvg);
        }
    }

    // Mode 3: Full continuous staircase contour wrapping the entire overlay silhouette
    if (out_mode == 3 && count > 0) {
        nvg_GlobalAlpha(nvg, FULLY_SHOWN);
        nvg_StrokeWidth(nvg, ow);
        nvg_LineCap(nvg, 1 /* NVG_ROUND */);
        nvg_LineJoin(nvg, 1 /* NVG_ROUND */);

        float rx = screen_w - half_ow;
        float top_y = half_ow;
        float bot_y = y + half_ow;

        if (!grad_outline) {
            nvg_StrokeColor(nvg, out_col);
            nvg_LineCap(nvg, 2 /* NVG_SQUARE */);
            nvg_BeginPath(nvg);
            nvg_MoveTo(nvg, rx, top_y);
            nvg_LineTo(nvg, row_x[0] - half_ow, top_y);
            for (unsigned long long i = 0; i < count; i++) {
                float xL = row_x[i] - half_ow;
                float yB = (i + 1 < count) ? row_y[i + 1] : bot_y;
                float r = row_r[i];
                float max_r = (yB - row_y[i]) * 0.5f;
                if (r > max_r) r = max_r;
                if (i + 1 < count) {
                    float next_xL = row_x[i + 1] - half_ow;
                    float step_w = next_xL - xL;
                    if (step_w > 0.0f) {
                        if (r > step_w) r = step_w;
                        if (r > 0.5f) {
                            nvg_LineTo(nvg, xL, yB - r);
                            nvg_QuadTo(nvg, xL, yB, xL + r, yB);
                        } else {
                            nvg_LineTo(nvg, xL, yB);
                        }
                        nvg_LineTo(nvg, next_xL, yB);
                    } else {
                        nvg_LineTo(nvg, xL, yB);
                        nvg_LineTo(nvg, next_xL, yB);
                    }
                } else {
                    if (r > 0.5f) {
                        nvg_LineTo(nvg, xL, bot_y - r);
                        nvg_QuadTo(nvg, xL, bot_y, xL + r, bot_y);
                    } else {
                        nvg_LineTo(nvg, xL, bot_y);
                    }
                    nvg_LineTo(nvg, rx, bot_y);
                    nvg_LineTo(nvg, rx, top_y);
                }
            }
            nvg_Stroke(nvg);
        } else {
            // Multi-stop / animated directional gradient staircase stroke (split per segment for true 3-color support)
            float xL0 = row_x[0] - half_ow;
            // Top edge (2 halves so 3-color horizontal gradients sweep cleanly across top)
            float topMidX = (rx + xL0) * 0.5f;
            ov_stroke_grad_seg(nvg, rx, top_y, topMidX, top_y, box_x, box_y, box_w, box_h, color_mode, name_c1, name_c2, name_c3, use_c3, grad_speed, now);
            ov_stroke_grad_seg(nvg, topMidX, top_y, xL0, top_y, box_x, box_y, box_w, box_h, color_mode, name_c1, name_c2, name_c3, use_c3, grad_speed, now);

            for (unsigned long long i = 0; i < count; i++) {
                float xL = row_x[i] - half_ow;
                float yT = (i == 0) ? top_y : row_y[i];
                float yB = (i + 1 < count) ? row_y[i + 1] : bot_y;
                float r = row_r[i];
                float max_r = (yB - yT) * 0.5f;
                if (r > max_r) r = max_r;
                if (i + 1 < count) {
                    float next_xL = row_x[i + 1] - half_ow;
                    float step_w = next_xL - xL;
                    if (step_w > 0.0f) {
                        if (r > step_w) r = step_w;
                        if (r > 0.5f) {
                            ov_stroke_grad_seg(nvg, xL, yT, xL, yB - r, box_x, box_y, box_w, box_h, color_mode, name_c1, name_c2, name_c3, use_c3, grad_speed, now);
                            ov_stroke_grad_quad(nvg, xL, yB - r, xL, yB, xL + r, yB, box_x, box_y, box_w, box_h, color_mode, name_c1, name_c2, name_c3, use_c3, grad_speed, now);
                            ov_stroke_grad_seg(nvg, xL + r, yB, next_xL, yB, box_x, box_y, box_w, box_h, color_mode, name_c1, name_c2, name_c3, use_c3, grad_speed, now);
                        } else {
                            ov_stroke_grad_seg(nvg, xL, yT, xL, yB, box_x, box_y, box_w, box_h, color_mode, name_c1, name_c2, name_c3, use_c3, grad_speed, now);
                            ov_stroke_grad_seg(nvg, xL, yB, next_xL, yB, box_x, box_y, box_w, box_h, color_mode, name_c1, name_c2, name_c3, use_c3, grad_speed, now);
                        }
                    } else {
                        ov_stroke_grad_seg(nvg, xL, yT, xL, yB, box_x, box_y, box_w, box_h, color_mode, name_c1, name_c2, name_c3, use_c3, grad_speed, now);
                        ov_stroke_grad_seg(nvg, xL, yB, next_xL, yB, box_x, box_y, box_w, box_h, color_mode, name_c1, name_c2, name_c3, use_c3, grad_speed, now);
                    }
                } else {
                    if (r > 0.5f) {
                        ov_stroke_grad_seg(nvg, xL, yT, xL, bot_y - r, box_x, box_y, box_w, box_h, color_mode, name_c1, name_c2, name_c3, use_c3, grad_speed, now);
                        ov_stroke_grad_quad(nvg, xL, bot_y - r, xL, bot_y, xL + r, bot_y, box_x, box_y, box_w, box_h, color_mode, name_c1, name_c2, name_c3, use_c3, grad_speed, now);
                        float bMidX = (xL + r + rx) * 0.5f;
                        ov_stroke_grad_seg(nvg, xL + r, bot_y, bMidX, bot_y, box_x, box_y, box_w, box_h, color_mode, name_c1, name_c2, name_c3, use_c3, grad_speed, now);
                        ov_stroke_grad_seg(nvg, bMidX, bot_y, rx, bot_y, box_x, box_y, box_w, box_h, color_mode, name_c1, name_c2, name_c3, use_c3, grad_speed, now);
                    } else {
                        ov_stroke_grad_seg(nvg, xL, yT, xL, bot_y, box_x, box_y, box_w, box_h, color_mode, name_c1, name_c2, name_c3, use_c3, grad_speed, now);
                        float bMidX = (xL + rx) * 0.5f;
                        ov_stroke_grad_seg(nvg, xL, bot_y, bMidX, bot_y, box_x, box_y, box_w, box_h, color_mode, name_c1, name_c2, name_c3, use_c3, grad_speed, now);
                        ov_stroke_grad_seg(nvg, bMidX, bot_y, rx, bot_y, box_x, box_y, box_w, box_h, color_mode, name_c1, name_c2, name_c3, use_c3, grad_speed, now);
                    }
                    // Right vertical edge per row so 3-color vertical gradients stay smooth along entire height
                    for (unsigned long long k = 0; k < count; k++) {
                        float ry0 = (k == 0) ? top_y : row_y[k];
                        float ry1 = (k + 1 < count) ? row_y[k + 1] : bot_y;
                        ov_stroke_grad_seg(nvg, rx, ry0, rx, ry1, box_x, box_y, box_w, box_h, color_mode, name_c1, name_c2, name_c3, use_c3, grad_speed, now);
                    }
                }
            }
        }
    }

    nvg_GlobalAlpha(nvg, FULLY_SHOWN);
    nvg_Restore(nvg);
}

extern "C" void mod_overlay_append_entry(Module *module) {
    if (mod_overlay_entry_count >= 50)                // mod_overlay_entries is exactly 50 * sizeof(Entry) bytes
        return;
    Entry *entry = &mod_overlay_entries[mod_overlay_entry_count];
    entry->mod = module;
    entry->anim = 0.0f;
    entry->alive = 1;
    if (mod_overlay_lowercase) {
        unsigned long long n = libc_strlen(module->name);
        if (n > 0x13) n = 0x13;           // text is 0x14 bytes including the terminator
        for (unsigned long long j = 0; j < n; j++)
            entry->text[j] = lower(module->name[j]);
        entry->text[n] = 0;
    } else {
        log_fmt(entry->text, 0x14, str_s_in_mod_overlay, module->name);
        module = entry->mod;
    }
    if (module->suffix && mod_overlay_show_details) {
        module->suffix(entry->suffix);
        if (mod_overlay_lowercase == 1 && entry->suffix[0])
            for (unsigned long long j = 0; j < libc_strlen(entry->suffix); j++)
                entry->suffix[j] = lower(entry->suffix[j]);
    } else {
        entry->suffix[0] = 0;
    }
    mod_overlay_entry_count += 1;
}
