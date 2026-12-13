// Stasis - faithful port of OpenB4's StasisModule into Starline.
#include "starline/engine.h"
#include "starline/jcall.h"

extern "C" float timer_speed_value;
extern "C" char timer_module_descriptor[];

struct Vec3 { double x, y, z; };
struct TimerState {
    char padding_00[8];
    Ctx *ctx;
    void *tag;
    bool flag;
};

struct PacketHook {
    int type;                 // 2 = incoming, 3 = outgoing
    char padding_04[4];
    Jvm *jvm;
    void *packet;
    char padding_18[12];
    int verdict;              // 2 = cancel, 1 = hold, 3 = force through
};

FN(Vec3, java_get_entity_motion_x, (void *jvm, void *entity));
FN(void, java_set_entity_motion_x, (void *jvm, void *entity, Vec3 value));
FN(void, java_clear_entity_living_base_move_input, (void *jvm, void *entity));
FN(int, java_get_entity_ticks_existed, (void *jvm, void *entity));
FN(void *, java_jni_is_instance_of_c03_packet_player, (void *jvm, void *packet));
FN(bool, java_get_c03_packet_player_moving, (void *jvm, void *packet));
FN(void *, java_jni_is_instance_of_s08_packet_player_pos_look, (void *jvm, void *packet));
FN(void *, java_jni_is_instance_of_s12_packet_entity_velocity, (void *jvm, void *packet));
FN(int, java_get_s12_packet_entity_velocity_entity_id, (void *jvm, void *packet));
FN(int, java_get_entity_entity_id, (void *jvm, void *entity));

static Vec3 saved_motion;
static int frozen_at;
static int delay;
static int processed_tick = -1;
static volatile unsigned char frozen;
static volatile unsigned char pending_s08;
static volatile unsigned char pending_velocity;
static volatile int own_entity_id = -1;

extern "C" unsigned char timer_motion_locked();
extern "C" unsigned char timer_input_locked();

static void restore(Ctx *ctx) {
    if (ctx && ctx->player) java_set_entity_motion_x(ctx->jvm, ctx->player, saved_motion);
    __atomic_store_n(&frozen, (unsigned char)0, __ATOMIC_SEQ_CST);
}
static void freeze(Ctx *ctx) {
    if (!ctx || !ctx->player) return;
    saved_motion = java_get_entity_motion_x(ctx->jvm, ctx->player);
    frozen_at = java_get_entity_ticks_existed(ctx->jvm, ctx->player);
    Vec3 zero = {0.0, 0.0, 0.0};
    java_set_entity_motion_x(ctx->jvm, ctx->player, zero);
    __atomic_store_n(&frozen, (unsigned char)1, __ATOMIC_SEQ_CST);
}

extern "C" void timer_on_frame(TimerState *s) {
    Ctx *ctx = s->ctx;
    if (!ctx || !ctx->world || !ctx->player) {
        restore(ctx);
        delay = 0;
        processed_tick = -1;
        __atomic_store_n(&own_entity_id, -1, __ATOMIC_SEQ_CST);
        __atomic_store_n(&pending_s08, (unsigned char)0, __ATOMIC_SEQ_CST);
        __atomic_store_n(&pending_velocity, (unsigned char)0, __ATOMIC_SEQ_CST);
        return;
    }
    __atomic_store_n(&own_entity_id, java_get_entity_entity_id(ctx->jvm, ctx->player), __ATOMIC_SEQ_CST);

    // The module is registered on both Starline's normal tick event and the
    // vanilla player-update event. The former can run more than once per game
    // tick on high-FPS clients, so advance the Stasis state machine only once
    // for each ticksExisted value.
    int tick = java_get_entity_ticks_existed(ctx->jvm, ctx->player);
    if (tick == processed_tick) {
        if (timer_motion_locked()) {
            Vec3 zero = {0.0, 0.0, 0.0};
            java_set_entity_motion_x(ctx->jvm, ctx->player, zero);
        }
        if (timer_input_locked()) {
            java_clear_entity_living_base_move_input(ctx->jvm, ctx->player);
        }
        return;
    }
    processed_tick = tick;

    // Network callbacks only set flags. Motion writes stay on the client tick,
    // matching OpenB4's pre-update callback and avoiding cross-thread JNI writes.
    if (__atomic_exchange_n(&pending_s08, (unsigned char)0, __ATOMIC_SEQ_CST)) {
        restore(ctx);
        delay = 3;
    }
    if (__atomic_exchange_n(&pending_velocity, (unsigned char)0, __ATOMIC_SEQ_CST) &&
        __atomic_load_n(&frozen, __ATOMIC_SEQ_CST)) {
        restore(ctx);
        delay = 4;
    }

    if (delay > 0 && --delay == 0) freeze(ctx);
    if (!__atomic_load_n(&frozen, __ATOMIC_SEQ_CST)) {
        if (timer_input_locked())
            java_clear_entity_living_base_move_input(ctx->jvm, ctx->player);
        return;
    }
    Vec3 zero = {0.0, 0.0, 0.0};
    java_set_entity_motion_x(ctx->jvm, ctx->player, zero);
    java_clear_entity_living_base_move_input(ctx->jvm, ctx->player);
    int pulse = (int)timer_speed_value;
    // Pulse's minimum value is the OpenB4 disabled state.
    if (pulse > 2 && java_get_entity_ticks_existed(ctx->jvm, ctx->player) - frozen_at >= pulse) {
        restore(ctx);
        delay = 1;
    }
}

extern "C" void timer_on_toggle(TimerState *s) {
    if (s->tag != (void *)timer_module_descriptor) return;
    if (s->flag) {
        // OpenB4 starts a two-tick arming delay on enable.
        delay = 2;
        processed_tick = -1;
        __atomic_store_n(&pending_s08, (unsigned char)0, __ATOMIC_SEQ_CST);
        __atomic_store_n(&pending_velocity, (unsigned char)0, __ATOMIC_SEQ_CST);
        return;
    }
    restore(s->ctx);
    delay = 0;
    processed_tick = -1;
    __atomic_store_n(&pending_s08, (unsigned char)0, __ATOMIC_SEQ_CST);
    __atomic_store_n(&pending_velocity, (unsigned char)0, __ATOMIC_SEQ_CST);
}

// Prevent moveFlying from rebuilding motion while the player is frozen.
extern "C" unsigned char timer_motion_locked() {
    if (timer_module_descriptor[0x14] != 1) return 0;
    return __atomic_load_n(&frozen, __ATOMIC_SEQ_CST) ? 1 : 0;
}

// OpenB4's one-tick release guard suppresses fresh keyboard input while it
// leaves the saved motion intact for that release tick. Keep this separate
// from timer_motion_locked(), which means the motion itself must be zero.
extern "C" unsigned char timer_input_locked() {
    if (timer_module_descriptor[0x14] != 1) return 0;
    return (__atomic_load_n(&frozen, __ATOMIC_SEQ_CST) || delay == 1) ? 1 : 0;
}

// A few 1.8.9 clients run the entity tick without going through moveFlying.
// Enforce the same lock after the vanilla entity update as a second guard.
extern "C" void timer_enforce_motion(Ctx *ctx) {
    if (!ctx || !ctx->player || !timer_input_locked()) return;
    java_clear_entity_living_base_move_input(ctx->jvm, ctx->player);
    if (timer_motion_locked()) {
        Vec3 zero = {0.0, 0.0, 0.0};
        java_set_entity_motion_x(ctx->jvm, ctx->player, zero);
    }
}

// S08 and local-player S12 are handled on the next client tick. Outgoing C03
// movement packets are cancelled while frozen, matching Stasis' packet hook.
extern "C" void timer_on_packet(PacketHook *hook) {
    if (!hook || !hook->jvm || !__atomic_load_n(&frozen, __ATOMIC_SEQ_CST)) return;
    if (hook->type == 3) {
        void *movement = java_jni_is_instance_of_c03_packet_player(hook->jvm, hook->packet);
        // C05PacketPlayerLook is the one C03 subtype OpenB4 lets through.
        if (movement && java_get_c03_packet_player_moving(hook->jvm, movement))
            hook->verdict = 2;
        return;
    }
    if (hook->type != 2) return;
    if (java_jni_is_instance_of_s08_packet_player_pos_look(hook->jvm, hook->packet)) {
        __atomic_store_n(&pending_s08, (unsigned char)1, __ATOMIC_SEQ_CST);
        return;
    }
    void *velocity = java_jni_is_instance_of_s12_packet_entity_velocity(hook->jvm, hook->packet);
    if (velocity &&
        java_get_s12_packet_entity_velocity_entity_id(hook->jvm, velocity) ==
        __atomic_load_n(&own_entity_id, __ATOMIC_SEQ_CST)) {
        __atomic_store_n(&pending_velocity, (unsigned char)1, __ATOMIC_SEQ_CST);
    }
}
