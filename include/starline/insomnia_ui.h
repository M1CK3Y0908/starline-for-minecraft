// Insomnia.rip ClickGUI theme, NanoVG primitives, shared window/scroll/animation state,
// and deferred floating overlays (ComboBox dropdown, ColorTooltip, and IRC overlays).
#pragma once
#include "starline/engine.h"
#include "starline/gui_state.h"

struct InsRect { float x, y, w, h; };
// Header strip height: brand + icon/label tab bar. Every page starts below it.
#define INS_HEADER_H 70.0f
#define INS_TITLE_W 115.0f
struct InsCol { float r, g, b, a; };
struct InsPaint { float v[19]; };

// Insomnia RGBA helper (0..255 -> 0..1)
static inline InsCol ins_col(int r, int g, int b, int a = 255) {
    return InsCol{r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f};
}

static inline float ins_clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline float ins_floorf(float x) {
    int i = (int)x;
    return (float)(x < (float)i ? i - 1 : i);
}

static inline float ins_minf(float a, float b) { return a < b ? a : b; }
static inline float ins_maxf(float a, float b) { return a > b ? a : b; }

static inline float ins_lerpf(float a, float b, float t) {
    t = ins_clampf(t, 0.0f, 1.0f);
    return a + (b - a) * t;
}

static inline float ins_ease_dt(float cur, float target, float dt, float speed) {
    float k = ins_clampf(dt * speed, 0.0f, 1.0f);
    // Smooth exponential-like approximation without CRT expf
    float s = 1.0f - (1.0f - k) * (1.0f - k);
    float diff = target - cur;
    if (diff > -0.02f && diff < 0.02f) return target;
    return cur + diff * s;
}

static inline float ins_ease_out_cubic(float t) {
    t = ins_clampf(t, 0.0f, 1.0f);
    float inv = 1.0f - t;
    return 1.0f - inv * inv * inv;
}

static inline InsCol ins_lerp_col(InsCol a, InsCol b, float t) {
    t = ins_clampf(t, 0.0f, 1.0f);
    return InsCol{
        a.r + (b.r - a.r) * t,
        a.g + (b.g - a.g) * t,
        a.b + (b.b - a.b) * t,
        a.a + (b.a - a.a) * t
    };
}

static inline bool ins_pt_in(float mx, float my, InsRect r) {
    return mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h;
}

// Flat monochrome palette: #191919 backgrounds, #585858 text, #797979 hover, #D8D8D8 active
namespace ins_pal {
static inline InsCol window_bg()       { return ins_col(25, 25, 25, 255); }
static inline InsCol main_bg()         { return ins_col(13, 13, 13, 128); }   // #0d0d0d at 50%
static inline InsCol border_dark()     { return ins_col(7, 7, 9, 255); }
static inline InsCol border_light()    { return ins_col(30, 30, 36, 255); }
static inline InsCol group_dark()      { return ins_col(25, 25, 25, 255); }
static inline InsCol group_light()     { return ins_col(30, 30, 36, 255); }
static inline InsCol line()            { return ins_col(40, 40, 40, 255); }
static inline InsCol divider()         { return ins_col(40, 40, 40, 255); }   // #282828
static inline InsCol frame_border()    { return ins_col(6, 6, 8, 255); }
static inline InsCol frame_top()       { return ins_col(25, 25, 25, 255); }
static inline InsCol frame_bottom()    { return ins_col(25, 25, 25, 255); }
static inline InsCol frame_top_hov()   { return ins_col(121, 121, 121, 255); }
static inline InsCol frame_bot_hov()   { return ins_col(121, 121, 121, 255); }
static inline InsCol box_off_top()     { return ins_col(25, 25, 25, 255); }
static inline InsCol box_off_mid()     { return ins_col(25, 25, 25, 255); }
static inline InsCol box_off_bot()     { return ins_col(25, 25, 25, 255); }
static inline InsCol default_accent()  { return ins_col(216, 216, 216, 255); }
static inline InsCol text()            { return ins_col(88, 88, 88, 255); }
static inline InsCol text_hover()      { return ins_col(121, 121, 121, 255); }
static inline InsCol text_active()     { return ins_col(216, 216, 216, 255); }
static inline InsCol text_title()      { return ins_col(88, 88, 88, 255); }
static inline InsCol text_dim()        { return ins_col(88, 88, 88, 255); }
static inline InsCol text_tab()        { return ins_col(88, 88, 88, 255); }
static inline InsCol text_group()      { return ins_col(88, 88, 88, 255); }
static inline InsCol text_selected()   { return ins_col(10, 10, 20, 255); }
static inline InsCol popup_border()    { return ins_col(36, 36, 44, 255); }
static inline InsCol popup_bg()        { return ins_col(25, 25, 25, 255); }
static inline InsCol popup_picker_bg() { return ins_col(25, 25, 25, 255); }
static inline InsCol tooltip_bg()      { return ins_col(25, 25, 25, 255); }
static inline InsCol field_bg()        { return ins_col(25, 25, 25, 255); }
static inline InsCol item_hover()      { return ins_col(25, 25, 25, 255); }
static inline InsCol item_hover_edge() { return ins_col(42, 42, 50, 255); }
static inline InsCol danger()          { return ins_col(224, 82, 82, 255); }
static inline InsCol danger_hov()      { return ins_col(245, 104, 104, 255); }
static inline InsCol online_green()    { return ins_col(96, 214, 132, 255); }
} // namespace ins_pal

// Active accent color (respects gui->accent_color with Insomnia lavender fallback)
static inline InsCol ins_accent(const GuiState *gui) {
    if (!gui) return ins_pal::default_accent();
    float r = gui->accent_color.r;
    float g = gui->accent_color.g;
    float b = gui->accent_color.b;
    if (r == 0.0f && g == 0.0f && b == 0.0f) return ins_pal::default_accent();
    return InsCol{ins_clampf(r, 0.0f, 1.0f), ins_clampf(g, 0.0f, 1.0f), ins_clampf(b, 0.0f, 1.0f), 1.0f};
}

static inline InsCol ins_scale_col(InsCol c, float k, float a = 1.0f) {
    return InsCol{ins_clampf(c.r * k, 0.0f, 1.0f), ins_clampf(c.g * k, 0.0f, 1.0f), ins_clampf(c.b * k, 0.0f, 1.0f), a};
}

static inline InsCol ins_sel_text_for(InsCol accent) {
    float lum = 0.299f * accent.r + 0.587f * accent.g + 0.114f * accent.b;
    return lum > 0.42f ? ins_pal::text_selected() : ins_pal::text_active();
}

// Shared Insomnia UI state (lives outside GuiState to preserve all GuiState ABI offsets)
struct InsomniaState {
    // Draggable window rect (screen-logical coords)
    bool pos_init;
    bool dragging;
    float win_x, win_y;
    float win_w, win_h;
    float drag_ox, drag_oy;

    // Raw input helpers from handle_gui_input
    float wheel_accum;
    unsigned char rclick_down;
    unsigned char rclick_prev;

    // Per-category scroll (target + smooth visual) & selected module
    // Indices 0..5 = combat, move, visual, block, utility, env; 6 = config; 7 = irc; 8 = list
    float left_scroll[9];
    float left_scroll_vis[9];
    float left_scroll_max[9];
    float right_scroll[9];
    float right_scroll_vis[9];
    float right_scroll_max[9];
    void *selected_mod[6];

    // Smooth UI animations
    bool tab_ul_init;
    float tab_ul_x;
    float tab_ul_w;
    unsigned long long last_tab;
    float tab_anim;           // 0..1 page transition
    float mod_anim;           // 0..1 right-pane transition on module switch
    float mod_sel_y_vis[6];   // sliding selection indicator Y in module list
    bool  mod_sel_init[6];
    float combo_anim;         // 0..1 floating dropdown open animation
    float last_dt;

    // Active right-pane scroll offset while drawing widget rows
    float active_scroll_y;

    // Config tab state
    int selected_profile;
    char cfg_name_buf[32];
    int cfg_name_token;

    // Floating ComboBox dropdown overlay
    bool combo_open;
    bool combo_blocking;
    void *combo_id;
    InsRect combo_anchor;
    const char **combo_items;
    unsigned combo_count;
    int *combo_sel;
    bool combo_opt;
    bool combo_changed;
    void *combo_changed_id;
    bool combo_opened_this_frame;

    // Floating ColorTooltip overlay
    bool tooltip_pending;
    float tooltip_r, tooltip_g, tooltip_b, tooltip_a;
    float tooltip_mx, tooltip_my;

    // Floating ColorPicker4 anchor & HSV drag state
    bool picker_has_anchor;
    float picker_x, picker_y;
    float pk_h, pk_s, pk_v;
    int pk_drag; // 0 none, 1 SV, 2 Hue
    void *pk_last_ctx;
    double pk_last_open_time;

    // Header user avatar (hot-reloaded from %TEMP%\starline_avatar.png / session.ini)
    int avatar_img;
    unsigned long avatar_mtime_lo;
    unsigned long avatar_mtime_hi;
    unsigned long avatar_fsize;
    double avatar_last_check;

    // Active frame context for ClickGUI multi-color directional accent gradients
    const GuiState *active_gui;
    double active_time;
};

extern "C" {
extern InsomniaState g_ins;

// Resource teardown (called on GL thread during unhook)
void ins_shutdown_resources(void *nvg);

// Multi-color directional ClickGUI accent gradient helpers
bool ins_accent_is_gradient(void);
InsCol ins_accent_at(const GuiState *gui, float x, float y);
void ins_accent_fill_rect(void *nvg, float x, float y, float w, float h, float r, float bright, float alpha);
void ins_accent_line(void *nvg, float x, float y, float w, float h, float alpha);
void ins_accent_slider_bar(void *nvg, float x, float y, float w, float h, bool hovered);

// Refresh/load header avatar image into NanoVG
int ins_get_avatar_image(void *nvg, double now);

// Input hooks called from gui_layout.cpp
void ins_push_wheel(float delta);
float ins_consume_wheel();
void ins_set_rclick(unsigned char down);
bool ins_rclicked_in(GuiState *gui, InsRect r);
bool ins_combo_is_open();
bool ins_combo_is_blocking();
void ins_combo_close();

// Floating combo & tooltip & picker registration
void ins_combo_toggle(void *id, InsRect anchor_scrolled, unsigned count, const char **items, int *sel, bool opt);
bool ins_combo_take_changed(void *id);
void ins_queue_color_tooltip(float r, float g, float b, float a, float mx, float my);
void ins_set_picker_anchor(float sx, float sy);

// Deferred overlay rendering (called at end of draw_gui_frame, outside groupbox clips)
void ins_render_floating_overlays(GuiState *gui, void *window, float screen_w, float screen_h);

// ClickGUI IRC tab hooks (implemented in gui_irc.cpp)
static inline bool ins_is_list_tab(const GuiState *gui) { return gui && gui->selected_tab == 6; }
static inline bool ins_is_irc_tab(const GuiState *gui) { return gui && gui->selected_tab == 8; }
void ins_draw_list_page(GuiState *gui, void *window, float dt);
bool ins_list_handle_input(GuiState *gui, void *in_ev);
void ins_list_on_gui_close(void);
void ins_draw_irc_page(GuiState *gui, void *window, float dt);
void ins_irc_render_overlays(GuiState *gui, void *window, float screen_w, float screen_h);
bool ins_irc_handle_input(GuiState *gui, void *in_ev);
bool ins_irc_any_popup_open();
void ins_irc_close_popups();
void ins_irc_on_gui_close();
float ins_irc_measure_rich_line(void *window, const char *text, float font_sz);
float ins_irc_layout_rich_text(void *window, const char *text, float x0, float y0, float max_w,
                               float font_sz, float line_h, InsCol base_col, InsCol accent, bool do_draw);

// Insomnia HUD Notification API (implemented in notifications.cpp)
enum {
    STARLINE_NOTE_PROFILE   = 0,
    STARLINE_NOTE_INFO      = 1,
    STARLINE_NOTE_ERROR     = 2,
    STARLINE_NOTE_ENABLED   = 3,
    STARLINE_NOTE_DISABLED  = 4,
    STARLINE_NOTE_IRC       = 5,
    STARLINE_NOTE_BEDWARS   = 6,
    STARLINE_NOTE_SKYWARS   = 7,
    STARLINE_NOTE_ANTICHEAT = 8
};
void Starline_PushNotification(int kind, const char *tag, const char *text, float duration_sec);

// HSV <-> RGB helpers (zero CRT math)
void ins_rgb_to_hsv(float r, float g, float b, float *h, float *s, float *v);
void ins_hsv_to_rgb(float h, float s, float v, float *r, float *g, float *b);

// NanoVG Insomnia drawing primitives
void ins_drop_shadow(void *nvg, float x, float y, float w, float h, float r, float blur, float alpha);
void ins_fill_rect(void *nvg, float x, float y, float w, float h, InsCol c, float r);
void ins_stroke_rect(void *nvg, float x, float y, float w, float h, InsCol c, float width, float r);
void ins_vgrad(void *nvg, float x, float y, float w, float h, InsCol top, InsCol bot, float r);
void ins_hgrad(void *nvg, float x, float y, float w, float h, InsCol left, InsCol right, float r);
void ins_ring(void *nvg, float x, float y, float w, float h, float r, InsCol outer, InsCol mid, InsCol inner);
void ins_frame(void *nvg, float x, float y, float w, float h, bool hovered);
void ins_groupbox_frame(void *window, const char *title, float x, float y, float w, float h);
void ins_checkbox_box(void *nvg, float x, float y, bool checked, bool hovered, InsCol accent);
void ins_checkbox_box_anim(void *nvg, float x, float y, float t, bool hovered, InsCol accent);
void ins_gear_icon(void *nvg, float x, float y, bool selected, bool hovered, InsCol accent);
void ins_selected_bar(void *nvg, float x, float y, float w, float h, InsCol accent);
void ins_scrollbar(void *nvg, float x, float y, float h, float scroll, float scroll_max, float view_h, InsCol accent);
void ins_checkerboard(void *nvg, float x, float y, float w, float h, float cell);
void ins_bar_arrows(void *nvg, float bar_x, float cy, float bar_w);
bool ins_button(GuiState *gui, void *window, const char *label, InsRect r, bool danger);
}
