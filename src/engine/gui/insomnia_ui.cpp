// Insomnia.rip ClickGUI shared primitives, state, and floating overlays.
#include "starline/insomnia_ui.h"
#include "starline/gui_preview.h"
#include "starline/win32.h"

extern "C" InsomniaState g_ins = {};

struct GWinLite { void *ig; double t; void *pad10; float w, h, scale; };

FN(void, nvg_Save, (void *nvg));
FN(void, nvg_Restore, (void *nvg));
FN(void, nvg_BeginPath, (void *nvg));
FN(void, nvg_ClosePath, (void *nvg));
FN(void, nvg_MoveTo, (void *nvg, float x, float y));
FN(void, nvg_LineTo, (void *nvg, float x, float y));
FN(void, nvg_Rect, (void *nvg, float x, float y, float w, float h));
FN(void, nvg_RoundedRect, (void *nvg, float x, float y, float w, float h, float r));
FN(void, nvg_Circle, (void *nvg, float x, float y, float r));
FN(void, nvg_FillColor, (void *nvg, InsCol *c));
FN(void, nvg_StrokeColor, (void *nvg, InsCol *c));
FN(void, nvg_StrokeWidth, (void *nvg, float w));
FN(InsPaint, nvg_linear_gradient, (void *nvg, float sx, float sy, float ex, float ey, InsCol i, InsCol o));
FN(InsPaint, nvg_box_gradient, (void *nvg, float x, float y, float w, float h, float r, float f, InsCol i, InsCol o));
FN(void, nvg_FillPaint, (void *nvg, InsPaint p));
FN(void, nvg_GlobalAlpha, (void *nvg, float a));
FN(void, nvg_Fill, (void *nvg));
FN(void, nvg_Stroke, (void *nvg));
FN(void, nvg_FontSize, (void *nvg, float size));
FN(void, nvg_Scissor, (void *nvg, float x, float y, float w, float h));
FN(void, nvg_IntersectScissor, (void *nvg, float x, float y, float w, float h));
FN(int, nvg_create_image_mem, (void *nvg, int flags, unsigned char *data, int ndata));
FN(void, nvg_delete_image, (void *nvg, int image));
FN(float, draw_text, (void *window, InsRect r, unsigned align, unsigned font_slot, const char *text));
FN(bool, popup_is_open, (GuiState *gui));
FN(int, libc_snprintf, (char *buf, unsigned long long n, const char *fmt, ...));
FN(void *, libc_malloc, (unsigned long long n));
FN(void, libc_free, (void *ptr));

extern "C" {
__declspec(dllimport) DWORD WINAPI GetTempPathW(DWORD n, wchar_t *buf);
void Starline_RefreshSessionConfig(void);
const char *Starline_GetSessionAvatarPath(void);

extern unsigned char gui_accent_mode_setting[];
extern unsigned char gui_accent_color2_setting[];
extern unsigned char gui_accent_color3_enable_setting[];
extern unsigned char gui_accent_color3_setting[];
extern unsigned char gui_accent_speed_setting[];
}

extern "C" void ins_shutdown_resources(void *nvg) {
    if (nvg && g_ins.avatar_img > 0) {
        nvg_delete_image(nvg, g_ins.avatar_img);
    }
    __builtin_memset(&g_ins, 0, sizeof(g_ins));
}

static inline unsigned ins_grad_mode(void) {
    unsigned m = *(const unsigned *)(gui_accent_mode_setting + 0x30);
    return m <= 5 ? m : 0;
}

static inline InsCol ins_grad_c2(void) {
    const float *rgb = (const float *)(gui_accent_color2_setting + 8);
    return InsCol{ins_clampf(rgb[0], 0.0f, 1.0f), ins_clampf(rgb[1], 0.0f, 1.0f), ins_clampf(rgb[2], 0.0f, 1.0f), 1.0f};
}

static inline bool ins_grad_use3(void) {
    return (*(const unsigned char *)(gui_accent_color3_enable_setting + 0x18)) == 1;
}

static inline InsCol ins_grad_c3(void) {
    const float *rgb = (const float *)(gui_accent_color3_setting + 8);
    return InsCol{ins_clampf(rgb[0], 0.0f, 1.0f), ins_clampf(rgb[1], 0.0f, 1.0f), ins_clampf(rgb[2], 0.0f, 1.0f), 1.0f};
}

static inline float ins_grad_speed(void) {
    return *(const float *)(gui_accent_speed_setting + 0x30);
}

extern "C" bool ins_accent_is_gradient(void) {
    return ins_grad_mode() != 0;
}

static InsCol ins_eval_grad(float u, InsCol c1, InsCol c2, InsCol c3, bool use3, float speed, double now) {
    u = ins_clampf(u, 0.0f, 1.0f);
    if (speed > 0.01f) {
        double shift = now * (double)speed * 0.35;
        shift -= (double)(long long)shift;
        float ph = u - (float)shift;
        while (ph < 0.0f) ph += 1.0f;
        while (ph >= 1.0f) ph -= 1.0f;
        if (use3) {
            float p3 = ph * 3.0f;
            if (p3 < 1.0f) return ins_lerp_col(c1, c2, p3);
            if (p3 < 2.0f) return ins_lerp_col(c2, c3, p3 - 1.0f);
            return ins_lerp_col(c3, c1, p3 - 2.0f);
        }
        float p2 = (ph < 0.5f) ? (ph * 2.0f) : ((1.0f - ph) * 2.0f);
        return ins_lerp_col(c1, c2, p2);
    }
    if (use3) {
        if (u <= 0.5f) return ins_lerp_col(c1, c2, u * 2.0f);
        return ins_lerp_col(c2, c3, (u - 0.5f) * 2.0f);
    }
    return ins_lerp_col(c1, c2, u);
}

// Evaluate the ClickGUI accent color at logical position (x, y), compensating for any active scroll offset.
extern "C" InsCol ins_accent_at(const GuiState *gui, float x, float y) {
    const GuiState *g = gui ? gui : g_ins.active_gui;
    InsCol c1 = ins_accent(g);
    unsigned mode = ins_grad_mode();
    if (mode == 0) return c1;

    float sy = y - g_ins.active_scroll_y;
    float ww = g_ins.win_w > 1.0f ? g_ins.win_w : 548.0f;
    float wh = g_ins.win_h > 1.0f ? g_ins.win_h : 424.0f;
    float nx = ins_clampf((x - g_ins.win_x) / ww, 0.0f, 1.0f);
    float ny = ins_clampf((sy - g_ins.win_y) / wh, 0.0f, 1.0f);
    float u = 0.0f;
    switch (mode) {
        case 1: u = ny; break;               // Top to Bottom
        case 2: u = 1.0f - ny; break;        // Bottom to Top
        case 3: u = nx; break;               // Left to Right
        case 4: u = 1.0f - nx; break;        // Right to Left
        case 5: u = 0.5f * (nx + ny); break; // Diagonal
        default: u = 0.0f; break;
    }
    return ins_eval_grad(u, c1, ins_grad_c2(), ins_grad_c3(), ins_grad_use3(), ins_grad_speed(), g_ins.active_time);
}

static void ins_fill_grad_rect_raw(void *nvg, float x, float y, float w, float h, float r,
                                   float sx, float sy, float ex, float ey, InsCol ca, InsCol cb) {
    if (w <= 0.0f || h <= 0.0f) return;
    nvg_BeginPath(nvg);
    if (r > 0.0f) nvg_RoundedRect(nvg, x, y, w, h, r);
    else nvg_Rect(nvg, x, y, w, h);
    InsPaint p = nvg_linear_gradient(nvg, sx, sy, ex, ey, ca, cb);
    nvg_FillPaint(nvg, p);
    nvg_Fill(nvg);
}

extern "C" void ins_accent_fill_rect(void *nvg, float x, float y, float w, float h, float r, float bright, float alpha) {
    if (w <= 0.0f || h <= 0.0f) return;
    unsigned mode = ins_grad_mode();
    if (mode == 0) {
        ins_fill_rect(nvg, x, y, w, h, ins_scale_col(ins_accent(g_ins.active_gui), bright, alpha), r);
        return;
    }
    bool horiz = (mode == 3 || mode == 4);
    bool vert  = (mode == 1 || mode == 2);
    bool split_h = (horiz || (mode == 5 && w >= h)) && w > 48.0f && (ins_grad_use3() || ins_grad_speed() > 0.01f);
    bool split_v = (vert  || (mode == 5 && h > w))  && h > 48.0f && (ins_grad_use3() || ins_grad_speed() > 0.01f);
    if (split_h) {
        // Two-half smooth horizontal/diagonal gradient so 3-color & wave sweeps render accurately across wide bars
        float hw = w * 0.5f;
        float my = y + h * 0.5f;
        InsCol c0 = ins_scale_col(ins_accent_at(g_ins.active_gui, x, my), bright, alpha);
        InsCol cm = ins_scale_col(ins_accent_at(g_ins.active_gui, x + hw, my), bright, alpha);
        InsCol c1 = ins_scale_col(ins_accent_at(g_ins.active_gui, x + w, my), bright, alpha);
        nvg_Save(nvg);
        nvg_IntersectScissor(nvg, x, y, hw + 0.5f, h);
        ins_fill_grad_rect_raw(nvg, x, y, w, h, r, x, my, x + hw, my, c0, cm);
        nvg_Restore(nvg);
        nvg_Save(nvg);
        nvg_IntersectScissor(nvg, x + hw, y, w - hw + 0.5f, h);
        ins_fill_grad_rect_raw(nvg, x, y, w, h, r, x + hw, my, x + w, my, cm, c1);
        nvg_Restore(nvg);
        return;
    }
    if (split_v) {
        float hh = h * 0.5f;
        float mx = x + w * 0.5f;
        InsCol c0 = ins_scale_col(ins_accent_at(g_ins.active_gui, mx, y), bright, alpha);
        InsCol cm = ins_scale_col(ins_accent_at(g_ins.active_gui, mx, y + hh), bright, alpha);
        InsCol c1 = ins_scale_col(ins_accent_at(g_ins.active_gui, mx, y + h), bright, alpha);
        nvg_Save(nvg);
        nvg_IntersectScissor(nvg, x, y, w, hh + 0.5f);
        ins_fill_grad_rect_raw(nvg, x, y, w, h, r, mx, y, mx, y + hh, c0, cm);
        nvg_Restore(nvg);
        nvg_Save(nvg);
        nvg_IntersectScissor(nvg, x, y + hh, w, h - hh + 0.5f);
        ins_fill_grad_rect_raw(nvg, x, y, w, h, r, mx, y + hh, mx, y + h, cm, c1);
        nvg_Restore(nvg);
        return;
    }
    float sx = x, sy = y, ex = x + w, ey = y + h;
    if (horiz) { sy = ey = y + h * 0.5f; }
    else if (vert) { sx = ex = x + w * 0.5f; }
    InsCol ca = ins_scale_col(ins_accent_at(g_ins.active_gui, sx, sy), bright, alpha);
    InsCol cb = ins_scale_col(ins_accent_at(g_ins.active_gui, ex, ey), bright, alpha);
    ins_fill_grad_rect_raw(nvg, x, y, w, h, r, sx, sy, ex, ey, ca, cb);
}

// Separator line that adapts to multi-color gradient when enabled, or uses standard Insomnia col::line when static
extern "C" void ins_accent_line(void *nvg, float x, float y, float w, float h, float alpha) {
    if (ins_accent_is_gradient()) {
        ins_accent_fill_rect(nvg, x, y, w, h, 0.0f, 1.0f, alpha);
    } else {
        InsCol c = ins_pal::line();
        c.a *= alpha;
        ins_fill_rect(nvg, x, y, w, h, c, 0.0f);
    }
}

// Slider bar fill with Insomnia vertical depth shading + full multi-color directional accent gradient
extern "C" void ins_accent_slider_bar(void *nvg, float x, float y, float w, float h, bool hovered) {
    if (w <= 0.0f || h <= 0.0f) return;
    if (!ins_accent_is_gradient()) {
        InsCol acc = ins_accent(g_ins.active_gui);
        InsCol ftop = ins_scale_col(acc, hovered ? 0.98f : 0.93f);
        InsCol fbot = ins_scale_col(acc, hovered ? 0.68f : 0.63f);
        ins_vgrad(nvg, x, y, w, h, ftop, fbot, 0.0f);
        return;
    }
    ins_accent_fill_rect(nvg, x, y, w, h, 0.0f, hovered ? 0.98f : 0.94f, 1.0f);
    // Subtle dark bottom shade to preserve Insomnia 3D slider depth
    ins_vgrad(nvg, x, y, w, h, InsCol{0.0f, 0.0f, 0.0f, 0.0f}, InsCol{0.0f, 0.0f, 0.0f, 0.28f}, 0.0f);
}

static bool ins_try_load_avatar_file(void *nvg, const wchar_t *wpath) {
    WIN32_FIND_DATAW fd = {};
    HANDLE hf = FindFirstFileW(wpath, &fd);
    if (hf == INVALID_HANDLE) return false;
    FindClose(hf);

    if (fd.size_lo == 0 || fd.size_lo > (2u * 1024u * 1024u)) return false;
    if (g_ins.avatar_img > 0 &&
        g_ins.avatar_mtime_lo == fd.written.lo &&
        g_ins.avatar_mtime_hi == fd.written.hi &&
        g_ins.avatar_fsize == fd.size_lo) {
        return true; // up to date
    }

    HANDLE f = CreateFileW(wpath, GENERIC_READ, FILE_SHARE_READ | 2u, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (f == INVALID_HANDLE) return false;
    unsigned char *buf = (unsigned char *)libc_malloc(fd.size_lo);
    if (!buf) {
        CloseHandle(f);
        return false;
    }
    DWORD got = 0;
    BOOL ok = ReadFile(f, buf, fd.size_lo, &got, 0);
    CloseHandle(f);
    if (!ok || got < 8) {
        libc_free(buf);
        return false;
    }

    int img = nvg_create_image_mem(nvg, 0, buf, (int)got);
    libc_free(buf);
    if (img <= 0) return false;

    if (g_ins.avatar_img > 0) nvg_delete_image(nvg, g_ins.avatar_img);
    g_ins.avatar_img = img;
    g_ins.avatar_mtime_lo = fd.written.lo;
    g_ins.avatar_mtime_hi = fd.written.hi;
    g_ins.avatar_fsize = fd.size_lo;
    return true;
}

extern "C" int ins_get_avatar_image(void *nvg, double now) {
    if (!nvg) return 0;
    if (g_ins.avatar_last_check > 0.0 && (now - g_ins.avatar_last_check) < 1.5) {
        return g_ins.avatar_img;
    }
    g_ins.avatar_last_check = now;
    Starline_RefreshSessionConfig();

    // 1. Check explicit avatar path from starline_session.ini
    const char *cfg_path = Starline_GetSessionAvatarPath();
    if (cfg_path && cfg_path[0]) {
        wchar_t wpath[320] = {};
        int wn = MultiByteToWideChar(65001 /* CP_UTF8 */, 0, cfg_path, -1, wpath, 319);
        if (wn > 1 && ins_try_load_avatar_file(nvg, wpath)) {
            return g_ins.avatar_img;
        }
    }

    // 2. Fallback to %TEMP%\starline_avatar.png
    wchar_t tmp[320] = {};
    DWORD len = GetTempPathW(280, tmp);
    if (len > 0 && len < 280) {
        const wchar_t nm[] = L"starline_avatar.png";
        for (int i = 0; i <= 18; i++) tmp[len + i] = nm[i];
        ins_try_load_avatar_file(nvg, tmp);
    }
    return g_ins.avatar_img;
}

extern "C" void ins_push_wheel(float delta) { g_ins.wheel_accum += delta; }
extern "C" float ins_consume_wheel() {
    float w = g_ins.wheel_accum;
    g_ins.wheel_accum = 0.0f;
    return w;
}
extern "C" void ins_set_rclick(unsigned char down) { g_ins.rclick_down = down; }
extern "C" bool ins_rclicked_in(GuiState *gui, InsRect r) {
    if (popup_is_open(gui) || g_ins.combo_blocking) return false;
    if (gui->input_mode != 0 && gui->input_mode != 3) return false;
    if (!g_ins.rclick_down || g_ins.rclick_prev) return false;
    return ins_pt_in(gui->mouse_scene.x, gui->mouse_scene.y, r);
}
extern "C" bool ins_combo_is_open() { return g_ins.combo_open; }
extern "C" bool ins_combo_is_blocking() { return g_ins.combo_blocking || ins_irc_any_popup_open(); }
extern "C" void ins_combo_close() {
    g_ins.combo_open = false;
    g_ins.combo_blocking = false;
    g_ins.combo_id = 0;
    g_ins.combo_anim = 0.0f;
}

extern "C" void ins_combo_toggle(void *id, InsRect anchor_scrolled, unsigned count, const char **items, int *sel, bool opt) {
    if (g_ins.combo_open && g_ins.combo_id == id) {
        ins_combo_close();
        return;
    }
    ins_irc_close_popups();
    g_ins.combo_open = true;
    g_ins.combo_id = id;
    g_ins.combo_anchor = InsRect{
        anchor_scrolled.x,
        anchor_scrolled.y - g_ins.active_scroll_y,
        anchor_scrolled.w,
        anchor_scrolled.h
    };
    g_ins.combo_count = count;
    g_ins.combo_items = items;
    g_ins.combo_sel = sel;
    g_ins.combo_opt = opt;
    g_ins.combo_opened_this_frame = true;
    g_ins.combo_anim = 0.0f;
}

extern "C" bool ins_combo_take_changed(void *id) {
    if (g_ins.combo_changed && g_ins.combo_changed_id == id) {
        g_ins.combo_changed = false;
        g_ins.combo_changed_id = 0;
        return true;
    }
    return false;
}

extern "C" void ins_queue_color_tooltip(float r, float g, float b, float a, float mx, float my) {
    g_ins.tooltip_pending = true;
    g_ins.tooltip_r = r;
    g_ins.tooltip_g = g;
    g_ins.tooltip_b = b;
    g_ins.tooltip_a = a;
    g_ins.tooltip_mx = mx;
    g_ins.tooltip_my = my;
}

extern "C" void ins_set_picker_anchor(float sx, float sy) {
    g_ins.picker_has_anchor = true;
    g_ins.picker_x = sx;
    g_ins.picker_y = sy - g_ins.active_scroll_y;
}

extern "C" void ins_rgb_to_hsv(float r, float g, float b, float *h, float *s, float *v) {
    float mx = ins_maxf(r, ins_maxf(g, b));
    float mn = ins_minf(r, ins_minf(g, b));
    float d = mx - mn;
    *v = mx;
    *s = (mx > 1e-6f) ? (d / mx) : 0.0f;
    if (d <= 1e-6f) {
        *h = 0.0f;
        return;
    }
    float hh;
    if (mx == r) hh = (g - b) / d + (g < b ? 6.0f : 0.0f);
    else if (mx == g) hh = (b - r) / d + 2.0f;
    else hh = (r - g) / d + 4.0f;
    *h = hh / 6.0f;
    if (*h < 0.0f) *h += 1.0f;
    if (*h >= 1.0f) *h -= 1.0f;
}

extern "C" void ins_hsv_to_rgb(float h, float s, float v, float *r, float *g, float *b) {
    if (s <= 1e-6f) {
        *r = v; *g = v; *b = v;
        return;
    }
    h = ins_clampf(h, 0.0f, 1.0f);
    float hf = h * 6.0f;
    int sector = (int)hf;
    if (sector >= 6) sector = 0;
    float f = hf - (float)sector;
    float p = v * (1.0f - s);
    float q = v * (1.0f - s * f);
    float t = v * (1.0f - s * (1.0f - f));
    switch (sector) {
    case 0: *r = v; *g = t; *b = p; break;
    case 1: *r = q; *g = v; *b = p; break;
    case 2: *r = p; *g = v; *b = t; break;
    case 3: *r = p; *g = q; *b = v; break;
    case 4: *r = t; *g = p; *b = v; break;
    default: *r = v; *g = p; *b = q; break;
    }
}

extern "C" void ins_drop_shadow(void *nvg, float x, float y, float w, float h, float r, float blur, float alpha) {
    if (w <= 0.0f || h <= 0.0f || alpha <= 0.005f) return;
    InsPaint sp = nvg_box_gradient(nvg, x, y + 3.0f, w, h, r + 2.0f, blur,
                                   InsCol{0.0f, 0.0f, 0.0f, alpha}, InsCol{0.0f, 0.0f, 0.0f, 0.0f});
    nvg_BeginPath(nvg);
    nvg_Rect(nvg, x - blur, y - blur, w + blur * 2.0f, h + blur * 2.0f + 4.0f);
    nvg_FillPaint(nvg, sp);
    nvg_Fill(nvg);
}

extern "C" void ins_fill_rect(void *nvg, float x, float y, float w, float h, InsCol c, float r) {
    if (w <= 0.0f || h <= 0.0f) return;
    nvg_BeginPath(nvg);
    if (r > 0.0f) nvg_RoundedRect(nvg, x, y, w, h, r);
    else nvg_Rect(nvg, x, y, w, h);
    nvg_FillColor(nvg, &c);
    nvg_Fill(nvg);
}

extern "C" void ins_stroke_rect(void *nvg, float x, float y, float w, float h, InsCol c, float width, float r) {
    if (w <= 0.0f || h <= 0.0f) return;
    nvg_BeginPath(nvg);
    if (r > 0.0f) nvg_RoundedRect(nvg, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, r);
    else nvg_Rect(nvg, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f);
    nvg_StrokeColor(nvg, &c);
    nvg_StrokeWidth(nvg, width);
    nvg_Stroke(nvg);
}

extern "C" void ins_vgrad(void *nvg, float x, float y, float w, float h, InsCol top, InsCol bot, float r) {
    if (w <= 0.0f || h <= 0.0f) return;
    nvg_BeginPath(nvg);
    if (r > 0.0f) nvg_RoundedRect(nvg, x, y, w, h, r);
    else nvg_Rect(nvg, x, y, w, h);
    InsPaint p = nvg_linear_gradient(nvg, x, y, x, y + h, top, bot);
    nvg_FillPaint(nvg, p);
    nvg_Fill(nvg);
}

extern "C" void ins_hgrad(void *nvg, float x, float y, float w, float h, InsCol left, InsCol right, float r) {
    if (w <= 0.0f || h <= 0.0f) return;
    nvg_BeginPath(nvg);
    if (r > 0.0f) nvg_RoundedRect(nvg, x, y, w, h, r);
    else nvg_Rect(nvg, x, y, w, h);
    InsPaint p = nvg_linear_gradient(nvg, x, y, x + w, y, left, right);
    nvg_FillPaint(nvg, p);
    nvg_Fill(nvg);
}

// 3 nested rounded fills: outer dark outline, 1px light ring, interior fill.
extern "C" void ins_ring(void *nvg, float x, float y, float w, float h, float r, InsCol outer, InsCol mid, InsCol inner) {
    ins_fill_rect(nvg, x, y, w, h, outer, r);
    ins_fill_rect(nvg, x + 1.0f, y + 1.0f, w - 2.0f, h - 2.0f, mid, r > 1.0f ? r - 1.0f : 0.0f);
    ins_fill_rect(nvg, x + 2.0f, y + 2.0f, w - 4.0f, h - 4.0f, inner, r > 2.0f ? r - 2.0f : 0.0f);
}

// Bordered Insomnia frame with vertical subtle gradient.
extern "C" void ins_frame(void *nvg, float x, float y, float w, float h, bool hovered) {
    ins_fill_rect(nvg, x, y, w, h, ins_pal::frame_border(), 1.0f);
    ins_vgrad(nvg, x + 1.0f, y + 1.0f, w - 2.0f, h - 2.0f,
              hovered ? ins_pal::frame_top_hov() : ins_pal::frame_top(),
              hovered ? ins_pal::frame_bot_hov() : ins_pal::frame_bottom(), 0.0f);
}

// Flat card: 30px rounded corners, 1px hairline border, #151515 title bar with #A7A7A7 text,
// #282828 hairline separator. The whole card is filled with the title colour first and the body is
// repainted below the header clipped to a rectangle, so the outer 30px corners stay round while the
// header strip follows them exactly.
extern "C" void ins_groupbox_frame(void *window, const char *title, float x, float y, float w, float h) {
    void *nvg = ((GWinLite *)window)->ig;
    const float R = 30.0f;
    ins_fill_rect(nvg, x, y, w, h, ins_col(21, 21, 21, 255), R);
    nvg_Save(nvg);
    nvg_Scissor(nvg, x, y + 25.0f, w, h - 25.0f);
    ins_fill_rect(nvg, x, y, w, h, ins_pal::group_dark(), R);
    nvg_Restore(nvg);
    ins_stroke_rect(nvg, x, y, w, h, ins_pal::group_light(), 1.0f, R);
    ins_fill_rect(nvg, x + 1.0f, y + 25.0f, w - 2.0f, 1.0f, ins_pal::divider(), 0.0f);
    nvg_FontSize(nvg, 13.5f);
    InsCol tc = ins_col(167, 167, 167, 255);
    nvg_FillColor(nvg, &tc);
    InsRect tr = {x + 10.0f, y, w - 20.0f, 26.0f};
    draw_text(window, tr, 0, 0, title ? title : "");
}

// Smoothly animated Insomnia 14x14 square checkbox (t in 0..1).
extern "C" void ins_checkbox_box_anim(void *nvg, float x, float y, float t, bool hovered, InsCol accent) {
    t = ins_clampf(t, 0.0f, 1.0f);
    ins_fill_rect(nvg, x, y, 14.0f, 14.0f, ins_pal::frame_border(), 1.0f);
    InsCol off_t = hovered ? ins_col(28, 28, 31, 255) : ins_pal::box_off_top();
    InsCol off_m = hovered ? ins_col(30, 30, 33, 255) : ins_pal::box_off_mid();
    InsCol off_b = hovered ? ins_col(23, 23, 25, 255) : ins_pal::box_off_bot();
    ins_vgrad(nvg, x + 1.0f, y + 1.0f, 12.0f, 6.0f, off_t, off_m, 0.0f);
    ins_vgrad(nvg, x + 1.0f, y + 7.0f, 12.0f, 6.0f, off_m, off_b, 0.0f);

    if (t > 0.01f) {
        float e = ins_ease_out_cubic(t);
        float inset = (1.0f - e) * 3.5f;
        float sz = ins_maxf(2.0f, 12.0f - inset * 2.0f);
        float fx = x + 1.0f + inset;
        float fy = y + 1.0f + inset;
        if (ins_accent_is_gradient()) {
            ins_accent_fill_rect(nvg, fx, fy, sz, sz, (1.0f - e) * 1.5f, hovered ? 1.06f : 1.00f, e);
            ins_vgrad(nvg, fx, fy, sz, sz, InsCol{0.0f, 0.0f, 0.0f, 0.0f}, InsCol{0.0f, 0.0f, 0.0f, 0.14f * e}, 0.0f);
        } else {
            InsCol top = ins_scale_col(accent, hovered ? 1.07f : 1.00f, e);
            InsCol bot = ins_scale_col(accent, hovered ? 0.96f : 0.90f, e);
            ins_vgrad(nvg, fx, fy, sz, sz, top, bot, (1.0f - e) * 1.5f);
        }
        if (e > 0.5f) {
            // Subtle 1px top inner specular highlight
            ins_fill_rect(nvg, fx, fy, sz, 1.0f, InsCol{1.0f, 1.0f, 1.0f, 0.22f * e}, 0.0f);
        }
    }
}

// Insomnia 14x14 square checkbox.
extern "C" void ins_checkbox_box(void *nvg, float x, float y, bool checked, bool hovered, InsCol accent) {
    ins_checkbox_box_anim(nvg, x, y, checked ? 1.0f : 0.0f, hovered, accent);
}

// Crisp 16x16 Insomnia gear button (8-tooth vector gear inside dark framed box).
extern "C" void ins_gear_icon(void *nvg, float x, float y, bool selected, bool hovered, InsCol accent) {
    ins_fill_rect(nvg, x, y, 16.0f, 16.0f, ins_pal::frame_border(), 1.0f);
    InsCol bg = selected ? ins_pal::group_dark() : (hovered ? ins_pal::group_dark() : ins_pal::group_dark());
    ins_fill_rect(nvg, x + 1.0f, y + 1.0f, 14.0f, 14.0f, bg, 0.0f);

    InsCol fg_acc = ins_accent_is_gradient() ? ins_accent_at(g_ins.active_gui, x + 8.0f, y + 8.0f) : accent;
    InsCol fg = selected ? fg_acc : (hovered ? ins_pal::text_hover() : ins_pal::text());
    float cx = x + 8.0f, cy = y + 8.0f;

    // 8 teeth precomputed cos/sin at 45-degree intervals (zero CRT trig calls)
    static const float cs[8] = { 1.0000f, 0.7071f,  0.0000f, -0.7071f, -1.0000f, -0.7071f,  0.0000f,  0.7071f };
    static const float sn[8] = { 0.0000f, 0.7071f,  1.0000f,  0.7071f,  0.0000f, -0.7071f, -1.0000f, -0.7071f };

    nvg_FillColor(nvg, &fg);
    // Draw 8 rounded rectangular teeth radiating from center
    for (int i = 0; i < 8; i++) {
        float dx = cs[i], dy = sn[i];
        float px = -dy, py = dx; // perpendicular
        float r0 = 3.2f, r1 = 6.1f, hw = 1.25f;
        nvg_BeginPath(nvg);
        nvg_MoveTo(nvg, cx + dx * r0 - px * hw, cy + dy * r0 - py * hw);
        nvg_LineTo(nvg, cx + dx * r1 - px * (hw * 0.82f), cy + dy * r1 - py * (hw * 0.82f));
        nvg_LineTo(nvg, cx + dx * r1 + px * (hw * 0.82f), cy + dy * r1 + py * (hw * 0.82f));
        nvg_LineTo(nvg, cx + dx * r0 + px * hw, cy + dy * r0 + py * hw);
        nvg_ClosePath(nvg);
        nvg_Fill(nvg);
    }
    // Outer gear body ring
    nvg_BeginPath(nvg);
    nvg_Circle(nvg, cx, cy, 4.4f);
    nvg_FillColor(nvg, &fg);
    nvg_Fill(nvg);
    // Inner hole punchout
    nvg_BeginPath(nvg);
    nvg_Circle(nvg, cx, cy, 1.95f);
    nvg_FillColor(nvg, &bg);
    nvg_Fill(nvg);
}

// Insomnia 2-stop vertical gradient selection bar (matches ComboBox selected & Config ListEntry).
extern "C" void ins_selected_bar(void *nvg, float x, float y, float w, float h, InsCol accent) {
    ins_fill_rect(nvg, x, y, w, 1.0f, ins_pal::group_light(), 0.0f);
    if (ins_accent_is_gradient()) {
        ins_accent_fill_rect(nvg, x, y + 1.0f, w, h - 2.0f, 0.0f, 0.92f, 1.0f);
        ins_vgrad(nvg, x, y + 1.0f, w, h - 2.0f, InsCol{0.0f, 0.0f, 0.0f, 0.02f}, InsCol{0.0f, 0.0f, 0.0f, 0.36f}, 0.0f);
    } else {
        float hm = ins_floorf((h - 2.0f) * 0.5f);
        if (hm < 1.0f) hm = 1.0f;
        InsCol top = ins_scale_col(accent, 0.94f);
        InsCol mid = ins_scale_col(accent, 0.72f);
        InsCol bot = ins_scale_col(accent, 0.48f);
        ins_vgrad(nvg, x, y + 1.0f, w, hm, top, mid, 0.0f);
        ins_vgrad(nvg, x, y + 1.0f + hm, w, h - 2.0f - hm, mid, bot, 0.0f);
    }
    ins_fill_rect(nvg, x, y + h - 1.0f, w, 1.0f, ins_col(14, 14, 14, 255), 0.0f);
}

extern "C" void ins_scrollbar(void *nvg, float x, float y, float h, float scroll, float scroll_max, float view_h, InsCol accent) {
    if (scroll_max <= 1.0f || h <= 8.0f) return;
    float total = view_h + scroll_max;
    float thumb_h = ins_maxf(20.0f, h * (view_h / total));
    float frac = ins_clampf(scroll / scroll_max, 0.0f, 1.0f);
    float thumb_y = y + (h - thumb_h) * frac;
    ins_fill_rect(nvg, x, y, 2.0f, h, ins_col(24, 24, 26, 180), 1.0f);
    if (ins_accent_is_gradient()) {
        ins_accent_fill_rect(nvg, x, thumb_y, 2.0f, thumb_h, 1.0f, 0.88f, 0.90f);
    } else {
        ins_fill_rect(nvg, x, thumb_y, 2.0f, thumb_h, ins_scale_col(accent, 0.82f, 0.85f), 1.0f);
    }
}

extern "C" void ins_checkerboard(void *nvg, float x, float y, float w, float h, float cell) {
    if (cell < 2.0f) cell = 2.0f;
    nvg_Save(nvg);
    nvg_Scissor(nvg, x, y, w, h);
    InsCol c_light = ins_col(188, 188, 188, 255);
    InsCol c_dark  = ins_col(120, 120, 120, 255);
    ins_fill_rect(nvg, x, y, w, h, c_light, 0.0f);
    int cols = (int)(w / cell) + 2;
    int rows = (int)(h / cell) + 2;
    for (int r = 0; r < rows; r++) {
        for (int c = 0; c < cols; c++) {
            if ((r + c) & 1) {
                ins_fill_rect(nvg, x + c * cell, y + r * cell, cell, cell, c_dark, 0.0f);
            }
        }
    }
    nvg_Restore(nvg);
}

static void draw_tri(void *nvg, float x0, float y0, float x1, float y1, float x2, float y2, InsCol c) {
    nvg_BeginPath(nvg);
    nvg_MoveTo(nvg, x0, y0);
    nvg_LineTo(nvg, x1, y1);
    nvg_LineTo(nvg, x2, y2);
    nvg_ClosePath(nvg);
    nvg_FillColor(nvg, &c);
    nvg_Fill(nvg);
}

// Opposing white-with-black-outline arrows for Hue/Alpha bars (matches Insomnia RenderBarArrows).
extern "C" void ins_bar_arrows(void *nvg, float bar_x, float cy, float bar_w) {
    float hs_y = ins_floorf(bar_w * 0.2f);
    if (hs_y < 2.0f) hs_y = 2.0f;
    float hs_x = hs_y + 1.0f;
    InsCol blk = ins_col(0, 0, 0, 255);
    InsCol wht = ins_col(255, 255, 255, 255);
    // Left arrow pointing right
    float lx = bar_x - 1.0f;
    draw_tri(nvg, lx - 1.0f, cy - hs_y - 1.0f, lx + hs_x + 1.5f, cy, lx - 1.0f, cy + hs_y + 1.0f, blk);
    draw_tri(nvg, lx,        cy - hs_y,        lx + hs_x,        cy, lx,        cy + hs_y,        wht);
    // Right arrow pointing left
    float rx = bar_x + bar_w + 1.0f;
    draw_tri(nvg, rx + 1.0f, cy - hs_y - 1.0f, rx - hs_x - 1.5f, cy, rx + 1.0f, cy + hs_y + 1.0f, blk);
    draw_tri(nvg, rx,        cy - hs_y,        rx - hs_x,        cy, rx,        cy + hs_y,        wht);
}

extern "C" bool ins_button(GuiState *gui, void *window, const char *label, InsRect r, bool danger) {
    void *nvg = ((GWinLite *)window)->ig;
    bool allow = !popup_is_open(gui) && !g_ins.combo_blocking && (gui->input_mode == 0 || gui->input_mode == 3);
    bool hov = allow && ins_pt_in(gui->mouse_scene.x, gui->mouse_scene.y, r);
    bool clicked = false;
    if (hov && gui->click_capture == 1 && gui->click_consumed == 0) {
        gui->click_consumed = 1;
        clicked = true;
    }
    ins_frame(nvg, r.x, r.y, r.w, r.h, hov);
    nvg_FontSize(nvg, 15.0f);
    InsCol tc = danger ? (hov ? ins_pal::danger_hov() : ins_pal::danger())
                       : (hov ? ins_pal::text_hover() : ins_pal::text());
    nvg_FillColor(nvg, &tc);
    draw_text(window, r, 1, 0, label);
    return clicked;
}

extern "C" void ins_render_floating_overlays(GuiState *gui, void *window, float screen_w, float screen_h) {
    void *nvg = ((GWinLite *)window)->ig;
    InsCol accent = ins_accent(gui);

    // 1. Floating ComboBox dropdown panel (drawn on top of all groupboxes!)
    if (g_ins.combo_open && g_ins.combo_items && g_ins.combo_sel && g_ins.combo_count > 0) {
        g_ins.combo_blocking = false; // allow hit testing inside the dropdown itself
        float dt = g_ins.last_dt > 0.001f ? g_ins.last_dt : 0.016f;
        g_ins.combo_anim = ins_clampf(g_ins.combo_anim + dt / 0.13f, 0.0f, 1.0f);
        float anim_e = ins_ease_out_cubic(g_ins.combo_anim);

        float w = g_ins.combo_anchor.w;
        float item_h = 18.0f;
        float item_step = 20.0f;
        float h = 12.0f + (float)g_ins.combo_count * item_step - 2.0f;
        float px = g_ins.combo_anchor.x;
        float py = g_ins.combo_anchor.y + g_ins.combo_anchor.h + 3.0f;
        bool open_above = false;
        if (py + h > screen_h - 6.0f) {
            float above = g_ins.combo_anchor.y - h - 3.0f;
            if (above >= 6.0f) { py = above; open_above = true; }
            else py = screen_h - h - 6.0f;
        }
        if (px + w > screen_w - 6.0f) px = screen_w - w - 6.0f;
        if (px < 6.0f) px = 6.0f;
        py += (open_above ? 5.0f : -5.0f) * (1.0f - anim_e);

        InsRect panel = {px, py, w, h};
        nvg_Save(nvg);
        nvg_GlobalAlpha(nvg, anim_e);
        ins_drop_shadow(nvg, px, py, w, h, 2.0f, 12.0f, 0.55f * anim_e);
        ins_fill_rect(nvg, px, py, w, h, ins_pal::popup_border(), 0.0f);
        ins_fill_rect(nvg, px + 1.0f, py + 1.0f, w - 2.0f, h - 2.0f, ins_pal::popup_bg(), 0.0f);

        float mx = gui->mouse_scene.x;
        float my = gui->mouse_scene.y;
        bool hov_panel = ins_pt_in(mx, my, panel);
        bool fresh_click = (gui->click_capture == 1 && gui->click_consumed == 0);
        int cur = *g_ins.combo_sel;

        nvg_FontSize(nvg, 15.0f);
        for (unsigned i = 0; i < g_ins.combo_count; i++) {
            InsRect ir = {px + 6.0f, py + 6.0f + (float)i * item_step, w - 12.0f, item_h};
            bool hov = ins_pt_in(mx, my, ir);
            bool sel = ((int)i == cur);
            if (sel) {
                ins_selected_bar(nvg, ir.x, ir.y, ir.w, ir.h, accent);
            } else if (hov) {
                ins_fill_rect(nvg, ir.x, ir.y, ir.w, ir.h, ins_pal::item_hover(), 0.0f);
                ins_fill_rect(nvg, ir.x, ir.y, ir.w, 1.0f, ins_pal::item_hover_edge(), 0.0f);
            }
            InsCol sel_acc = ins_accent_at(gui, ir.x + ir.w * 0.5f, ir.y + ir.h * 0.5f);
            InsCol tc = sel ? ins_sel_text_for(sel_acc)
                            : (hov ? ins_pal::text_hover()
                                   : ((g_ins.combo_opt && i == 0) ? ins_pal::text_dim() : ins_pal::text()));
            nvg_FillColor(nvg, &tc);
            InsRect tr = {ir.x + 4.0f, ir.y, ir.w - 8.0f, ir.h};
            draw_text(window, tr, 0, 0, g_ins.combo_items[i]);

            if (hov && fresh_click && !g_ins.combo_opened_this_frame) {
                gui->click_consumed = 1;
                *g_ins.combo_sel = (int)i;
                g_ins.combo_changed = true;
                g_ins.combo_changed_id = g_ins.combo_id;
                ins_combo_close();
                break;
            }
        }
        nvg_Restore(nvg);

        // Click outside panel closes dropdown
        if (g_ins.combo_open && fresh_click && !g_ins.combo_opened_this_frame && !hov_panel) {
            ins_combo_close();
            gui->click_consumed = 1;
        }
        g_ins.combo_opened_this_frame = false;
    }

    // 1.5. Floating IRC Overlays & Visual Model Editor anchored micro-popovers
    ins_irc_render_overlays(gui, window, screen_w, screen_h);
    gui_preview_render_overlay(gui, window, screen_w, screen_h);

    // 2. Floating ColorTooltip (exact Insomnia style: 202x58 dark framed box with checkerboard swatch + hex + RGB + floats)
    if (g_ins.tooltip_pending && !popup_is_open(gui) && !g_ins.combo_open && !ins_irc_any_popup_open()) {
        float tw = 204.0f, th = 58.0f;
        float tx = ins_floorf(g_ins.tooltip_mx) + 18.0f;
        float ty = ins_floorf(g_ins.tooltip_my) + 8.0f;
        if (tx + tw > screen_w - 6.0f) tx = ins_floorf(g_ins.tooltip_mx) - tw - 12.0f;
        if (ty + th > screen_h - 6.0f) ty = screen_h - th - 6.0f;
        if (tx < 6.0f) tx = 6.0f;
        if (ty < 6.0f) ty = 6.0f;

        ins_drop_shadow(nvg, tx, ty, tw, th, 2.0f, 10.0f, 0.45f);
        ins_fill_rect(nvg, tx, ty, tw, th, ins_pal::frame_border(), 0.0f);
        ins_fill_rect(nvg, tx + 1.0f, ty + 1.0f, tw - 2.0f, th - 2.0f, ins_pal::tooltip_bg(), 0.0f);
        ins_stroke_rect(nvg, tx + 1.0f, ty + 1.0f, tw - 2.0f, th - 2.0f, ins_pal::popup_border(), 1.0f, 0.0f);

        float sx = tx + 10.0f, sy = ty + 10.0f, sw = 38.0f, sh = 38.0f;
        ins_checkerboard(nvg, sx, sy, sw, sh, 9.5f);
        ins_fill_rect(nvg, sx, sy, sw, sh, InsCol{g_ins.tooltip_r, g_ins.tooltip_g, g_ins.tooltip_b, g_ins.tooltip_a}, 2.0f);
        ins_stroke_rect(nvg, sx, sy, sw, sh, ins_pal::frame_border(), 1.0f, 2.0f);

        int r8 = (int)(ins_clampf(g_ins.tooltip_r, 0.0f, 1.0f) * 255.0f + 0.5f);
        int g8 = (int)(ins_clampf(g_ins.tooltip_g, 0.0f, 1.0f) * 255.0f + 0.5f);
        int b8 = (int)(ins_clampf(g_ins.tooltip_b, 0.0f, 1.0f) * 255.0f + 0.5f);
        int a8 = (int)(ins_clampf(g_ins.tooltip_a, 0.0f, 1.0f) * 255.0f + 0.5f);

        char l1[32], l2[48], l3[64];
        libc_snprintf(l1, sizeof(l1), "#%02X%02X%02X%02X", r8, g8, b8, a8);
        libc_snprintf(l2, sizeof(l2), "R:%d, G:%d, B:%d, A:%d", r8, g8, b8, a8);
        libc_snprintf(l3, sizeof(l3), "(%.3f, %.3f, %.3f, %.3f)",
                      (double)g_ins.tooltip_r, (double)g_ins.tooltip_g,
                      (double)g_ins.tooltip_b, (double)g_ins.tooltip_a);

        nvg_FontSize(nvg, 13.5f);
        InsCol tc = ins_pal::text();
        nvg_FillColor(nvg, &tc);
        draw_text(window, InsRect{tx + 56.0f, ty + 9.0f,  tw - 62.0f, 13.0f}, 0, 0, l1);
        draw_text(window, InsRect{tx + 56.0f, ty + 22.0f, tw - 62.0f, 13.0f}, 0, 0, l2);
        draw_text(window, InsRect{tx + 56.0f, ty + 35.0f, tw - 62.0f, 13.0f}, 0, 0, l3);
    }
    g_ins.tooltip_pending = false;
}
