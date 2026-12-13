// GUI: Insomnia-style 2-column category layout (left module list + right settings groupbox)
// and open/close animation.
#include "starline/engine.h"
#include "starline/gui_state.h"
#include "starline/insomnia_ui.h"
#include "starline/gui_preview.h"

FN(void, close_popup, (void *x));
extern "C" void close_popup_now(void *x) {
    ins_combo_close();
    close_popup(x);
}
extern "C" void reset_drag_state(GuiState *gui) {
    gui->input_mode = 0;
    gui->click_capture = 0;
    g_ins.dragging = false;
    g_ins.pk_drag = 0;
    ins_combo_close();
}

struct R16f { float x, y, w, h; };
struct V4f { float x, y, z, w; };
FN(float, libc_powf, (float x, float y));
FN(void, nvg_Save, (void *nvg));
FN(void, nvg_Restore, (void *nvg));
FN(void, nvg_GlobalAlpha, (void *nvg, float alpha));
FN(V4f, nvg_rgba_f, (float r, float g, float b, float a));
FN(void, nvg_FillColor, (void *nvg, V4f *c));
FN(R16f, make_rect, (float x, float y, float w, float h));
FN(void, draw_rect_filled, (void *window, R16f *r));
FN(void, nvg_Translate, (void *nvg, float a, float b));
FN(void, nvg_Scissor, (void *nvg, float x, float y, float w, float h));
FN(void, nvg_FontSize, (void *nvg, float size));
FN(float, nvg_text_bounds, (void *nvg, float x, float y, const char *text, const char *end, const float *bounds));
FN(float, draw_text, (void *window, R16f r, int align, int col, const char *text));
FN(void, set_draw_color, (void *window, unsigned col));
FN(bool, mouse_over_rect_r, (GuiState *gui, const R16f *r));
FN(unsigned char, clicked_inside_r_frame, (GuiState *gui, R16f r));
FN(bool, drag_owner_is, (GuiState *gui, void *object));
FN(void, begin_drag, (GuiState *gui, void *object, void *other_object));
FN(const char *, mouse_button_name, (int key));
FN(void, queue_module_toggle, (void *module_manager, void *module, unsigned char enabled));
FN(void, set_profile_dirty, (unsigned char v));
FN(void, mod_overlay_refresh_visibility, (void *mgr));
FN(void, reset_layout_columns, (GuiState *gui));
FN(void, push_layout_row, (GuiState *gui, R16f *r, float sp, float pad));
FN(void, pop_layout_row, (GuiState *gui, int n));
FN(R16f, add_cell, (GuiState *gui, float h));
FN(float, end_layout_row, (void *window, GuiState *gui));
FN(bool, rects_intersect, (const R16f *a, const R16f *b));
FN(void, draw_module_description, (GuiState *gui, void *object, void *cbArg, void *target, int key, unsigned char *hold, const R16f *r));

struct WinA { void *ig; char padding_08[0x10]; float w, h; };

// Smooth Insomnia fade-in (no backdrop dim: the game stays fully visible behind the menu)
extern "C" void card_open_animation(WinA *window, float t) {
    float tc = ins_clampf(t, 0.0f, 1.0f);
    float alpha = 1.0f - libc_powf(1.0f - tc, 4.0f);
    void *nvg = window->ig;
    nvg_GlobalAlpha(nvg, alpha);
}

// ---- Insomnia 2-column category page: left = module list groupbox, right = selected module settings groupbox ----
struct Reg2 { void **list; unsigned long long n; };
struct Mgr2 { void *mods; unsigned long long count; Reg2 cat[5]; char padding_60[0x308 - 0x60]; void *set308; };
struct ModC {
    const char *name; const char *desc; char padding_10[4]; unsigned char enabled; char padding_15[3]; unsigned flags;
    int bind; unsigned char hold; char padding_21[7]; char anim[0x10]; float height; char padding_3c[4];
    unsigned char expanded; char padding_41[0x1b7]; void (*settings)(GuiState *gui, void *w);
};

static const char *const kCatTitles[6] = {"combat", "move", "visual", "block", "utility", "environment"};
extern "C" char gui_module_descriptor[];
extern "C" char chams_module_descriptor[];
extern "C" char name_tags_module_descriptor[];
FN(Reg2 *, module_manager_get_category, (Mgr2 *mgr, unsigned cat));

// GUI lives in config -> menu settings; Chams & Name Tags are merged directly into Player ESP.
static inline bool is_hidden_in_category(unsigned cat, void *mod) {
    return cat == 2 && (mod == (void *)gui_module_descriptor ||
                        mod == (void *)chams_module_descriptor ||
                        mod == (void *)name_tags_module_descriptor);
}

extern "C" void draw_module_cards(GuiState *gui, WinA *window, Mgr2 *mgr, unsigned cat, float dt) {
    if (cat >= 6) return;
    if (dt < 0.001f || dt > 0.2f) dt = 0.016f;
    void *nvg = window->ig;
    Reg2 *list = module_manager_get_category(mgr, cat);
    if (!list) return;
    InsCol accent = ins_accent(gui);

    // Geometry inside the Insomnia outer window
    const float pad_x = 14.0f;
    const float col_gap = 10.0f;
    const float top_y = g_ins.win_y + INS_HEADER_H;
    const float bot_y = g_ins.win_y + g_ins.win_h - 14.0f;
    const float box_h = bot_y - top_y;
    const float inner_w = g_ins.win_w - pad_x * 2.0f - col_gap;
    const float left_w = ins_floorf(inner_w * 0.47f);
    const float right_w = inner_w - left_w;
    const float lx = g_ins.win_x + pad_x;
    const float rx = lx + left_w + col_gap;

    // Validate / pick default selected module for this category (skipping hidden modules)
    ModC *selected = (ModC *)g_ins.selected_mod[cat];
    bool valid_sel = false;
    int vis_count = 0;
    for (unsigned long long i = 0; i < list->n; i++) {
        if (!list->list[i] || is_hidden_in_category(cat, list->list[i])) continue;
        vis_count++;
        if (list->list[i] == selected) valid_sel = true;
    }
    if (!valid_sel) {
        selected = 0;
        for (unsigned long long i = 0; i < list->n; i++) {
            if (is_hidden_in_category(cat, list->list[i])) continue;
            ModC *m = (ModC *)list->list[i];
            if (m && m->settings) { selected = m; break; }
        }
        if (!selected) {
            for (unsigned long long i = 0; i < list->n; i++) {
                if (list->list[i] && !is_hidden_in_category(cat, list->list[i])) {
                    selected = (ModC *)list->list[i];
                    break;
                }
            }
        }
        g_ins.selected_mod[cat] = selected;
        g_ins.mod_anim = 0.0f;
    }

    // Apply pending wheel scroll to hovered column
    float wheel = ins_consume_wheel();
    InsRect left_box  = {lx, top_y, left_w, box_h};
    InsRect right_box = {rx, top_y, right_w, box_h};
    GuiVec2 orig_mouse = gui->mouse_scene;
    bool right_is_embedded = gui_preview_is_embedded_module(cat, selected);
    float embedded_wheel = 0.0f;
    if (wheel != 0.0f) {
        if (ins_pt_in(orig_mouse.x, orig_mouse.y, left_box)) {
            g_ins.left_scroll[cat] = ins_clampf(g_ins.left_scroll[cat] + wheel, 0.0f, g_ins.left_scroll_max[cat]);
        } else if (ins_pt_in(orig_mouse.x, orig_mouse.y, right_box)) {
            if (right_is_embedded) embedded_wheel = wheel;
            else g_ins.right_scroll[cat] = ins_clampf(g_ins.right_scroll[cat] + wheel, 0.0f, g_ins.right_scroll_max[cat]);
        }
    }

    // =========================================================================
    // LEFT GROUPBOX: Module list
    // =========================================================================
    ins_groupbox_frame(window, kCatTitles[cat], lx, top_y, left_w, box_h);

    const float lbody_x = lx + 3.0f;
    const float lbody_y = top_y + 26.0f;
    const float lbody_w = left_w - 6.0f;
    const float lbody_h = box_h - 29.0f;
    const float row_h = 26.0f;
    const float top_pad = 5.0f;
    const float bot_pad = 6.0f;
    float total_left_h = top_pad + (float)vis_count * row_h + bot_pad;
    g_ins.left_scroll_max[cat] = ins_maxf(0.0f, total_left_h - lbody_h);
    g_ins.left_scroll[cat] = ins_clampf(g_ins.left_scroll[cat], 0.0f, g_ins.left_scroll_max[cat]);
    g_ins.left_scroll_vis[cat] = ins_ease_dt(g_ins.left_scroll_vis[cat], g_ins.left_scroll[cat], dt, 16.0f);
    float lscroll = g_ins.left_scroll_vis[cat];

    InsRect lclip = {lbody_x, lbody_y, lbody_w, lbody_h};
    bool mouse_in_left = ins_pt_in(orig_mouse.x, orig_mouse.y, lclip);

    nvg_Save(nvg);
    nvg_Scissor(nvg, lbody_x, lbody_y, lbody_w, lbody_h);
    if (!mouse_in_left) {
        gui->mouse_scene.x = -99999.0f;
        gui->mouse_scene.y = -99999.0f;
    }

    // Smoothly sliding selection bar behind the active module row
    int sel_idx = -1;
    for (unsigned long long i = 0, v = 0; i < list->n; i++) {
        if (!list->list[i] || is_hidden_in_category(cat, list->list[i])) continue;
        if (list->list[i] == selected) { sel_idx = (int)v; break; }
        v++;
    }
    if (sel_idx >= 0) {
        float target_sel_y = top_pad + (float)sel_idx * row_h;
        if (!g_ins.mod_sel_init[cat]) {
            g_ins.mod_sel_y_vis[cat] = target_sel_y;
            g_ins.mod_sel_init[cat] = true;
        } else {
            g_ins.mod_sel_y_vis[cat] = ins_ease_dt(g_ins.mod_sel_y_vis[cat], target_sel_y, dt, 18.0f);
        }
        float sy = lbody_y + g_ins.mod_sel_y_vis[cat] - lscroll;
        ins_fill_rect(nvg, lbody_x + 2.0f, sy + 1.0f, lbody_w - 8.0f, row_h - 2.0f, ins_col(22, 22, 26, 255), 2.0f);
        ins_accent_fill_rect(nvg, lbody_x + 2.0f, sy + 3.0f, 2.0f, row_h - 6.0f, 1.0f, 1.0f, 1.0f);
    }

    int vis_row = 0;
    for (unsigned long long i = 0; i < list->n; i++) {
        ModC *mod = (ModC *)list->list[i];
        if (!mod || is_hidden_in_category(cat, mod)) continue;
        float ry = ins_floorf(lbody_y + top_pad + (float)vis_row * row_h - lscroll);
        vis_row++;
        if (ry + row_h < lbody_y || ry > lbody_y + lbody_h) continue;

        bool is_sel = (mod == selected);
        bool can_toggle = !(mod->flags & 2);
        bool can_bind = !(mod->flags & 1);
        bool has_panel = (mod->settings != 0) || can_bind;
        bool can_hide = !(mod->flags & 4) && can_toggle;
        bool is_hidden = (mod->flags & 0x20u) != 0;
        bool enabled = (mod->enabled != 0);

        InsRect row_rect = {lbody_x + 2.0f, ry, lbody_w - 8.0f, row_h};
        R16f row_r16 = {row_rect.x, row_rect.y, row_rect.w, row_rect.h};
        bool row_hov = mouse_over_rect_r(gui, &row_r16);
        if (!is_sel && row_hov) {
            ins_fill_rect(nvg, row_rect.x, ry + 1.0f, row_rect.w, row_h - 2.0f, ins_col(19, 19, 22, 180), 2.0f);
        }

        // Right-click anywhere on row selects module for right pane
        if (ins_rclicked_in(gui, row_rect)) {
            if (g_ins.selected_mod[cat] != mod) {
                g_ins.selected_mod[cat] = mod;
                g_ins.right_scroll[cat] = 0.0f;
                g_ins.right_scroll_vis[cat] = 0.0f;
                g_ins.mod_anim = 0.0f;
                ins_combo_close();
                gui_preview_close_popover();
            }
            selected = mod;
        }

        // Right edge, from the outside in: on/off box, "hide", gear
        const float toggle_x = lbody_x + lbody_w - 8.0f - 14.0f;
        float right_cursor = toggle_x - 6.0f;
        const float gear_x = right_cursor - 16.0f;
        right_cursor = gear_x - 4.0f;
        if (has_panel) {
            float gy = ry + 3.0f;
            R16f gr = {gear_x, gy, 16.0f, 16.0f};
            bool ghov = mouse_over_rect_r(gui, &gr);
            ins_gear_icon(nvg, gear_x, gy, is_sel, ghov, accent);
            if (clicked_inside_r_frame(gui, gr)) {
                if (g_ins.selected_mod[cat] != mod) {
                    g_ins.selected_mod[cat] = mod;
                    g_ins.right_scroll[cat] = 0.0f;
                    g_ins.right_scroll_vis[cat] = 0.0f;
                    g_ins.mod_anim = 0.0f;
                    ins_combo_close();
                    gui_preview_close_popover();
                }
                selected = mod;
            }
        }

        // Per-module overlay visibility toggle ("hide": hides from Mod Overlay while staying enabled)
        if (can_hide) {
            const float hw = 30.0f;
            const float hh = 14.0f;
            R16f hr = {right_cursor - hw, ry + 4.0f, hw, hh};
            bool hhov = mouse_over_rect_r(gui, &hr);
            InsCol hacc = ins_accent_at(gui, hr.x + hr.w * 0.5f, hr.y + hr.h * 0.5f);
            if (is_hidden) {
                ins_fill_rect(nvg, hr.x, hr.y, hr.w, hr.h, InsCol{hacc.r, hacc.g, hacc.b, hhov ? 0.24f : 0.16f}, 2.0f);
                ins_stroke_rect(nvg, hr.x, hr.y, hr.w, hr.h, InsCol{hacc.r, hacc.g, hacc.b, hhov ? 0.90f : 0.62f}, 1.0f, 2.0f);
            } else if (hhov) {
                ins_fill_rect(nvg, hr.x, hr.y, hr.w, hr.h, ins_col(28, 28, 34, 220), 2.0f);
                ins_stroke_rect(nvg, hr.x, hr.y, hr.w, hr.h, ins_col(52, 52, 62, 255), 1.0f, 2.0f);
            }
            nvg_FontSize(nvg, 10.5f);
            InsCol hc = is_hidden ? hacc : (hhov ? ins_pal::text_active() : ins_pal::text_dim());
            nvg_FillColor(nvg, (V4f *)&hc);
            draw_text(window, R16f{hr.x, hr.y - 0.5f, hr.w, hr.h}, 1, is_hidden ? 1 : 0, "hide");
            if (clicked_inside_r_frame(gui, hr)) {
                mod->flags ^= 0x20u;
                set_profile_dirty(1);
                mod_overlay_refresh_visibility(mgr);
            }
            right_cursor = hr.x - 4.0f;
        }

        // Name on the left, square on/off box on the right (screenshot row layout)
        float bx = lbody_x + 10.0f;
        float by = ry + 6.0f;
        float hit_w = ins_maxf(20.0f, (toggle_x + 14.0f) - bx);
        R16f toggle_hit = {bx, ry + 1.0f, hit_w, row_h - 2.0f};
        bool thov = mouse_over_rect_r(gui, &toggle_hit);

        float *manim = (float *)mod->anim;
        float target_on = (can_toggle ? enabled : is_sel) ? 1.0f : 0.0f;
        manim[0] = ins_ease_dt(ins_clampf(manim[0], 0.0f, 1.0f), target_on, dt, 18.0f);

        nvg_FontSize(nvg, 12.5f);
        InsCol nc = (can_toggle ? enabled : is_sel)
                        ? ins_pal::text_active()
                        : (thov ? ins_col(230, 230, 238, 255) : ins_pal::text());
        nvg_FillColor(nvg, (V4f *)&nc);
        R16f nr = {bx, ry, ins_maxf(10.0f, right_cursor - bx), row_h};
        draw_text(window, nr, 0, (can_toggle && enabled) ? 1 : 0, mod->name);

        ins_checkbox_box_anim(nvg, toggle_x, by, manim[0], thov, accent);

        // hairline row separator
        ins_fill_rect(nvg, lbody_x + 10.0f, ry + row_h - 1.0f, lbody_w - 20.0f, 1.0f, ins_col(26, 26, 32, 255), 0.0f);

        if (clicked_inside_r_frame(gui, toggle_hit)) {
            if (can_toggle) {
                queue_module_toggle(mgr, mod, (unsigned char)(mod->enabled ^ 1));
            } else {
                if (g_ins.selected_mod[cat] != mod) {
                    g_ins.selected_mod[cat] = mod;
                    g_ins.right_scroll[cat] = 0.0f;
                    g_ins.right_scroll_vis[cat] = 0.0f;
                    g_ins.mod_anim = 0.0f;
                    ins_combo_close();
                }
                selected = mod;
            }
        }
    }

    gui->mouse_scene = orig_mouse;
    nvg_Restore(nvg);
    ins_scrollbar(nvg, lx + left_w - 5.0f, lbody_y + 2.0f, lbody_h - 4.0f, lscroll, g_ins.left_scroll_max[cat], lbody_h, accent);

    // =========================================================================
    // RIGHT GROUPBOX: Selected module settings (or Embedded Interactive Visual Editor)
    // =========================================================================
    ins_groupbox_frame(window, selected ? selected->name : "settings", rx, top_y, right_w, box_h);

    const float rbody_x = rx + 3.0f;
    const float rbody_y = top_y + 26.0f;
    const float rbody_w = right_w - 6.0f;
    const float rbody_h = box_h - 29.0f;

    g_ins.mod_anim = ins_clampf(g_ins.mod_anim + dt / 0.14f, 0.0f, 1.0f);
    float me = ins_ease_out_cubic(g_ins.mod_anim);

    if (gui_preview_is_embedded_module(cat, selected)) {
        g_ins.right_scroll[cat] = 0.0f;
        g_ins.right_scroll_vis[cat] = 0.0f;
        g_ins.right_scroll_max[cat] = 0.0f;
        g_ins.active_scroll_y = 0.0f;
        gui->mouse_scene = orig_mouse;
        nvg_Save(nvg);
        if (g_ins.mod_anim < 0.999f) {
            nvg_GlobalAlpha(nvg, ins_ease_out_cubic(gui->card_open_progress) * (0.4f + 0.6f * me));
        }
        gui_preview_draw_embedded(gui, window, mgr, selected, rbody_x, rbody_y, rbody_w, rbody_h, dt, embedded_wheel);
        nvg_Restore(nvg);
        return;
    }

    g_ins.right_scroll[cat] = ins_clampf(g_ins.right_scroll[cat], 0.0f, g_ins.right_scroll_max[cat]);
    g_ins.right_scroll_vis[cat] = ins_ease_dt(g_ins.right_scroll_vis[cat], g_ins.right_scroll[cat], dt, 16.0f);
    float rscroll = g_ins.right_scroll_vis[cat];

    InsRect rclip = {rbody_x, rbody_y, rbody_w, rbody_h};
    bool mouse_in_right = ins_pt_in(orig_mouse.x, orig_mouse.y, rclip);

    nvg_Save(nvg);
    nvg_Scissor(nvg, rbody_x, rbody_y, rbody_w, rbody_h);
    float mod_dy = (1.0f - me) * 5.0f;
    nvg_Translate(nvg, 0.0f, -rscroll + mod_dy);
    if (g_ins.mod_anim < 0.999f) {
        nvg_GlobalAlpha(nvg, ins_ease_out_cubic(gui->card_open_progress) * (0.4f + 0.6f * me));
    }

    // Adjust mouse into scrolled settings space; keep X live for slider drags even if Y exits clip
    g_ins.active_scroll_y = rscroll;
    if (mouse_in_right) {
        gui->mouse_scene.x = orig_mouse.x;
        gui->mouse_scene.y = orig_mouse.y + rscroll;
    } else {
        gui->mouse_scene.x = orig_mouse.x;
        gui->mouse_scene.y = -99999.0f;
    }

    reset_layout_columns(gui);
    R16f lay = {rbody_x, rbody_y, rbody_w - 4.0f, 100000.0f};
    push_layout_row(gui, &lay, 6.0f, 9.0f);
    pop_layout_row(gui, 1);

    if (selected) {
        // Optional dim description at top of module settings
        if (selected->desc && selected->desc[0]) {
            R16f dr = add_cell(gui, 15.0f);
            nvg_FontSize(nvg, 11.5f);
            InsCol dc = ins_pal::text_dim();
            nvg_FillColor(nvg, (V4f *)&dc);
            draw_text(window, dr, 0, 0, selected->desc);
        }
        // Keybind + Hold row for bindable modules
        if (!(selected->flags & 1)) {
            R16f kr = add_cell(gui, 18.0f);
            nvg_FontSize(nvg, 12.5f);
            InsCol lc = ins_pal::text();
            nvg_FillColor(nvg, (V4f *)&lc);
            draw_text(window, kr, 0, 0, "keybind");
            R16f kb_area = {kr.x + 62.0f, kr.y, kr.w - 62.0f, kr.h};
            draw_module_description(gui, window, mgr->set308, selected, selected->bind,
                                    (selected->flags & 8) ? 0 : &selected->hold, &kb_area);
        }
        if (selected->settings) {
            selected->settings(gui, window);
        } else {
            R16f er = add_cell(gui, 22.0f);
            nvg_FontSize(nvg, 12.5f);
            InsCol ec = ins_pal::text_dim();
            nvg_FillColor(nvg, (V4f *)&ec);
            draw_text(window, er, 1, 0, "no configurable settings");
        }
    }

    float used_h = end_layout_row(window, gui);
    g_ins.active_scroll_y = 0.0f;
    gui->mouse_scene = orig_mouse;
    nvg_Restore(nvg);

    g_ins.right_scroll_max[cat] = ins_maxf(0.0f, used_h + 6.0f - rbody_h);
    g_ins.right_scroll[cat] = ins_clampf(g_ins.right_scroll[cat], 0.0f, g_ins.right_scroll_max[cat]);
    ins_scrollbar(nvg, rx + right_w - 5.0f, rbody_y + 2.0f, rbody_h - 4.0f, g_ins.right_scroll_vis[cat], g_ins.right_scroll_max[cat], rbody_h, accent);
}

extern "C" unsigned char is_unload_requested(GuiState *gui) { return (unsigned char)gui->unload_requested; }

extern "C" bool rect_in_viewport(GuiState *gui, WinA *w, const R16f *r) {
    (void)gui; (void)w; (void)r;
    return true;
}
