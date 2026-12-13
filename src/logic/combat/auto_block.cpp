// Auto Block - block with your sword automatically while fighting.
//
// Modes:
//   0 = Smart     Low-slowdown tap-block using user-tunable Ground hold / Air hold / Unblock ticks:
//                 triggers cleanly on hits or incoming trades, preserves vanilla sprint momentum
//                 without NoSlow, and respects manual RMB triggers immediately.
//   1 = BlockHit  Crisp hit-synced block right after landing/taking a hit using Ground/Air hold
//                 and Unblock ticks to reset sprint and cut trade damage without swallowing swings.
//   2 = Legit     Classic Starline AutoBlock cadence (max_hold_time + 10-tick cooldown + Lag).
//
// Callbacks (descriptor slots +0x48 / +0x78 / +0x98 / +0x128 / +0x168):
//   auto_block_on_tick         every tick: block / unblock
//   auto_block_on_packet_sent  every outgoing packet: hold it while lagging
//   auto_block_on_toggle       module switched on/off: clean state reset & key/lag release
//   auto_block_on_attack       right-click hook: suppress raw RMB during unblocked swing window
//   auto_block_on_late_tick    every tick: smooth cosmetic fake block animation
#include "starline/engine.h"
#include "starline/jids.h"

struct Vec3 { double x, y, z; };
struct Rot  { float yaw, pitch; };

struct AttackHook {
    char padding_00[8];
    Ctx *ctx;               // +0x08 game context
    unsigned char phase;    // +0x10 0 = right click, 1 = left click
    unsigned char cancel;   // +0x11 set to 1 to cancel the click
};

struct EvHook {
    char padding_00[8];
    Ctx *ctx;            // +0x08 game context
    void *ev;            // +0x10 module descriptor that was toggled
    unsigned char on;    // +0x18 1 = switched on
};

struct PktHook { char padding_00[0x24]; int verdict; };   // +0x24 set to 1 to hold the packet
struct Mouse { unsigned char padding_00, lmb, rmb; };      // Ctx::key_state_table: +1 left, +2 right (bit0=virt, bit1=synth)

// ---- Setting ABI Structs (exact Starline R_enum / R_num layout) ----
struct AbEnumSetting {
    char padding_00[0x18];
    const char *label;
    unsigned count;
    int padding_24;
    const char *const *items;
    unsigned value;
    unsigned saved;
    unsigned char opt;
    char padding_39[7];
};

struct AbSliderSetting {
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

static_assert(__builtin_offsetof(AbEnumSetting, label) == 0x18, "AbEnumSetting::label");
static_assert(__builtin_offsetof(AbEnumSetting, value) == 0x30, "AbEnumSetting::value");
static_assert(__builtin_offsetof(AbSliderSetting, value) == 0x30, "AbSliderSetting::value");

static const char *const kAutoBlockModes[3] = { "Smart", "BlockHit", "Legit" };
extern "C" AbEnumSetting   auto_block_mode_setting          = { {}, "Mode", 3, 0, kAutoBlockModes, 0, 0, 0, {} };
extern "C" AbSliderSetting auto_block_ground_hold_setting   = { {}, "Ground hold",   "%.1f ticks", 0.5f, 1.0f, 1.0f, 6.0f,  1.5f, 1.5f, {} };
extern "C" AbSliderSetting auto_block_air_hold_setting      = { {}, "Air hold",      "%.1f ticks", 0.5f, 1.0f, 1.0f, 6.0f,  2.5f, 2.5f, {} };
extern "C" AbSliderSetting auto_block_unblock_ticks_setting = { {}, "Unblock ticks", "%.1f ticks", 0.5f, 1.0f, 1.0f, 10.0f, 3.5f, 3.5f, {} };

// ---- settings ----
extern "C" float auto_block_max_hold_time_value;                // "max_hold_time": ticks (Legit mode)
extern "C" float auto_block_lag_chance_value;                   // "lag_chance"
extern "C" float auto_block_lag_duration_value;                 // "lag_duration": ticks
extern "C" float auto_block_max_hurt_time_value;                // "max_hurt_time": don't block later than this after being hit
extern "C" unsigned char auto_block_require_left_mouse_pressed_value;    // "require_left_mouse_pressed"
extern "C" unsigned char auto_block_require_right_mouse_pressed_value;   // "require_right_mouse_pressed"
extern "C" unsigned char auto_block_require_damage_value;       // "require_damage": only after being hit
extern "C" unsigned char auto_block_fake_block_animation;       // "fake_block_animation"
extern "C" unsigned char auto_block_fake_block_animation_require_target_value;   // "fake_block_animation_require_target"
extern "C" float auto_block_range_value;                        // "range": target distance to block at
extern "C" unsigned char auto_block_lag_flush_attack_value;     // "lag_flush_attack": stop lagging when we hit
extern "C" unsigned char auto_block_lag_reblock_value;          // "lag_reblock": block again right after lagging

// ---- module state ----
extern "C" char auto_block_module_descriptor[];
extern "C" unsigned char auto_block_blocking;            // we are actively blocking
extern "C" unsigned char auto_block_use_key_forced;      // we control the use key
extern "C" int auto_block_re_block_cooldown;             // ticks before blocking again
extern "C" int auto_block_ticks_held;                    // ticks blocked so far
extern "C" unsigned auto_block_ticks_since_target_hit;
extern "C" int auto_block_last_target_id;
extern "C" unsigned char auto_block_right_mouse_required;   // "require_right_mouse_pressed" is active this tick
extern "C" int auto_block_lag_ticks_left;                // > 0 while lagging (read by the network thread)
extern "C" unsigned char auto_block_fake_animation_this_tick;
extern "C" unsigned char auto_block_animation_started;
extern "C" int auto_block_animation_counter;             // item use count shown for the fake animation

static int s_last_target_hurt_time  = 0;
static int s_blockhit_window        = 0;
static int s_unblock_recovery_ticks = 0;                 // minimum unblocked sprint-recovery gap
static int s_fake_anim_grace        = 0;                 // hysteresis grace ticks for smooth fake animation

// ---- game / engine functions ----
extern "C" bool bridge_assist_is_actively_bridging(void);
FN(unsigned char, java_call_entity_player_is_using_item, (void *jvm, void *entity_player));
FN(void, java_set_entity_player_item_in_use_count, (void *jvm, void *entity_player, int n));
FN(int, java_get_entity_living_base_hurt_time, (void *jvm, void *entity_living_base));   // 10 on the tick of being hit
FN(unsigned char, java_get_entity_on_ground, (void *jvm, void *entity));
FN(void *, item_held_hotbar_slot, (void *jvm, void *slot));
FN(unsigned char, item_sword, (void *jvm, void *item));                                  // is it a sword?
FN(unsigned char, timer_range_is_delay_pending, ());                                     // Timer Range is busy
FN(unsigned char, random_chance, (float chance));
FN(void *, get_game_settings, (void *jvm, void *object));
FN(void *, java_get_game_settings_use_item_key, (void *jvm, void *game_settings));
FN(unsigned char, java_get_key_binding_key_code, (void *jvm, void *key_binding));       // key physically held down
FN(void, java_set_key_binding_pressed, (void *jvm, void *key_binding, unsigned char on));
FN(void, java_increment_key_binding_press_time, (void *jvm, void *key_binding));        // = one right click
FN(void, java_set_key_binding_press_time, (void *jvm, void *key_binding, int val));     // clear pending pressTime
FN(int, java_get_entity_ticks_existed, (void *jvm, void *entity));
FN(int, java_get_entity_living_base_last_attacker_time, (void *jvm, void *entity_living_base));   // tick of our last attack
FN(int, java_get_entity_entity_id, (void *jvm, void *entity));
FN(Vec3, java_get_entity_pos_x, (void *jvm, void *entity));
FN(Rot, get_entity_rotation, (void *jvm, void *entity));
FN(Rot, rot_look_at, (Vec3 from, Vec3 to));
FN(float, wrap_angle, (float deg));

static inline void ab_del_local(void *jvm, void *obj) {
    if (obj) {
        JNIEnv *env = ((Jvm *)jvm)->env;
        (*env)->DeleteLocalRef(env, (jobject)obj);
    }
}

// True physical mouse button state from key_state_table (bit0 = virtual state, bit1 = flipped by synthetic click).
// Avoids false drop-outs when Auto Clicker sends synthetic mouse-up events (byte == 2 -> physical is still DOWN!).
static inline bool ab_phys_button_down(unsigned char state_byte) {
    return (((state_byte & 1u) ^ ((state_byte >> 1) & 1u)) != 0u);
}

// Round a tick count randomly: 1.5 gives 2 with 50% chance, else 1.
static int random_round(float value) {
    if (value <= 0.0f) return 0;
    int whole = (int)value;
    return random_chance(value - (float)whole) + whole;
}

static void stop_lagging() {
    __atomic_exchange_n(&auto_block_lag_ticks_left, 0, __ATOMIC_SEQ_CST);
}

// Set use key pressed state cleanly:
//   - when pressed==0: ALWAYS clears pressTime=0 so MC never fires an extra C08+C07 bounce / extra slowdown tick!
//   - when pressed==1: only increments pressTime on initial click (avoids per-tick resetEquippedProgress2 sword bobbing!)
static void ab_set_use_key(Ctx *ctx, unsigned char pressed, bool initial_click) {
    if (!ctx || !ctx->minecraft) return;
    void *gs = get_game_settings(ctx->jvm, ctx->minecraft);
    if (!gs) return;
    void *key = java_get_game_settings_use_item_key(ctx->jvm, gs);
    if (key) {
        java_set_key_binding_pressed(ctx->jvm, key, pressed);
        if (!pressed) {
            java_set_key_binding_press_time(ctx->jvm, key, 0);
        } else if (initial_click) {
            java_increment_key_binding_press_time(ctx->jvm, key);
        }
        ab_del_local(ctx->jvm, key);
    }
    ab_del_local(ctx->jvm, gs);
}

static void ab_restore_use_key(Ctx *ctx, bool suppress_rmb) {
    if (!ctx || !ctx->minecraft) return;
    void *gs = get_game_settings(ctx->jvm, ctx->minecraft);
    if (!gs) return;
    void *key = java_get_game_settings_use_item_key(ctx->jvm, gs);
    if (key) {
        unsigned char val = suppress_rmb ? 0 : java_get_key_binding_key_code(ctx->jvm, key);
        java_set_key_binding_pressed(ctx->jvm, key, val);
        if (!val)
            java_set_key_binding_press_time(ctx->jvm, key, 0);
        ab_del_local(ctx->jvm, key);
    }
    ab_del_local(ctx->jvm, gs);
}

static bool ab_holding_sword(void *jvm, void *player) {
    if (!player) return false;
    void *held = item_held_hotbar_slot(jvm, player);
    unsigned char ok = item_sword(jvm, held);
    ab_del_local(jvm, held);
    return ok != 0;
}

static bool target_within_dist(Ctx *ctx, float max_dist) {
    CombatTarget *target = (CombatTarget *)ctx->target;
    return target && target->ent && (double)(max_dist * max_dist) > target->dist2;
}

static bool target_in_range(Ctx *ctx) {
    return target_within_dist(ctx, auto_block_range_value);
}

// Lightweight anti-chase check (used only in Smart full-auto mode when RMB is not explicitly required):
// returns false only when the opponent has their back clearly turned (>115 deg away) and cannot swing at us.
static bool ab_target_threat_facing(Ctx *ctx, void *target) {
    if (!target || !ctx->player) return true;
    Vec3 ppos = java_get_entity_pos_x(ctx->jvm, ctx->player);
    Vec3 tpos = java_get_entity_pos_x(ctx->jvm, target);
    Rot  trot = get_entity_rotation(ctx->jvm, target);
    Rot  to_us = rot_look_at(tpos, ppos);
    float diff = __builtin_fabsf(wrap_angle(to_us.yaw - trot.yaw));
    return diff <= 115.0f;
}

// Exposed to Auto Clicker so cosmetic fake_block_animation never triggers "Pause when using".
extern "C" bool auto_block_is_fake_blocking(void) {
    return (auto_block_module_descriptor[0x14] == 1) &&
           (auto_block_animation_started == 1) &&
           (auto_block_blocking == 0);
}

extern "C" void auto_block_on_tick(Hook *hook) {
    auto_block_fake_animation_this_tick = 0;
    Ctx *ctx = hook->ctx;

    // End last tick's cosmetic fake animation cleanly without disturbing real item use (e.g. eating golden apple).
    if (auto_block_animation_started == 1) {
        if (ctx->player && !java_call_entity_player_is_using_item(ctx->jvm, ctx->player))
            java_set_entity_player_item_in_use_count(ctx->jvm, ctx->player, 0);
        auto_block_animation_started = 0;
    }
    if (auto_block_re_block_cooldown > 0)
        auto_block_re_block_cooldown -= 1;
    if (s_blockhit_window > 0)
        s_blockhit_window -= 1;
    if (s_unblock_recovery_ticks > 0)
        s_unblock_recovery_ticks -= 1;

    if (!ctx->in_game) {
        if (auto_block_use_key_forced == 1) {
            ab_restore_use_key(ctx, false);
            auto_block_use_key_forced = 0;
        }
        auto_block_blocking = 0;
        auto_block_ticks_held = 0;
        auto_block_right_mouse_required = 0;
        s_blockhit_window = 0;
        s_unblock_recovery_ticks = 0;
        s_last_target_hurt_time = 0;
        s_fake_anim_grace = 0;
        stop_lagging();
        return;
    }

    int hurt_time = java_get_entity_living_base_hurt_time(ctx->jvm, ctx->player);
    bool holding_sword = ab_holding_sword(ctx->jvm, ctx->player);
    bool bridge_busy   = bridge_assist_is_actively_bridging();
    auto_block_right_mouse_required = 0;

    // Evaluate input & combat conditions using true physical mouse state (immune to Auto Clicker synthetic up-edges!).
    unsigned char conditions_ok = 0;   // sword + mouse conditions (drives smooth fake block animation)
    unsigned char key_forced = 0;      // we own the use key this tick for real blocking
    unsigned char fake_animation = 0;
    bool give_key_back = false;

    if (!holding_sword || bridge_busy) {
        stop_lagging();
        auto_block_blocking = 0;
        auto_block_ticks_held = 0;
        s_blockhit_window = 0;
        s_unblock_recovery_ticks = 0;
        s_fake_anim_grace = 0;
        if (auto_block_use_key_forced == 1) {
            if (!bridge_busy)
                ab_restore_use_key(ctx, false);
            auto_block_use_key_forced = 0;
        }
        goto bookkeeping;
    } else {
        Mouse *mouse = (Mouse *)ctx->key_state_table;
        bool lmb_phys = ab_phys_button_down(mouse->lmb);
        bool rmb_phys = ab_phys_button_down(mouse->rmb);
        if (auto_block_require_left_mouse_pressed_value == 1 && !lmb_phys) {
            give_key_back = true;
        } else {
            unsigned char need_rmb = auto_block_require_right_mouse_pressed_value;
            auto_block_right_mouse_required = need_rmb;
            if ((need_rmb != 0) != rmb_phys) {
                give_key_back = true;
            } else {
                // Sword + physical mouse trigger satisfied -> keep fake animation smooth even across Timer Range / hurt_time!
                conditions_ok = 1;
                if (timer_range_is_delay_pending())
                    give_key_back = true;
                else if (hurt_time == 0 && auto_block_require_damage_value)
                    give_key_back = true;
                else if (hurt_time > random_round(auto_block_max_hurt_time_value))
                    give_key_back = true;
                else
                    give_key_back = false;
            }
        }
    }

    // Smooth Force Block Animation with 0.6-block hysteresis + 3-tick grace when "Only within range" is enabled.
    if (conditions_ok && auto_block_fake_block_animation) {
        if (auto_block_fake_block_animation_require_target_value == 1) {
            bool in_strict = target_in_range(ctx);
            bool in_hyst   = (s_fake_anim_grace > 0) && target_within_dist(ctx, auto_block_range_value + 0.6f);
            if (in_strict || in_hyst) {
                s_fake_anim_grace = 3;
                fake_animation = 1;
            } else if (s_fake_anim_grace > 0) {
                s_fake_anim_grace -= 1;
                fake_animation = 1;
            }
        } else {
            s_fake_anim_grace = 3;
            fake_animation = 1;
        }
    } else {
        s_fake_anim_grace = 0;
    }

    if (give_key_back) {
        if (auto_block_use_key_forced == 1 || auto_block_blocking == 1 || auto_block_right_mouse_required == 1)
            ab_restore_use_key(ctx, auto_block_right_mouse_required != 0);
        auto_block_blocking = 0;
        auto_block_ticks_held = 0;
        key_forced = 0;
        auto_block_use_key_forced = 0;
    } else {
        key_forced = 1;
        auto_block_use_key_forced = 1;
    }

bookkeeping:
    auto_block_fake_animation_this_tick = fake_animation;
    if (hurt_time == 10)
        auto_block_re_block_cooldown = 0;   // just got hit: ready to re-block once hurt_time <= max_hurt_time

    // Track whether we just landed a hit on our combat target (both local attacker tick & target hurtTime spike).
    unsigned ticks = auto_block_ticks_since_target_hit + 1;
    auto_block_ticks_since_target_hit = ticks;
    unsigned char hit_target = 0;
    if (ticks >= 6) {
        hit_target = (java_get_entity_ticks_existed(ctx->jvm, ctx->player) ==
                      java_get_entity_living_base_last_attacker_time(ctx->jvm, ctx->player) + 1);
        if (hit_target)
            auto_block_ticks_since_target_hit = 0;
    }

    void *target = ((CombatTarget *)ctx->target)->ent;
    int target_id = target ? java_get_entity_entity_id(ctx->jvm, target) : 0;
    if (target_id != auto_block_last_target_id) {
        auto_block_last_target_id = target_id;
        auto_block_ticks_since_target_hit = 0;
        s_last_target_hurt_time = target ? java_get_entity_living_base_hurt_time(ctx->jvm, target) : 0;
        hit_target = 1;
    } else if (target) {
        int th = java_get_entity_living_base_hurt_time(ctx->jvm, target);
        if (th >= 8 && th > s_last_target_hurt_time) {
            hit_target = 1;
            auto_block_ticks_since_target_hit = 0;
        }
        s_last_target_hurt_time = th;
    } else {
        s_last_target_hurt_time = 0;
    }

    unsigned mode = auto_block_mode_setting.value;
    if (hit_target && target_id != 0) {
        s_blockhit_window = 2;
        if (mode == 0 || mode == 1)
            auto_block_re_block_cooldown = 0;
    }

    // Count outgoing packet lag down safely (never underflow below 0; flush immediately on hit if requested).
    int lag_rem = __atomic_load_n(&auto_block_lag_ticks_left, __ATOMIC_SEQ_CST);
    if (lag_rem > 0) {
        if ((hit_target & auto_block_lag_flush_attack_value) == 1 || lag_rem <= 1) {
            stop_lagging();
            if (auto_block_lag_reblock_value == 1)
                auto_block_re_block_cooldown = 0;
        } else {
            __atomic_fetch_sub(&auto_block_lag_ticks_left, 1, __ATOMIC_SEQ_CST);
        }
    }

    if (!key_forced)
        return;

    // ---- Exact-Tick State Machine (decide unblock BEFORE writing use_key so zero extra slowdown tick occurs!) ----
    if (auto_block_blocking) {
        int held = auto_block_ticks_held + 1;
        auto_block_ticks_held = held;

        float hold_target;
        if (mode == 2) {
            hold_target = auto_block_max_hold_time_value;
        } else {
            bool on_ground = java_get_entity_on_ground(ctx->jvm, ctx->player) != 0;
            hold_target = on_ground ? auto_block_ground_hold_setting.value : auto_block_air_hold_setting.value;
        }
        int limit = random_round(hold_target);
        if (limit < 1) limit = 1;

        if (held < limit) {
            // Continue holding block smoothly: only click if MC somehow dropped isUsingItem(), preventing sword bob!
            bool need_click = (java_call_entity_player_is_using_item(ctx->jvm, ctx->player) == 0);
            ab_set_use_key(ctx, 1, need_click);
            auto_block_use_key_forced = 1;
            return;
        }

        // Exact-tick release: clears pressed=0 AND pressTime=0 so MC unblocks on THIS tick with zero bounce!
        ab_set_use_key(ctx, 0, false);
        auto_block_use_key_forced = 1;
        auto_block_blocking = 0;
        auto_block_ticks_held = 0;
        if (mode != 2) {
            int rec = random_round(auto_block_unblock_ticks_setting.value);
            if (rec < 1) rec = 1;
            s_unblock_recovery_ticks = rec;
        }
        if (auto_block_lag_chance_value > 0.0f && random_chance(auto_block_lag_chance_value)) {
            int ld = random_round(auto_block_lag_duration_value);
            if (ld > 0)
                __atomic_exchange_n(&auto_block_lag_ticks_left, ld, __ATOMIC_SEQ_CST);
        }
        return;
    }

    // Not currently blocking: check recovery window, cooldown, range, and mode trigger.
    bool can_start = (auto_block_re_block_cooldown <= 0) &&
                     (mode == 2 || s_unblock_recovery_ticks <= 0) &&
                     target_in_range(ctx);

    if (can_start && mode == 1) {
        // BlockHit mode: only block right after landing a hit or right on taking damage.
        if (s_blockhit_window <= 0 && hurt_time < 8)
            can_start = false;
    } else if (can_start && mode == 0) {
        // Smart mode: in full-auto (RMB not required), don't slow down chasing a fleeing enemy unless we just hit them.
        if (auto_block_require_right_mouse_pressed_value == 0 && s_blockhit_window <= 0 &&
            hurt_time == 0 && !ab_target_threat_facing(ctx, target))
            can_start = false;
    }

    if (!can_start) {
        // Stay cleanly unblocked during sprint-recovery / attack window.
        ab_set_use_key(ctx, 0, false);
        auto_block_use_key_forced = 1;
        return;
    }

    ab_set_use_key(ctx, 1, true);
    auto_block_use_key_forced = 1;
    auto_block_blocking = 1;
    auto_block_ticks_held = 0;
    s_blockhit_window = 0;
    if (mode == 1) {
        auto_block_re_block_cooldown = 4;
    } else if (mode == 0) {
        auto_block_re_block_cooldown = 6 + (random_chance(0.5f) ? 2 : 0);
    } else {
        auto_block_re_block_cooldown = 10;
    }
    stop_lagging();
}

extern "C" void auto_block_on_packet_sent(PktHook *hook) {
    if (__atomic_load_n(&auto_block_lag_ticks_left, __ATOMIC_SEQ_CST) > 0)
        hook->verdict = 1;
}

// On enable/disable: clean state reset, release forced use key, clear fake animation, and ALWAYS flush packet lag!
extern "C" void auto_block_on_toggle(EvHook *hook) {
    if (!hook || hook->ev != auto_block_module_descriptor)
        return;
    Ctx *ctx = hook->ctx;
    if (hook->on == 1) {
        auto_block_blocking = 0;
        auto_block_use_key_forced = 0;
        auto_block_re_block_cooldown = 0;
        auto_block_ticks_held = 0;
        auto_block_right_mouse_required = 0;
        auto_block_fake_animation_this_tick = 0;
        auto_block_animation_started = 0;
        auto_block_animation_counter = 72000;
        s_blockhit_window = 0;
        s_unblock_recovery_ticks = 0;
        s_last_target_hurt_time = 0;
        s_fake_anim_grace = 0;
        stop_lagging();
        return;
    }

    if (ctx && auto_block_use_key_forced == 1) {
        ab_restore_use_key(ctx, false);
        auto_block_use_key_forced = 0;
    }
    if (ctx && ctx->player && auto_block_animation_started == 1 &&
        !java_call_entity_player_is_using_item(ctx->jvm, ctx->player)) {
        java_set_entity_player_item_in_use_count(ctx->jvm, ctx->player, 0);
    }
    auto_block_blocking = 0;
    auto_block_ticks_held = 0;
    auto_block_right_mouse_required = 0;
    auto_block_fake_animation_this_tick = 0;
    auto_block_animation_started = 0;
    s_blockhit_window = 0;
    s_unblock_recovery_ticks = 0;
    s_last_target_hurt_time = 0;
    s_fake_anim_grace = 0;
    stop_lagging();
}

extern "C" void auto_block_on_attack(AttackHook *hook) {
    if (!hook || hook->phase != 0)
        return;
    if (bridge_assist_is_actively_bridging())
        return;
    if (!ab_holding_sword(hook->ctx->jvm, hook->ctx->player)) {
        stop_lagging();
        return;
    }
    // With "require_right_mouse_pressed", suppress raw right-clicks during the unblocked attack window.
    if (auto_block_right_mouse_required == 1 && !(auto_block_blocking & 1))
        hook->cancel = 1;
}

// Smooth cosmetic fake block animation: keeps itemInUseCount smoothly non-zero across both block & unblock ticks.
extern "C" void auto_block_on_late_tick(Hook *hook) {
    if (!auto_block_fake_animation_this_tick) {
        auto_block_animation_counter = 72000;   // a sword's full use duration
        return;
    }
    Ctx *ctx = hook->ctx;
    if (ctx && ctx->player) {
        auto_block_animation_started = 1;
        int count = auto_block_animation_counter - 1;
        if (count < 100) count = 71999;
        auto_block_animation_counter = count;
        java_set_entity_player_item_in_use_count(ctx->jvm, ctx->player, count);
    }
}
