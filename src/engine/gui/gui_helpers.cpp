// GUI: Insomnia-styled color swatch row (with floating tooltip & ColorPicker4 anchor)
// and list editor row.
#include "starline/engine.h"
#include "starline/gui_state.h"
#include "starline/insomnia_ui.h"

extern "C" void select_index(int *out, int i, void *sel) { if (sel) *out = i + 1; }
struct C12 { long long a; int b; };
extern "C" void copy_pair12(C12 *o, const C12 *i) { o->b = i->b; o->a = i->a; }

FN(unsigned long long, libc_strlen, (const char *str));
extern "C" void text_filter_alnum(char *buf, char character) {
    unsigned long long n = libc_strlen(buf);
    if (n > 99) return;
    unsigned char u = (unsigned char)((character & 0xdf) - 0x41);
    asm("" : "+r"(u));
    if (u >= 0x1a) {
        unsigned char d = (unsigned char)(character - 0x30);
        asm("" : "+r"(d));
        unsigned char notdigit = d >= 10;
        asm("" : "+r"(notdigit));
        unsigned char notspace = character != 0x20;
        asm("" : "+r"(notspace));
        if (notdigit & notspace) return;
    }
    buf[n] = character;
}

// ---- Insomnia colour setting row: label left, compact 20x10 rounded swatch right ----
struct R15 { float x, y, w, h; };
struct V15 { float x, y, z, w; };
struct Col15 { float r, g, b; };
struct GW15 { void *ig; double t; };
FN(R15, add_cell, (GuiState *gui, float h));
FN(void, nvg_FillColor, (void *nvg, V15 *c));
FN(void, nvg_StrokeColor, (void *nvg, V15 *c));
FN(void, nvg_StrokeWidth, (void *nvg, float w));
FN(void, nvg_FontSize, (void *nvg, float size));
FN(float, draw_text, (GW15 *window, R15 r, int align, int col, const char *text));
FN(bool, mouse_over_rect_r, (GuiState *gui, R15 r));
FN(unsigned char, clicked_inside_r_frame, (GuiState *gui, R15 r));
FN(void, open_colour_picker_colour_c, (GuiState *gui, const char *label, Col15 *col, const Col15 *c, void *cb));

extern "C" unsigned char draw_color_swatch_row(GuiState *gui, GW15 *window, const char *label, Col15 *col) {
    void *nvg = window->ig;
    R15 r = add_cell(gui, 18.0f);

    // Compact rounded 20x10 swatch on right edge (matches Insomnia Swatch!)
    R15 sw = {r.x + r.w - 20.0f, r.y + ins_floorf((r.h - 10.0f) * 0.5f), 20.0f, 10.0f};
    bool row_hov = mouse_over_rect_r(gui, r);
    bool sw_hov = mouse_over_rect_r(gui, sw);

    nvg_FontSize(nvg, 12.5f);
    InsCol tc = row_hov ? ins_pal::text_active() : ins_pal::text();
    nvg_FillColor(nvg, (V15 *)&tc);
    draw_text(window, R15{r.x, r.y, ins_maxf(10.0f, r.w - 26.0f), r.h}, 0, 0, label);

    InsCol base = {ins_clampf(col->r, 0.0f, 1.0f), ins_clampf(col->g, 0.0f, 1.0f), ins_clampf(col->b, 0.0f, 1.0f), 1.0f};
    InsCol edge = sw_hov ? ins_pal::text_active() : ins_scale_col(base, 0.78f);
    ins_fill_rect(nvg, sw.x, sw.y, sw.w, sw.h, edge, 2.0f);
    ins_vgrad(nvg, sw.x + 1.0f, sw.y + 1.0f, sw.w - 2.0f, sw.h - 2.0f, base, ins_scale_col(base, 0.94f), 1.5f);

    if (sw_hov && !gui->click_capture) {
        ins_queue_color_tooltip(base.r, base.g, base.b, 1.0f, gui->mouse_scene.x, gui->mouse_scene.y - g_ins.active_scroll_y);
    }

    R15 hit = {sw.x - 4.0f, r.y, sw.w + 4.0f, r.h};
    unsigned char clicked = clicked_inside_r_frame(gui, hit);
    if (clicked) {
        ins_combo_close();
        ins_set_picker_anchor(sw.x, sw.y + sw.h + 4.0f);
        Col15 c = *col;
        open_colour_picker_colour_c(gui, label, col, &c, (void *)copy_pair12);
    }
    return clicked;
}

// ---- Insomnia list setting: label above, framed dark list box below with color swatches, delete X, and "click to add" ----
struct ListOps {
    void *ctx;
    unsigned long long (*count)(void *ctx);
    const char *(*name)(void *ctx, unsigned long long i);
    Col15 *(*color)(void *ctx, unsigned long long i);
    void (*add)(void *ctx, const char *name, Col15 *color);
    void (*remove)(void *ctx, unsigned long long i);
};
FN(float, draw_text_sized, (GW15 *window, R15 r, unsigned align, unsigned col, const char *text, const char *end));
FN(void, nvg_BeginPath, (void *nvg));
FN(void, nvg_MoveTo, (void *nvg, float x, float y));
FN(void, nvg_LineTo, (void *nvg, float x, float y));
FN(void, nvg_Stroke, (void *nvg));
FN(void, pick_add_highlight, (void *p, void *, void *key));
FN(void, pick_add_shadow, (void *p, void *key));
FN(void, open_list_popup, (GuiState *gui, void *object, void *other_object, void *c, void *d0, void *d1, void *e));
FN(void, start_timed_popup_drag_payload, (GuiState *gui, void *object, void *other_object, void *c, void *d));
extern "C" const char str_click_to_add[];

extern "C" bool draw_list_editor_row(GuiState *gui, GW15 *window, const char *label, void *title, void *filter, int kind, ListOps *sel, void *items,
                                     void *p9) {
    void *nvg = window->ig;
    unsigned long long n = sel->count(sel->ctx);
    const float row_h = 19.0f;
    const float label_h = 15.0f;
    const float box_h = (float)(n + 1) * row_h + 2.0f;
    R15 r = add_cell(gui, label_h + box_h);

    nvg_FontSize(nvg, 12.5f);
    InsCol lc = ins_pal::text();
    nvg_FillColor(nvg, (V15 *)&lc);
    draw_text(window, R15{r.x, r.y, r.w, 14.0f}, 0, 0, label);

    R15 box = {r.x, r.y + label_h, r.w, box_h};
    ins_fill_rect(nvg, box.x, box.y, box.w, box.h, ins_pal::frame_border(), 1.0f);
    ins_fill_rect(nvg, box.x + 1.0f, box.y + 1.0f, box.w - 2.0f, box.h - 2.0f, ins_pal::popup_bg(), 0.0f);

    bool changed = false;
    if (n) {
        unsigned long long del = ~0ull;
        for (unsigned long long i = 0; i != n; i++) {
            R15 row = {box.x + 1.0f, box.y + 1.0f + (float)i * row_h, box.w - 2.0f, row_h};
            bool rhov = mouse_over_rect_r(gui, row);
            if (rhov) {
                ins_fill_rect(nvg, row.x, row.y, row.w, row.h, ins_pal::item_hover(), 0.0f);
            }

            float tx = row.x + 6.0f;
            if (kind == 1) {
                R15 sw = {row.x + 5.0f, row.y + 4.0f, 16.0f, 10.0f};
                Col15 *col = sel->color(sel->ctx, i);
                InsCol c = {ins_clampf(col->r, 0.0f, 1.0f), ins_clampf(col->g, 0.0f, 1.0f), ins_clampf(col->b, 0.0f, 1.0f), 1.0f};
                ins_fill_rect(nvg, sw.x, sw.y, sw.w, sw.h, ins_scale_col(c, 0.78f), 2.0f);
                ins_fill_rect(nvg, sw.x + 1.0f, sw.y + 1.0f, sw.w - 2.0f, sw.h - 2.0f, c, 1.0f);
                if (clicked_inside_r_frame(gui, sw)) {
                    ins_combo_close();
                    ins_set_picker_anchor(sw.x, sw.y + sw.h + 4.0f);
                    Col15 cc = *col;
                    open_colour_picker_colour_c(gui, sel->name(sel->ctx, i), col, &cc, (void *)copy_pair12);
                    changed = true;
                }
                tx = sw.x + sw.w + 6.0f;
            }

            const char *name = sel->name(sel->ctx, i);
            unsigned long long len = libc_strlen(name);
            if (len >= 0x18) len = 0x18;
            nvg_FontSize(nvg, 12.0f);
            InsCol nc = rhov ? ins_pal::text_active() : ins_pal::text();
            nvg_FillColor(nvg, (V15 *)&nc);
            draw_text_sized(window, R15{tx, row.y, ins_maxf(10.0f, row.w - (tx - row.x) - row_h - 2.0f), row.h}, 0, 0, name, name + len);

            // Remove X on right edge
            R15 xr = {row.x + row.w - row_h, row.y, row_h, row_h};
            bool xhov = mouse_over_rect_r(gui, xr);
            InsCol xc = xhov ? ins_pal::danger_hov() : ins_pal::text_dim();
            nvg_StrokeColor(nvg, (V15 *)&xc);
            nvg_StrokeWidth(nvg, 1.4f);
            float in = 5.5f;
            nvg_BeginPath(nvg);
            nvg_MoveTo(nvg, xr.x + in, xr.y + in);
            nvg_LineTo(nvg, xr.x + xr.w - in, xr.y + xr.h - in);
            nvg_MoveTo(nvg, xr.x + xr.w - in, xr.y + in);
            nvg_LineTo(nvg, xr.x + in, xr.y + xr.h - in);
            nvg_Stroke(nvg);
            if (clicked_inside_r_frame(gui, xr)) del = i;

            // Subtle 1px divider
            ins_fill_rect(nvg, row.x, row.y + row.h - 1.0f, row.w, 1.0f, ins_col(24, 25, 27, 255), 0.0f);
        }
        if (del != ~0ull) {
            sel->remove(sel->ctx, del);
            changed = true;
        }
    }

    // Bottom "click to add" row
    R15 add = {box.x + 1.0f, box.y + 1.0f + (float)n * row_h, box.w - 2.0f, row_h};
    bool ahov = mouse_over_rect_r(gui, add);
    ins_vgrad(nvg, add.x, add.y, add.w, add.h,
              ahov ? ins_pal::frame_top_hov() : ins_pal::frame_top(),
              ahov ? ins_pal::frame_bot_hov() : ins_pal::frame_bottom(), 0.0f);
    nvg_FontSize(nvg, 12.0f);
    InsCol ac = ahov ? ins_pal::text_active() : ins_pal::text_dim();
    nvg_FillColor(nvg, (V15 *)&ac);
    draw_text(window, add, 1, 0, str_click_to_add);
    if (clicked_inside_r_frame(gui, add)) {
        ins_combo_close();
        if (items) open_list_popup(gui, title, sel, filter, (void *)pick_add_highlight, items, p9);
        else start_timed_popup_drag_payload(gui, title, sel, filter, (void *)pick_add_shadow);
        changed = true;
    }
    return changed;
}
