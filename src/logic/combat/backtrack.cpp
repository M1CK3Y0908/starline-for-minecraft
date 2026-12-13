// Backtrack - hit your target where it was a moment ago.
//
// While you fight a target in range, the movement packets the server sends about that
// target are held back for up to "delay" ms. On your screen the target stays where it was,
// which makes it easier to hit when it moves away. Packets are released once the hold time
// is up, when the target would be closer if released, or when you take knockback
// ("disable_on_hit"). A box can show where the target really is.
//
// Callbacks:
//   backtrack_packet_hook_under    every incoming packet (network thread): hold or release
//   backtrack_render_box_held      every frame: draw the box at the target's real position
//   backtrack_tick_decide_whether  every tick: start / keep / stop backtracking
#include "starline/engine.h"

struct Vec3 { double x, y, z; };
struct Rot { float yaw, pitch; };

struct RenderHook {
    char padding_00[8];
    Vec3 cam;           // +0x08 camera position
    char padding_20[8];
    float partial;      // +0x28 how far we are between two ticks (0..1)
};

struct PktHook {
    char padding_00[8];
    void *ctx;              // +0x08 JVM handle
    void *ev;               // +0x10 the packet
    long long budget;       // +0x18 ms the packet has been held so far
    int seq;                // +0x20 packet sequence number
    int verdict;            // +0x24 0 = let through, 1 = hold, 3 = let through even while holding
};

// ---- settings ----
extern "C" float backtrack_delay;                             // "delay": max hold (ms)
extern "C" float backtrack_cooldown;                          // "cooldown": ticks to wait after stopping
extern "C" float backtrack_max_target_hurt_time;              // only while the target's hurt time is at most this
extern "C" float backtrack_min_max_range, backtrack_min_max_range_second;   // target distance range (min, max)
extern "C" unsigned char backtrack_require_mouse_pressed_value;   // "require_mouse_pressed"
extern "C" unsigned char backtrack_require_weapon_value;          // "require_weapon"
extern "C" unsigned char backtrack_disable_on_hit_value;          // "disable_on_hit": stop when we take knockback
extern "C" unsigned char backtrack_render_remote_pos;             // "render_remote_pos": draw the box
extern "C" unsigned char backtrack_rotate_box;                    // turn the box with the target's yaw
extern "C" float backtrack_line_width_setting;                    // "line_width"
extern "C" float backtrack_color_setting[3];                      // "color" (r, g, b)
extern "C" unsigned char backtrack_filled_setting;                // "filled"

// ---- module state (shared with the network thread, guarded by the spin lock) ----
extern "C" unsigned char backtrack_spin_lock;
extern "C" unsigned char backtrack_active;                 // holding the target's packets
extern "C" long long backtrack_max_hold_budget;            // "delay" as a whole number
extern "C" int backtrack_target_entity_id;
extern "C" int backtrack_own_entity_id;
extern "C" unsigned char backtrack_stop_on_velocity_setting;   // copy of "disable_on_hit" for the network thread
extern "C" int backtrack_last_released_sequence;
extern "C" int backtrack_last_held_sequence;
extern "C" int backtrack_cooldown_ticks;

struct ToggleSetting {
    char padding_00[0x10];
    const char *label;
    unsigned char value;
    unsigned char saved;
    char padding_1a[6];
};

extern "C" ToggleSetting backtrack_indicator_animations_setting = {
    {}, "Animations", 1, 1, {}
};

// The target's real (server-side) position, built from the held packets (see reach_distance_checks.cpp):
extern "C" Vec3 backtrack_accumulated_offset;                       // movement in the held packets (or an absolute position, see below)
extern "C" unsigned char backtrack_stop_on_velocity_setting_field_0x1f;  // 1: the offset is an absolute position (a teleport was held)
extern "C" float backtrack_stop_on_velocity_setting_field_0x23;          // yaw from the held packets
extern "C" unsigned char backtrack_stop_on_velocity_setting_field_0x27;  // 1: that yaw is set
// For the box: real position and yaw, last tick / this tick / latest.
extern "C" unsigned char backtrack_render_box;
extern "C" Vec3 backtrack_previous_current_server_position;                              // last tick
extern "C" Vec3 backtrack_previous_current_server_position_in_reach_distance_checks_a;   // this tick
extern "C" Vec3 backtrack_previous_current_server_position_in_reach_distance_checks;     // latest
extern "C" float backtrack_yaws, backtrack_yaws_in_reach_distance_checks_a, backtrack_yaws_in_reach_distance_checks;

// ---- OpenGL ----
extern "C" void (**ptr_to_pGlLineWidth)(float);
extern "C" void (**ptr_to_pGlPushMatrix)();
extern "C" void (**ptr_to_pGlPopMatrix)();
extern "C" void (**ptr_to_pGlTranslatef)(float, float, float);
extern "C" void (**ptr_to_pGlScalef)(float, float, float);
extern "C" void (**ptr_to_pGlRotatef)(float, float, float, float);
extern "C" void (**ptr_to_pGlColor3f)(float, float, float);
extern "C" void (**ptr_to_pGlColor4f)(float, float, float, float);
extern "C" void (**ptr_to_pGlEnable)(unsigned);
extern "C" void (**ptr_to_pGlDisable)(unsigned);
FN(void, gl_array_xyz_float, ());          // set up the unit box vertex array
FN(void, gl_array_color1, ());             // draw it filled
FN(void, gl_array_color2, ());             // draw its outline
FN(void, disable_vertex_array_state, ());

// ---- game / engine functions ----
FN(Vec3, vec3_lerp, (Vec3 a, Vec3 b, double t));
FN(Vec3, vec3_sub, (Vec3 a, Vec3 b));
FN(Vec3, vec3_add, (Vec3 a, Vec3 b));
FN(Vec3, vec3_make, (double x, double y, double z));
FN(Vec3, vec3_add_eye_height_sneak, (Vec3 v));
FN(float, lerp_unclamped_float, (float a, float b, float t));
FN(unsigned char, vertex_pointer_current, (Ctx *ctx));                                       // a mouse button is held
FN(unsigned char, is_holding_accepted_weapon, (void *jvm, void *object));
FN(int, java_get_entity_living_base_last_attacker_time, (void *jvm, void *entity_living_base));   // tick of our last attack
FN(int, java_get_entity_ticks_existed, (void *jvm, void *entity));
FN(int, java_get_entity_living_base_hurt_time, (void *jvm, void *entity_living_base));
FN(Vec3, java_get_entity_pos_x, (void *jvm, void *entity));
FN(unsigned char, java_variant, (void *jvm));
FN(Vec3, java_get_entity_other_player_mp_other_player_mpx, (void *jvm, void *entity_other_player_mp));   // position the client shows
FN(Rot, get_entity_rotation, (void *jvm, void *entity));
FN(int, java_get_entity_entity_id, (void *jvm, void *entity));
FN(unsigned char, java_get_entity_is_dead, (void *jvm, void *entity));
FN(unsigned char, entity_reach_check, (Ctx *ctx, void *entity, Vec3 eye));                 // worth starting? (see reach_distance_checks.cpp)
FN(double, segment_distance, (Vec3 eye, Vec3 pos, Vec3 off));                              // how much further away the real position is
FN(void, backtrack_record_server_position, (Vec3 off, float yaw));
FN(void *, java_jni_is_instance_of_s19_packet_entity_status, (void *ctx, void *event));
FN(int, java_get_s19_packet_entity_status_entity_id, (void *ctx, void *s19_packet_entity_status));
FN(void *, java_jni_is_instance_of_s06_packet_update_health, (void *ctx, void *event));
FN(void *, java_jni_is_instance_of_s29_packet_sound_effect, (void *ctx, void *event));
FN(void *, java_jni_is_instance_of_s12_packet_entity_velocity, (void *ctx, void *event));
FN(int, java_get_s12_packet_entity_velocity_entity_id, (void *ctx, void *s12_packet_entity_velocity));
FN(void *, java_jni_is_instance_of_s08_packet_player_pos_look, (void *ctx, void *event));  // server teleported us
FN(void, check_entity_distance, (void **hook_ctx, unsigned char hold));                     // track the target's movement in a packet

static void lock() {
    while (__atomic_exchange_n(&backtrack_spin_lock, (unsigned char)1, __ATOMIC_SEQ_CST))
        __builtin_ia32_pause();
}
static void unlock() { backtrack_spin_lock = 0; }

// Forget the tracked movement.
static void clear_tracked_offset() {
    backtrack_accumulated_offset = vec3_make(0.0, 0.0, 0.0);
    backtrack_stop_on_velocity_setting_field_0x1f = 0;
    backtrack_stop_on_velocity_setting_field_0x27 = 0;
}

// Every incoming packet (network thread).
extern "C" void backtrack_packet_hook_under(PktHook *hook) {
    lock();
    if (backtrack_active == 1) {
        // Hurt / health / sound packets about the target go through at once (hit feedback).
        bool pass = false;
        void *status = java_jni_is_instance_of_s19_packet_entity_status(hook->ctx, hook->ev);
        if (status)
            pass = java_get_s19_packet_entity_status_entity_id(hook->ctx, status) == backtrack_target_entity_id;
        else
            pass = java_jni_is_instance_of_s06_packet_update_health(hook->ctx, hook->ev) || java_jni_is_instance_of_s29_packet_sound_effect(hook->ctx, hook->ev);
        if (pass) {
            hook->verdict = 3;
            unlock();
            return;
        }

        // We were teleported, or took knockback with "disable_on_hit": stop.
        bool stop = false;
        void *velocity = java_jni_is_instance_of_s12_packet_entity_velocity(hook->ctx, hook->ev);
        if (!velocity)
            stop = java_jni_is_instance_of_s08_packet_player_pos_look(hook->ctx, hook->ev) != nullptr;
        else
            stop = backtrack_stop_on_velocity_setting && java_get_s12_packet_entity_velocity_entity_id(hook->ctx, velocity) == backtrack_own_entity_id;
        if (stop) {
            backtrack_active = 0;
            unlock();
            return;
        }

        if (hook->budget <= backtrack_max_hold_budget) {
            // Hold it, and add its movement to the tracked offset (once per packet).
            hook->verdict = 1;
            int seq = hook->seq;
            if (seq > backtrack_last_released_sequence) {
                backtrack_last_released_sequence = seq;
                check_entity_distance(&hook->ctx, 0);
            }
        } else if (hook->verdict == 0 && hook->seq > backtrack_last_held_sequence) {
            // Held long enough: released now, take its movement back out of the offset.
            check_entity_distance(&hook->ctx, 1);
            backtrack_last_held_sequence = hook->seq;
        }
    }
    unlock();
}

// Every frame: a box (0.6 wide, 2 tall) at the target's real position.
struct BacktrackAnimator {
    Vec3 prev_pos;
    Vec3 cur_pos;
    Vec3 target_pos;

    float prev_yaw;
    float cur_yaw;
    float target_yaw;

    float prev_alpha;
    float cur_alpha;
    float target_alpha;

    int last_target_id;
    bool initialized;

    void reset() {
        prev_pos = cur_pos = target_pos = vec3_make(0, 0, 0);
        prev_yaw = cur_yaw = target_yaw = 0.0f;
        prev_alpha = cur_alpha = target_alpha = 0.0f;
        last_target_id = -1;
        initialized = false;
    }

    void update(bool has_target, int target_id, Vec3 real_pos, float real_yaw, bool enable_anim) {
        prev_pos = cur_pos;
        prev_yaw = cur_yaw;
        prev_alpha = cur_alpha;

        if (has_target) {
            target_alpha = 1.0f;
            target_pos = real_pos;
            target_yaw = real_yaw;

            if (!enable_anim) {
                // If animation is disabled, snap immediately to server position and full opacity
                cur_pos = prev_pos = real_pos;
                cur_yaw = prev_yaw = real_yaw;
                cur_alpha = prev_alpha = 1.0f;
                last_target_id = target_id;
                initialized = true;
                return;
            }

            if (!initialized || last_target_id != target_id) {
                // First appearance or target switch: snap to initial position
                cur_pos = prev_pos = real_pos;
                cur_yaw = prev_yaw = real_yaw;
                if (!enable_anim) {
                    cur_alpha = prev_alpha = 1.0f;
                } else if (!initialized) {
                    cur_alpha = prev_alpha = 0.0f;
                }
                last_target_id = target_id;
                initialized = true;
                if (!enable_anim) return;
            } else {
                // Smooth follow damping (lerp towards target position)
                cur_pos.x += (target_pos.x - cur_pos.x) * 0.40;
                cur_pos.y += (target_pos.y - cur_pos.y) * 0.40;
                cur_pos.z += (target_pos.z - cur_pos.z) * 0.40;

                // Yaw wrap-around protection
                float d_yaw = target_yaw - cur_yaw;
                while (d_yaw < -180.0f) d_yaw += 360.0f;
                while (d_yaw > 180.0f) d_yaw -= 360.0f;
                cur_yaw += d_yaw * 0.40f;
            }
        } else {
            // Target lost: smoothly fade out or immediately vanish
            target_alpha = 0.0f;
            if (!enable_anim || cur_alpha <= 0.01f) {
                cur_alpha = 0.0f;
                prev_alpha = 0.0f;
                initialized = false;
                last_target_id = -1;
                return;
            }
        }

        if (enable_anim) {
            // Alpha transition (fade in: +0.30/tick; fade out: -0.20/tick)
            float alpha_speed = (target_alpha > cur_alpha) ? 0.30f : 0.20f;
            cur_alpha += (target_alpha - cur_alpha) * alpha_speed;
            if (cur_alpha < 0.001f) cur_alpha = 0.0f;
            if (cur_alpha > 0.999f) cur_alpha = 1.0f;
        } else {
            cur_alpha = prev_alpha = target_alpha;
        }
    }
};

static BacktrackAnimator s_anim;

// Every frame: a box (0.6 wide, 2 tall) at the target's real position.
extern "C" void backtrack_render_box_held(RenderHook *hook) {
    if (backtrack_render_remote_pos != 1)
        return;

    bool anim_enabled = (backtrack_indicator_animations_setting.value == 1);

    // Alpha: sub-tick interpolation if animation enabled, otherwise direct alpha
    float alpha = anim_enabled
        ? lerp_unclamped_float(s_anim.prev_alpha, s_anim.cur_alpha, hook->partial)
        : s_anim.cur_alpha;
    if (alpha <= 0.005f)
        return;
    if (alpha > 1.0f) alpha = 1.0f;

    // Position: sub-tick interpolation if animation enabled, otherwise direct position
    Vec3 anim_pos = anim_enabled
        ? vec3_lerp(s_anim.prev_pos, s_anim.cur_pos, (double)hook->partial)
        : s_anim.cur_pos;
    Vec3 pos = vec3_sub(anim_pos, hook->cam);

    // Yaw: sub-tick interpolation if animation enabled, otherwise direct yaw
    float dyaw = s_anim.cur_yaw - s_anim.prev_yaw;
    while (dyaw < -180.0f) dyaw += 360.0f;
    while (dyaw > 180.0f) dyaw -= 360.0f;
    float yaw = anim_enabled ? (s_anim.prev_yaw + dyaw * hook->partial) : s_anim.cur_yaw;

    // Transition animation: scale pop (0.90 -> 1.0 based on ease-out alpha) if enabled, otherwise 1.0
    float scale_factor = anim_enabled ? (0.90f + 0.10f * alpha) : 1.0f;

    if (ptr_to_pGlEnable && *ptr_to_pGlEnable) (*ptr_to_pGlEnable)(0x0be2);    // GL_BLEND
    if (ptr_to_pGlDisable && *ptr_to_pGlDisable) (*ptr_to_pGlDisable)(0x0b71); // GL_DEPTH_TEST

    gl_array_xyz_float();
    (*ptr_to_pGlLineWidth)(backtrack_line_width_setting);
    (*ptr_to_pGlPushMatrix)();
    (*ptr_to_pGlTranslatef)((float)pos.x, (float)(pos.y + 1.0), (float)pos.z);
    (*ptr_to_pGlScalef)(0.3f * scale_factor, 1.0f * scale_factor, 0.3f * scale_factor);
    if (backtrack_rotate_box == 1) {
        (*ptr_to_pGlRotatef)(180.0f - yaw, 0.0f, 1.0f, 0.0f);
    }
    if (backtrack_filled_setting == 1) {
        (*ptr_to_pGlColor4f)(backtrack_color_setting[0], backtrack_color_setting[1], backtrack_color_setting[2], 0.35f * alpha);
        gl_array_color1();
    }
    (*ptr_to_pGlColor4f)(backtrack_color_setting[0], backtrack_color_setting[1], backtrack_color_setting[2], 0.90f * alpha);
    gl_array_color2();
    (*ptr_to_pGlPopMatrix)();
    disable_vertex_array_state();

    if (ptr_to_pGlEnable && *ptr_to_pGlEnable) (*ptr_to_pGlEnable)(0x0b71);    // GL_DEPTH_TEST
}

// Are we fighting a target that is in range?
static bool should_backtrack(Ctx *ctx) {
    if (ctx->in_game != 1)
        return false;
    if (backtrack_require_mouse_pressed_value == 1 && !vertex_pointer_current(ctx))
        return false;
    if (backtrack_require_weapon_value == 1 && !is_holding_accepted_weapon(ctx->jvm, ctx->player))
        return false;
    // We attacked in the last second.
    int last_attack = java_get_entity_living_base_last_attacker_time(ctx->jvm, ctx->player);
    if (java_get_entity_ticks_existed(ctx->jvm, ctx->player) - last_attack > 20)
        return false;
    CombatTarget *target = (CombatTarget *)ctx->target;
    if (!target->ent)
        return false;
    if ((float)java_get_entity_living_base_hurt_time(ctx->jvm, target->ent) > backtrack_max_target_hurt_time)
        return false;
    double distance_sq = target->dist2;
    if ((double)(backtrack_min_max_range * backtrack_min_max_range) > distance_sq ||
        distance_sq > (double)(backtrack_min_max_range_second * backtrack_min_max_range_second))
        return false;
    return true;
}

// Static state for combat target persistence across attack swings and crosshair jitters
static void *s_locked_target_ent = nullptr;
static int s_locked_target_id = -1;
static int s_target_hold_ticks = 0;

// Every tick: start, keep or stop backtracking.
extern "C" void backtrack_tick_decide_whether(Hook *hook) {
    Ctx *ctx = hook->ctx;

    // 1. Visual animator update: detect active combat target and compute real server position
    bool has_target = false;
    int anim_target_id = -1;
    Vec3 anim_real_pos = vec3_make(0, 0, 0);
    float anim_real_yaw = 0.0f;

    if (ctx && ctx->in_game == 1 && ctx->player) {
        Vec3 my_pos = java_get_entity_pos_x(ctx->jvm, ctx->player);
        double max_range = (double)backtrack_min_max_range_second;
        if (max_range < 6.0) max_range = 6.0;
        double max_dist2 = (max_range + 2.5) * (max_range + 2.5);

        // Check if there is an active CombatTarget right now
        CombatTarget *ct = (CombatTarget *)ctx->target;
        void *current_ent = (ct && ct->ent) ? ct->ent : nullptr;

        // Acquire or refresh target lock when an entity is in range
        if (current_ent && !java_get_entity_is_dead(ctx->jvm, current_ent)) {
            Vec3 pos = java_get_entity_pos_x(ctx->jvm, current_ent);
            double dx = pos.x - my_pos.x;
            double dy = pos.y - my_pos.y;
            double dz = pos.z - my_pos.z;
            if (dx * dx + dy * dy + dz * dz <= max_dist2) {
                s_locked_target_ent = current_ent;
                s_locked_target_id = java_get_entity_entity_id(ctx->jvm, current_ent);
                s_target_hold_ticks = 20; // Keep target locked for at least 20 ticks (1s) through attacks
            }
        }

        // If player attacked recently (within 20 ticks / 1 second), keep the lock refreshed
        int last_attack = java_get_entity_living_base_last_attacker_time(ctx->jvm, ctx->player);
        int ticks_since_attack = java_get_entity_ticks_existed(ctx->jvm, ctx->player) - last_attack;
        if (ticks_since_attack >= 0 && ticks_since_attack <= 20 && s_locked_target_ent) {
            if (s_target_hold_ticks < 15) {
                s_target_hold_ticks = 15;
            }
        }

        // Validate the locked target (survives crosshair slippage and attack click frames)
        if (s_locked_target_ent) {
            bool valid_locked = false;
            if (!java_get_entity_is_dead(ctx->jvm, s_locked_target_ent)) {
                Vec3 pos = java_get_entity_pos_x(ctx->jvm, s_locked_target_ent);
                double dx = pos.x - my_pos.x;
                double dy = pos.y - my_pos.y;
                double dz = pos.z - my_pos.z;
                if (dx * dx + dy * dy + dz * dz <= max_dist2) {
                    valid_locked = true;
                }
            }

            if (valid_locked && s_target_hold_ticks > 0) {
                s_target_hold_ticks--;
                has_target = true;
                anim_target_id = s_locked_target_id;
                anim_real_yaw = get_entity_rotation(ctx->jvm, s_locked_target_ent).yaw;

                lock();
                if (backtrack_active == 1 && backtrack_target_entity_id == s_locked_target_id) {
                    Vec3 shown_pos = java_get_entity_other_player_mp_other_player_mpx(ctx->jvm, s_locked_target_ent);
                    if (shown_pos.x == 0.0 && shown_pos.y == 0.0 && shown_pos.z == 0.0) {
                        shown_pos = java_get_entity_pos_x(ctx->jvm, s_locked_target_ent);
                    }
                    anim_real_pos = (backtrack_stop_on_velocity_setting_field_0x1f == 1)
                        ? backtrack_accumulated_offset
                        : vec3_add(backtrack_accumulated_offset, shown_pos);
                    if (backtrack_stop_on_velocity_setting_field_0x27) {
                        anim_real_yaw = backtrack_stop_on_velocity_setting_field_0x23;
                    }
                } else {
                    Vec3 serv_pos = java_get_entity_other_player_mp_other_player_mpx(ctx->jvm, s_locked_target_ent);
                    if (serv_pos.x == 0.0 && serv_pos.y == 0.0 && serv_pos.z == 0.0) {
                        serv_pos = java_get_entity_pos_x(ctx->jvm, s_locked_target_ent);
                    }
                    anim_real_pos = serv_pos;
                }
                unlock();
            } else {
                s_locked_target_ent = nullptr;
                s_locked_target_id = -1;
                s_target_hold_ticks = 0;
            }
        }
    } else {
        s_locked_target_ent = nullptr;
        s_locked_target_id = -1;
        s_target_hold_ticks = 0;
    }

    s_anim.update(has_target, anim_target_id, anim_real_pos, anim_real_yaw, backtrack_indicator_animations_setting.value == 1);

    // 2. Original backtrack packet holding & reach decision logic
    int cooldown = backtrack_cooldown_ticks;
    if (cooldown > 0) {
        backtrack_cooldown_ticks = cooldown - 1;
        if (cooldown != 1)
            return;
    }

    if (!should_backtrack(ctx)) {
        lock();
        if (backtrack_active == 1) {
            backtrack_cooldown_ticks = (int)backtrack_cooldown;
            backtrack_active = 0;
        }
        unlock();
        backtrack_render_box = 0;
        return;
    }

    void *target = ((CombatTarget *)ctx->target)->ent;
    Vec3 eye = java_get_entity_pos_x(ctx->jvm, ctx->player);
    if (java_variant(ctx->jvm))
        eye = vec3_add_eye_height_sneak(eye);
    Vec3 shown_pos = java_get_entity_other_player_mp_other_player_mpx(ctx->jvm, target);
    float yaw = get_entity_rotation(ctx->jvm, target).yaw;
    int target_id = java_get_entity_entity_id(ctx->jvm, target);
    int own_id = java_get_entity_entity_id(ctx->jvm, ctx->player);

    lock();
    backtrack_max_hold_budget = (long long)backtrack_delay;
    int old_target_id = backtrack_target_entity_id;
    backtrack_target_entity_id = target_id;
    backtrack_own_entity_id = own_id;
    backtrack_stop_on_velocity_setting = backtrack_disable_on_hit_value;

    if (backtrack_active != 1) {
        // Not active yet: start if it is worth it, with the box at the target's current position.
        if (!entity_reach_check(ctx, target, eye)) {
            backtrack_render_box = 0;
            unlock();
            return;
        }
        backtrack_active = 1;
        clear_tracked_offset();
        Vec3 position = java_get_entity_pos_x(ctx->jvm, target);
        backtrack_previous_current_server_position = position;
        backtrack_previous_current_server_position_in_reach_distance_checks_a = position;
        backtrack_previous_current_server_position_in_reach_distance_checks = position;
        backtrack_yaws = yaw;
        backtrack_yaws_in_reach_distance_checks_a = yaw;
        backtrack_yaws_in_reach_distance_checks = yaw;
        backtrack_render_box = backtrack_render_remote_pos;
        unlock();
        return;
    }

    // Active: where is the target really?
    Vec3 real_offset = backtrack_stop_on_velocity_setting_field_0x1f == 1 ? backtrack_accumulated_offset : vec3_add(backtrack_accumulated_offset, shown_pos);
    double further = segment_distance(eye, shown_pos, real_offset);
    if (-0.05 > further || old_target_id != target_id) {
        // Releasing would bring the target closer (or a new target): stop and cool down.
        clear_tracked_offset();
        backtrack_render_box = 0;
        backtrack_active = 0;
        backtrack_cooldown_ticks = (int)backtrack_cooldown;
        unlock();
        return;
    }
    backtrack_record_server_position(real_offset, backtrack_stop_on_velocity_setting_field_0x27 ? backtrack_stop_on_velocity_setting_field_0x23 : yaw);
    backtrack_render_box = backtrack_render_remote_pos;
    unlock();
}
