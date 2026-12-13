// Notifications — Insomnia-styled adaptive HUD pop-up notifications in top-left corner.
// Supports module toggles, profiles, errors, friends, IRC live alerts (with official Google Noto Emoji),
// BedWars, SkyWars, and AntiCheat alerts with per-notification custom durations and adaptive sizing.
#include "starline/engine.h"
#include "starline/insomnia_ui.h"

struct Module { const char *name; char padding_08[8]; int category; int padding_14; int flags; int padding_1c; unsigned char hidden; };
struct ToggleEvt { char padding_00[0x10]; Module *mod; unsigned char on; };
struct Recent { const char *name; int count; };
struct Note { int kind; char text[0x68]; float age; }; // legacy .bss layout preserved
struct ProfileEvt { char padding_00[8]; const char *name; unsigned status; };
struct ErrorEvt { char padding_00[8]; int code; int padding_0c; const char *msg; };
struct FriendEvt { char padding_00[8]; unsigned char added; };

struct NotifSliderSetting {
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

extern "C" NotifSliderSetting notifications_duration_setting = {
    {}, "Duration", "%.1fs", 0.5f, 1.0f, 1.5f, 12.0f, 4.0f, 4.0f, {}
};

S(fmt_str_str);                    // "%s %s"
S(str_default_in_notifications);   // "Default"
S(str_s_in_notifications);         // "%s"
S(str_error_code_d);               // "Error code %d"
extern "C" const char *const ptr_to_str_loaded_profile[2]; // "Loaded profile", "Saved profile"
extern "C" char gui_module_descriptor[];
extern "C" unsigned char notifications_hide_flagged_hidden_modules, notifications_hide_flagged_hidden_modules_second;
extern "C" unsigned char notifications_per_category, notifications_per_category_second, notifications_per_category_third, notifications_per_category_fourth, notifications_per_category_fifth;
extern "C" unsigned char notifications_gui_hint_shown;
extern "C" Recent notifications_last_enabled;
extern "C" Recent notifications_last_disabled;
extern "C" int *const ptr_to_gui_module_descriptor;
S(str_press_s_to_open_gui);
static unsigned char notifications_hint_done;

S(str_enabled_in_notifications);   // "Enabled"
S(str_disabled);                   // "Disabled"
S(str_s_u_mods);                   // "%s %u mods"
S(str_starline_in_notifications);    // "STARLINE"

struct Ui { void *dl; double t; void *pad10; float w, h, scale; };
struct TickHook { char padding_00[0x10]; unsigned flags; float dt; };
struct DrawHook { char padding_00[0x10]; Ui *ui; };
extern "C" unsigned char notifications_only_while_gui_open;

FN(void, nvg_Save, (void *nvg));
FN(void, nvg_Restore, (void *nvg));
FN(void, nvg_IntersectScissor, (void *nvg, float x, float y, float w, float h));
FN(void, nvg_FontSize, (void *nvg, float v));
FN(void, nvg_GlobalAlpha, (void *nvg, float alpha));
FN(void, nvg_FillColor, (void *nvg, InsCol *c));
FN(void, set_draw_color, (void *window, unsigned col));
FN(float, nvg_text_bounds, (void *nvg, float x, float y, const char *text, const char *end, float *bounds));
FN(float, draw_text, (void *window, InsRect r, unsigned align, unsigned font_slot, const char *text));
FN(const char *, mouse_button_name, (int key));
FN(InsCol, get_speed_pair, ());

// Legacy globals preserved for ABI compatibility
extern "C" unsigned long long active_notification_count;
extern "C" Note notification_queue[10];
extern "C" unsigned long long notifications_head;

// =========================================================================
// Thread-safe Insomnia Notification Ring Buffer (12 slots, custom tag & duration)
// =========================================================================
#define MAX_INS_NOTIFS 12

struct InsNotif {
    int kind;
    char tag[24];
    char text[256];
    float age;
    float duration;
    float y_vis;
    bool y_init;
};

static unsigned char g_notif_lock = 0;
static inline void notif_lock() {
    while (__atomic_exchange_n(&g_notif_lock, 1, __ATOMIC_SEQ_CST)) __builtin_ia32_pause();
}
static inline void notif_unlock() {
    __atomic_store_n(&g_notif_lock, 0, __ATOMIC_SEQ_CST);
}

static InsNotif g_notifs[MAX_INS_NOTIFS];
static int g_notif_head = 0;
static int g_notif_count = 0;
static float g_last_hud_dt = 0.016f;

static void copy_str_safe(char *dst, int cap, const char *src) {
    if (!dst || cap <= 0) return;
    if (!src) { dst[0] = 0; return; }
    int i = 0;
    while (src[i] && i + 1 < cap) {
        unsigned char c = (unsigned char)src[i];
        int seq = 1;
        if ((c & 0x80u) == 0) seq = 1;
        else if ((c & 0xE0u) == 0xC0u) seq = 2;
        else if ((c & 0xF0u) == 0xE0u) seq = 3;
        else if ((c & 0xF8u) == 0xF0u) seq = 4;
        if (i + seq >= cap) break;
        for (int k = 0; k < seq && src[i + k]; k++) dst[i + k] = src[i + k];
        i += seq;
    }
    dst[i] = 0;
}

static float default_notif_duration() {
    float d = notifications_duration_setting.value;
    if (d < 1.5f) d = 1.5f;
    if (d > 15.0f) d = 15.0f;
    return d;
}

extern "C" void Starline_PushNotification(int kind, const char *tag, const char *text, float duration_sec) {
    if (!text || !text[0]) return;
    float dur = (duration_sec > 0.5f) ? duration_sec : default_notif_duration();
    if (dur < 1.0f) dur = 1.0f;
    if (dur > 20.0f) dur = 20.0f;

    notif_lock();
    int slot;
    if (g_notif_count < MAX_INS_NOTIFS) {
        slot = (g_notif_head + g_notif_count) % MAX_INS_NOTIFS;
        g_notif_count++;
    } else {
        slot = g_notif_head;
        g_notif_head = (g_notif_head + 1) % MAX_INS_NOTIFS;
    }
    InsNotif &n = g_notifs[slot];
    n.kind = kind;
    copy_str_safe(n.tag, sizeof(n.tag), (tag && tag[0]) ? tag : "STARLINE");
    copy_str_safe(n.text, sizeof(n.text), text);
    n.age = 0.0f;
    n.duration = dur;
    n.y_vis = 0.0f;
    n.y_init = false;
    active_notification_count = (unsigned long long)g_notif_count;
    notif_unlock();
}

// =========================================================================
// Legacy Module/Profile/Error/Friend Hooks
// =========================================================================
extern "C" char java_natives_world_module_manager[];
struct MgrTables {
    void **data; unsigned long long count;
    char padding_10[0x2e8 - 0x10];
    void **en_list; unsigned long long en_count;
    void **dis_list; unsigned long long dis_count;
};
static bool holds(void **list, unsigned long long n, void *mod) {
    for (unsigned long long i = 0; i < n; i++)
        if (list[i] == mod) return true;
    return false;
}
static unsigned long long count_enabled_modules() {
    MgrTables *mgr = (MgrTables *)java_natives_world_module_manager;
    unsigned long long n = 0;
    if (!mgr->data) return 0;
    for (unsigned long long i = 0; i < mgr->count; i++) {
        void *mod = mgr->data[i];
        if (!mod) continue;
        bool on = *(unsigned char *)((char *)mod + 0x14) == 1;
        if (holds(mgr->en_list, mgr->en_count, mod)) on = true;
        if (holds(mgr->dis_list, mgr->dis_count, mod)) on = false;
        if (on) n++;
    }
    return n;
}

extern "C" void notifications_profile_loaded_saved(ProfileEvt *p) {
    unsigned st = p->status;
    if (st == 2) return;
    char buf[128];
    if (st == 0) {
        unsigned long long count = count_enabled_modules();
        log_fmt(buf, sizeof(buf) - 1, str_s_u_mods, str_enabled_in_notifications, count);
        Starline_PushNotification(STARLINE_NOTE_ENABLED, "STARLINE", buf, 0.0f);
    }
    const char *label = ptr_to_str_loaded_profile[st];
    const char *name = p->name ? p->name : str_default_in_notifications;
    log_fmt(buf, sizeof(buf) - 1, fmt_str_str, label, name);
    Starline_PushNotification(STARLINE_NOTE_PROFILE, "CONFIG", buf, 0.0f);
}

extern "C" void notifications_on_error_event(ErrorEvt *p) {
    char buf[128];
    if (p->msg) log_fmt(buf, sizeof(buf) - 1, str_s_in_notifications, p->msg);
    else log_fmt(buf, sizeof(buf) - 1, str_error_code_d, p->code);
    Starline_PushNotification(STARLINE_NOTE_ERROR, "ERROR", buf, 0.0f);
}

extern "C" void notifications_on_friend_event(FriendEvt *p) {
    Starline_PushNotification(p->added == 1 ? STARLINE_NOTE_ENABLED : STARLINE_NOTE_DISABLED,
                             "FRIENDS",
                             p->added == 1 ? "Friend added" : "Friend removed",
                             0.0f);
}

static bool announced(Module *module) {
    int flags = module->flags;
    if (flags & 0x10) return false;
    if ((flags & 2) && notifications_hide_flagged_hidden_modules) return false;
    if (module->hidden == 1 && notifications_hide_flagged_hidden_modules_second) return false;
    switch ((unsigned)module->category) {
    case 0: return notifications_per_category;
    case 1: return notifications_per_category_second;
    case 2: return notifications_per_category_fourth;
    case 3: return notifications_per_category_third;
    case 4: return notifications_per_category_fifth == 1;
    default: return true;
    }
}

extern "C" void notifications_module_toggled_gui(ToggleEvt *h) {
    Module *module = h->mod;
    if ((void *)module == gui_module_descriptor) {
        if (!h->on) {
            return;
        }
        unsigned char expected = 0;
        if (!__atomic_compare_exchange_n(&notifications_gui_hint_shown, &expected, 1, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
            return;
        char buf[128];
        log_fmt(buf, sizeof(buf) - 1, str_press_s_to_open_gui, mouse_button_name(ptr_to_gui_module_descriptor[0x1c / 4]));
        Starline_PushNotification(STARLINE_NOTE_INFO, "STARLINE", buf, 5.0f);
        return;
    }
    if (!announced(module)) return;
    Recent *recent = h->on ? &notifications_last_enabled : &notifications_last_disabled;
    recent->name = module->name;
    recent->count += 1;
}

// =========================================================================
// Per-frame Tick: Age messages, drop expired, flush batched module toggles
// =========================================================================
extern "C" void notifications_tick_age_messages(TickHook *hook) {
    if (notifications_only_while_gui_open == 1 && !((unsigned char *)ptr_to_gui_module_descriptor)[0x14]) {
        notif_lock();
        g_notif_count = 0;
        g_notif_head = 0;
        active_notification_count = 0;
        notif_unlock();
        notifications_last_enabled.count = 0;
        notifications_last_disabled.count = 0;
        return;
    }

    if (notifications_hint_done == 0) {
        notifications_hint_done = 1;
        unsigned char expected = 0;
        if (__atomic_compare_exchange_n(&notifications_gui_hint_shown, &expected, 1, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
            char buf[128];
            log_fmt(buf, sizeof(buf) - 1, str_press_s_to_open_gui, mouse_button_name(ptr_to_gui_module_descriptor[0x1c / 4]));
            Starline_PushNotification(STARLINE_NOTE_INFO, "STARLINE", buf, 5.0f);
        }
    }

    if (notifications_last_enabled.count) {
        char buf[128];
        if (notifications_last_enabled.count == 1)
            log_fmt(buf, sizeof(buf) - 1, fmt_str_str, str_enabled_in_notifications, notifications_last_enabled.name);
        else
            log_fmt(buf, sizeof(buf) - 1, str_s_u_mods, str_enabled_in_notifications, notifications_last_enabled.count);
        notifications_last_enabled.count = 0;
        Starline_PushNotification(STARLINE_NOTE_ENABLED, "STARLINE", buf, 0.0f);
    }
    if (notifications_last_disabled.count) {
        char buf[128];
        if (notifications_last_disabled.count == 1)
            log_fmt(buf, sizeof(buf) - 1, fmt_str_str, str_disabled, notifications_last_disabled.name);
        else
            log_fmt(buf, sizeof(buf) - 1, str_s_u_mods, str_disabled, notifications_last_disabled.count);
        notifications_last_disabled.count = 0;
        Starline_PushNotification(STARLINE_NOTE_DISABLED, "STARLINE", buf, 0.0f);
    }

    float dt = hook->dt;
    if (dt < 0.0f || dt > 0.2f) dt = 0.016f;
    g_last_hud_dt = dt;

    notif_lock();
    // Age all active notifications and compact any expired entries (supports heterogeneous custom durations!)
    int write_off = 0;
    for (int i = 0; i < g_notif_count; i++) {
        int idx = (g_notif_head + i) % MAX_INS_NOTIFS;
        g_notifs[idx].age += dt;
        if (g_notifs[idx].age < g_notifs[idx].duration) {
            if (write_off != i) {
                int dst = (g_notif_head + write_off) % MAX_INS_NOTIFS;
                g_notifs[dst] = g_notifs[idx];
            }
            write_off++;
        }
    }
    g_notif_count = write_off;
    active_notification_count = (unsigned long long)g_notif_count;
    int alive = g_notif_count;
    notif_unlock();

    if (alive > 0) {
        // Keep HUD redrawing smoothly for countdown bar & slide animations
        hook->flags |= 3;
    }
}

// =========================================================================
// Insomnia-Styled Adaptive HUD Notification Renderer
// =========================================================================
static InsCol notif_accent_for_kind(int kind) {
    InsCol acc = get_speed_pair();
    if (acc.r == 0.0f && acc.g == 0.0f && acc.b == 0.0f) acc = ins_pal::default_accent();
    acc.a = 1.0f;
    switch (kind) {
    case STARLINE_NOTE_PROFILE:
    case STARLINE_NOTE_ENABLED:   return ins_col(116, 212, 146, 255); // soft Insomnia mint green
    case STARLINE_NOTE_DISABLED:  return ins_col(214, 102, 108, 255); // muted crimson
    case STARLINE_NOTE_ERROR:
    case STARLINE_NOTE_ANTICHEAT: return ins_col(236, 86, 92, 255);   // crisp alert red
    case STARLINE_NOTE_IRC:       return acc;                         // ClickGUI lavender accent
    case STARLINE_NOTE_BEDWARS:   return ins_col(238, 178, 84, 255);  // warm BedWars gold/amber
    case STARLINE_NOTE_SKYWARS:   return ins_col(108, 206, 238, 255); // crisp SkyWars cyan
    case STARLINE_NOTE_INFO:
    default:                     return acc;
    }
}

extern "C" void notifications_draw_slide_boxes(DrawHook *hook) {
    if (notifications_only_while_gui_open == 1 && !((unsigned char *)ptr_to_gui_module_descriptor)[0x14])
        return;

    // Take quick snapshot under spinlock
    InsNotif snap[MAX_INS_NOTIFS];
    int count = 0;
    notif_lock();
    count = g_notif_count;
    for (int i = 0; i < count; i++) {
        snap[i] = g_notifs[(g_notif_head + i) % MAX_INS_NOTIFS];
    }
    notif_unlock();

    if (count <= 0) return;

    Ui *window = hook->ui;
    void *nvg = window->dl;
    float screen_w = (window->w > 200.0f) ? window->w : 960.0f;
    float max_box_w = ins_clampf(screen_w * 0.44f, 240.0f, 410.0f);
    float dt = g_last_hud_dt > 0.001f ? g_last_hud_dt : 0.016f;

    // Minimalist Insomnia HUD notifications: clean 3-ring dark card, no left stripe, no boxed pill badge.
    // Category prefix is shown inline as subtle accent-colored lowercase text only for IRC/BedWars/SkyWars/AntiCheat.
    const float x0 = 10.0f;
    float y_target = 10.0f;
    const float gap = 5.0f;

    nvg_Save(nvg);

    for (int i = 0; i < count; i++) {
        InsNotif &n = snap[i];
        float dur = n.duration > 0.6f ? n.duration : 4.0f;
        float age = n.age;

        // Smooth ease-out cubic entrance (0.20s) & exit (0.24s)
        float alpha = 1.0f;
        float slide_x = 0.0f;
        const float fade_in = 0.20f;
        const float fade_out = 0.24f;
        if (age < fade_in) {
            float e = ins_ease_out_cubic(age / fade_in);
            alpha = e;
            slide_x = (1.0f - e) * -18.0f;
        } else if (age > dur - fade_out) {
            float rem = (dur - age) / fade_out;
            float e = ins_ease_out_cubic(ins_clampf(rem, 0.0f, 1.0f));
            alpha = e;
            slide_x = (1.0f - e) * -14.0f;
        }
        if (alpha <= 0.01f) continue;

        InsCol accent = notif_accent_for_kind(n.kind);

        // Optional clean inline lowercase source label (only for IRC / BedWars / SkyWars / AntiCheat — no box!)
        const char *prefix = nullptr;
        switch (n.kind) {
        case STARLINE_NOTE_IRC:       prefix = "irc"; break;
        case STARLINE_NOTE_BEDWARS:   prefix = "bedwars"; break;
        case STARLINE_NOTE_SKYWARS:   prefix = "skywars"; break;
        case STARLINE_NOTE_ANTICHEAT: prefix = "anticheat"; break;
        default:                     prefix = nullptr; break;
        }

        const float font_sz = 12.0f;
        const float line_h = 16.0f;
        const float pad_x = 10.0f;

        float prefix_w = 0.0f;
        if (prefix) {
            nvg_FontSize(nvg, font_sz);
            set_draw_color(window, 1);
            prefix_w = nvg_text_bounds(nvg, 0.0f, 0.0f, prefix, 0, 0) + 7.0f;
        }

        float single_tw = ins_irc_measure_rich_line(window, n.text, font_sz);
        float max_inline_text_w = max_box_w - pad_x * 2.0f - prefix_w;
        bool multi_line = (single_tw > max_inline_text_w);

        float box_w, box_h;
        float text_x, text_y, text_max_w;

        if (!multi_line) {
            box_w = ins_clampf(ins_floorf(pad_x * 2.0f + prefix_w + single_tw + 2.0f), 84.0f, max_box_w);
            box_h = 26.0f;
            text_x = pad_x + prefix_w;
            text_y = ins_floorf((box_h - 2.0f - line_h) * 0.5f);
            text_max_w = box_w - text_x - pad_x + 4.0f;
        } else {
            box_w = max_box_w;
            text_x = pad_x;
            text_max_w = box_w - pad_x * 2.0f;
            float body_h = ins_irc_layout_rich_text(window, n.text, 0.0f, 0.0f, text_max_w, font_sz, line_h,
                                                    ins_pal::text(), accent, false);
            if (body_h > line_h * 3.0f) body_h = line_h * 3.0f;
            text_y = prefix ? 21.0f : 6.0f;
            box_h = ins_floorf(text_y + body_h + 7.0f);
        }

        // Smoothly ease Y stack position so expiring cards glide upward cleanly
        float draw_y = y_target;
        if (!n.y_init) {
            n.y_vis = y_target;
            n.y_init = true;
        } else {
            n.y_vis = ins_ease_dt(n.y_vis, y_target, dt, 16.0f);
            draw_y = n.y_vis;
        }
        notif_lock();
        if (i < g_notif_count) {
            int idx = (g_notif_head + i) % MAX_INS_NOTIFS;
            g_notifs[idx].y_vis = n.y_vis;
            g_notifs[idx].y_init = true;
        }
        notif_unlock();

        float bx = ins_floorf(x0 + slide_x);
        float by = ins_floorf(draw_y);

        nvg_GlobalAlpha(nvg, alpha);

        // 1. Soft drop shadow + exact Insomnia 3-ring dark border shell
        ins_drop_shadow(nvg, bx, by, box_w, box_h, 4.0f, 10.0f, 0.45f * alpha);
        ins_ring(nvg, bx, by, box_w, box_h, 4.0f,
                 ins_pal::border_dark(), ins_pal::border_light(), ins_pal::window_bg());

        // 2. Optional clean inline source label (plain accent text, zero box/border)
        if (prefix) {
            nvg_FontSize(nvg, font_sz);
            nvg_FillColor(nvg, &accent);
            float py = multi_line ? (by + 4.0f) : (by + text_y);
            draw_text(window, InsRect{bx + pad_x, py, prefix_w, line_h}, 0, 1, prefix);
        }

        // 3. Adaptive body text (supports UTF-8, official Google Noto Color Emoji & @mention highlight)
        nvg_Save(nvg);
        nvg_IntersectScissor(nvg, bx + text_x - 2.0f, by + 2.0f, text_max_w + 4.0f, box_h - 5.0f);
        InsCol text_col = ins_col(218, 218, 226, 255);
        ins_irc_layout_rich_text(window, n.text, bx + text_x, by + text_y, text_max_w,
                                 font_sz, line_h, text_col, accent, true);
        nvg_Restore(nvg);

        // 4. Subtle 1px bottom countdown line
        float remain = ins_clampf(1.0f - (age / dur), 0.0f, 1.0f);
        float pb_w = (box_w - 6.0f) * remain;
        if (pb_w > 1.0f) {
            ins_fill_rect(nvg, bx + 3.0f, by + box_h - 2.5f, pb_w, 1.0f, ins_scale_col(accent, 0.95f, 0.78f), 0.0f);
        }

        y_target += alpha * (box_h + gap);
    }

    nvg_Restore(nvg);
}
