// GUI: Insomnia-styled text widgets - section labels, square checkboxes, framed sliders, keybinds.
#include "starline/engine.h"
#include "starline/gui_state.h"
#include "starline/insomnia_ui.h"

FN(unsigned long long, libc_strlen, (const char *str));
// file-name text filter: printable, no slashes, max 15 chars
extern "C" void file_name_text_filter(char *buf, char character) {
    unsigned long long n = libc_strlen(buf);
    unsigned char lng = n >= 0xf;
    unsigned char np = (unsigned char)(character - 0x20) >= 0x5f;
    if (np | lng) return;
    if (character == 0x2f || character == 0x5c) return;
    buf[n] = character;
}

struct R16c { float x, y, w, h; };
struct V4 { float x, y, z, w; };
FN(R16c, add_cell, (const void *src, float f));
FN(V4, nvg_rgba_f, (float r, float g, float b, float a));
FN(void, nvg_FillColor, (void *nvg, V4 *c));
FN(void, nvg_FontSize, (void *nvg, float f));
FN(float, draw_text, (void *window, R16c r, int a, int b, void *x));

// Insomnia section header: subtle title + thin 1px separator line
extern "C" float draw_section_label(const void *src, void **window, void *other_object) {
    void *nvg = window[0];
    R16c r = add_cell(src, 18.0f);
    InsCol c = ins_pal::text_group();
    nvg_FillColor(nvg, (V4 *)&c);
    nvg_FontSize(nvg, 12.0f);
    R16c tr = {r.x, r.y + 1.0f, r.w, 13.0f};
    float end_x = draw_text(window, tr, 0, 1, other_object);
    if (ins_accent_is_gradient()) {
        ins_accent_fill_rect(nvg, r.x, r.y + 16.0f, r.w, 1.0f, 0.0f, 0.95f, 0.60f);
    } else {
        ins_fill_rect(nvg, r.x, r.y + 16.0f, r.w, 1.0f, ins_pal::group_light(), 0.0f);
    }
    return end_x;
}

FN(void *, libc_malloc, (unsigned long long n));
FN(void, libc_free, (void *ptr));
FN(void *, libc_memcpy, (void *dest, const void *src, unsigned long long n));
FN(void, confirmation_popup_formatted_message, (void *gui, void *object, void *other_object, const char *fmt, ...));
FN(void, run_confirmed_profile_action, (void *p));
extern "C" const int format_string_offsets[];
extern "C" const char str_default[];
struct Confirm { GuiState *gui; void *module_manager; void *profile_list; char *name; int kind; };

extern "C" void ask_sure_before_running_action(GuiState *gui, void *module_manager, void *profile_list, const char *name, int kind) {
    Confirm *c = (Confirm *)libc_malloc(0x28);
    if (!c) return;
    c->gui = gui; c->module_manager = module_manager; c->profile_list = profile_list; c->name = 0; c->kind = kind;
    if (name) {
        unsigned long long n = libc_strlen(name);
        char *s = (char *)libc_malloc(n + 1);
        if (!s) { libc_free(c); return; }
        libc_memcpy(s, name, n);
        s[n] = 0;
        c->name = s;
    } else {
        name = str_default;
    }
    const char *fmt = (const char *)format_string_offsets + format_string_offsets[(unsigned)kind];
    confirmation_popup_formatted_message(gui, c, (void *)run_confirmed_profile_action, fmt, name);
}

FN(int, load_profile_name, (const char *name, void *mods));
FN(int, save_profile, (const char *name, bool text, void *mods));
FN(int, open_profiles_folder, ());
FN(int, delete_profile_file, (const char *name));
FN(void, dispatch_event, (void *mgr, void *object));
struct ProfEvent { int type; int padding_04; union { int code; const char *name; }; int kind; char rest[0x2c]; };

extern "C" void run_confirmed_profile_action(void *cv) {
    Confirm *c = (Confirm *)cv;
    int error_code;
    switch ((unsigned)c->kind) {
    case 0: error_code = load_profile_name(c->name, c->module_manager); break;
    case 1: error_code = save_profile(c->name, true, c->module_manager); break;
    case 2: error_code = open_profiles_folder(); break;
    case 3: error_code = delete_profile_file(c->name); break;
    default: error_code = 0; goto ok;
    }
    if (error_code) {
        ProfEvent e = {};
        e.type = 0xc;
        e.code = error_code;
        dispatch_event(c->module_manager, &e);
        goto done;
    }
ok:
    {
        ProfEvent e = {};
        e.type = 0xb;
        e.name = c->name;
        e.kind = c->kind;
        dispatch_event(c->module_manager, &e);
    }
done:
    c->gui->profile_refresh_time = -1.0;
    libc_free(c->name);
    libc_free(c);
}

// ---- Insomnia 14x14 square checkbox toggle; returns true when clicked ----
struct Anim { float pos; int padding_04; double last; };
struct WT2 { void *ig; double t; };
FN(bool, mouse_over_rect_r, (GuiState *gui, const R16c *r));
FN(unsigned char, clicked_inside_r_frame, (GuiState *gui, R16c r));

extern "C" bool draw_animated_description(GuiState *gui, WT2 *window, R16c *r, Anim *an, unsigned char *val) {
    void *nvg = window->ig;
    bool hov = mouse_over_rect_r(gui, r);
    bool clicked = clicked_inside_r_frame(gui, *r);
    if (clicked) *val ^= 1;
    float target = *val ? 1.0f : 0.0f;
    float anim_pos = target;
    if (an) {
        float dt = (float)(window->t - an->last);
        if (dt < 0.0f || dt > 0.25f) an->pos = target;
        else an->pos = ins_ease_dt(ins_clampf(an->pos, 0.0f, 1.0f), target, dt, 18.0f);
        an->last = window->t;
        anim_pos = an->pos;
    }
    float bx = r->x;
    float by = r->y + ins_floorf((r->h - 14.0f) * 0.5f);
    ins_checkbox_box_anim(nvg, bx, by, anim_pos, hov, ins_accent(gui));
    return clicked;
}

// ---- legacy module header helper (retained for ABI completeness, Insomnia styled) ----
FN(R16c, make_rect, (float x, float y, float w, float h));
FN(float, nvg_text_bounds, (void *nvg, float x, float y, const char *text, const char *end, const float *bounds));
struct ModHdr { char padding_00[0x40]; unsigned char expanded; char padding_41[0x1b7]; void *settings; };
extern "C" float draw_module_header(GuiState *gui, WT2 *window, ModHdr *m, const R16c *r, float fsz, const V4 *col, const V4 *hcol,
                                    const char *text) {
    void *nvg = window->ig;
    nvg_FontSize(nvg, fsz);
    bool hov = mouse_over_rect_r(gui, r);
    V4 c = *(hov ? hcol : col);
    nvg_FillColor(nvg, &c);
    if (m->settings && clicked_inside_r_frame(gui, *r)) m->expanded ^= 1;
    return draw_text(window, *r, 0, 0, (void *)text);
}

// ---- Insomnia key-bind button ("..." while capturing, "None" when unbound) + optional "hold" toggle ----
FN(void, set_draw_color, (void *window, unsigned col));
FN(bool, drag_owner_is, (GuiState *gui, void *object));
FN(void, begin_drag, (GuiState *gui, void *object, void *other_object));
FN(float, libc_ceilf, (float x));
FN(const char *, mouse_button_name, (int key));

extern "C" void draw_module_description(GuiState *gui, WT2 *window, void *cbArg, void *target, int key, unsigned char *hold, const R16c *r) {
    void *nvg = window->ig;
    InsCol accent = ins_accent_at(gui, r->x + r->w * 0.5f, r->y + r->h * 0.5f);
    nvg_FontSize(nvg, 11.5f);
    set_draw_color(window, 0);

    bool capturing = drag_owner_is(gui, target);
    const char *kb_text = capturing ? "..." : (key ? mouse_button_name(key) : "None");
    float kb_tw = libc_ceilf(nvg_text_bounds(nvg, 0.0f, 0.0f, kb_text, 0, 0));
    float kb_w = ins_maxf(38.0f, kb_tw + 12.0f);

    float hold_w = 0.0f;
    if (key && hold) hold_w = 36.0f;
    float right_edge = r->x + r->w;

    // Optional right-most "hold" button when a key is bound
    if (key && hold) {
        R16c hb = {right_edge - hold_w, r->y + 1.0f, hold_w, r->h - 2.0f};
        bool hhov = mouse_over_rect_r(gui, &hb);
        ins_frame(nvg, hb.x, hb.y, hb.w, hb.h, hhov);
        if (*hold) {
            ins_accent_fill_rect(nvg, hb.x + 1.0f, hb.y + hb.h - 2.0f, hb.w - 2.0f, 1.0f, 0.0f, 1.0f, 1.0f);
        }
        InsCol htc = *hold ? accent : (hhov ? ins_pal::text_active() : ins_pal::text_dim());
        nvg_FillColor(nvg, (V4 *)&htc);
        draw_text(window, hb, 1, 0, (void *)"hold");
        if (clicked_inside_r_frame(gui, hb)) *hold ^= 1;
        right_edge = hb.x - 4.0f;
    } else if (!key && hold) {
        *hold = 0;
    }

    R16c btn = {right_edge - kb_w, r->y + 1.0f, kb_w, r->h - 2.0f};
    bool bhov = mouse_over_rect_r(gui, &btn);
    ins_frame(nvg, btn.x, btn.y, btn.w, btn.h, bhov);
    InsCol btc = capturing ? accent : (bhov ? ins_pal::text_active() : (key ? accent : ins_pal::text_dim()));
    nvg_FillColor(nvg, (V4 *)&btc);
    draw_text(window, btn, 1, 0, (void *)kb_text);
    if (clicked_inside_r_frame(gui, btn)) begin_drag(gui, cbArg, target);
}

// ---- Insomnia Checkbox row: 14x14 square checkbox on LEFT + label on RIGHT (bold white when ON) ----
extern "C" bool draw_toggle_row(GuiState *gui, WT2 *window, const char *label, Anim *an, unsigned char *val) {
    void *nvg = window->ig;
    R16c r = add_cell(gui, 18.0f);
    bool hov = mouse_over_rect_r(gui, &r);
    bool clicked = clicked_inside_r_frame(gui, r);
    if (clicked) *val ^= 1;
    bool on = (*val != 0);
    float target = on ? 1.0f : 0.0f;
    float anim_pos = target;
    if (an) {
        float dt = (float)(window->t - an->last);
        if (dt < 0.0f || dt > 0.25f) an->pos = target;
        else an->pos = ins_ease_dt(ins_clampf(an->pos, 0.0f, 1.0f), target, dt, 18.0f);
        an->last = window->t;
        anim_pos = an->pos;
    }

    float by = r.y + ins_floorf((r.h - 14.0f) * 0.5f);
    ins_checkbox_box_anim(nvg, r.x, by, anim_pos, hov, ins_accent(gui));

    nvg_FontSize(nvg, 13.0f);
    InsCol tc = on ? ins_pal::text_active() : (hov ? ins_col(226, 226, 232, 255) : ins_pal::text());
    nvg_FillColor(nvg, (V4 *)&tc);
    R16c lr = {r.x + 21.0f, r.y, ins_maxf(10.0f, r.w - 21.0f), r.h};
    draw_text(window, lr, 0, on ? 1 : 0, (void *)label);
    return clicked;
}

// ---- Insomnia float slider: label above, dark bordered bar with gradient fill + centered value text ----
struct SAnim { unsigned char active; char padding_01[3]; float pos; double last; };
FN(unsigned char, draw_slider_track, (GuiState *gui, R16c track, R16c hit, float lo, float hi, float step, float scale, SAnim *an, float *val));
FN(float, limit_rotation_delta, (float lo, float hi, float x));
FN(float, lerp_clamped_float, (float a, float b, float t));
FN(bool, dragged_item_is, (GuiState *gui, void *item));
FN(int, libc_snprintf, (char *buf, unsigned long long n, const char *fmt, ...));
extern "C" const char fmt_float_2dp[];
extern "C" char value_label_buffer[];

extern "C" unsigned char draw_slider_row(GuiState *gui, WT2 *window, const char *label, const char *fmt, SAnim *active, float lo, float hi,
                                         float step, float scale, float *val) {
    void *nvg = window->ig;
    R16c r = add_cell(gui, 28.0f);

    // Label line on top
    nvg_FontSize(nvg, 12.5f);
    InsCol lc = ins_pal::text();
    nvg_FillColor(nvg, (V4 *)&lc);
    R16c lr = {r.x, r.y, r.w, 14.0f};
    draw_text(window, lr, 0, 0, (void *)label);

    // Framed slider bar below (matches Insomnia fps limit bar)
    R16c track = {r.x, r.y + 16.0f, r.w, 10.0f};
    R16c hit = {r.x, r.y + 13.0f, r.w, 16.0f};
    bool hov = mouse_over_rect_r(gui, &hit) || (active->active != 0);

    float span = hi - lo;
    float t = (span > 1e-6f || span < -1e-6f) ? limit_rotation_delta(0.0f, 1.0f, (*val - lo) / span) : 0.0f;
    float dt = (float)(window->t - active->last);
    if (dt < 0.0f || dt > 0.2f) dt = 0.016f;
    float pos = lerp_clamped_float(active->pos, t, dt / 0.06f);
    active->pos = pos;
    active->last = window->t;

    // 1px black border + dark gradient empty track
    ins_fill_rect(nvg, track.x, track.y, track.w, track.h, ins_pal::frame_border(), 1.0f);
    ins_vgrad(nvg, track.x + 1.0f, track.y + 1.0f, track.w - 2.0f, track.h - 2.0f,
              hov ? ins_col(28, 28, 30, 255) : ins_col(24, 24, 24, 255),
              hov ? ins_col(18, 18, 20, 255) : ins_col(16, 16, 16, 255), 0.0f);

    // Filled gradient bar
    float fill_w = ins_floorf((track.w - 2.0f) * pos);
    if (fill_w > 0.0f) {
        ins_accent_slider_bar(nvg, track.x + 1.0f, track.y + 1.0f, fill_w, track.h - 2.0f, hov);
    }

    unsigned char res = draw_slider_track(gui, track, hit, lo, hi, step, scale, active, val);

    // Value string centered directly on the slider bar (and edit text when Ctrl+click typing)
    const char *text;
    bool typing = dragged_item_is(gui, val);
    if (typing) {
        libc_snprintf(value_label_buffer, 0x40, "%s_", gui->edit_text);
        text = value_label_buffer;
    } else {
        float v = *val;
        float shown = scale != 0.0f ? scale * v : v;
        libc_snprintf(value_label_buffer, 0x40, fmt ? fmt : fmt_float_2dp, (double)shown);
        text = value_label_buffer;
    }

    nvg_FontSize(nvg, 11.5f);
    R16c tr = {track.x, track.y - 2.0f, track.w, track.h + 3.0f};
    // Subtle 1px drop shadow so value stays razor-sharp over both dark track and lavender fill
    InsCol sh = ins_col(0, 0, 0, 220);
    nvg_FillColor(nvg, (V4 *)&sh);
    draw_text(window, R16c{tr.x + 1.0f, tr.y + 1.0f, tr.w, tr.h}, 1, 0, (void *)text);
    InsCol vc = (typing || hov) ? ins_pal::text_active() : ins_pal::text();
    nvg_FillColor(nvg, (V4 *)&vc);
    draw_text(window, tr, 1, 0, (void *)text);
    return res;
}
