// ClickGUI backdrop blur.
//
// Captures the live screen (the game frame already rendered to the backbuffer), downsamples it to
// half resolution, runs a separable Gaussian blur and exposes the result as a NanoVG image.
// gui_blur_draw_backdrop() paints that image behind the ClickGUI window on the screen pass, right
// before the HUD framebuffer is composited; the window background is #0d0d0d at 90% opacity, so
// the blurred game shows through the window.
// before the blur's GL calls
#define STARLINE_GL_MACROS 1
#include "starline/engine.h"
#include "starline/gl_slots.h"
#include "starline/gui_state.h"
#include "starline/insomnia_ui.h"

extern "C" void starline_logf(const char *fmt, ...);
extern "C" int nvg_create_image_from_gl(void *nvg, unsigned int tex, int w, int h, int flags);
extern "C" void nvg_delete_image(void *nvg, int image);
extern "C" unsigned char gui_gui_open;

struct GbPaint { float v[19]; };
struct GbUi { void *ig; double t; int px_w, px_h; float width, height, scale; };

FN(void, nvg_Save, (void *nvg));
FN(void, nvg_Restore, (void *nvg));
FN(void, nvg_Translate, (void *nvg, float x, float y));
FN(void, nvg_Scale, (void *nvg, float x, float y));
FN(void, nvg_GlobalAlpha, (void *nvg, float a));
FN(void, nvg_BeginPath, (void *nvg));
FN(void, nvg_RoundedRect, (void *nvg, float x, float y, float w, float h, float r));
FN(void, nvg_FillPaint, (void *nvg, GbPaint p));
FN(void, nvg_Fill, (void *nvg));
FN(GbPaint, nvg_image_pattern, (void *nvg, float ox, float oy, float ex, float ey, float angle, int image, float alpha));

struct GbState {
    bool shader_tried, shader_ok;
    GLuint prog;
    GLint u_tex, u_dir, u_step;
    GLuint fbo_a, tex_a, fbo_b, tex_b;
    int bw, bh;
    int nvg_img;
    void *nvg_ctx;
    bool frame_ready;
};
static GbState g_gb;

static const char *kGbVertSrc =
    "#version 120\n"
    "varying vec2 vUv;\n"
    "void main() {\n"
    "    vUv = gl_MultiTexCoord0.st;\n"
    "    gl_Position = gl_Vertex;\n"
    "}\n";

static const char *kGbFragSrc =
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

static bool gb_ensure_shader(void) {
    if (g_gb.shader_tried) return g_gb.shader_ok;
    g_gb.shader_tried = true;
    if (!pGlCreateShader || !pGlShaderSource || !pGlCompileShader || !pGlGetShaderiv ||
        !pGlDeleteShader || !pGlCreateProgram || !pGlAttachShader || !pGlLinkProgram ||
        !pGlGetProgramiv || !pGlDeleteProgram || !pGlUseProgram || !pGlGetUniformLocation ||
        !pGlUniform1i || !pGlUniform1f || !pGlUniform2f) {
        return false;
    }
    GLuint vs = glCreateShader(0x8B31);
    GLuint fs = glCreateShader(0x8B30);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return false;
    }
    glShaderSource(vs, 1, &kGbVertSrc, 0);
    glCompileShader(vs);
    glShaderSource(fs, 1, &kGbFragSrc, 0);
    glCompileShader(fs);
    GLint okv = 0, okf = 0;
    glGetShaderiv(vs, 0x8B81, &okv);
    glGetShaderiv(fs, 0x8B81, &okf);
    if (!okv || !okf) {
        glDeleteShader(vs);
        glDeleteShader(fs);
        return false;
    }
    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint okl = 0;
    glGetProgramiv(prog, 0x8B82, &okl);
    if (!okl) {
        glDeleteProgram(prog);
        return false;
    }
    g_gb.prog = prog;
    g_gb.u_tex = glGetUniformLocation(prog, "uTex");
    g_gb.u_dir = glGetUniformLocation(prog, "uDir");
    g_gb.u_step = glGetUniformLocation(prog, "uStep");
    g_gb.shader_ok = true;
    return true;
}

static void gb_destroy_fbos(void) {
    if (g_gb.nvg_img > 0 && g_gb.nvg_ctx) nvg_delete_image(g_gb.nvg_ctx, g_gb.nvg_img);
    g_gb.nvg_img = 0;
    g_gb.nvg_ctx = nullptr;
    if (g_gb.fbo_a && pGlDeleteFramebuffers) glDeleteFramebuffers(1, &g_gb.fbo_a);
    if (g_gb.fbo_b && pGlDeleteFramebuffers) glDeleteFramebuffers(1, &g_gb.fbo_b);
    if (g_gb.tex_a && pGlDeleteTextures) glDeleteTextures(1, &g_gb.tex_a);
    if (g_gb.tex_b && pGlDeleteTextures) glDeleteTextures(1, &g_gb.tex_b);
    g_gb.fbo_a = g_gb.fbo_b = 0;
    g_gb.tex_a = g_gb.tex_b = 0;
    g_gb.bw = g_gb.bh = 0;
    g_gb.frame_ready = false;
}

static bool gb_ensure_fbos(void *nvg, int full_w, int full_h) {
    int bw = full_w / 2;
    int bh = full_h / 2;
    if (bw < 64) bw = full_w;
    if (bh < 64) bh = full_h;
    if (bw <= 0 || bh <= 0) return false;
    if (g_gb.fbo_a && g_gb.fbo_b && g_gb.tex_a && g_gb.tex_b && g_gb.bw == bw && g_gb.bh == bh &&
        g_gb.nvg_img > 0 && g_gb.nvg_ctx == nvg) {
        return true;
    }
    if (!pGlGenFramebuffers || !pGlBindFramebuffer || !pGlFramebufferTexture2D ||
        !pGlCheckFramebufferStatus || !pGlGenTextures || !pGlBindTexture || !pGlTexImage2D ||
        !pGlTexParameteri || !pGlGetIntegerv) {
        return false;
    }
    GLint prev_fbo = 0, prev_active = 0x84C0, prev_tex0 = 0;
    if (pGlGetError) glGetError();
    glGetIntegerv(0x8CA6, &prev_fbo);
    glGetIntegerv(0x84E0, &prev_active);
    if (pGlActiveTexture) glActiveTexture(0x84C0);
    glGetIntegerv(0x8069, &prev_tex0);

    gb_destroy_fbos();
    GLuint *fbos[2] = { &g_gb.fbo_a, &g_gb.fbo_b };
    GLuint *texs[2] = { &g_gb.tex_a, &g_gb.tex_b };
    bool ok = true;
    for (int k = 0; k < 2; k++) {
        glGenTextures(1, texs[k]);
        glBindTexture(0x0DE1, *texs[k]);
        glTexImage2D(0x0DE1, 0, 0x8058, bw, bh, 0, 0x1908, 0x1401, 0);
        glTexParameteri(0x0DE1, 0x2801, 0x2601);
        glTexParameteri(0x0DE1, 0x2800, 0x2601);
        glTexParameteri(0x0DE1, 0x2802, 0x812F);
        glTexParameteri(0x0DE1, 0x2803, 0x812F);
        glGenFramebuffers(1, fbos[k]);
        glBindFramebuffer(0x8D40, *fbos[k]);
        glFramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, *texs[k], 0);
        if (glCheckFramebufferStatus(0x8D40) != 0x8CD5) {
            ok = false;
            break;
        }
    }
    glBindFramebuffer(0x8D40, (GLuint)prev_fbo);
    glBindTexture(0x0DE1, (GLuint)prev_tex0);
    if (pGlActiveTexture) glActiveTexture((GLenum)prev_active);
    if (!ok) {
        gb_destroy_fbos();
        return false;
    }
    // NVG_IMAGE_FLIPY (1<<3) | NVG_IMAGE_PREMULTIPLIED (1<<4) | NVG_IMAGE_NODELETE (1<<16)
    g_gb.nvg_img = nvg_create_image_from_gl(nvg, g_gb.tex_a, bw, bh, (1 << 3) | (1 << 4) | (1 << 16));
    if (g_gb.nvg_img <= 0) {
        gb_destroy_fbos();
        return false;
    }
    g_gb.nvg_ctx = nvg;
    g_gb.bw = bw;
    g_gb.bh = bh;
    starline_logf("gui_blur: fbo ready %dx%d", bw, bh);
    return true;
}

typedef void (APIENTRY *gb_fn_glBegin)(GLenum);
typedef void (APIENTRY *gb_fn_glEnd)(void);
typedef void (APIENTRY *gb_fn_glTexCoord2f)(GLfloat, GLfloat);
typedef void (APIENTRY *gb_fn_glVertex2f)(GLfloat, GLfloat);

static void gb_draw_quad(void) {
    ((gb_fn_glBegin)pGlBegin)(0x0007);
    ((gb_fn_glTexCoord2f)pGlTexCoord2f)(0.0f, 0.0f); ((gb_fn_glVertex2f)pGlVertex2f)(-1.0f, -1.0f);
    ((gb_fn_glTexCoord2f)pGlTexCoord2f)(1.0f, 0.0f); ((gb_fn_glVertex2f)pGlVertex2f)( 1.0f, -1.0f);
    ((gb_fn_glTexCoord2f)pGlTexCoord2f)(1.0f, 1.0f); ((gb_fn_glVertex2f)pGlVertex2f)( 1.0f,  1.0f);
    ((gb_fn_glTexCoord2f)pGlTexCoord2f)(0.0f, 1.0f); ((gb_fn_glVertex2f)pGlVertex2f)(-1.0f,  1.0f);
    ((gb_fn_glEnd)pGlEnd)();
}

// Capture the current screen and blur it. Called right after the HUD framebuffer has been rendered
// (the backbuffer still holds the game frame) and before the NanoVG screen pass that composites it.
extern "C" void gui_blur_prepare(void *ui_ptr, int full_w, int full_h) {
    g_gb.frame_ready = false;
    if (!gui_gui_open) return;
    if (!ui_ptr || full_w <= 0 || full_h <= 0) return;
    GbUi *ui = (GbUi *)ui_ptr;
    void *nvg = ui->ig;
    if (!nvg) return;
    if (!gb_ensure_shader()) return;
    if (!gb_ensure_fbos(nvg, full_w, full_h)) return;
    if (!pGlBlitFramebuffer || !pGlGetIntegerv || !pGlViewport || !pGlScissor || !pGlEnable ||
        !pGlDisable || !pGlColorMask || !pGlDepthMask || !pGlGetBooleanv || !pGlIsEnabled ||
        !pGlBindFramebuffer || !pGlBindTexture || !pGlUseProgram || !pGlBegin || !pGlEnd ||
        !pGlTexCoord2f || !pGlVertex2f) {
        return;
    }

    GLint prev_read = 0, prev_draw = 0, prev_prog = 0, prev_active = 0x84C0, prev_tex0 = 0;
    GLint prev_vao = 0, prev_vbo = 0, prev_vp[4] = {}, prev_sc[4] = {};
    GLboolean prev_scissor = 0, prev_blend = 0, prev_depth = 0, prev_cull = 0, prev_stencil = 0, prev_alpha = 0;
    GLboolean prev_cmask[4] = {1, 1, 1, 1}, prev_dmask = 1;
    glGetIntegerv(0x8CAA, &prev_read);
    glGetIntegerv(0x8CA6, &prev_draw);
    glGetIntegerv(0x8B8D, &prev_prog);
    glGetIntegerv(0x84E0, &prev_active);
    if (pGlActiveTexture) glActiveTexture(0x84C0);
    glGetIntegerv(0x8069, &prev_tex0);
    if (pGlGetIntegerv) glGetIntegerv(0x85B5, &prev_vao);
    if (pGlGetIntegerv) glGetIntegerv(0x8894, &prev_vbo);
    glGetIntegerv(0x0BA2, prev_vp);
    glGetIntegerv(0x0C10, prev_sc);
    prev_scissor = glIsEnabled(0x0C11);
    prev_blend = glIsEnabled(0x0BE2);
    prev_depth = glIsEnabled(0x0B71);
    prev_cull = glIsEnabled(0x0B44);
    prev_stencil = glIsEnabled(0x0B90);
    prev_alpha = glIsEnabled(0x0BC0);
    glGetBooleanv(0x0C23, prev_cmask);
    glGetBooleanv(0x0B72, &prev_dmask);

    int bw = g_gb.bw, bh = g_gb.bh;

    // 1. Capture the live backbuffer into half-res tex_a.
    glEnable(0x0C11);
    glScissor(0, 0, bw, bh);
    glColorMask(1, 1, 1, 1);
    glBindFramebuffer(0x8CA8, (GLuint)prev_draw);
    glBindFramebuffer(0x8CA9, g_gb.fbo_a);
    glBlitFramebuffer(0, 0, full_w, full_h, 0, 0, bw, bh, 0x4000, 0x2601);

    // 2. Separable Gaussian blur: tex_a -> tex_b (H) -> tex_a (V), twice for a wide radius.
    if (pGlBindVertexArray) glBindVertexArray(0);
    if (pGlBindBuffer) glBindBuffer(0x8892, 0);
    glDisable(0x0BE2);
    glDisable(0x0B71);
    glDisable(0x0B44);
    glDisable(0x0B90);
    glDisable(0x0BC0);
    glDepthMask(0);
    if (pGlPolygonMode) glPolygonMode(0x0408, 0x1B02);
    glViewport(0, 0, bw, bh);

    glUseProgram(g_gb.prog);
    if (g_gb.u_tex >= 0) glUniform1i(g_gb.u_tex, 0);

    const float radius = 12.0f;
    const int iters = 2;
    float eff_r = radius * 0.62f;
    float step = eff_r / 4.2f;
    if (step < 0.35f) step = 0.35f;
    float inv_w = 1.0f / (float)bw;
    float inv_h = 1.0f / (float)bh;
    for (int it = 0; it < iters; it++) {
        float iter_step = (it == 1) ? (step * 1.18f) : step;
        if (g_gb.u_step >= 0) glUniform1f(g_gb.u_step, iter_step);

        glBindFramebuffer(0x8D40, g_gb.fbo_b);
        glBindTexture(0x0DE1, g_gb.tex_a);
        if (g_gb.u_dir >= 0) glUniform2f(g_gb.u_dir, inv_w, 0.0f);
        gb_draw_quad();

        glBindFramebuffer(0x8D40, g_gb.fbo_a);
        glBindTexture(0x0DE1, g_gb.tex_b);
        if (g_gb.u_dir >= 0) glUniform2f(g_gb.u_dir, 0.0f, inv_h);
        gb_draw_quad();
    }

    // 3. Restore the GL state cleanly.
    if (pGlIsProgram && prev_prog && glIsProgram((GLuint)prev_prog)) glUseProgram((GLuint)prev_prog);
    else glUseProgram(0);
    glBindFramebuffer(0x8CA8, (GLuint)prev_read);
    glBindFramebuffer(0x8CA9, (GLuint)prev_draw);
    if (pGlBindVertexArray) glBindVertexArray((GLuint)prev_vao);
    if (pGlBindBuffer) glBindBuffer(0x8892, (GLuint)prev_vbo);
    glViewport(prev_vp[0], prev_vp[1], prev_vp[2], prev_vp[3]);
    glScissor(prev_sc[0], prev_sc[1], prev_sc[2], prev_sc[3]);
    if (!prev_scissor) glDisable(0x0C11);
    if (prev_blend) glEnable(0x0BE2);
    if (prev_depth) glEnable(0x0B71);
    if (prev_cull) glEnable(0x0B44);
    if (prev_stencil) glEnable(0x0B90);
    if (prev_alpha) glEnable(0x0BC0);
    glColorMask(prev_cmask[0], prev_cmask[1], prev_cmask[2], prev_cmask[3]);
    glDepthMask(prev_dmask);
    if (pGlActiveTexture) glActiveTexture(0x84C0);
    glBindTexture(0x0DE1, (GLuint)prev_tex0);
    if (pGlActiveTexture) glActiveTexture((GLenum)prev_active);

    g_gb.frame_ready = true;
}

// Paint the blurred backdrop under the ClickGUI window (screen pass, before the HUD FBO composite).
extern "C" void gui_blur_draw_backdrop(void *ui_ptr) {
    if (!g_gb.frame_ready || g_gb.nvg_img <= 0) return;
    if (!ui_ptr) return;
    if (g_ins.win_w < 1.0f || g_ins.win_h < 1.0f) return;
    GbUi *ui = (GbUi *)ui_ptr;
    void *nvg = ui->ig;
    if (!nvg) return;

    // Match the window's open animation (scale around the centre + upward glide + fade-in).
    const GuiState *gui = g_ins.active_gui;
    float op = gui ? gui->card_open_progress : 1.0f;
    if (op < 0.0f) op = 0.0f;
    if (op > 1.0f) op = 1.0f;
    float inv = 1.0f - op;
    float alpha = 1.0f - inv * inv * inv * inv;
    float open_e = ins_ease_out_cubic(op);

    nvg_Save(nvg);
    nvg_GlobalAlpha(nvg, alpha);
    if (op < 0.999f) {
        float sc = 0.965f + 0.035f * open_e;
        float dy = (1.0f - open_e) * 8.0f;
        float wcx = g_ins.win_x + g_ins.win_w * 0.5f;
        float wcy = g_ins.win_y + g_ins.win_h * 0.5f;
        nvg_Translate(nvg, wcx, wcy + dy);
        nvg_Scale(nvg, sc, sc);
        nvg_Translate(nvg, -wcx, -wcy);
    }

    float sw = ui->width > 1.0f ? ui->width : (float)ui->px_w;
    float sh = ui->height > 1.0f ? ui->height : (float)ui->px_h;
    GbPaint paint = nvg_image_pattern(nvg, 0.0f, 0.0f, sw, sh, 0.0f, g_gb.nvg_img, 1.0f);
    nvg_BeginPath(nvg);
    nvg_RoundedRect(nvg, g_ins.win_x, g_ins.win_y, g_ins.win_w, g_ins.win_h, 5.0f);
    nvg_FillPaint(nvg, paint);
    nvg_Fill(nvg);
    nvg_Restore(nvg);
}

extern "C" void gui_blur_shutdown(void) {
    gb_destroy_fbos();
    if (g_gb.prog && pGlDeleteProgram) glDeleteProgram(g_gb.prog);
    g_gb.prog = 0;
    g_gb.shader_tried = false;
    g_gb.shader_ok = false;
}
