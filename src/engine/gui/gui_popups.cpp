// 0x16000: Insomnia-styled popups:
//   1 = text prompt, 2 = Insomnia ColorPicker4 (SV square, 6-stop vertical Hue bar,
//       alpha checkerboard bar, RGBA fields, editable hex field, recent colors),
//   3 = confirm dialog, 4 = searchable list picker.
#include "starline/engine.h"
#include "starline/gui_state.h"
#include "starline/insomnia_ui.h"
#include <stdarg.h>

FN(void, set_popup_open, (void *x, bool b));
extern "C" void close_popup(void *x) { set_popup_open(x, true); }
extern "C" bool popup_is_open(GuiState *gui) { return gui->popup_kind_i != 0; }
extern "C" unsigned char popup_is_animating(GuiState *gui) { return (unsigned char)gui->popup_animating; }

struct Col3 { float r, g, b; };
struct Pick { void *ctx; char padding_08[0x18]; void (*add)(void *ctx, void *key, Col3 *c); };
extern "C" const float one_in_gui_popups, one_in_gui_popups_a;
extern "C" void pick_add_highlight(Pick *p, void *, void *key) {
    if (!key) return;
    void *ctx = p->ctx;
    auto add = p->add;
    alignas(16) Col3 c = {180.0f / 255.0f, 180.0f / 255.0f, 208.0f / 255.0f};
    add(ctx, key, &c);
}
extern "C" void pick_add_shadow(Pick *p, void *key) {
    if (!key) return;
    void *ctx = p->ctx;
    auto add = p->add;
    alignas(16) Col3 c = {180.0f / 255.0f, 180.0f / 255.0f, 208.0f / 255.0f};
    add(ctx, key, &c);
}

FN(unsigned long long, libc_strlen, (const char *str));
extern "C" void numeric_text_filter(char *buf, char character) {
    unsigned long long n = libc_strlen(buf);
    if (n == 100) return;
    unsigned char d = (unsigned char)(character - 0x30);
    unsigned char nd = d >= 10;
    unsigned char e = (unsigned char)(character - 0x2c);
    unsigned char np = e >= 3;
    if (np & nd) return;
    buf[n] = character;
}

struct R16 { long long a, b; };
FN(unsigned char, clicked_inside_r_frame, (void *gui, R16 r));
FN(void, start_dragging_item_b, (void *gui, void *item, void *other_object));
FN(bool, dragged_item_is, (GuiState *gui, void *item));
extern "C" __attribute__((noinline)) bool drag_item(GuiState *gui, void *, R16 *r, void *item, void *b) {
    if (clicked_inside_r_frame(gui, *r)) start_dragging_item_b(gui, item, b);
    return dragged_item_is(gui, b);
}

struct R16d { float x, y, w, h; };
struct V4b { float x, y, z, w; };
FN(float, draw_text, (void *window, R16d r, int a, int b, void *x));
FN(V4b, nvg_rgba_f, (float r, float g, float b, float a));
FN(void, draw_accent_line, (void *window, R16d r, V4b c, float a, float b));
extern "C" const float offset_1_in_gui_popups_b, gui_popup_title_grey_level, gui_popup_title_inset_a;
extern "C" __attribute__((noinline)) void draw_tracked_text(GuiState *gui, void *object, const R16d *rp) {
    R16d r = *rp;
    float f = draw_text(object, *rp, 1, 0, gui->edit_text) + offset_1_in_gui_popups_b;
    InsCol acc = ins_accent_at(gui, f, r.y + r.h * 0.5f);
    R16d n = {f, r.y + 2.0f, r.w, r.h - 4.0f};
    draw_accent_line(object, n, *(V4b *)&acc, gui_popup_title_inset_a, 1.0f);
}

extern "C" const float one_in_gui_popups_c, gui_popup_text_grey_level, gui_popup_title_inset_b;
extern "C" __attribute__((noinline)) void draw_clipped_text(GuiState *gui, void *object, const R16d *rp, int align) {
    float f = draw_text(object, *rp, align, 0, gui->edit_text);
    R16d r = *rp;
    f += one_in_gui_popups_c;
    InsCol acc = ins_accent_at(gui, f, r.y + r.h * 0.5f);
    R16d n = {f, r.y + 2.0f, r.w, r.h - 4.0f};
    draw_accent_line(object, n, *(V4b *)&acc, gui_popup_title_inset_b, 1.0f);
}

FN(double, time_now, ());
FN(int, libc_vsnprintf, (char *buf, unsigned long long n, const char *fmt, va_list ap));
FN(void, end_drag, (void *gui));
extern "C" const char str_are_you_sure[];

extern "C" void start_timed_popup_drag_payload(GuiState *gui, void *object, void *other_object, void *item, void *d) {
    set_popup_open(gui, true);
    double now = time_now();
    gui->popup_kind = 1;
    gui->popup_context = other_object;
    gui->popup_title = object;
    gui->popup_open_time = now;
    __builtin_memset(&gui->popup_opacity, 0, 0x10);
    gui->popup_callback = d;
    gui->popup_list_callback = item;
    __builtin_memset(&gui->popup_rgb.b, 0, 0x60);
    start_dragging_item_b(gui, item, &gui->popup_kind);
}

extern "C" void confirmation_popup_formatted_message(GuiState *gui, void *object, void *other_object, const char *fmt, ...) {
    set_popup_open(gui, true);
    double now = time_now();
    gui->popup_kind = 3;
    gui->popup_context = object;
    gui->popup_title_text = str_are_you_sure;
    gui->popup_open_time = now;
    __builtin_memset(&gui->popup_opacity, 0, 0x10);
    gui->popup_callback = other_object;
    __builtin_memset(gui->popup_message, 0, 0x68);
    va_list ap;
    va_start(ap, fmt);
    libc_vsnprintf(gui->popup_message, 100, fmt, ap);
    va_end(ap);
}

extern "C" void open_list_popup(GuiState *gui, void *object, void *other_object, void *item, void *d0, void *d1, void *e) {
    set_popup_open(gui, true);
    double now = time_now();
    gui->popup_kind = 4;
    gui->popup_context = other_object;
    gui->popup_title = object;
    gui->popup_open_time = now;
    __builtin_memset(&gui->popup_opacity, 0, 0x10);
    gui->popup_callback = item;
    gui->popup_list_callback = d0;
    gui->popup_list_items = d1;
    gui->popup_list_extra = e;
    __builtin_memset(&gui->popup_list_state, 0, 0x50);
    start_dragging_item_b(gui, item, &gui->popup_kind);
    end_drag(gui);
}

struct Col3b { float r, g, b; };
extern "C" unsigned long long gui_popups_recent_colour_ring_position;
extern "C" Col3b recent_colors_ring[8];
struct ListV { unsigned long long n, cap; void *data; };
static inline bool same_col(const Col3b &a, const Col3b &b) {
    return a.r == b.r && a.g == b.g && a.b == b.b;
}

FN(void, libc_free, (void *ptr));
extern "C" __attribute__((noinline)) void set_popup_open(void *gv, bool apply) {
    GuiState *gui = (GuiState *)gv;
    gui->input_mode = 0;
    g_ins.pk_drag = 0;
    switch (gui->popup_kind_u) {
    case 0:
        return;
    case 1:
        if (apply) ((void (*)(void *, void *))gui->popup_callback)(gui->popup_context, 0);
        break;
    case 2: {
        if (apply) {
            Col3b c = *(Col3b *)&gui->popup_rgb;
            ((void (*)(void *, Col3b *))gui->popup_callback)(gui->popup_context, &c);
        }
        Col3b c = *(Col3b *)&gui->popup_rgb;
        unsigned long long p = gui_popups_recent_colour_ring_position;
        for (unsigned j = 0; j < 8; j++)
            if (same_col(c, recent_colors_ring[(p + 8 - j) & 7])) goto out;
        p = p ? p - 1 : 7;
        gui_popups_recent_colour_ring_position = p;
        recent_colors_ring[p] = c;
        break;
    }
    case 3:
        break;
    case 4: {
        if (apply) ((void (*)(void *, void *, void *))gui->popup_list_callback)(gui->popup_context, 0, 0);
        ListV *popup_list_view = ((ListV *)gui->popup_list_view);
        if (popup_list_view) {
            popup_list_view->n = 0;
            popup_list_view->cap = 0;
            libc_free(popup_list_view->data);
            popup_list_view->data = 0;
            libc_free(gui->popup_list_view);
            gui->popup_list_view = 0;
        }
        break;
    }
    }
out:
    gui->popup_kind = 0;
    g_ins.picker_has_anchor = false;
}

extern "C" void open_colour_picker_colour_c(GuiState *gui, void *object, void *other_object, const Col3b *c, void *cb) {
    set_popup_open(gui, true);
    double now = time_now();
    Col3b in = *c;
    float h = 0.0f, s = 0.0f, v = 0.0f;
    ins_rgb_to_hsv(in.r, in.g, in.b, &h, &s, &v);

    gui->popup_kind = 2;
    gui->popup_context = other_object;
    gui->popup_title = object;
    gui->popup_open_time = now;
    __builtin_memset(&gui->popup_opacity, 0, 0x10);
    gui->popup_callback = cb;
    *(Col3b *)&gui->popup_rgb = in;
    gui->popup_hsl.h = h;
    gui->popup_hsl.s = s;
    gui->popup_hsl.l = v;
    __builtin_memset(&gui->popup_list_state, 0, 0x50);

    g_ins.pk_h = h;
    g_ins.pk_s = s;
    g_ins.pk_v = v;
    g_ins.pk_drag = 0;
    g_ins.pk_last_ctx = other_object;
    g_ins.pk_last_open_time = now;
}

struct GW16 { void *ig; double t; void *pad10; float w, h, scale; };
struct Hit { unsigned long long idx; const char *name; };

FN(void, nvg_FillColor, (void *nvg, V4b *c));
FN(void, nvg_StrokeColor, (void *nvg, V4b *c));
FN(void, nvg_StrokeWidth, (void *nvg, float w));
FN(void, nvg_FontSize, (void *nvg, float size));
FN(void, nvg_BeginPath, (void *nvg));
FN(void, nvg_MoveTo, (void *nvg, float x, float y));
FN(void, nvg_LineTo, (void *nvg, float x, float y));
FN(void, nvg_Circle, (void *nvg, float x, float y, float r));
FN(void, nvg_Stroke, (void *nvg));
FN(void, nvg_Fill, (void *nvg));
FN(bool, mouse_over_rect_r, (GuiState *gui, R16d r));
FN(unsigned char, point_in_rect_local, (void *gui, R16d r)) __asm__("clicked_inside_r_frame");
FN(void *, take_dragged_item, (GuiState *gui));
FN(char *, dragged_payload, (GuiState *gui));
FN(void, hex_colour_text_filter, (char *buf, char character));
FN(void *, libc_calloc, (unsigned long long n, unsigned long long size));
FN(unsigned char, vector_grow, (void *vec, unsigned long long elem, unsigned long long n, void *cap));
FN(int, libc_snprintf, (char *buf, unsigned long long n, const char *fmt, ...));

extern "C" const char str_continue[], str_d_more[];
extern "C" char color_hex_string_buffer[];

static inline unsigned char lower16(unsigned char c) {
    return (unsigned char)(c - 'A') < 26 ? (unsigned char)(c | 0x20) : c;
}
static inline unsigned char hexval(signed char c) {
    return (unsigned char)(c + (c >= 'a' ? 0xa9 : 0xd0));
}

// Render exact Insomnia ColorPicker4 floating panel (SV square + vertical 6-stop Hue bar + alpha preview + RGBA/Hex + recent)
static void draw_insomnia_color_picker(GuiState *gui, GW16 *window) {
    void *nvg = window->ig;
    const float pw = 157.0f;
    const float ph = 184.0f; // 162 Insomnia core + 22 recent colors strip

    float ox = g_ins.picker_has_anchor ? g_ins.picker_x : (g_ins.win_x + g_ins.win_w - pw - 16.0f);
    float oy = g_ins.picker_has_anchor ? g_ins.picker_y : (g_ins.win_y + 80.0f);
    if (ox + pw > window->w - 6.0f) ox = window->w - pw - 6.0f;
    if (oy + ph > window->h - 6.0f) oy = window->h - ph - 6.0f;
    if (ox < 6.0f) ox = 6.0f;
    if (oy < 6.0f) oy = 6.0f;
    ox = ins_floorf(ox);
    oy = ins_floorf(oy);

    InsRect panel = {ox, oy, pw, ph};

    // Soft drop shadow + outer 1px black border + popup_picker_bg (14,14,12)
    ins_drop_shadow(nvg, ox, oy, pw, ph, 2.0f, 14.0f, 0.55f);
    ins_fill_rect(nvg, ox, oy, pw, ph, ins_pal::frame_border(), 0.0f);
    ins_fill_rect(nvg, ox + 1.0f, oy + 1.0f, pw - 2.0f, ph - 2.0f, ins_pal::popup_picker_bg(), 0.0f);
    ins_stroke_rect(nvg, ox + 1.0f, oy + 1.0f, pw - 2.0f, ph - 2.0f, ins_pal::popup_border(), 1.0f, 0.0f);

    const float sv_x = ox + 10.0f, sv_y = oy + 10.0f, sv_w = 104.0f, sv_h = 104.0f;
    const float bar_y = oy + 9.0f, bar_h = 105.0f;
    const float hue_x = ox + 118.0f, hue_w = 11.0f;
    const float alp_x = ox + 133.0f, alp_w = 10.0f;

    float mx = gui->mouse_scene.x;
    float my = gui->mouse_scene.y;
    bool fresh_click = (gui->click_capture == 1 && gui->click_consumed == 0);
    if (gui->click_capture == 0) g_ins.pk_drag = 0;

    bool changed = false;

    // 1. SV Square (White -> Pure Hue horizontally, Transparent -> Black vertically)
    float hr = 1.0f, hg = 0.0f, hb = 0.0f;
    ins_hsv_to_rgb(g_ins.pk_h, 1.0f, 1.0f, &hr, &hg, &hb);
    ins_fill_rect(nvg, sv_x - 1.0f, sv_y - 1.0f, sv_w + 2.0f, sv_h + 2.0f, ins_pal::frame_border(), 0.0f);
    ins_hgrad(nvg, sv_x, sv_y, sv_w, sv_h, InsCol{1.0f, 1.0f, 1.0f, 1.0f}, InsCol{hr, hg, hb, 1.0f}, 0.0f);
    ins_vgrad(nvg, sv_x, sv_y, sv_w, sv_h, InsCol{0.0f, 0.0f, 0.0f, 0.0f}, InsCol{0.0f, 0.0f, 0.0f, 1.0f}, 0.0f);

    InsRect sv_r = {sv_x, sv_y, sv_w, sv_h};
    if (fresh_click && ins_pt_in(mx, my, sv_r)) {
        g_ins.pk_drag = 1;
        gui->click_consumed = 1;
        gui->input_mode = 0;
    }
    if (g_ins.pk_drag == 1 && gui->click_capture == 1) {
        g_ins.pk_s = ins_clampf((mx - sv_x) / (sv_w - 1.0f), 0.0f, 1.0f);
        g_ins.pk_v = 1.0f - ins_clampf((my - sv_y) / (sv_h - 1.0f), 0.0f, 1.0f);
        changed = true;
    }

    // SV circular cursor (matching Insomnia ColorPicker4: solid core, grey outer ring, white inner ring)
    float cur_x = sv_x + ins_clampf(ins_floorf(g_ins.pk_s * sv_w) + 0.5f, 2.0f, sv_w - 2.0f);
    float cur_y = sv_y + ins_clampf(ins_floorf((1.0f - g_ins.pk_v) * sv_h) + 0.5f, 2.0f, sv_h - 2.0f);
    InsCol solid = {gui->popup_rgb.r, gui->popup_rgb.g, gui->popup_rgb.b, 1.0f};
    nvg_BeginPath(nvg);
    nvg_Circle(nvg, cur_x, cur_y, 3.6f);
    nvg_FillColor(nvg, (V4b *)&solid);
    nvg_Fill(nvg);
    InsCol ring_grey = ins_col(128, 128, 128, 255);
    nvg_BeginPath(nvg);
    nvg_Circle(nvg, cur_x, cur_y, 4.6f);
    nvg_StrokeColor(nvg, (V4b *)&ring_grey);
    nvg_StrokeWidth(nvg, 1.0f);
    nvg_Stroke(nvg);
    InsCol ring_wht = ins_col(255, 255, 255, 255);
    nvg_BeginPath(nvg);
    nvg_Circle(nvg, cur_x, cur_y, 3.6f);
    nvg_StrokeColor(nvg, (V4b *)&ring_wht);
    nvg_StrokeWidth(nvg, 1.0f);
    nvg_Stroke(nvg);

    // 2. Vertical 6-Segment Hue Rainbow Bar
    static const InsCol hues[7] = {
        {1.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f, 1.0f},
        {0.0f, 1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 1.0f, 1.0f}, {1.0f, 0.0f, 1.0f, 1.0f},
        {1.0f, 0.0f, 0.0f, 1.0f}
    };
    ins_fill_rect(nvg, hue_x - 1.0f, bar_y - 1.0f, hue_w + 2.0f, bar_h + 2.0f, ins_pal::frame_border(), 0.0f);
    float seg_h = bar_h / 6.0f;
    for (int i = 0; i < 6; i++) {
        float y0 = bar_y + (float)i * seg_h;
        ins_vgrad(nvg, hue_x, y0, hue_w, seg_h + 0.5f, hues[i], hues[i + 1], 0.0f);
    }
    InsRect hue_r = {hue_x - 2.0f, bar_y, hue_w + 4.0f, bar_h};
    if (fresh_click && ins_pt_in(mx, my, hue_r)) {
        g_ins.pk_drag = 2;
        gui->click_consumed = 1;
        gui->input_mode = 0;
    }
    if (g_ins.pk_drag == 2 && gui->click_capture == 1) {
        g_ins.pk_h = ins_clampf((my - bar_y) / (bar_h - 1.0f), 0.0f, 0.999f);
        changed = true;
    }
    ins_bar_arrows(nvg, hue_x, ins_floorf(bar_y + g_ins.pk_h * bar_h), hue_w);

    // 3. Vertical Alpha / Preview Checkerboard Bar (matches Insomnia ColorPicker4 silhouette)
    ins_fill_rect(nvg, alp_x - 1.0f, bar_y - 1.0f, alp_w + 2.0f, bar_h + 2.0f, ins_pal::frame_border(), 0.0f);
    ins_checkerboard(nvg, alp_x, bar_y, alp_w, bar_h, 5.0f);
    ins_vgrad(nvg, alp_x, bar_y, alp_w, bar_h, solid, InsCol{solid.r, solid.g, solid.b, 0.0f}, 0.0f);
    ins_bar_arrows(nvg, alp_x, bar_y + 1.0f, alp_w);

    if (changed) {
        ins_hsv_to_rgb(g_ins.pk_h, g_ins.pk_s, g_ins.pk_v, &gui->popup_rgb.r, &gui->popup_rgb.g, &gui->popup_rgb.b);
        Col3b live = *(Col3b *)&gui->popup_rgb;
        ((void (*)(void *, Col3b *))gui->popup_callback)(gui->popup_context, &live);
    }

    // 4. RGBA numeric boxes (R, G, B, 255)
    int c8[4] = {
        (int)(ins_clampf(gui->popup_rgb.r, 0.0f, 1.0f) * 255.0f + 0.5f),
        (int)(ins_clampf(gui->popup_rgb.g, 0.0f, 1.0f) * 255.0f + 0.5f),
        (int)(ins_clampf(gui->popup_rgb.b, 0.0f, 1.0f) * 255.0f + 0.5f),
        255
    };
    nvg_FontSize(nvg, 11.0f);
    InsCol tc = ins_pal::text();
    for (int i = 0; i < 4; i++) {
        float fx = ox + 10.0f + (float)i * 34.0f;
        float fy = oy + 118.0f;
        ins_fill_rect(nvg, fx, fy, 31.0f, 14.0f, ins_pal::frame_border(), 0.0f);
        ins_fill_rect(nvg, fx + 1.0f, fy + 1.0f, 29.0f, 12.0f, ins_pal::field_bg(), 0.0f);
        char nbuf[8];
        libc_snprintf(nbuf, sizeof(nbuf), "%d", c8[i]);
        nvg_FillColor(nvg, (V4b *)&tc);
        draw_text(window, R16d{fx, fy, 31.0f, 14.0f}, 1, 0, nbuf);
    }

    // 5. Editable #RRGGBBFF Hex Field (click to type 6 hex digits + Enter)
    R16d hex_box = {ox + 10.0f, oy + 138.0f, 133.0f, 14.0f};
    bool hex_hov = mouse_over_rect_r(gui, hex_box);
    ins_fill_rect(nvg, hex_box.x, hex_box.y, hex_box.w, hex_box.h, ins_pal::frame_border(), 0.0f);
    ins_fill_rect(nvg, hex_box.x + 1.0f, hex_box.y + 1.0f, hex_box.w - 2.0f, hex_box.h - 2.0f,
                  hex_hov ? ins_col(20, 22, 20, 255) : ins_pal::field_bg(), 0.0f);

    R16 ed;
    __builtin_memcpy(&ed, &hex_box, sizeof(ed));
    R16d hex_txt = {hex_box.x + 4.0f, hex_box.y, hex_box.w - 8.0f, hex_box.h};
    if (drag_item(gui, window, &ed, (void *)hex_colour_text_filter, &gui->popup_callback)) {
        InsCol wc = ins_pal::text_active();
        nvg_FillColor(nvg, (V4b *)&wc);
        draw_text(window, R16d{hex_txt.x, hex_txt.y, 8.0f, hex_txt.h}, 0, 0, (void *)"#");
        R16d edit_r = {hex_txt.x + 8.0f, hex_txt.y, hex_txt.w - 8.0f, hex_txt.h};
        draw_clipped_text(gui, window, &edit_r, 0);
        const char *s = (const char *)take_dragged_item(gui);
        if (s && libc_strlen(s) > 5) {
            gui->popup_rgb.r = (float)(hexval(s[0]) << 4 | hexval(s[1])) / 255.0f;
            gui->popup_rgb.g = (float)(hexval(s[2]) << 4 | hexval(s[3])) / 255.0f;
            gui->popup_rgb.b = (float)(hexval(s[4]) << 4 | hexval(s[5])) / 255.0f;
            ins_rgb_to_hsv(gui->popup_rgb.r, gui->popup_rgb.g, gui->popup_rgb.b, &g_ins.pk_h, &g_ins.pk_s, &g_ins.pk_v);
            Col3b live = *(Col3b *)&gui->popup_rgb;
            ((void (*)(void *, Col3b *))gui->popup_callback)(gui->popup_context, &live);
        }
    } else {
        libc_snprintf(color_hex_string_buffer, 12, "#%02X%02X%02XFF", c8[0], c8[1], c8[2]);
        InsCol hc = hex_hov ? ins_pal::text_active() : ins_pal::text();
        nvg_FillColor(nvg, (V4b *)&hc);
        draw_text(window, hex_txt, 0, 0, color_hex_string_buffer);
    }

    // 6. Recent colors strip (8 crisp 14x14 swatches)
    float rx = ox + 10.0f;
    float ry = oy + 160.0f;
    for (long long i = -8; i; i++) {
        unsigned long long p = gui_popups_recent_colour_ring_position + (unsigned long long)(i + 8);
        unsigned long long idx = p < 8 ? p : gui_popups_recent_colour_ring_position + (unsigned long long)i;
        R16d cell = {rx, ry, 14.0f, 14.0f};
        bool chov = mouse_over_rect_r(gui, cell);
        Col3b *e = &recent_colors_ring[idx];
        ins_fill_rect(nvg, cell.x, cell.y, cell.w, cell.h, chov ? ins_pal::text_active() : ins_pal::frame_border(), 1.0f);
        ins_fill_rect(nvg, cell.x + 1.0f, cell.y + 1.0f, cell.w - 2.0f, cell.h - 2.0f, InsCol{e->r, e->g, e->b, 1.0f}, 0.0f);
        if (point_in_rect_local(gui, cell)) {
            *(Col3b *)&gui->popup_rgb = *e;
            ins_rgb_to_hsv(e->r, e->g, e->b, &g_ins.pk_h, &g_ins.pk_s, &g_ins.pk_v);
            Col3b live = *e;
            ((void (*)(void *, Col3b *))gui->popup_callback)(gui->popup_context, &live);
        }
        rx += 17.0f;
    }

    // Click outside picker panel closes and saves to recent colors
    if (fresh_click && g_ins.pk_drag == 0 && !ins_pt_in(mx, my, panel)) {
        gui->click_consumed = 1;
        set_popup_open(gui, true);
    }
}

extern "C" void close_popup_animated(GuiState *gui, GW16 *window) {
    gui->popup_animating = 1;
    float op = gui->popup_opacity + (float)(window->t - gui->popup_open_time) / 0.2f;
    gui->popup_opacity = op > 1.0f ? 1.0f : op;

    // ColorPicker4 renders as an Insomnia floating panel without dimming the whole UI
    if (gui->popup_kind_i == 2) {
        draw_insomnia_color_picker(gui, window);
        gui->popup_animating = 0;
        gui->popup_open_time = window->t;
        return;
    }

    void *nvg = window->ig;
    InsCol accent = ins_accent(gui);

    // Subtle dim overlay for modal dialogs (text prompt, confirm, searchable list)
    ins_fill_rect(nvg, 0.0f, 0.0f, window->w, window->h, InsCol{0.0f, 0.0f, 0.0f, 0.48f}, 0.0f);

    float dw = (gui->popup_kind_i == 4) ? 360.0f : 300.0f;
    float dh = (gui->popup_kind_i == 4) ? 280.0f : (gui->popup_kind_i == 3 ? 112.0f : 96.0f);
    if (dw > window->w - 20.0f) dw = window->w - 20.0f;
    if (dh > window->h - 20.0f) dh = window->h - 20.0f;
    float dx = ins_floorf((window->w - dw) * 0.5f);
    float dy = ins_floorf((window->h - dh) * 0.5f);
    InsRect dlg = {dx, dy, dw, dh};

    // Insomnia 3-ring rounded modal frame + drop shadow + title header + 1px separator (gradient-aware)
    ins_drop_shadow(nvg, dx, dy, dw, dh, 6.0f, 18.0f, 0.58f);
    ins_ring(nvg, dx, dy, dw, dh, 6.0f, ins_pal::border_dark(), ins_pal::border_light(), ins_pal::window_bg());
    ins_accent_line(nvg, dx + 2.0f, dy + 25.0f, dw - 4.0f, 1.0f, 0.92f);

    nvg_FontSize(nvg, 13.0f);
    InsCol tc = ins_pal::text_group();
    nvg_FillColor(nvg, (V4b *)&tc);
    draw_text(window, R16d{dx + 10.0f, dy + 2.0f, dw - 34.0f, 22.0f}, 0, 0, gui->popup_title);

    // Close X on top-right
    R16d xr = {dx + dw - 24.0f, dy + 3.0f, 20.0f, 20.0f};
    bool xhov = mouse_over_rect_r(gui, xr);
    InsCol xc = xhov ? ins_pal::danger_hov() : ins_pal::text_dim();
    nvg_StrokeColor(nvg, (V4b *)&xc);
    nvg_StrokeWidth(nvg, 1.5f);
    nvg_BeginPath(nvg);
    nvg_MoveTo(nvg, xr.x + 6.0f, xr.y + 6.0f);
    nvg_LineTo(nvg, xr.x + 14.0f, xr.y + 14.0f);
    nvg_MoveTo(nvg, xr.x + 14.0f, xr.y + 6.0f);
    nvg_LineTo(nvg, xr.x + 6.0f, xr.y + 14.0f);
    nvg_Stroke(nvg);
    bool closed = point_in_rect_local(gui, xr) != 0;

    int res = 0; // 0 keep open, 1 cancel, 2 done
    void *key = &gui->popup_kind;
    const float pad = 12.0f;
    const float body_x = dx + pad;
    const float body_y = dy + 34.0f;
    const float body_w = dw - pad * 2.0f;

    switch (gui->popup_kind_i) {
    case 1: { // text prompt
        R16d f = {body_x, body_y + 4.0f, body_w, 22.0f};
        ins_frame(nvg, f.x, f.y, f.w, f.h, true);
        if (!dragged_item_is(gui, key)) {
            res = 1;
            break;
        }
        nvg_FontSize(nvg, 13.0f);
        InsCol wc = ins_pal::text_active();
        nvg_FillColor(nvg, (V4b *)&wc);
        R16d ir = {f.x + 6.0f, f.y, f.w - 12.0f, f.h};
        draw_clipped_text(gui, window, &ir, 0);

        nvg_FontSize(nvg, 11.5f);
        InsCol dc = ins_pal::text_dim();
        nvg_FillColor(nvg, (V4b *)&dc);
        draw_text(window, R16d{body_x, body_y + 32.0f, body_w, 16.0f}, 1, 0, (void *)"press enter to confirm, esc to cancel");

        void *s = take_dragged_item(gui);
        if (s) {
            ((void (*)(void *, void *))gui->popup_callback)(gui->popup_context, s);
            res = 2;
        }
        break;
    }
    case 3: { // confirm dialog
        nvg_FontSize(nvg, 13.0f);
        InsCol mc = ins_pal::text();
        nvg_FillColor(nvg, (V4b *)&mc);
        draw_text(window, R16d{body_x, body_y + 2.0f, body_w, 24.0f}, 1, 0, gui->popup_message);

        float bw = ins_floorf((body_w - 8.0f) * 0.5f);
        R16d b_cancel = {body_x, dy + dh - 32.0f, bw, 20.0f};
        R16d b_ok     = {body_x + bw + 8.0f, dy + dh - 32.0f, body_w - bw - 8.0f, 20.0f};

        bool chov = mouse_over_rect_r(gui, b_cancel);
        ins_frame(nvg, b_cancel.x, b_cancel.y, b_cancel.w, b_cancel.h, chov);
        InsCol ctc = chov ? ins_pal::text_active() : ins_pal::text();
        nvg_FillColor(nvg, (V4b *)&ctc);
        draw_text(window, b_cancel, 1, 0, (void *)"cancel");
        if (point_in_rect_local(gui, b_cancel)) res = 1;

        bool ohov = mouse_over_rect_r(gui, b_ok);
        ins_frame(nvg, b_ok.x, b_ok.y, b_ok.w, b_ok.h, ohov);
        ins_fill_rect(nvg, b_ok.x + 1.0f, b_ok.y + b_ok.h - 2.0f, b_ok.w - 2.0f, 1.0f, ins_pal::danger(), 0.0f);
        InsCol otc = ohov ? ins_pal::danger_hov() : ins_pal::danger();
        nvg_FillColor(nvg, (V4b *)&otc);
        draw_text(window, b_ok, 1, 0, (void *)str_continue);
        if (point_in_rect_local(gui, b_ok)) {
            ((void (*)(void *))gui->popup_callback)(gui->popup_context);
            res = 2;
        }
        break;
    }
    case 4: { // searchable list picker
        R16d f = {body_x, body_y, body_w, 20.0f};
        ins_frame(nvg, f.x, f.y, f.w, f.h, true);
        if (!dragged_item_is(gui, key)) {
            res = 1;
            break;
        }
        nvg_FontSize(nvg, 12.5f);
        InsCol wc = ins_pal::text_active();
        nvg_FillColor(nvg, (V4b *)&wc);
        R16d ir = {f.x + 6.0f, f.y, f.w - 12.0f, f.h};
        draw_clipped_text(gui, window, &ir, 0);

        const char *q = dragged_payload(gui);
        double now = window->t;
        if (!(0.15 > now - gui->popup_list_state)) {
            ListV *popup_list_view = ((ListV *)gui->popup_list_view);
            if (!popup_list_view) {
                popup_list_view = (ListV *)libc_calloc(1, 0x18);
                gui->popup_list_view = popup_list_view;
            }
            if (popup_list_view) {
                popup_list_view->n = 0;
                popup_list_view->cap = 0;
                libc_free(popup_list_view->data);
                popup_list_view->data = 0;
                gui->popup_list_count = 0;
                for (unsigned long long k = 0; k < gui->popup_list_extra_u; k++) {
                    const char *it = (((const char **)gui->popup_list_items))[k];
                    unsigned long long il = libc_strlen(it), ql = libc_strlen(q);
                    if (il < ql) continue;
                    if (ql) {
                        for (unsigned long long st = 0;; st++) {
                            unsigned long long p = 0;
                            while (lower16(it[st + p]) == lower16(q[p]))
                                if (++p == ql) goto match;
                            if (st + 1 > il - ql) goto next;
                        }
                    }
                match:
                    if (popup_list_view->n >= 20) {
                        (gui->popup_list_count)++;
                        continue;
                    }
                    if (!vector_grow(&popup_list_view->data, 0x10, popup_list_view->n, &popup_list_view->cap)) continue;
                    Hit *h = &((Hit *)popup_list_view->data)[popup_list_view->n];
                    h->idx = k;
                    h->name = it;
                    popup_list_view->n++;
                next:;
                }
                gui->popup_list_state = now;
            }
        }

        ListV *lv = (ListV *)gui->popup_list_view;
        float list_y = body_y + 26.0f;
        float list_h = (dy + dh - 10.0f) - list_y;
        ins_fill_rect(nvg, body_x, list_y, body_w, list_h, ins_pal::popup_bg(), 1.0f);
        ins_stroke_rect(nvg, body_x, list_y, body_w, list_h, ins_pal::popup_border(), 1.0f, 1.0f);

        if (lv && lv->n > 0) {
            nvg_FontSize(nvg, 12.0f);
            const char *chosen = 0;
            unsigned long long cidx = 0;
            float cw = ins_floorf((body_w - 10.0f) * 0.5f);
            float rh = 19.0f;
            for (unsigned long long i = 0; i < lv->n; i++) {
                float cx2 = body_x + 4.0f + ((i & 1) ? (cw + 2.0f) : 0.0f);
                float cy2 = list_y + 4.0f + (float)(i >> 1) * rh;
                if (cy2 + rh > list_y + list_h - 18.0f) break;
                R16d cell = {cx2, cy2, cw, rh - 1.0f};
                bool hov = mouse_over_rect_r(gui, cell);
                if (hov) {
                    ins_fill_rect(nvg, cell.x, cell.y, cell.w, cell.h, ins_pal::item_hover(), 0.0f);
                    ins_fill_rect(nvg, cell.x, cell.y, cell.w, 1.0f, ins_pal::item_hover_edge(), 0.0f);
                }
                Hit *h = &((Hit *)lv->data)[i];
                InsCol ic = hov ? accent : ins_pal::text();
                nvg_FillColor(nvg, (V4b *)&ic);
                draw_text(window, R16d{cell.x + 5.0f, cell.y, cell.w - 8.0f, cell.h}, 0, 0, (void *)h->name);
                if (point_in_rect_local(gui, cell)) {
                    chosen = h->name;
                    cidx = h->idx;
                }
            }
            if (gui->popup_list_count) {
                char mbuf[24];
                libc_snprintf(mbuf, sizeof(mbuf), str_d_more, gui->popup_list_count < 9999 ? (int)gui->popup_list_count : 9999);
                InsCol mc = ins_pal::text_dim();
                nvg_FillColor(nvg, (V4b *)&mc);
                draw_text(window, R16d{body_x + 6.0f, list_y + list_h - 18.0f, body_w - 12.0f, 16.0f}, 0, 0, mbuf);
            }
            if (chosen) {
                ((void (*)(void *, unsigned long long, const char *))gui->popup_list_callback)(gui->popup_context, cidx, chosen);
                res = 2;
            }
        }
        break;
    }
    }

    // Click outside modal dialog cancels it
    if (res == 0 && !closed && gui->click_capture == 1 && gui->click_consumed == 0 &&
        !ins_pt_in(gui->mouse_scene.x, gui->mouse_scene.y, dlg)) {
        gui->click_consumed = 1;
        closed = true;
    }

    gui->popup_animating = 0;
    gui->popup_open_time = window->t;
    if (res) set_popup_open(gui, res == 1);
    else if (closed) set_popup_open(gui, true);
}

// ---- Insomnia-styled selectable button helper (retained for ABI completeness) ----
extern "C" bool draw_icon_button(GuiState *gui, GW16 *window, const char *text, bool selectable, const R16d *rect) {
    void *nvg = window->ig;
    bool hov = selectable && mouse_over_rect_r(gui, *rect);
    bool clicked = selectable ? (point_in_rect_local(gui, *rect) != 0) : false;
    ins_frame(nvg, rect->x, rect->y, rect->w, rect->h, hov);
    InsCol fg = selectable ? (hov ? ins_pal::text_active() : ins_pal::text()) : ins_pal::text_dim();
    nvg_FillColor(nvg, (V4b *)&fg);
    nvg_FontSize(nvg, 12.5f);
    draw_text(window, *rect, 1, 0, (void *)text);
    return clicked;
}
