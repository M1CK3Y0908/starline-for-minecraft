// 0x11000: GUI state helpers + Insomnia ClickGUI window frame, tab bar, and config page.
#include "starline/engine.h"
#include "starline/gui_state.h"
#include "starline/insomnia_ui.h"
#include "starline/gui_preview.h"
#include "starline/api.h"

extern "C" __attribute__((noinline)) void mark_click_consumed(GuiState *gui) {
    if (gui->click_capture == 1 && gui->click_consumed == 0) { gui->click_consumed = 1; }
    SHARED_EPILOG();
}
extern "C" void begin_drag(GuiState *gui, void *object, void *other_object) {
    gui->input_mode = 1;
    gui->keybind_callback = object;
    gui->keybind_target = other_object;
}
extern "C" bool drag_owner_is(GuiState *gui, void *object) {
    if (gui->input_mode != 1) return false;
    return gui->keybind_target == object;
}
extern "C" void end_drag(GuiState *gui) {
    if (gui->input_mode == 2) gui->input_mode = 3;
}
extern "C" void *dragged_payload(GuiState *gui) { return (gui->input_mode_u & ~1u) == 2 ? gui->edit_text : 0; }
extern "C" void request_unload(GuiState *gui) { gui->unload_requested = 1; }
extern "C" void set_tab_animation(GuiState *gui, double t) {
    gui->card_open_progress_i = 0;
    gui->card_anim_start_time = t;
}
extern "C" bool dragged_item_is(GuiState *gui, void *item) {
    if ((gui->input_mode_u & ~1u) != 2) return false;
    return gui->edit_filter_arg == item;
}
extern "C" __attribute__((noinline)) void *take_dragged_item(GuiState *gui) {
    if ((gui->input_mode_u & ~1u) != 2 || gui->edit_confirmed != 1) return 0;
    void *edit_text = gui->edit_text;
    gui->input_mode = 0;
    gui->edit_confirmed = 0;
    return edit_text;
}

struct R16b { long long a, b; };
FN(bool, popup_is_open, (GuiState *gui));
FN(unsigned char, popup_is_animating, (GuiState *gui));
FN(bool, point_in_rect, (R16b r, unsigned long long mouse));

extern "C" __attribute__((noinline)) bool mouse_over_rect_r(GuiState *gui, const R16b *r) {
    if (popup_is_open(gui) && !popup_is_animating(gui)) return false;
    if (ins_combo_is_blocking()) return false;
    if (!point_in_rect(*r, *(unsigned long long *)&gui->mouse_scene)) return false;
    int st = gui->input_mode;
    return (st == 0) | (st == 3);
}

extern "C" bool clicked_inside_r_frame(GuiState *gui, R16b r) {
    R16b c = r;
    if (popup_is_open(gui) && !popup_is_animating(gui)) return false;
    if (ins_combo_is_blocking()) return false;
    if (!point_in_rect(c, *(unsigned long long *)&gui->mouse_scene)) return false;
    int st = gui->input_mode;
    if (st != 3 && st != 0) return false;
    if (gui->click_capture != 1 || gui->click_consumed != 0) return false;
    gui->click_consumed = 1;
    return true;
}

extern "C" void start_dragging_item_b(GuiState *gui, void *item, void *other_object) {
    if ((gui->input_mode_u & ~1u) == 2 && gui->edit_filter_arg == other_object) return;
    gui->input_mode = 2;
    __builtin_memset(gui->edit_text, 0, 0x80);
    gui->edit_char_filter = item;
    gui->edit_filter_arg = other_object;
}

// ---- Insomnia top-right inline tab bar ----
struct R16t { float x, y, w, h; };
struct V4t { float x, y, z, w; };
struct WT3 { void *ig; double t; };
FN(V4t, nvg_rgba_f, (float r, float g, float b, float a));
FN(void, nvg_FillColor, (void *nvg, V4t *c));
FN(void, nvg_FontSize, (void *nvg, float size));
FN(void, set_draw_color, (void *window, unsigned col));
FN(float, nvg_text_bounds, (void *nvg, float x, float y, const char *text, const char *end, const float *bounds));
FN(unsigned char, clicked_inside_r_frame_local, (GuiState *gui, R16t r)) __asm__("clicked_inside_r_frame");
FN(bool, mouse_over_rect_r_local, (GuiState *gui, R16t r)) __asm__("mouse_over_rect_r");
FN(float, draw_text, (WT3 *w, R16t r, int align, int col, void *text));
FN(void, confirmation_popup_formatted_message, (void *gui, void *object, void *other_object, const char *fmt, ...));
FN(int, StarlineIrc_GetUnreadCount, ());
FN(void, StarlineIrc_SetUiOpenState, (int gui_open, int on_irc_tab));
FN(void, nvg_Translate, (void *nvg, float x, float y));
FN(void, nvg_Scale, (void *nvg, float x, float y));
FN(void, nvg_GlobalAlpha, (void *nvg, float a));
FN(void, nvg_BeginPath, (void *nvg));
FN(void, nvg_Circle, (void *nvg, float x, float y, float r));
FN(void, nvg_Fill, (void *nvg));
FN(void, nvg_StrokeColor, (void *nvg, V4t *c));
FN(void, nvg_StrokeWidth, (void *nvg, float w));
FN(void, nvg_Stroke, (void *nvg));
FN(void, nvg_MoveTo, (void *nvg, float x, float y));
FN(void, nvg_LineTo, (void *nvg, float x, float y));
FN(void, nvg_ClosePath, (void *nvg));
FN(void, nvg_RoundedRect, (void *nvg, float x, float y, float w, float h, float r));
FN(void, nvg_QuadTo, (void *nvg, float cx, float cy, float x, float y));
extern "C" const char str_unload_starline[];

static float g_ins_tab_strip_left = 0.0f;

struct InsTabDef { int kind; const char *label; };
static const InsTabDef kInsTabs[9] = {
    {0, "combat"},
    {1, "move"},
    {2, "visual"},
    {3, "block"},
    {4, "utility"},
    {5, "env"},
    {8, "list"},
    {6, "config"},
    {7, "irc"}
};


// ---- header tab icons: 16x16 vector glyphs, monochrome (drawn with NanoVG paths) ----
static void tab_icon(void *nvg, int kind, float cx, float cy, InsCol c) {
    V4t col = {c.r, c.g, c.b, c.a};
    const float h = 7.0f;
    switch (kind) {
        case 0:   // combat: crosshair
            nvg_StrokeColor(nvg, &col);
            nvg_StrokeWidth(nvg, 1.2f);
            nvg_BeginPath(nvg); nvg_Circle(nvg, cx, cy, 4.2f); nvg_Stroke(nvg);
            nvg_BeginPath(nvg);
            nvg_MoveTo(nvg, cx, cy - h); nvg_LineTo(nvg, cx, cy - 4.6f);
            nvg_MoveTo(nvg, cx, cy + 4.6f); nvg_LineTo(nvg, cx, cy + h);
            nvg_MoveTo(nvg, cx - h, cy); nvg_LineTo(nvg, cx - 4.6f, cy);
            nvg_MoveTo(nvg, cx + 4.6f, cy); nvg_LineTo(nvg, cx + h, cy);
            nvg_Stroke(nvg);
            nvg_BeginPath(nvg); nvg_Circle(nvg, cx, cy, 1.1f); nvg_FillColor(nvg, &col); nvg_Fill(nvg);
            break;
        case 1:   // move: four-way arrows
            nvg_StrokeColor(nvg, &col);
            nvg_StrokeWidth(nvg, 1.2f);
            nvg_BeginPath(nvg);
            nvg_MoveTo(nvg, cx - 6.0f, cy); nvg_LineTo(nvg, cx + 6.0f, cy);
            nvg_MoveTo(nvg, cx, cy - 6.0f); nvg_LineTo(nvg, cx, cy + 6.0f);
            nvg_Stroke(nvg);
            nvg_FillColor(nvg, &col);
            nvg_BeginPath(nvg); nvg_MoveTo(nvg, cx, cy - h - 1.0f);
            nvg_LineTo(nvg, cx - 2.2f, cy - h + 2.4f); nvg_LineTo(nvg, cx + 2.2f, cy - h + 2.4f);
            nvg_ClosePath(nvg); nvg_Fill(nvg);
            nvg_BeginPath(nvg); nvg_MoveTo(nvg, cx, cy + h + 1.0f);
            nvg_LineTo(nvg, cx - 2.2f, cy + h - 2.4f); nvg_LineTo(nvg, cx + 2.2f, cy + h - 2.4f);
            nvg_ClosePath(nvg); nvg_Fill(nvg);
            nvg_BeginPath(nvg); nvg_MoveTo(nvg, cx - h - 1.0f, cy);
            nvg_LineTo(nvg, cx - h + 2.4f, cy - 2.2f); nvg_LineTo(nvg, cx - h + 2.4f, cy + 2.2f);
            nvg_ClosePath(nvg); nvg_Fill(nvg);
            nvg_BeginPath(nvg); nvg_MoveTo(nvg, cx + h + 1.0f, cy);
            nvg_LineTo(nvg, cx + h - 2.4f, cy - 2.2f); nvg_LineTo(nvg, cx + h - 2.4f, cy + 2.2f);
            nvg_ClosePath(nvg); nvg_Fill(nvg);
            break;
        case 2:   // visual: eye
            nvg_StrokeColor(nvg, &col);
            nvg_StrokeWidth(nvg, 1.2f);
            nvg_BeginPath(nvg);
            nvg_MoveTo(nvg, cx - h, cy); nvg_LineTo(nvg, cx, cy - 4.2f);
            nvg_LineTo(nvg, cx + h, cy); nvg_LineTo(nvg, cx, cy + 4.2f);
            nvg_ClosePath(nvg); nvg_Stroke(nvg);
            nvg_BeginPath(nvg); nvg_Circle(nvg, cx, cy, 1.7f); nvg_FillColor(nvg, &col); nvg_Fill(nvg);
            break;
        case 3:   // block: cube
            nvg_StrokeColor(nvg, &col);
            nvg_StrokeWidth(nvg, 1.1f);
            nvg_BeginPath(nvg);
            nvg_MoveTo(nvg, cx - 6.0f, cy - 1.5f); nvg_LineTo(nvg, cx, cy - 5.0f);
            nvg_LineTo(nvg, cx + 6.0f, cy - 1.5f); nvg_LineTo(nvg, cx, cy + 2.0f);
            nvg_ClosePath(nvg);
            nvg_MoveTo(nvg, cx - 6.0f, cy - 1.5f); nvg_LineTo(nvg, cx - 6.0f, cy + 3.0f);
            nvg_LineTo(nvg, cx, cy + 6.5f); nvg_LineTo(nvg, cx + 6.0f, cy + 3.0f);
            nvg_LineTo(nvg, cx + 6.0f, cy - 1.5f);
            nvg_MoveTo(nvg, cx, cy + 2.0f); nvg_LineTo(nvg, cx, cy + 6.5f);
            nvg_Stroke(nvg);
            break;
        case 4:   // utility: sliders
            nvg_StrokeColor(nvg, &col);
            nvg_StrokeWidth(nvg, 1.1f);
            nvg_BeginPath(nvg);
            nvg_MoveTo(nvg, cx - 6.0f, cy - 4.0f); nvg_LineTo(nvg, cx + 6.0f, cy - 4.0f);
            nvg_MoveTo(nvg, cx - 6.0f, cy);        nvg_LineTo(nvg, cx + 6.0f, cy);
            nvg_MoveTo(nvg, cx - 6.0f, cy + 4.0f); nvg_LineTo(nvg, cx + 6.0f, cy + 4.0f);
            nvg_Stroke(nvg);
            nvg_FillColor(nvg, &col);
            nvg_BeginPath(nvg); nvg_Circle(nvg, cx - 2.5f, cy - 4.0f, 1.8f); nvg_Fill(nvg);
            nvg_BeginPath(nvg); nvg_Circle(nvg, cx + 2.0f, cy, 1.8f); nvg_Fill(nvg);
            nvg_BeginPath(nvg); nvg_Circle(nvg, cx - 0.5f, cy + 4.0f, 1.8f); nvg_Fill(nvg);
            break;
        case 5:   // env: sun
            nvg_StrokeColor(nvg, &col);
            nvg_StrokeWidth(nvg, 1.2f);
            nvg_BeginPath(nvg); nvg_Circle(nvg, cx, cy, 3.2f); nvg_Stroke(nvg);
            nvg_BeginPath(nvg);
            nvg_MoveTo(nvg, cx, cy - 6.0f);     nvg_LineTo(nvg, cx, cy - 5.0f);
            nvg_MoveTo(nvg, cx, cy + 5.0f);     nvg_LineTo(nvg, cx, cy + 6.0f);
            nvg_MoveTo(nvg, cx - 6.0f, cy);     nvg_LineTo(nvg, cx - 5.0f, cy);
            nvg_MoveTo(nvg, cx + 5.0f, cy);     nvg_LineTo(nvg, cx + 6.0f, cy);
            nvg_MoveTo(nvg, cx - 4.3f, cy - 4.3f); nvg_LineTo(nvg, cx - 3.6f, cy - 3.6f);
            nvg_MoveTo(nvg, cx + 3.6f, cy + 3.6f); nvg_LineTo(nvg, cx + 4.3f, cy + 4.3f);
            nvg_MoveTo(nvg, cx + 4.3f, cy - 4.3f); nvg_LineTo(nvg, cx + 3.6f, cy - 3.6f);
            nvg_MoveTo(nvg, cx - 3.6f, cy + 3.6f); nvg_LineTo(nvg, cx - 4.3f, cy + 4.3f);
            nvg_Stroke(nvg);
            break;
        case 6:   // list: two users
            nvg_FillColor(nvg, &col);
            nvg_BeginPath(nvg); nvg_Circle(nvg, cx - 3.0f, cy - 2.5f, 2.2f); nvg_Fill(nvg);
            nvg_BeginPath(nvg); nvg_Circle(nvg, cx + 3.5f, cy - 2.5f, 1.8f); nvg_Fill(nvg);
            nvg_StrokeColor(nvg, &col);
            nvg_StrokeWidth(nvg, 1.2f);
            nvg_BeginPath(nvg);
            nvg_MoveTo(nvg, cx - 6.5f, cy + 5.0f);
            nvg_QuadTo(nvg, cx - 3.0f, cy + 0.8f, cx + 0.5f, cy + 5.0f);
            nvg_Stroke(nvg);
            nvg_BeginPath(nvg);
            nvg_MoveTo(nvg, cx + 1.5f, cy + 4.4f);
            nvg_QuadTo(nvg, cx + 3.6f, cy + 1.2f, cx + 6.5f, cy + 4.4f);
            nvg_Stroke(nvg);
            break;
        case 7:   // config: gear
            nvg_StrokeColor(nvg, &col);
            nvg_StrokeWidth(nvg, 1.2f);
            nvg_BeginPath(nvg); nvg_Circle(nvg, cx, cy, 3.4f); nvg_Stroke(nvg);
            nvg_BeginPath(nvg);
            nvg_MoveTo(nvg, cx, cy - 6.5f); nvg_LineTo(nvg, cx, cy - 4.6f);
            nvg_MoveTo(nvg, cx, cy + 4.6f); nvg_LineTo(nvg, cx, cy + 6.5f);
            nvg_MoveTo(nvg, cx - 5.6f, cy - 3.2f); nvg_LineTo(nvg, cx - 4.0f, cy - 2.3f);
            nvg_MoveTo(nvg, cx + 4.0f, cy + 2.3f); nvg_LineTo(nvg, cx + 5.6f, cy + 3.2f);
            nvg_MoveTo(nvg, cx - 5.6f, cy + 3.2f); nvg_LineTo(nvg, cx - 4.0f, cy + 2.3f);
            nvg_MoveTo(nvg, cx + 4.0f, cy - 2.3f); nvg_LineTo(nvg, cx + 5.6f, cy - 3.2f);
            nvg_Stroke(nvg);
            break;
        default:  // irc: chat bubble
            nvg_StrokeColor(nvg, &col);
            nvg_StrokeWidth(nvg, 1.2f);
            nvg_BeginPath(nvg); nvg_RoundedRect(nvg, cx - 6.5f, cy - 5.5f, 13.0f, 9.0f, 2.5f); nvg_Stroke(nvg);
            nvg_FillColor(nvg, &col);
            nvg_BeginPath(nvg);
            nvg_MoveTo(nvg, cx - 2.5f, cy + 3.4f); nvg_LineTo(nvg, cx - 4.0f, cy + 6.6f);
            nvg_LineTo(nvg, cx + 0.5f, cy + 3.4f);
            nvg_ClosePath(nvg); nvg_Fill(nvg);
            break;
    }
}

extern "C" void draw_tab_bar(GuiState *gui, WT3 *window, float dt) {
    void *nvg = window->ig;
    nvg_FontSize(nvg, 10.5f);
    set_draw_color(window, 0);

    float tws[9];
    float slot[9];
    float gap = 4.0f;
    float total_w = 0.0f;
    for (int i = 0; i < 9; i++) {
        tws[i] = nvg_text_bounds(nvg, 0.0f, 0.0f, kInsTabs[i].label, 0, 0);
        slot[i] = ins_maxf(46.0f, tws[i] + 16.0f);
        total_w += slot[i] + (i ? gap : 0.0f);
    }
    if (total_w > g_ins.win_w - 150.0f) {
        gap = 1.0f;
        for (int i = 0; i < 9; i++) slot[i] = ins_maxf(38.0f, slot[i] - 6.0f);
        total_w = 0.0f;
        for (int i = 0; i < 9; i++) total_w += slot[i] + (i ? gap : 0.0f);
    }

    float cx = ins_floorf(g_ins.win_x + g_ins.win_w - 12.0f - total_w);
    g_ins_tab_strip_left = cx;

    float active_x = cx;
    float active_w = slot[0];
    int unread_irc = StarlineIrc_GetUnreadCount();

    for (unsigned long long i = 0; i < 9; i++) {
        const InsTabDef *tab = &kInsTabs[i];
        const char *lbl = tab->label;
        float sw = slot[i];
        R16t hit = {cx, g_ins.win_y + 3.0f, sw, INS_HEADER_H - 7.0f};
        R16t tr = {cx, g_ins.win_y + 30.0f, sw, 14.0f};
        bool active = (gui->selected_tab == i);
        bool hov = mouse_over_rect_r_local(gui, hit);

        if (clicked_inside_r_frame_local(gui, hit)) {
            ins_combo_close();
            ins_irc_close_popups();
            gui_preview_close_popover();
            if (gui->selected_tab != i) {
                gui->selected_tab = i;
                g_ins.tab_anim = 0.0f;
                g_ins.last_tab = i;
            }
            gui->input_mode = 0;
            active = true;
        }

        if (active) {
            active_x = cx + 8.0f;
            active_w = ins_floorf(sw - 16.0f);
        }

        InsCol tc;
        if (active) {
            tc = ins_pal::text_active();
        } else if (hov) {
            tc = ins_col(232, 232, 240, 255);
        } else {
            tc = ins_pal::text_tab();
        }
        tab_icon(nvg, (int)i, cx + sw * 0.5f, g_ins.win_y + 16.0f, tc);
        nvg_FontSize(nvg, 10.5f);
        nvg_FillColor(nvg, (V4t *)&tc);
        draw_text(window, tr, 1, 0, (void *)lbl);

        // Pulsing unread indicator dot on the IRC tab when unread messages exist
        if (tab->kind == 7 && unread_irc > 0 && !active) {
            float dot_x = cx + sw - 6.0f;
            float dot_y = g_ins.win_y + 11.0f;
            InsCol dacc = ins_accent_at(gui, dot_x, dot_y);
            InsCol glow = ins_scale_col(dacc, 1.0f, 0.35f);
            nvg_BeginPath(nvg);
            nvg_Circle(nvg, dot_x, dot_y, 4.0f);
            nvg_FillColor(nvg, (V4t *)&glow);
            nvg_Fill(nvg);
            nvg_BeginPath(nvg);
            nvg_Circle(nvg, dot_x, dot_y, 2.2f);
            nvg_FillColor(nvg, (V4t *)&dacc);
            nvg_Fill(nvg);
        }

        cx += sw + gap;
    }

    // Sliding active-tab indicator under the strip
    if (!g_ins.tab_ul_init) {
        g_ins.tab_ul_x = active_x;
        g_ins.tab_ul_w = active_w;
        g_ins.tab_ul_init = true;
    } else {
        g_ins.tab_ul_x = ins_ease_dt(g_ins.tab_ul_x, active_x, dt, 18.0f);
        g_ins.tab_ul_w = ins_ease_dt(g_ins.tab_ul_w, active_w, dt, 18.0f);
    }
    ins_accent_fill_rect(nvg, g_ins.tab_ul_x, g_ins.win_y + INS_HEADER_H - 9.0f, g_ins.tab_ul_w, 2.0f, 1.0f, 1.0f, 1.0f);
}

// ---- Insomnia ClickGUI Frame ----
struct GWin { void *ig; double t; void *padding_10; float w, h, scale; };
struct R2f { float x, y; };
struct Prof { const char *name, *end; char desc[0x28]; int key; int padding_3c; };
struct GEv { int type, padding_04; union { void *p; int i; } a, b; char rest[0x30]; };
typedef void (*SetBindF)(void *mod, int key);

FN(void, nvg_Save, (void *nvg));
FN(void, nvg_Restore, (void *nvg));
FN(void, nvg_Scissor, (void *nvg, float x, float y, float w, float h));
FN(R2f, rot_scale, (R2f a, float s));
FN(void, card_open_animation, (GWin *window, float t));
FN(void, reset_layout_columns, (GuiState *gui));
FN(void, push_layout_row, (GuiState *gui, R16t r, float sp, float pad));
FN(void, pop_layout_row, (GuiState *gui, int n));
FN(R16t, add_cell, (GuiState *gui, float h));
FN(float, end_layout_row, (GWin *window, GuiState *gui));
FN(void, draw_module_cards, (GuiState *gui, GWin *window, void *mgr, unsigned cat, float dt));
FN(int, load_profiles, (void *profiles));
FN(void, dispatch_event, (void *mgr, GEv *e));
FN(Prof *, profile_array, (void *profiles, unsigned long long *n));
FN(SetBindF, profile_set_bind, (void *profiles));
FN(void, ask_sure_before_running_action, (GuiState *gui, void *mgr, void *profiles, const char *name, int kind));
FN(bool, get_profile_dirty, ());
FN(const char *, get_saved_string, ());
FN(int, libc_strcmp, (const char *left, const char *right));
FN(unsigned long long, libc_strlen, (const char *str));
FN(void *, libc_memcpy, (void *dest, const void *src, unsigned long long n));
FN(int, load_profile_name, (const char *name, void *mgr));
FN(int, save_profile, (const char *name, bool text, void *mgr));
FN(int, open_profiles_folder, ());
FN(void, file_name_text_filter, (char *buf, char character));
FN(bool, drag_item, (GuiState *gui, GWin *window, R16t r, void (*filter)(char *, char), void *b));
FN(void, draw_clipped_text, (GuiState *gui, void *window, const R16t *r, int align));
FN(void, close_popup_animated, (GuiState *gui, GWin *window));
FN(const char *, mouse_button_name, (int key));
FN(float, draw_text_sized, (GWin *window, R16t r, unsigned align, unsigned col, const char *text, const char *end));
FN(void, nvg_Stroke, (void *nvg));
FN(void, nvg_StrokeColor, (void *nvg, V4t *c));
FN(void, nvg_StrokeWidth, (void *nvg, float w));
FN(InsPaint, nvg_image_pattern, (void *nvg, float ox, float oy, float ex, float ey, float angle, int image, float alpha));
FN(void, nvg_FillPaint, (void *nvg, InsPaint p));
FN(const char *, Starline_GetSessionUsername, ());
FN(void, draw_module_description, (GuiState *gui, void *object, void *cbArg, void *target, int key, unsigned char *hold, const R16t *r));

struct MgrCfg { char padding_00[0x308]; void *set308; };

extern "C" const char str_default[], str_default_profile_cannot_be_dele[], str_default_profile_cannot_be_over[], str_profile_name_is_taken[];
extern "C" char gui_module_descriptor[];
extern "C" int gui_toggle_key;
extern "C" unsigned char gui_accent_color_setting[];
extern "C" unsigned char gui_accent_mode_setting[];
extern "C" unsigned char gui_accent_color2_setting[];
extern "C" unsigned char gui_accent_color3_enable_setting[];
extern "C" unsigned char gui_accent_color3_setting[];
extern "C" unsigned char gui_accent_speed_setting[];
extern "C" unsigned char gui_scale_setting[];
extern "C" unsigned char gui_allow_input_setting[];
extern "C" unsigned char gui_compact_setting[];
extern "C" unsigned char gui_wide_setting[];
extern "C" unsigned char stream_proof_enabled_setting[];
extern "C" unsigned char stream_proof_mute_audio_setting[];
extern "C" unsigned char stream_proof_borderless_setting[];

static inline void prof_event(void *mgr, int type, GEv *ev) {
    ev->type = type;
    dispatch_event(mgr, ev);
}

static void draw_insomnia_config_page(GuiState *gui, GWin *window, void *mgr, void *profiles) {
    void *nvg = window->ig;
    InsCol accent = ins_accent(gui);

    // Periodic refresh of profiles from disk
    if (gui->input_mode == 0 && window->t > gui->profile_refresh_time + 2.0) {
        int e = load_profiles(profiles);
        if (e) {
            GEv ev = {};
            ev.a.i = e;
            prof_event(mgr, 0xc, &ev);
        }
        gui->profile_refresh_time = window->t;
    }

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

    // =========================================================================
    // LEFT GROUPBOX: configs (exact Insomnia DrawConfig layout)
    // =========================================================================
    ins_groupbox_frame(window, "configs", lx, top_y, left_w, box_h);

    unsigned long long n = 0;
    Prof *list = profile_array(profiles, &n);
    int total_entries = (int)n + 1;
    if (g_ins.selected_profile < 0) g_ins.selected_profile = 0;
    if (g_ins.selected_profile >= total_entries) g_ins.selected_profile = total_entries - 1;

    const float ix = lx + 9.0f;
    const float iw = left_w - 18.0f;
    const float list_top = top_y + 32.0f;
    const float controls_h = 108.0f; // textfield + 3 rows of buttons + margins
    const float list_h = ins_maxf(60.0f, box_h - 32.0f - controls_h - 8.0f);

    float wheel = ins_consume_wheel();
    const float sys_h = 58.0f;
    const float menu_box_h = ins_maxf(228.0f, box_h - sys_h - 8.0f);
    InsRect list_box = {ix, list_top, iw, list_h};
    InsRect menu_box = {rx, top_y, right_w, menu_box_h};
    if (wheel != 0.0f) {
        if (ins_pt_in(gui->mouse_scene.x, gui->mouse_scene.y, list_box)) {
            g_ins.left_scroll[6] = ins_clampf(g_ins.left_scroll[6] + wheel, 0.0f, g_ins.left_scroll_max[6]);
        } else if (ins_pt_in(gui->mouse_scene.x, gui->mouse_scene.y, menu_box)) {
            g_ins.right_scroll[6] = ins_clampf(g_ins.right_scroll[6] + wheel, 0.0f, g_ins.right_scroll_max[6]);
        }
    }

    const float entry_h = 19.0f;
    float total_list_h = (float)total_entries * entry_h + 4.0f;
    g_ins.left_scroll_max[6] = ins_maxf(0.0f, total_list_h - list_h);
    g_ins.left_scroll[6] = ins_clampf(g_ins.left_scroll[6], 0.0f, g_ins.left_scroll_max[6]);
    g_ins.left_scroll_vis[6] = ins_ease_dt(g_ins.left_scroll_vis[6], g_ins.left_scroll[6], g_ins.last_dt, 16.0f);
    float cscroll = g_ins.left_scroll_vis[6];

    // Subtle dark list well
    ins_fill_rect(nvg, ix, list_top, iw, list_h, ins_col(10, 10, 11, 255), 1.0f);
    ins_stroke_rect(nvg, ix, list_top, iw, list_h, ins_col(26, 26, 28, 255), 1.0f, 1.0f);

    GuiVec2 orig_mouse = gui->mouse_scene;
    bool mouse_in_list = ins_pt_in(orig_mouse.x, orig_mouse.y, list_box);

    nvg_Save(nvg);
    nvg_Scissor(nvg, ix + 1.0f, list_top + 1.0f, iw - 2.0f, list_h - 2.0f);
    if (!mouse_in_list) {
        gui->mouse_scene.x = -99999.0f;
        gui->mouse_scene.y = -99999.0f;
    }

    for (int i = 0; i < total_entries; i++) {
        float ey = ins_floorf(list_top + 2.0f + (float)i * entry_h - cscroll);
        if (ey + entry_h < list_top || ey > list_top + list_h) continue;

        Prof *ent = i ? &list[i - 1] : 0;
        bool sel = (g_ins.selected_profile == i);
        R16t row = {ix + 2.0f, ey, iw - 4.0f, entry_h - 1.0f};
        bool hov = mouse_over_rect_r_local(gui, row);

        if (sel) {
            ins_selected_bar(nvg, row.x, row.y, row.w, row.h, accent);
        } else if (hov) {
            ins_fill_rect(nvg, row.x, row.y, row.w, row.h, ins_pal::item_hover(), 0.0f);
            ins_fill_rect(nvg, row.x, row.y, row.w, 1.0f, ins_pal::item_hover_edge(), 0.0f);
        }

        InsCol row_acc = ins_accent_at(gui, row.x + row.w * 0.5f, row.y + row.h * 0.5f);
        // Right-aligned keybind for non-default profiles
        float name_max_w = row.w - 8.0f;
        if (ent) {
            bool capturing = drag_owner_is(gui, ent);
            const char *kb = capturing ? "..." : (ent->key ? mouse_button_name(ent->key) : "None");
            nvg_FontSize(nvg, 11.0f);
            set_draw_color(window, 0);
            float kw = nvg_text_bounds(nvg, 0.0f, 0.0f, kb, 0, 0);
            if (kw < 22.0f) kw = 22.0f;
            R16t kr = {row.x + row.w - kw - 6.0f, row.y, kw + 4.0f, row.h};
            bool khov = mouse_over_rect_r_local(gui, kr);
            InsCol kc = sel ? ins_sel_text_for(row_acc)
                            : (capturing ? row_acc : (khov ? ins_pal::text_active() : (ent->key ? row_acc : ins_pal::text_dim())));
            nvg_FillColor(nvg, (V4t *)&kc);
            draw_text((WT3 *)window, kr, 2, 0, (void *)kb);
            if (clicked_inside_r_frame_local(gui, kr)) {
                begin_drag(gui, (void *)profile_set_bind(profiles), ent);
            }
            name_max_w = (kr.x - row.x) - 6.0f;
        }

        nvg_FontSize(nvg, 12.5f);
        InsCol tc = sel ? ins_sel_text_for(row_acc) : (hov ? ins_pal::text_active() : ins_pal::text());
        nvg_FillColor(nvg, (V4t *)&tc);
        R16t nr = {row.x + 5.0f, row.y, ins_maxf(10.0f, name_max_w), row.h};
        if (ent) draw_text_sized(window, nr, 0, 0, ent->name, ent->end);
        else draw_text((WT3 *)window, nr, 0, 0, (void *)"default");

        R16t sel_hit = {row.x, row.y, ins_maxf(10.0f, name_max_w + 5.0f), row.h};
        if (clicked_inside_r_frame_local(gui, sel_hit)) {
            g_ins.selected_profile = i;
        }
    }

    gui->mouse_scene = orig_mouse;
    nvg_Restore(nvg);
    ins_scrollbar(nvg, ix + iw - 3.0f, list_top + 2.0f, list_h - 4.0f, cscroll, g_ins.left_scroll_max[6], list_h, accent);

    // Controls below list: TextField + save/load + create/delete + open folder
    float cy = list_top + list_h + 8.0f;
    R16t tf = {ix, cy, iw, 18.0f};
    bool tf_hov = mouse_over_rect_r_local(gui, tf);
    ins_frame(nvg, tf.x, tf.y, tf.w, tf.h, tf_hov);

    bool editing_name = drag_item(gui, window, tf, file_name_text_filter, &g_ins.cfg_name_token);
    if (editing_name) {
        // Mirror edit_text into cfg_name_buf so clicking "create" also works without pressing Enter
        unsigned long long el = libc_strlen(gui->edit_text);
        if (el >= sizeof(g_ins.cfg_name_buf)) el = sizeof(g_ins.cfg_name_buf) - 1;
        libc_memcpy(g_ins.cfg_name_buf, gui->edit_text, el);
        g_ins.cfg_name_buf[el] = 0;

        nvg_FontSize(nvg, 12.5f);
        InsCol wc = ins_pal::text_active();
        nvg_FillColor(nvg, (V4t *)&wc);
        R16t ir = {tf.x + 5.0f, tf.y, tf.w - 10.0f, tf.h};
        draw_clipped_text(gui, window, &ir, 0);

        const char *confirmed = (const char *)take_dragged_item(gui);
        if (confirmed && confirmed[0]) {
            int r = save_profile(confirmed, false, mgr);
            GEv ev = {};
            if (!r) {
                ev.a.p = (void *)confirmed;
                ev.b.i = 1;
                prof_event(mgr, 0xb, &ev);
                gui->profile_refresh_time = -1.0;
                g_ins.cfg_name_buf[0] = 0;
            } else {
                ev.a.i = r;
                ev.b.p = r == 0x3f4 ? (void *)str_profile_name_is_taken : 0;
                prof_event(mgr, 0xc, &ev);
            }
        }
    } else {
        nvg_FontSize(nvg, 12.5f);
        InsCol tc = g_ins.cfg_name_buf[0] ? ins_pal::text() : ins_pal::text_dim();
        nvg_FillColor(nvg, (V4t *)&tc);
        R16t ir = {tf.x + 5.0f, tf.y, tf.w - 10.0f, tf.h};
        draw_text((WT3 *)window, ir, 0, 0, (void *)(g_ins.cfg_name_buf[0] ? g_ins.cfg_name_buf : "config name..."));
    }

    cy += 24.0f;
    float bw2 = ins_floorf((iw - 6.0f) * 0.5f);
    float bh = 18.0f;
    Prof *sel_ent = (g_ins.selected_profile > 0 && (unsigned long long)(g_ins.selected_profile - 1) < n)
                        ? &list[g_ins.selected_profile - 1]
                        : 0;
    const char *sel_name = sel_ent ? sel_ent->name : 0;

    // Row 1: save | load
    if (ins_button(gui, window, "save", InsRect{ix, cy, bw2, bh}, false)) {
        if (!sel_ent) {
            GEv ev = {};
            ev.a.i = 0x1773;
            ev.b.p = (void *)str_default_profile_cannot_be_over;
            prof_event(mgr, 0xc, &ev);
        } else if (get_saved_string() && libc_strcmp(sel_name, get_saved_string()) == 0) {
            int ec = save_profile(sel_name, true, mgr);
            GEv ev = {};
            if (!ec) { ev.a.p = (void *)sel_name; ev.b.i = 1; prof_event(mgr, 0xb, &ev); gui->profile_refresh_time = -1.0; }
            else { ev.a.i = ec; prof_event(mgr, 0xc, &ev); }
        } else {
            ask_sure_before_running_action(gui, mgr, profiles, sel_name, 1);
        }
    }
    if (ins_button(gui, window, "load", InsRect{ix + bw2 + 6.0f, cy, iw - bw2 - 6.0f, bh}, false)) {
        const char *saved = get_saved_string();
        bool same_as_saved = saved && sel_name && libc_strcmp(sel_name, saved) == 0;
        if (get_profile_dirty() && !same_as_saved) {
            ask_sure_before_running_action(gui, mgr, profiles, sel_name, 0);
        } else {
            int ec = load_profile_name(sel_name, mgr);
            GEv ev = {};
            if (!ec) { ev.a.p = (void *)sel_name; ev.b.i = 0; prof_event(mgr, 0xb, &ev); gui->profile_refresh_time = -1.0; }
            else { ev.a.i = ec; prof_event(mgr, 0xc, &ev); }
        }
    }

    // Row 2: create | delete
    cy += bh + 5.0f;
    if (ins_button(gui, window, "create", InsRect{ix, cy, bw2, bh}, false)) {
        if (g_ins.cfg_name_buf[0]) {
            int r = save_profile(g_ins.cfg_name_buf, false, mgr);
            GEv ev = {};
            if (!r) {
                ev.a.p = (void *)g_ins.cfg_name_buf;
                ev.b.i = 1;
                prof_event(mgr, 0xb, &ev);
                gui->profile_refresh_time = -1.0;
                g_ins.cfg_name_buf[0] = 0;
                gui->input_mode = 0;
            } else {
                ev.a.i = r;
                ev.b.p = r == 0x3f4 ? (void *)str_profile_name_is_taken : 0;
                prof_event(mgr, 0xc, &ev);
            }
        } else {
            start_dragging_item_b(gui, (void *)file_name_text_filter, &g_ins.cfg_name_token);
        }
    }
    if (ins_button(gui, window, "delete", InsRect{ix + bw2 + 6.0f, cy, iw - bw2 - 6.0f, bh}, false)) {
        if (sel_ent) {
            ask_sure_before_running_action(gui, mgr, profiles, sel_name, 3);
        } else {
            GEv ev = {};
            ev.a.i = 0x1774;
            ev.b.p = (void *)str_default_profile_cannot_be_dele;
            prof_event(mgr, 0xc, &ev);
        }
    }

    // Row 3: open folder (full width)
    cy += bh + 5.0f;
    if (ins_button(gui, window, "open folder", InsRect{ix, cy, iw, bh}, false)) {
        int ec = open_profiles_folder();
        if (ec) {
            GEv ev = {};
            ev.a.i = ec;
            prof_event(mgr, 0xc, &ev);
        }
    }

    // =========================================================================
    // RIGHT GROUPBOX: menu settings (scrollable so multi-color & stream-proof options never clip into system)
    // =========================================================================
    ins_groupbox_frame(window, "menu settings", rx, top_y, right_w, menu_box_h);

    const float mbody_x = rx + 3.0f;
    const float mbody_y = top_y + 25.0f;
    const float mbody_w = right_w - 6.0f;
    const float mbody_h = menu_box_h - 28.0f;
    g_ins.right_scroll[6] = ins_clampf(g_ins.right_scroll[6], 0.0f, g_ins.right_scroll_max[6]);
    g_ins.right_scroll_vis[6] = ins_ease_dt(g_ins.right_scroll_vis[6], g_ins.right_scroll[6], g_ins.last_dt, 16.0f);
    float mscroll = g_ins.right_scroll_vis[6];

    InsRect mclip = {mbody_x, mbody_y, mbody_w, mbody_h};
    bool mouse_in_menu = ins_pt_in(orig_mouse.x, orig_mouse.y, mclip);

    nvg_Save(nvg);
    nvg_Scissor(nvg, mbody_x, mbody_y, mbody_w, mbody_h);
    nvg_Translate(nvg, 0.0f, -mscroll);
    g_ins.active_scroll_y = mscroll;
    if (mouse_in_menu) {
        gui->mouse_scene.x = orig_mouse.x;
        gui->mouse_scene.y = orig_mouse.y + mscroll;
    } else {
        gui->mouse_scene.x = orig_mouse.x;
        gui->mouse_scene.y = -99999.0f;
    }

    reset_layout_columns(gui);
    R16t mlay = {mbody_x, mbody_y, mbody_w - 4.0f, 100000.0f};
    push_layout_row(gui, mlay, 4.0f, 10.0f);
    pop_layout_row(gui, 1);

    {
        R16t kr = add_cell(gui, 18.0f);
        nvg_FontSize(nvg, 12.5f);
        InsCol lc = ins_pal::text();
        nvg_FillColor(nvg, (V4t *)&lc);
        draw_text((WT3 *)window, kr, 0, 0, (void *)"keybind");
        R16t kb_area = {kr.x + 62.0f, kr.y, kr.w - 62.0f, kr.h};
        draw_module_description(gui, window, ((MgrCfg *)mgr)->set308, gui_module_descriptor, gui_toggle_key, 0, &kb_area);
    }
    W_enumw(window, gui, gui_scale_setting);
    W_enumw(window, gui, gui_accent_mode_setting);
    W_color(window, gui, gui_accent_color_setting);
    if (*(const unsigned *)(gui_accent_mode_setting + 0x30) != 0) {
        W_color(window, gui, gui_accent_color2_setting);
        W_bool(window, gui, gui_accent_color3_enable_setting);
        if (gui_accent_color3_enable_setting[0x18] == 1) {
            W_color(window, gui, gui_accent_color3_setting);
        }
        W_slider(window, gui, gui_accent_speed_setting);
    }
    W_bool(window, gui, gui_allow_input_setting);
    W_bool(window, gui, gui_compact_setting);
    W_bool(window, gui, gui_wide_setting);
    W_bool(window, gui, stream_proof_enabled_setting);
    if (stream_proof_enabled_setting[0x18] == 1) {
        W_bool(window, gui, stream_proof_mute_audio_setting);
        W_bool(window, gui, stream_proof_borderless_setting);
    }
    float menu_used_h = end_layout_row(window, gui);
    g_ins.active_scroll_y = 0.0f;
    gui->mouse_scene = orig_mouse;
    nvg_Restore(nvg);

    g_ins.right_scroll_max[6] = ins_maxf(0.0f, menu_used_h + 6.0f - mbody_h);
    g_ins.right_scroll[6] = ins_clampf(g_ins.right_scroll[6], 0.0f, g_ins.right_scroll_max[6]);
    ins_scrollbar(nvg, rx + right_w - 5.0f, mbody_y + 2.0f, mbody_h - 4.0f, g_ins.right_scroll_vis[6], g_ins.right_scroll_max[6], mbody_h, accent);

    // Lower right GroupBox: system / unhook (matches Insomnia misc system card)
    const float sys_y = top_y + menu_box_h + 8.0f;
    if (sys_y + sys_h <= bot_y + 1.0f) {
        ins_groupbox_frame(window, "system", rx, sys_y, right_w, sys_h);
        if (ins_button(gui, window, "unhook", InsRect{rx + 12.0f, sys_y + 30.0f, right_w - 24.0f, 20.0f}, false)) {
            confirmation_popup_formatted_message(gui, gui, (void *)request_unload, str_unload_starline);
        }
    }
}

extern "C" void draw_gui_frame(GuiState *gui, GWin *window, void *mgr, void *profiles) {
    void *nvg = window->ig;
    nvg_Save(nvg);

    // Delta time & smooth fade-in progress
    float dt = (float)(window->t - gui->card_anim_start_time);
    if (dt < 0.0f || dt > 0.2f) dt = 0.016f;
    gui->card_anim_start_time = window->t;
    g_ins.last_dt = dt;
    g_ins.active_gui = gui;
    g_ins.active_time = window->t;
    float op = gui->card_open_progress + dt / 0.20f;
    gui->card_open_progress = op > 1.0f ? 1.0f : op;

    card_open_animation(window, gui->card_open_progress);

    // Mouse position in logical NanoVG coords (no global scroll!)
    float scale = window->scale > 0.01f ? window->scale : 1.0f;
    R2f m = rot_scale(*(R2f *)&gui->mouse_raw, 1.0f / scale);
    *(R2f *)&gui->mouse_scene = m;
    gui->scroll = 0.0f;
    gui->scroll_max = 0.0f;
    g_ins.active_scroll_y = 0.0f;

    // Window dimensions: fixed 850x600, clamped to the viewport
    const float want_w = 850.0f;
    const float want_h = 600.0f;
    g_ins.win_w = ins_minf(want_w, ins_maxf(400.0f, window->w - 16.0f));
    g_ins.win_h = ins_minf(want_h, ins_maxf(300.0f, window->h - 16.0f));

    if (!g_ins.pos_init) {
        g_ins.win_x = ins_floorf((window->w - g_ins.win_w) * 0.5f);
        g_ins.win_y = ins_floorf((window->h - g_ins.win_h) * 0.5f);
        g_ins.pos_init = true;
    }

    // Keep window clamped inside screen bounds
    float max_x = ins_maxf(4.0f, window->w - g_ins.win_w - 4.0f);
    float max_y = ins_maxf(4.0f, window->h - g_ins.win_h - 4.0f);
    g_ins.win_x = ins_clampf(g_ins.win_x, 4.0f, max_x);
    g_ins.win_y = ins_clampf(g_ins.win_y, 4.0f, max_y);

    // Window header drag handling (outside tab strip)
    if (g_ins.dragging) {
        if (gui->click_capture == 0) {
            g_ins.dragging = false;
        } else {
            g_ins.win_x = ins_clampf(ins_floorf(m.x - g_ins.drag_ox), 4.0f, max_x);
            g_ins.win_y = ins_clampf(ins_floorf(m.y - g_ins.drag_oy), 4.0f, max_y);
        }
    } else if (!popup_is_open(gui) && !g_ins.combo_open && gui->input_mode == 0 &&
               gui->click_capture == 1 && gui->click_consumed == 0) {
        float drag_w = ins_maxf(60.0f, g_ins_tab_strip_left - g_ins.win_x);
        InsRect drag_r = {g_ins.win_x, g_ins.win_y, drag_w, 28.0f};
        if (ins_pt_in(m.x, m.y, drag_r)) {
            g_ins.dragging = true;
            g_ins.drag_ox = m.x - g_ins.win_x;
            g_ins.drag_oy = m.y - g_ins.win_y;
            gui->click_consumed = 1;
        }
    }

    // Block background hits while a floating ComboBox dropdown, IRC popup, or Visual micro-popover is open
    g_ins.combo_blocking = g_ins.combo_open || ins_irc_any_popup_open() || gui_preview_popover_blocking();

    // Smooth open scale (0.965 -> 1.0) & upward glide (+8px -> 0) around window center
    float open_e = ins_ease_out_cubic(gui->card_open_progress);
    bool animating_open = (gui->card_open_progress < 0.999f);
    if (animating_open) {
        float sc = 0.965f + 0.035f * open_e;
        float dy = (1.0f - open_e) * 8.0f;
        float wcx = g_ins.win_x + g_ins.win_w * 0.5f;
        float wcy = g_ins.win_y + g_ins.win_h * 0.5f;
        nvg_Translate(nvg, wcx, wcy + dy);
        nvg_Scale(nvg, sc, sc);
        nvg_Translate(nvg, -wcx, -wcy);
    }

    // Flat square shell: soft shadow + 1px hairline border (no rounded ring)
    ins_drop_shadow(nvg, g_ins.win_x, g_ins.win_y, g_ins.win_w, g_ins.win_h, 5.0f, 16.0f, 0.38f * open_e);
    ins_ring(nvg, g_ins.win_x, g_ins.win_y, g_ins.win_w, g_ins.win_h, 5.0f,
             ins_pal::border_dark(), ins_pal::border_light(), ins_pal::window_bg());

    // Header brand title: "Starline ( [Avatar] username )"
    nvg_FontSize(nvg, 14.0f);
    set_draw_color(window, 1);
    const char *brand = "starline";
    float bw = nvg_text_bounds(nvg, 0.0f, 0.0f, brand, 0, 0);
    InsCol c_title = ins_col(226, 226, 236, 255);
    nvg_FillColor(nvg, (V4t *)&c_title);
    draw_text((WT3 *)window, R16t{g_ins.win_x + 12.0f, g_ins.win_y + 3.0f, bw + 4.0f, 22.0f}, 0, 1, (void *)brand);

    const char *uname = Starline_GetSessionUsername();
    if (!uname || !uname[0]) uname = "user";

    float hx = g_ins.win_x + 12.0f + ins_floorf(bw + 0.5f) + 6.0f;
    nvg_FontSize(nvg, 12.0f);
    set_draw_color(window, 0);
    InsCol c_dim = ins_pal::text_dim();
    nvg_FillColor(nvg, (V4t *)&c_dim);
    float lp_w = nvg_text_bounds(nvg, 0.0f, 0.0f, "(", 0, 0);
    draw_text((WT3 *)window, R16t{hx, g_ins.win_y + 3.0f, lp_w + 2.0f, 22.0f}, 0, 0, (void *)"(");
    hx += lp_w + 3.0f;

    // 16x16 circular user avatar (hot-reloaded from injector)
    const float av_sz = 16.0f;
    const float av_r = av_sz * 0.5f;
    const float av_x = ins_floorf(hx);
    const float av_y = ins_floorf(g_ins.win_y + 6.0f);
    InsCol av_acc = ins_accent_at(gui, av_x + av_r, av_y + av_r);
    int av_img = ins_get_avatar_image(nvg, window->t);
    if (av_img > 0) {
        nvg_BeginPath(nvg);
        nvg_Circle(nvg, av_x + av_r, av_y + av_r, av_r);
        InsPaint ip = nvg_image_pattern(nvg, av_x, av_y, av_sz, av_sz, 0.0f, av_img, 1.0f);
        nvg_FillPaint(nvg, ip);
        nvg_Fill(nvg);
    } else {
        InsCol av_bg = ins_col(26, 26, 32, 255);
        nvg_BeginPath(nvg);
        nvg_Circle(nvg, av_x + av_r, av_y + av_r, av_r);
        nvg_FillColor(nvg, (V4t *)&av_bg);
        nvg_Fill(nvg);
        char init_s[2] = { (uname[0] >= 'a' && uname[0] <= 'z') ? (char)(uname[0] - 32) : uname[0], 0 };
        nvg_FontSize(nvg, 9.5f);
        nvg_FillColor(nvg, (V4t *)&av_acc);
        draw_text((WT3 *)window, R16t{av_x, av_y - 0.5f, av_sz, av_sz}, 1, 1, (void *)init_s);
    }
    InsCol av_ring = ins_scale_col(av_acc, 0.85f, 0.9f);
    nvg_BeginPath(nvg);
    nvg_Circle(nvg, av_x + av_r, av_y + av_r, av_r);
    nvg_StrokeColor(nvg, (V4t *)&av_ring);
    nvg_StrokeWidth(nvg, 1.0f);
    nvg_Stroke(nvg);
    hx += av_sz + 4.0f;

    nvg_FontSize(nvg, 12.0f);
    set_draw_color(window, 0);
    float uw = nvg_text_bounds(nvg, 0.0f, 0.0f, uname, 0, 0);
    if (uw > 96.0f) uw = 96.0f;
    InsCol c_user = ins_col(196, 196, 208, 255);
    nvg_FillColor(nvg, (V4t *)&c_user);
    draw_text((WT3 *)window, R16t{hx, g_ins.win_y + 3.0f, uw + 2.0f, 22.0f}, 0, 0, (void *)uname);
    hx += uw + 3.0f;

    nvg_FillColor(nvg, (V4t *)&c_dim);
    draw_text((WT3 *)window, R16t{hx, g_ins.win_y + 3.0f, 10.0f, 22.0f}, 0, 0, (void *)")");

    // Header top-right tabs & full-width 1px separator line (adapts to multi-color gradient)
    draw_tab_bar(gui, (WT3 *)window, dt);
    ins_accent_line(nvg, g_ins.win_x + 6.0f, g_ins.win_y + 28.0f, g_ins.win_w - 12.0f, 1.0f, 0.95f);


    // Active tab page content + smooth tab transition animation
    unsigned long long cat = gui->selected_tab;
    if (cat >= 9) cat = 0;
    unsigned kind = (unsigned)kInsTabs[cat].kind;
    StarlineIrc_SetUiOpenState(1, kind == 7 ? 1 : 0);

    if (g_ins.last_tab != cat) {
        g_ins.last_tab = cat;
        g_ins.tab_anim = 0.0f;
    }
    g_ins.tab_anim = ins_clampf(g_ins.tab_anim + dt / 0.16f, 0.0f, 1.0f);
    float te = ins_ease_out_cubic(g_ins.tab_anim);

    nvg_Save(nvg);
    if (g_ins.tab_anim < 0.999f) {
        nvg_GlobalAlpha(nvg, open_e * (0.45f + 0.55f * te));
        nvg_Translate(nvg, 0.0f, (1.0f - te) * 6.0f);
    }
    if (kind < 6) {
        draw_module_cards(gui, window, mgr, kind, dt);
    } else if (kind == 6) {
        draw_insomnia_config_page(gui, window, mgr, profiles);
    } else if (kind == 7) {
        ins_draw_irc_page(gui, window, dt);
    } else if (kind == 8) {
        ins_draw_list_page(gui, window, dt);
    }
    nvg_Restore(nvg);

    // Render deferred floating ComboBox dropdown, IRC popups, Visual micro-popovers & ColorTooltip outside clips
    ins_render_floating_overlays(gui, window, window->w, window->h);

    // Toast cleanup (sliders now show inline value directly in Insomnia style)
    gui->toast_visible = 0;
    gui->toast_fade = 0.0f;

    nvg_Restore(nvg);

    // Modal popups (ColorPicker4, Confirm dialog, Text prompt, Searchable list picker)
    if (popup_is_open(gui)) {
        nvg_Save(nvg);
        reset_layout_columns(gui);
        close_popup_animated(gui, window);
        nvg_Restore(nvg);
    }

    mark_click_consumed(gui);
    gui->click_consumed = gui->click_capture;
    g_ins.rclick_prev = g_ins.rclick_down;
}
