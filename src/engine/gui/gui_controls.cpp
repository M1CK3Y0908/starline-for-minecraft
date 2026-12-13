// GUI: Insomnia-styled controls - sliders, dual-range sliders, and floating ComboBox dropdowns.
#include "starline/engine.h"
#include "starline/gui_state.h"
#include "starline/insomnia_ui.h"

FN(void *, libc_memcpy, (void *dest, const void *src, unsigned long long n));
FN(unsigned long long, libc_strlen, (const char *str));
extern "C" void set_slider_text(char *o, void *, const char *src, int a, int b) {
    o[0x268] = 1;
    unsigned long long n = libc_strlen(src);
    if (n > 0x65) n = 0x65;
    libc_memcpy(o + 0x26a, src, n);
    o[0x26a + n] = 0;
    float *f = (float *)(o + 0x2d0);
    f[0] = (float)a;
    f[1] = (float)b;
}

// ---- slider track input: drag along track or Ctrl+click to type, rounded to step, clamped ----
struct R16g { float x, y, w, h; };
FN(unsigned char, clicked_inside_r_frame, (GuiState *gui, R16g r));
FN(void, start_dragging_item_b, (GuiState *gui, void *item, void *other_object));
FN(bool, dragged_item_is, (GuiState *gui, void *item));
FN(const char *, take_dragged_item, (GuiState *gui));
FN(void, numeric_text_filter, (char *buf, char character));
FN(float, libc_roundf, (float x));
extern "C" const float tenth_b;
extern "C" const double factor_0_1_in_gui_controls;

extern "C" unsigned char draw_slider_track(GuiState *gui, const R16g *track, const R16g *hit, float lo, float hi, float step,
                                           float scale, unsigned char *active, float *val) {
    if (clicked_inside_r_frame(gui, *hit)) {
        *active = 1;
        if (gui->numeric_drag_enabled == 1) start_dragging_item_b(gui, (void *)numeric_text_filter, val);
    } else if (gui->click_capture == 0 && !dragged_item_is(gui, val)) {
        *active = 0;
    }
    unsigned char a = *active;
    if (a != 1) return a;
    float v;
    if (dragged_item_is(gui, val)) {
        const char *s = take_dragged_item(gui);
        if (!s) return a;
        int neg = *s == '-';
        const char *p = s + neg;
        int sign = -neg | 1;
        int ip = 0;
        char c = *p;
        while ((unsigned)(c - '0') <= 9) {
            ip = ip * 10 + (c - '0');
            c = *++p;
        }
        if ((unsigned char)(c | 2) == '.') {
            float f = 0.0f;
            float m = tenth_b;
            ++p;
            for (int d; (unsigned)(d = *p - '0') < 10; p++) {
                f += (float)d * m;
                m = (float)((double)m * factor_0_1_in_gui_controls);
            }
            v = ((float)ip + f) * (float)sign;
        } else {
            v = (float)(ip * sign);
        }
        if (scale != 0.0f) v /= scale;
    } else {
        float t = (gui->mouse_scene.x - track->x) / track->w;
        v = (hi - lo) * t + lo;
    }
    if (step != 0.0f) v = libc_roundf(v / step) * step;
    *val = v;
    if (lo >= v) *val = lo;
    else if (!(v < hi)) *val = hi;
    return a;
}

// ---- Insomnia dual-range slider: label above, framed bar with fill between vlo..vhi + centered range value ----
struct V4g { float x, y, z, w; };
struct GW14 { void *ig; double t; };
struct RAnim { unsigned char low_knob_active, high_knob_active; char padding_02[2]; float p0, p1; int padding_0c; double last; };
FN(R16g, add_cell, (GuiState *gui, float h));
FN(void, nvg_FillColor, (void *nvg, V4g *c));
FN(void, nvg_FontSize, (void *nvg, float size));
FN(float, draw_text, (GW14 *window, R16g r, int align, int col, const char *text));
FN(bool, mouse_over_rect_r, (GuiState *gui, R16g r));
FN(float, limit_rotation_delta, (float lo, float hi, float x));
FN(float, lerp_clamped_float, (float a, float b, float t));
FN(float, lerp_unclamped_float, (float a, float b, float t));
FN(unsigned char, draw_slider_track_local, (GuiState *gui, R16g track, R16g hit, float lo, float hi, float step, float scale,
                                            unsigned char *active, float *val)) __asm__("draw_slider_track");
FN(int, libc_snprintf, (char *buf, unsigned long long n, const char *fmt, ...));
extern "C" const char fmt_float_2dp[], fmt_float_2dp_float_2dp[];
extern "C" char value_label_buffer[], range_label_buffer[];

extern "C" bool draw_range_slider_row(GuiState *gui, GW14 *window, const char *label, const char *fmt, const char *rfmt, RAnim *an, float lo,
                                      float hi, float step, float scale, float *vlo, float *vhi) {
    (void)fmt;
    void *nvg = window->ig;
    R16g r = add_cell(gui, 28.0f);

    // Label on top
    nvg_FontSize(nvg, 12.5f);
    InsCol lc = ins_pal::text();
    nvg_FillColor(nvg, (V4g *)&lc);
    draw_text(window, R16g{r.x, r.y, r.w, 14.0f}, 0, 0, label);

    // Framed track below
    R16g track = {r.x, r.y + 16.0f, r.w, 10.0f};
    R16g hit_all = {r.x, r.y + 13.0f, r.w, 16.0f};
    bool hov = mouse_over_rect_r(gui, hit_all) || an->low_knob_active || an->high_knob_active;

    float range = hi - lo;
    float t0 = (range > 1e-6f || range < -1e-6f) ? limit_rotation_delta(0.0f, 1.0f, (*vlo - lo) / range) : 0.0f;
    float t1 = (range > 1e-6f || range < -1e-6f) ? limit_rotation_delta(0.0f, 1.0f, (*vhi - lo) / range) : 1.0f;
    float dt = (float)(window->t - an->last);
    if (dt < 0.0f || dt > 0.2f) dt = 0.016f;
    an->p0 = lerp_clamped_float(an->p0, t0, dt / 0.06f);
    an->p1 = lerp_clamped_float(an->p1, t1, dt / 0.06f);
    an->last = window->t;

    ins_fill_rect(nvg, track.x, track.y, track.w, track.h, ins_pal::frame_border(), 1.0f);
    ins_vgrad(nvg, track.x + 1.0f, track.y + 1.0f, track.w - 2.0f, track.h - 2.0f,
              hov ? ins_col(28, 28, 30, 255) : ins_col(24, 24, 24, 255),
              hov ? ins_col(18, 18, 20, 255) : ins_col(16, 16, 16, 255), 0.0f);

    float ix0 = track.x + 1.0f;
    float iw = track.w - 2.0f;
    float a = lerp_unclamped_float(ix0, ix0 + iw, an->p0);
    float b = lerp_unclamped_float(ix0, ix0 + iw, an->p1);
    float fw = ins_maxf(2.0f, b - a);
    ins_accent_slider_bar(nvg, a, track.y + 1.0f, fw, track.h - 2.0f, hov);

    // Split hit zone at midpoint between a and b so each handle grabs cleanly
    float mid = ins_floorf((a + b) * 0.5f);
    R16g hl = {track.x - 4.0f, hit_all.y, ins_maxf(8.0f, mid - (track.x - 4.0f)), hit_all.h};
    R16g hh = {mid, hit_all.y, ins_maxf(8.0f, (track.x + track.w + 4.0f) - mid), hit_all.h};

    bool changed = false;
    if (draw_slider_track_local(gui, track, hl, lo, hi, step, scale, &an->low_knob_active, vlo)) {
        if (*vlo > *vhi) *vhi = *vlo;
        changed = true;
    } else if (draw_slider_track_local(gui, track, hh, lo, hi, step, scale, &an->high_knob_active, vhi)) {
        if (*vlo > *vhi) *vlo = *vhi;
        changed = true;
    }

    const char *text;
    bool typing = dragged_item_is(gui, vlo) || dragged_item_is(gui, vhi);
    if (typing) {
        libc_snprintf(range_label_buffer, 0x40, "%s_", gui->edit_text);
        text = range_label_buffer;
    } else {
        float l = *vlo, h = *vhi;
        float ls = scale == 0.0f ? l : scale * l;
        float hs = scale == 0.0f ? h : scale * h;
        libc_snprintf(range_label_buffer, 0x40, rfmt ? rfmt : fmt_float_2dp_float_2dp, (double)ls, (double)hs);
        text = range_label_buffer;
    }

    nvg_FontSize(nvg, 11.5f);
    R16g tr = {track.x, track.y - 2.0f, track.w, track.h + 3.0f};
    InsCol sh = ins_col(0, 0, 0, 220);
    nvg_FillColor(nvg, (V4g *)&sh);
    draw_text(window, R16g{tr.x + 1.0f, tr.y + 1.0f, tr.w, tr.h}, 1, 0, text);
    InsCol vc = (typing || hov) ? ins_pal::text_active() : ins_pal::text();
    nvg_FillColor(nvg, (V4g *)&vc);
    draw_text(window, tr, 1, 0, text);
    return changed;
}

// ---- Insomnia ComboBox: label above, dark bordered frame below, floating dropdown overlay (< 6 items)
// or searchable Insomnia popup (>= 6 items). ----
struct DDrop { char padding_00[8]; double last; float h; unsigned char open; };
FN(void, nvg_StrokeColor, (void *nvg, V4g *c));
FN(void, nvg_StrokeWidth, (void *nvg, float w));
FN(void, nvg_BeginPath, (void *nvg));
FN(void, nvg_MoveTo, (void *nvg, float x, float y));
FN(void, nvg_LineTo, (void *nvg, float x, float y));
FN(void, nvg_Stroke, (void *nvg));
FN(void, open_list_popup, (GuiState *gui, const char *title, void *sel, void *filter, void *pick, void *items, unsigned long long n));
FN(void, text_filter_alnum, (char *buf, char character));
FN(void, select_index, (int *out, int i, void *sel));
extern "C" const char str_select_item[];

extern "C" unsigned char draw_dropdown_row(GuiState *gui, GW14 *window, const char *label, DDrop *dd, unsigned n, const char **items,
                                           int *sel, bool opt) {
    void *nvg = window->ig;
    dd->last = window->t;
    dd->h = 34.0f;
    dd->open = 0;

    R16g r = add_cell(gui, 34.0f);

    // Label line above
    nvg_FontSize(nvg, 12.5f);
    InsCol lc = ins_pal::text();
    nvg_FillColor(nvg, (V4g *)&lc);
    draw_text(window, R16g{r.x, r.y, r.w, 14.0f}, 0, 0, label);

    // ComboBox bordered frame below
    R16g box = {r.x, r.y + 15.0f, r.w, 17.0f};
    bool is_open = (g_ins.combo_open && g_ins.combo_id == (void *)dd);
    bool hov = mouse_over_rect_r(gui, box) || is_open;
    ins_frame(nvg, box.x, box.y, box.w, box.h, hov);
    if (is_open) {
        ins_stroke_rect(nvg, box.x, box.y, box.w, box.h, ins_pal::popup_border(), 1.0f, 1.0f);
    }

    int s = *sel;
    bool small = (n <= 8);
    bool cleared = false;

    // Clear X button for optional large dropdowns (index 0 = none)
    float text_right_pad = 16.0f;
    if (opt && !small && s != 0) {
        R16g xr = {box.x + box.w - box.h, box.y, box.h, box.h};
        bool xhov = mouse_over_rect_r(gui, xr);
        InsCol xc = xhov ? ins_pal::danger_hov() : ins_pal::text_dim();
        nvg_StrokeColor(nvg, (V4g *)&xc);
        nvg_StrokeWidth(nvg, 1.4f);
        float in = 5.0f;
        nvg_BeginPath(nvg);
        nvg_MoveTo(nvg, xr.x + in, xr.y + in);
        nvg_LineTo(nvg, xr.x + xr.w - in, xr.y + xr.h - in);
        nvg_MoveTo(nvg, xr.x + xr.w - in, xr.y + in);
        nvg_LineTo(nvg, xr.x + in, xr.y + xr.h - in);
        nvg_Stroke(nvg);
        if (clicked_inside_r_frame(gui, xr)) {
            *sel = 0;
            s = 0;
            cleared = true;
        }
        hov = hov && !xhov;
        text_right_pad = box.h + 4.0f;
    } else {
        // Subtle small down/up chevron on right side
        float cx = box.x + box.w - 9.0f;
        float cy = box.y + box.h * 0.5f;
        InsCol ac = hov ? ins_pal::text_active() : ins_pal::text_dim();
        nvg_StrokeColor(nvg, (V4g *)&ac);
        nvg_StrokeWidth(nvg, 1.2f);
        nvg_BeginPath(nvg);
        if (is_open) {
            nvg_MoveTo(nvg, cx - 3.0f, cy + 1.5f);
            nvg_LineTo(nvg, cx,        cy - 1.5f);
            nvg_LineTo(nvg, cx + 3.0f, cy + 1.5f);
        } else {
            nvg_MoveTo(nvg, cx - 3.0f, cy - 1.5f);
            nvg_LineTo(nvg, cx,        cy + 1.5f);
            nvg_LineTo(nvg, cx + 3.0f, cy - 1.5f);
        }
        nvg_Stroke(nvg);
    }

    if (!n) return cleared ? 1 : 0;
    if ((unsigned)s >= n) s = 0;

    nvg_FontSize(nvg, 12.5f);
    InsCol tc = (opt && s == 0) ? (hov ? ins_pal::text() : ins_pal::text_dim())
                                : (hov ? ins_pal::text_active() : ins_pal::text());
    nvg_FillColor(nvg, (V4g *)&tc);
    draw_text(window, R16g{box.x + 7.0f, box.y, ins_maxf(10.0f, box.w - text_right_pad - 7.0f), box.h}, 0, 0, items[(unsigned)s]);

    if (!cleared && clicked_inside_r_frame(gui, box)) {
        if (n > 8) {
            ins_combo_close();
            open_list_popup(gui, str_select_item, sel, (void *)text_filter_alnum, (void *)select_index, items + 1, n - 1);
        } else {
            ins_combo_toggle(dd, InsRect{box.x, box.y, box.w, box.h}, n, items, sel, opt);
        }
    }

    return (cleared || ins_combo_take_changed(dd)) ? 1 : 0;
}
