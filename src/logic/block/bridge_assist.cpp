// Bridge Assist — Unified bridging suite with native Event 0x0d Silent Rotation across all 3 modes:
//   Mode 0: Legit       (classic edge-sneak + optional Silent auto-aim/auto-place with free local camera)
//   Mode 1: GodBridge   (dynamic ray-plane face-aiming 8-dir GodBridge + manual jump mid-air placement + Silent)
//   Mode 2: TellyBridge (sprint-jump + airborne 180 deg GCD point-aim flick + Y-increase + optional Silent)
//
// Callbacks (bridge_assist_module_descriptor in data.s):
//   bridge_assist_frame              Event 1   (per-frame): 1000Hz-equivalent GCD rotation controller & snap-back
//   bridge_assist_disable            Event 5   (toggle):    clean reset, release silent mode, restore physical keys & slot
//   bridge_assist_hud_tick           Event 9   (hud-tick):  request HUD composite/repaint for Block Counter pill
//   bridge_assist_hud_render         Event 0xa (hud-draw):  NanoVG Block Counter pill below crosshair
//   bridge_assist_rotation_override  Event 0xd (rot-hook):  native Starline silent rotation + smart moveFix claim
//   bridge_assist_place              Event 0xe (rightClick):block raw held right-click during auto-place; Legit edge guard
//   bridge_assist_tick               Event 0x11(pre-tick):  master mode state machine, block switch/restore, utilities
//   bridge_assist_on_late_tick       Event 0x12(post-tick): C03 sync capture, zero-lag face refresh, mouse-flick commit
//   bridge_assist_edge_check         helper:   zero-alloc 4-corner solid block check under predicted next position
#include "starline/engine.h"
#include "starline/jids.h"

struct Vec3 { double x, y, z; };
struct BlockPos { int x, y, z; };
struct Rot { float yaw, pitch; };
struct Range { float lo, hi; };
struct Box { double x0, y0, z0, x1, y1, z1; };

struct PlaceEvt {
    char padding_00[8];
    Ctx *ctx;                 // +0x08 game context
    unsigned char is_left;    // +0x10 1 = left click, 0 = right click
    unsigned char cancel;     // +0x11 set to 1 to cancel click
};

struct EvHook {
    char padding_00[8];
    Ctx *ctx;                 // +0x08 game context
    void *ev;                 // +0x10 module descriptor
    unsigned char on;         // +0x18 1 = enabled, 0 = disabled
};

struct FrameEvt {
    char padding_00[8];
    Ctx *ctx;                 // +0x08 game context
    float partial;            // +0x10 partial ticks
    int padding_14;
    double dt;                // +0x18 seconds since last frame
};

// NanoVG HUD Event 9 / Event 10 ABI structs (exact match with mod_overlay.cpp)
struct BaHudFlagEvt { char padding_00[0x10]; unsigned flags; };
struct BaUi { void *dl; double t; int px_w, px_h; float width, height, scale; };
struct BaHudRenderEvt { char padding_00[0x10]; BaUi *ui; float dt; };
struct BaNvgColor { float r, g, b, a; };
struct BaNvgMeasure { char padding_00[8]; float w, h; };

// ---- Setting ABI Structs (exact Starline R_bool / R_num / R_enum layout) ----
struct BaToggleSetting {
    char padding_00[0x10];
    const char *label;
    unsigned char value;
    unsigned char saved;
    char padding_1a[6];
};

struct BaSliderSetting {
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

struct BaEnumSetting {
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

static_assert(__builtin_offsetof(BaToggleSetting, value) == 0x18, "BaToggleSetting::value");
static_assert(__builtin_offsetof(BaSliderSetting, value) == 0x30, "BaSliderSetting::value");
static_assert(__builtin_offsetof(BaEnumSetting,   label) == 0x18, "BaEnumSetting::label");
static_assert(__builtin_offsetof(BaEnumSetting,   value) == 0x30, "BaEnumSetting::value");

static const char *const kBridgeModes[3]  = { "Legit", "GodBridge", "TellyBridge" };
static const char *const kTriggerModes[4] = { "Always", "Hold Right Click", "Hold Sneak", "On Toggle" };
static const char *const kSprintModes[3]  = { "Keep", "Off", "Jump Only" };
static const char *const kTowerModes[3]   = { "Off", "Vanilla", "Fast" };

// ---- Mode, Trigger, Silent, Block-Switch & Utility Settings (persisted under bridge_assist_register) ----
extern "C" BaEnumSetting   bridge_assist_mode_setting              = { {}, "Mode", 3, 0, kBridgeModes, 0, 0, 0, {} };
extern "C" BaToggleSetting bridge_assist_silent_setting            = { {}, "Silent", 1, 1, {} };
extern "C" BaEnumSetting   bridge_assist_trigger_setting           = { {}, "Trigger", 4, 0, kTriggerModes, 0, 0, 0, {} };
extern "C" BaSliderSetting bridge_assist_activation_blocks_setting = { {}, "Activation blocks", "%.0f", 1.0f, 1.0f, 0.0f, 4.0f, 1.0f, 1.0f, {} };
extern "C" BaSliderSetting bridge_assist_telly_y_inc_setting       = { {}, "Y increase", "%.0f", 1.0f, 1.0f, 0.0f, 3.0f, 1.0f, 1.0f, {} };
extern "C" BaSliderSetting bridge_assist_rot_speed_setting         = { {}, "Rotation speed", "%.1fx", 0.1f, 1.0f, 0.5f, 2.0f, 1.0f, 1.0f, {} };
extern "C" BaToggleSetting bridge_assist_keep_y_setting            = { {}, "Keep Y", 0, 0, {} };
extern "C" BaToggleSetting bridge_assist_switch_back_setting       = { {}, "Switch back", 1, 1, {} };
extern "C" BaSliderSetting bridge_assist_min_pitch_setting         = { {}, "Min pitch", "%.0f deg", 5.0f, 1.0f, 0.0f, 80.0f, 35.0f, 35.0f, {} };
extern "C" BaToggleSetting bridge_assist_cliff_only_setting        = { {}, "Cliff only", 1, 1, {} };
extern "C" BaToggleSetting bridge_assist_block_hud_setting         = { {}, "Block counter", 1, 1, {} };
extern "C" BaToggleSetting bridge_assist_safe_edge_setting         = { {}, "Safe edge", 1, 1, {} };
extern "C" BaEnumSetting   bridge_assist_sprint_mode_setting       = { {}, "Sprint", 3, 0, kSprintModes, 0, 0, 0, {} };
extern "C" BaEnumSetting   bridge_assist_tower_setting             = { {}, "Tower assist", 3, 0, kTowerModes, 1, 1, 0, {} };
extern "C" BaToggleSetting bridge_assist_auto_disable_setting      = { {}, "Auto disable", 0, 0, {} };
extern "C" BaToggleSetting bridge_assist_damage_pause_setting      = { {}, "Damage pause", 1, 1, {} };

// ---- Existing Legacy Settings & State (ABI preserved in data.s) ----
extern "C" int bridge_assist_activation_mode;
extern "C" unsigned char bridge_assist_only_while_sneak_held;
extern "C" unsigned char bridge_assist_only_when_looking_down;
extern "C" unsigned char bridge_assist_only_while_not_rising;
extern "C" unsigned char bridge_assist_only_few_ticks_after_landing;
extern "C" unsigned char bridge_assist_also_air_while_falling;
extern "C" unsigned char bridge_assist_randomise;
extern "C" unsigned char bridge_assist_edge_only_placing;
extern "C" float bridge_assist_edge_margin;
extern "C" float bridge_assist_release_delay;

extern "C" char bridge_assist_module_descriptor[];
extern "C" unsigned char bridge_assist_sneak_held_by_us;
extern "C" unsigned char bridge_assist_placing;
extern "C" unsigned char bridge_assist_restrict_placing_edge;
extern "C" int bridge_assist_cooldown_after_sneaking_ticks;
extern "C" int bridge_assist_ticks_left_hold;
extern "C" float bridge_assist_release_timer;
extern "C" char bridge_assist_rng_states[], bridge_assist_rng_states_second[], bridge_assist_rng_states_third[];

extern "C" const float random_range_bound_neg_0_5, random_range_bound_0_5_in_bridge_assist, random_range_bound_0_04_in_bridge_assist,
                       random_range_bound_0_08_in_bridge_assist, random_range_bound_3_in_bridge_assist, random_range_bound_0_15_in_bridge_assist;
extern "C" float mouse_sensitivity_step;
extern "C" unsigned char free_look_active;
extern "C" Rot free_look_saved_camera;
extern "C" void starline_logf(const char *fmt, ...);

// ---- Game / Engine Imports ----
FN(void *, get_game_settings, (void *jvm, void *object));
FN(void *, java_get_game_settings_sneak_key, (void *jvm, void *game_settings));
FN(void *, java_get_game_settings_forward_key, (void *jvm, void *game_settings));
FN(void *, java_get_game_settings_back_key, (void *jvm, void *game_settings));
FN(void *, java_get_game_settings_left_key, (void *jvm, void *game_settings));
FN(void *, java_get_game_settings_right_key, (void *jvm, void *game_settings));
FN(void *, java_get_game_settings_key_17_or_8, (void *jvm, void *game_settings));      // sprint key
FN(void *, get_held_item, (void *jvm, void *game_settings));                           // jump key
FN(void *, java_get_game_settings_use_item_key, (void *jvm, void *game_settings));     // right click key
FN(void *, java_get_game_settings_attack_key, (void *jvm, void *game_settings));       // left click / attack key
FN(unsigned char, java_get_key_binding_key_code, (void *jvm, void *key_binding));      // physically held down
FN(void, java_set_key_binding_pressed, (void *jvm, void *key_binding, unsigned char on));
FN(void, java_increment_key_binding_press_time, (void *jvm, void *key_binding));
FN(void, java_set_key_binding_press_time, (void *jvm, void *key_binding, int val));
FN(void, java_call_minecraft_right_click_mouse, (void *jvm, void *minecraft));
FN(unsigned char, is_key_down, (void *jvm, void *k));
FN(unsigned char, claim_release_hotbar_module, (void *owner));
FN(void, release_owner, (void *owner));
FN(void, queue_module_toggle, (void *module_manager, void *module, unsigned char enabled));
FN(void *, java_get_minecraft_object_mouse_over, (void *jvm, void *minecraft));
FN(int, java_get_moving_object_position_type_ordinal, (void *jvm, void *hit));
FN(BlockPos, java_get_moving_object_position_block_pos, (void *jvm, void *hit));
FN(unsigned, java_get_variant, (void *jvm, void *hit));                                // side hit: 0=D 1=U 2=N 3=S 4=W 5=E
FN(unsigned char, java_get_entity_on_ground, (void *jvm, void *entity));
FN(unsigned char, java_call_entity_is_sprinting, (void *jvm, void *entity));
FN(void, java_call_entity_set_sprinting, (void *jvm, void *entity, unsigned char on));
FN(int, java_get_entity_living_base_hurt_time, (void *jvm, void *entity));
FN(void *, item_held_hotbar_slot, (void *jvm, void *slot));
FN(unsigned char, block_entity_id, (void *jvm, void *entity));
FN(void *, java_get_entity_player_inventory, (void *jvm, void *entity_player));
FN(int, java_get_inventory_player_current_item, (void *jvm, void *inv));
FN(void, java_set_inventory_player_current_item, (void *jvm, void *inv, int slot));
FN(void *, java_get_inventory_player_main_inventory, (void *jvm, void *inv));
FN(void *, java_call_item_stack_get_item, (void *jvm, void *stack));
FN(int, java_call_static_item_get_id_from_item, (void *jvm, void *item));
FN(int, java_get_item_stack_stack_size, (void *jvm, void *stack));
FN(Rot, get_entity_rotation, (void *jvm, void *entity));
FN(unsigned char, is_silent_rotation_active, ());
FN(Rot, get_silent_rotation, ());                                                      // live local camera rotation
FN(Rot, get_silent_rotation_offset, ());
FN(void, apply_silent_rotation, (Rot rotation));
FN(unsigned char, update_rotation_priority_peak, (int prio));
FN(float, wrap_angle, (float deg));
FN(float, limit_rotation_delta, (float lo, float hi, float v));
FN(Rot, rot_look_at, (Vec3 from, Vec3 to));
FN(double, libc_fmod, (double x, double y));
FN(double, libc_floor, (double x));
FN(double, libc_atan2, (double y, double x));
FN(float, libc_sinf, (float x));
FN(float, libc_cosf, (float x));
FN(float, libc_truncf, (float x));
FN(double, time_now, ());
FN(Vec3, java_get_entity_pos_x, (void *jvm, void *entity));
FN(Vec3, java_get_entity_prev_pos_x, (void *jvm, void *entity));
FN(unsigned char, java_variant, (void *jvm));
FN(Vec3, vec3_add_eye_height_sneak, (Vec3 v));
FN(Vec3, vec3_lerp, (Vec3 a, Vec3 b, double t));
FN(void *, java_get_moving_object_position_hit_vec, (void *jvm, void *hit));
FN(Vec3, java_get_vec3_x_coord, (void *jvm, void *bp));
FN(Vec3, java_get_adjacent_block_position, (void *jvm, void *hit));
FN(float, java_get_entity_living_base_move_forward, (void *jvm, void *entity_living_base));
FN(Vec3, java_get_entity_motion_x, (void *jvm, void *entity));
FN(void, java_set_entity_motion_x, (void *jvm, void *entity, Vec3 value));
FN(void *, java_get_entity_bounding_box, (void *jvm, void *entity));
FN(Box, java_get_axis_aligned_bb_min_x, (void *jvm, void *bounding_box));
FN(Vec3, vec3_make, (double x, double y, double z));
FN(Vec3, vec3_add, (Vec3 a, Vec3 b));
FN(float, java_get_entity_living_base_land_movement_factor, (void *jvm, void *entity_living_base));
FN(Vec3, horizontal_motion, (Rot rotation, float fwd, float strafe, float speed));
FN(void *, java_call_variant, (void *jvm, void *world, int x, int y, int z));
FN(int, get_block_id, (void *jvm, void *block));
FN(Range, rot_make_floats, (float lo, float hi));
FN(float, walk_update, (void *state, Range r, double d));
FN(unsigned char, walk_should_change, (void *state, Range r, double d));
FN(float, random_rotation, (Range r));

// NanoVG HUD imports (for Block Counter pill)
FN(void, nvg_FontSize, (void *nvg, float size));
FN(void, nvg_TextAlign, (void *nvg, int align));
FN(void, set_draw_color, (BaUi *ui, int flags));
FN(void, nvg_text_bounds, (void *nvg, float x, float y, const char *text, void *end, BaNvgMeasure *out));
FN(BaNvgColor, nvg_rgba_f, (float r, float g, float b, float a));
FN(void, nvg_Save, (void *nvg));
FN(void, nvg_Restore, (void *nvg));
FN(void, nvg_Scale, (void *nvg, float x, float y));
FN(void, nvg_FillColor, (void *nvg, BaNvgColor c));
FN(void, nvg_StrokeColor, (void *nvg, BaNvgColor c));
FN(void, nvg_StrokeWidth, (void *nvg, float w));
FN(void, nvg_BeginPath, (void *nvg));
FN(void, nvg_Fill, (void *nvg));
FN(void, nvg_Stroke, (void *nvg));
FN(void, nvg_RoundedRectVarying, (void *nvg, float x, float y, float w, float h, float tl, float tr, float br, float bl));
FN(float, nvg_text, (void *nvg, float x, float y, const char *text, const char *end));

// ---- Zero-CRT Math Helpers ----
static inline double abs_d(double x) { return __builtin_fabs(x); }
static inline float  abs_f(float x)  { return __builtin_fabsf(x); }
static inline float  clamp_f(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline double clamp_d(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline double sqrt_d(double x) {
    if (x <= 0.0) return 0.0;
    double r;
    __asm__("sqrtsd %1, %0" : "=x"(r) : "x"(x));
    return r;
}

static unsigned s_rng_state = 0x6D2B79F5u;
static double ba_rand01(void) {
    unsigned x = s_rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_rng_state = x ? x : 0x9E3779B9u;
    return (double)(s_rng_state & 0xFFFFFFu) / (double)0x1000000u;
}

static inline double ba_yaw360(float yaw) {
    double y = libc_fmod((double)yaw, 360.0);
    if (y < 0.0) y += 360.0;
    return y;
}

static inline double ba_ang_dist(double a, double b) {
    double d = abs_d(libc_fmod(a - b, 360.0));
    return d > 180.0 ? (360.0 - d) : d;
}

static inline double ba_dist2d(double x0, double z0, double x1, double z1) {
    double dx = x1 - x0, dz = z1 - z0;
    return sqrt_d(dx * dx + dz * dz);
}

static inline void ba_del_local(void *jvm, void *obj) {
    if (obj) {
        JNIEnv *env = ((Jvm *)jvm)->env;
        (*env)->DeleteLocalRef(env, (jobject)obj);
    }
}

// =========================================================================
// Shared World / Direction / Silent View / Face-Finder / Hotbar / Keys
// =========================================================================

// Direction codes (exact OpenVape convention):
//   Cardinal: 5 = -Z (North), 6 = +X (East), 7 = +Z (South), 8 = -X (West)
//   Diagonal: 1 = (+X,+Z),    2 = (-X,+Z),   3 = (-X,-Z),    4 = (+X,-Z)
static int ba_cardinal_dir(float player_yaw) {
    double yaw = libc_fmod(ba_yaw360(player_yaw) + 180.0, 360.0);
    if (yaw > 315.0 || yaw <= 45.0)  return 7;
    if (yaw > 45.0  && yaw <= 135.0) return 8;
    if (yaw > 135.0 && yaw <= 225.0) return 5;
    return 6;
}

static double ba_dir_travel_yaw(int dir) {
    switch (dir) {
    case 7: return   0.0; // +Z
    case 2: return  45.0; // -X, +Z
    case 8: return  90.0; // -X
    case 3: return 135.0; // -X, -Z
    case 5: return 180.0; // -Z
    case 4: return 225.0; // +X, -Z
    case 6: return 270.0; // +X
    case 1: return 315.0; // +X, +Z
    default: return 0.0;
    }
}

static int ba_cardinal_dir_hysteresis(float player_yaw, int locked_dir) {
    if (locked_dir >= 5 && locked_dir <= 8) {
        double back_yaw = libc_fmod(ba_yaw360(player_yaw) + 180.0, 360.0);
        if (ba_ang_dist(back_yaw, ba_dir_travel_yaw(locked_dir)) <= 65.0)
            return locked_dir;
    }
    return ba_cardinal_dir(player_yaw);
}

static Vec3 ba_offset_pos(Vec3 p, int dist, int dir) {
    double d = (double)dist;
    switch (dir) {
    case 1: p.x += d; p.z += d; break;
    case 2: p.x -= d; p.z += d; break;
    case 3: p.x -= d; p.z -= d; break;
    case 4: p.x += d; p.z -= d; break;
    case 5: p.z -= d; break;
    case 6: p.x += d; break;
    case 7: p.z += d; break;
    case 8: p.x -= d; break;
    default: break;
    }
    return p;
}

static unsigned ba_cardinal_to_side(int dir) {
    if (dir == 5) return 2; // North (-Z)
    if (dir == 7) return 3; // South (+Z)
    if (dir == 8) return 4; // West  (-X)
    if (dir == 6) return 5; // East  (+X)
    return 0;
}

static double ba_feet_y(void *jvm, double pos_y) {
    return java_variant(jvm) ? (pos_y - 1.62) : pos_y;
}

static double ba_eye_y(void *jvm, double pos_y) {
    return java_variant(jvm) ? pos_y : (pos_y + 1.62);
}

static double ba_placement_y(void *jvm, double pos_y) {
    double py = ba_feet_y(jvm, pos_y);
    double f = libc_floor(py);
    if (abs_d((py - f) - 0.5) < 0.01) return f;
    return libc_floor(py - 1.0);
}

static bool ba_is_air_at(void *jvm, void *world, double x, double y, double z) {
    void *blk = java_call_variant(jvm, world, (int)libc_floor(x), (int)libc_floor(y), (int)libc_floor(z));
    int id = blk ? get_block_id(jvm, blk) : 0;
    ba_del_local(jvm, blk);
    return id == 0;
}

// Live local walking view (immune to silent server rotation AND locked to FreeLook's saved camera when FreeLook is held!)
static inline Rot ba_local_view(Ctx *ctx) {
    if (free_look_active == 1) return free_look_saved_camera;
    return is_silent_rotation_active() ? get_silent_rotation() : get_entity_rotation(ctx->jvm, ctx->player);
}

static inline bool ba_silent_enabled(void) {
    return bridge_assist_silent_setting.value != 0;
}

static bool ba_has_drifted(Vec3 place, Vec3 player_blk, int dir, int act_blocks, int placed_cnt) {
    if (dir > 4) {
        if ((dir % 2 == 0) ? (place.z != player_blk.z) : (place.x != player_blk.x))
            return true;
    } else if (abs_d(place.x - player_blk.x) >= 4.0 || abs_d(place.z - player_blk.z) >= 4.0) {
        return true;
    }
    if (place.y != player_blk.y)
        return true;
    Vec3 origin = ba_offset_pos(place, -placed_cnt, dir);
    return ba_dist2d(origin.x, origin.z, player_blk.x, player_blk.z) > (double)act_blocks + 2.0;
}

static Vec3 ba_compute_placement_aim_point(Vec3 pos, double lat_off, double vert_off, int dir) {
    double x = pos.x, y = pos.y + 0.5 + vert_off, z = pos.z;
    if (dir == 6)      { x += 1.0; z += 0.5 - lat_off; }
    else if (dir == 8) {           z += 0.5 + lat_off; }
    else if (dir == 7) { x += 0.5 + lat_off; z += 1.0; }
    else if (dir == 5) { x += 0.5 - lat_off;           }
    return vec3_make(x, y, z);
}

static Vec3 ba_compute_elevated_aim_point(Vec3 pos, double lat_off, int dir) {
    double x = pos.x, y = pos.y + 1.0, z = pos.z;
    double rnd = 0.45 + ba_rand01() * 0.20;
    if (dir == 6)      { x += rnd;       z += 0.5 - lat_off; }
    else if (dir == 8) { x += 1.0 - rnd; z += 0.5 + lat_off; }
    else if (dir == 7) { x += 0.5 + lat_off; z += rnd;       }
    else if (dir == 5) { x += 0.5 - lat_off; z += 1.0 - rnd; }
    return vec3_make(x, y, z);
}

// Exact OpenVape RotationUtil.p equivalent: checks whether player has passed the placement face
static bool ba_passed_placement_face(void *jvm, void *player, int dir, int bx, int by, int bz) {
    (void)by;
    Vec3 pos = java_get_entity_pos_x(jvm, player);
    Vec3 mot = java_get_entity_motion_x(jvm, player);
    int px = (int)libc_floor(pos.x - mot.x);
    int pz = (int)libc_floor(pos.z - mot.z);
    if (dir == 5) return pz < bz;
    if (dir == 6) return px > bx;
    if (dir == 7) return pz > bz;
    if (dir == 8) return px < bx;
    return true;
}

static float ba_dir_rot_speed(float cur_yaw, int dir) {
    double cur = ba_yaw360(cur_yaw);
    double target = cur;
    if (dir == 6)      target = 90.0;
    else if (dir == 8) target = 270.0;
    else if (dir == 7) target = 180.0;
    else if (dir == 5) target = 0.0;
    return clamp_f((float)(2.0 + ba_ang_dist(cur, target) / 8.0), 2.0f, 12.0f);
}

static float ba_yaw_rot_speed(float cur_yaw, float target_yaw, double divisor) {
    double d = ba_ang_dist(ba_yaw360(cur_yaw), ba_yaw360(target_yaw));
    return clamp_f((float)(2.0 + d / divisor), 2.0f, 12.0f);
}

static bool ba_is_blacklisted_block_id(int id) {
    switch (id) {
    case 6: case 12: case 13:
    case 14: case 15: case 16: case 21: case 73:
    case 23: case 25:
    case 27: case 28: case 66: case 157:
    case 30: case 31: case 32: case 37: case 38: case 39: case 40:
    case 46: case 50: case 75: case 76: case 52:
    case 53: case 67: case 108: case 109: case 114: case 128: case 134: case 135:
    case 136: case 156: case 163: case 164: case 180:
    case 54: case 130: case 146: case 65: case 69:
    case 70: case 72: case 147: case 148: case 77: case 143:
    case 78: case 79: case 174: case 81: case 84:
    case 85: case 113: case 188: case 189: case 190: case 191: case 192:
    case 96: case 167: case 101: case 102: case 160:
    case 103: case 111: case 116: case 131: case 137: case 138:
    case 145: case 151: case 178: case 152: case 154: case 171:
        return true;
    default:
        return false;
    }
}

// Strictly typed for net.minecraft.item.Item (returned by item_held_hotbar_slot & ItemStack.getItem)
static int ba_get_valid_block_id_from_item(void *jvm, void *item) {
    if (!item || !block_entity_id(jvm, item)) return -1;
    int id = java_call_static_item_get_id_from_item(jvm, item);
    if (id <= 0 || ba_is_blacklisted_block_id(id)) return -1;
    return id;
}

// Strictly typed for net.minecraft.item.ItemStack (elements of InventoryPlayer.mainInventory)
static int ba_get_valid_block_id_from_stack(void *jvm, void *stack) {
    if (!stack) return -1;
    void *item = java_call_item_stack_get_item(jvm, stack);
    if (!item) return -1;
    int id = ba_get_valid_block_id_from_item(jvm, item);
    ba_del_local(jvm, item);
    return id;
}

struct BaHotbarScan {
    int  cur_slot;
    int  cur_id;
    int  cur_cnt;
    int  best_any_slot;
    int  best_any_cnt;
    int  best_pref_slot;
    int  best_pref_cnt;
    int  total_blocks;
};

// Cached HUD & utility state (shared across tick / HUD render)
static int   s_hud_total_blocks  = 0;
static bool  s_hud_in_game       = false;
static bool  s_hud_holding_block = false;
static bool  s_hud_want_show     = false;
static float s_hud_alpha         = 0.0f;

// Scans hotbar 0..8: sums total valid building blocks and picks the largest stack (preferring prefer_item_id on refill).
static bool ba_scan_hotbar_blocks(Ctx *ctx, int prefer_item_id, BaHotbarScan *out) {
    __builtin_memset(out, 0, sizeof(BaHotbarScan));
    out->cur_slot = -1;
    out->cur_id = -1;
    out->best_any_slot = -1;
    out->best_pref_slot = -1;
    if (!ctx || !ctx->player) return false;

    void *jvm = ctx->jvm;
    JNIEnv *env = ((Jvm *)jvm)->env;
    void *inv = java_get_entity_player_inventory(jvm, ctx->player);
    if (!inv) return false;
    void *items = java_get_inventory_player_main_inventory(jvm, inv);
    if (!items) { ba_del_local(jvm, inv); return false; }

    int cur_slot = java_get_inventory_player_current_item(jvm, inv);
    out->cur_slot = cur_slot;

    for (int s = 0; s < 9; s++) {
        jobject st = (*env)->GetObjectArrayElement(env, (jobjectArray)items, s);
        if (!st) continue;
        int id = ba_get_valid_block_id_from_stack(jvm, st);
        if (id > 0) {
            int cnt = java_get_item_stack_stack_size(jvm, st);
            if (cnt > 0) {
                out->total_blocks += cnt;
                if (s == cur_slot) {
                    out->cur_id  = id;
                    out->cur_cnt = cnt;
                }
                if (cnt > out->best_any_cnt) {
                    out->best_any_cnt  = cnt;
                    out->best_any_slot = s;
                }
                if (prefer_item_id > 0 && id == prefer_item_id && cnt > out->best_pref_cnt) {
                    out->best_pref_cnt  = cnt;
                    out->best_pref_slot = s;
                }
            }
        }
        (*env)->DeleteLocalRef(env, st);
    }

    s_hud_total_blocks  = out->total_blocks;
    s_hud_holding_block = (out->cur_id > 0);

    ba_del_local(jvm, items);
    ba_del_local(jvm, inv);
    return true;
}

// Cached key-binding helper bundle (always releases local refs cleanly)
struct BaKeys {
    void *gs;
    void *fwd, *back, *left, *right, *sneak, *sprint, *jump, *use;
};

static bool ba_keys_acquire(Ctx *ctx, BaKeys *k) {
    __builtin_memset(k, 0, sizeof(BaKeys));
    void *jvm = ctx->jvm;
    k->gs = get_game_settings(jvm, ctx->minecraft);
    if (!k->gs) return false;
    k->fwd    = java_get_game_settings_forward_key(jvm, k->gs);
    k->back   = java_get_game_settings_back_key(jvm, k->gs);
    k->left   = java_get_game_settings_left_key(jvm, k->gs);
    k->right  = java_get_game_settings_right_key(jvm, k->gs);
    k->sneak  = java_get_game_settings_sneak_key(jvm, k->gs);
    k->sprint = java_get_game_settings_key_17_or_8(jvm, k->gs);
    k->jump   = get_held_item(jvm, k->gs);
    k->use    = java_get_game_settings_use_item_key(jvm, k->gs);
    return true;
}

static void ba_keys_release(Ctx *ctx, BaKeys *k) {
    void *jvm = ctx->jvm;
    ba_del_local(jvm, k->fwd);
    ba_del_local(jvm, k->back);
    ba_del_local(jvm, k->left);
    ba_del_local(jvm, k->right);
    ba_del_local(jvm, k->sneak);
    ba_del_local(jvm, k->sprint);
    ba_del_local(jvm, k->jump);
    ba_del_local(jvm, k->use);
    ba_del_local(jvm, k->gs);
}

static void ba_set_key(void *jvm, void *kb, bool down) {
    if (!kb) return;
    java_set_key_binding_pressed(jvm, kb, down ? 1 : 0);
    if (!down) java_set_key_binding_press_time(jvm, kb, 0);
}

static void ba_release_move_keys(void *jvm, const BaKeys *k) {
    ba_set_key(jvm, k->fwd, false);
    ba_set_key(jvm, k->back, false);
    ba_set_key(jvm, k->left, false);
    ba_set_key(jvm, k->right, false);
}

static void ba_release_all_keys(void *jvm, const BaKeys *k) {
    ba_release_move_keys(jvm, k);
    ba_set_key(jvm, k->sprint, false);
    ba_set_key(jvm, k->sneak, false);
    ba_set_key(jvm, k->jump, false);
}

static void ba_restore_physical_keys(void *jvm, const BaKeys *k) {
    if (k->fwd)    ba_set_key(jvm, k->fwd,    java_get_key_binding_key_code(jvm, k->fwd) != 0);
    if (k->back)   ba_set_key(jvm, k->back,   java_get_key_binding_key_code(jvm, k->back) != 0);
    if (k->left)   ba_set_key(jvm, k->left,   java_get_key_binding_key_code(jvm, k->left) != 0);
    if (k->right)  ba_set_key(jvm, k->right,  java_get_key_binding_key_code(jvm, k->right) != 0);
    if (k->sprint) ba_set_key(jvm, k->sprint, java_get_key_binding_key_code(jvm, k->sprint) != 0);
    if (k->sneak)  ba_set_key(jvm, k->sneak,  java_get_key_binding_key_code(jvm, k->sneak) != 0);
    if (k->jump)   ba_set_key(jvm, k->jump,   java_get_key_binding_key_code(jvm, k->jump) != 0);
}

// Unified Trigger Mode helpers:
//   0 = Always (edge-activated), 1 = Hold Right Click, 2 = Hold Sneak, 3 = On Toggle (immediate)
static inline unsigned ba_trigger_mode(void) {
    unsigned t = bridge_assist_trigger_setting.value;
    return (t < 4u) ? t : 0u;
}

static inline bool ba_trigger_is_sneak(void)  { return ba_trigger_mode() == 2u; }
static inline bool ba_trigger_is_rc(void)     { return ba_trigger_mode() == 1u; }
static inline bool ba_trigger_is_toggle(void) { return ba_trigger_mode() == 3u; }

static inline bool ba_trigger_held(void *jvm, const BaKeys *k) {
    unsigned t = ba_trigger_mode();
    if (t == 1u) return k->use   && (java_get_key_binding_key_code(jvm, k->use)   != 0);
    if (t == 2u) return k->sneak && (java_get_key_binding_key_code(jvm, k->sneak) != 0);
    return true; // Always (0) or On Toggle (3)
}

static inline bool ba_cliff_check_required(void *jvm, const BaKeys *k) {
    if (ba_trigger_mode() != 0u) return false;
    if (bridge_assist_cliff_only_setting.value == 0) return false;
    if (k->use && java_get_key_binding_key_code(jvm, k->use) != 0) return false;
    return true;
}

static inline bool ba_any_phys_move(void *jvm, const BaKeys *k) {
    return (k->fwd   && java_get_key_binding_key_code(jvm, k->fwd)   != 0) ||
           (k->back  && java_get_key_binding_key_code(jvm, k->back)  != 0) ||
           (k->left  && java_get_key_binding_key_code(jvm, k->left)  != 0) ||
           (k->right && java_get_key_binding_key_code(jvm, k->right) != 0);
}

// Resolve world travel direction (1..8) from local camera + physical WASD (supports W forward AND S backward!)
static int ba_silent_input_dir(Ctx *ctx, const BaKeys *k, bool allow_diag, int locked_dir) {
    void *jvm = ctx->jvm;
    int fwd = (k->fwd  && java_get_key_binding_key_code(jvm, k->fwd)  != 0 ? 1 : 0) -
              (k->back && java_get_key_binding_key_code(jvm, k->back) != 0 ? 1 : 0);
    int str = (k->left  && java_get_key_binding_key_code(jvm, k->left)  != 0 ? 1 : 0) -
              (k->right && java_get_key_binding_key_code(jvm, k->right) != 0 ? 1 : 0);
    if (fwd == 0 && str == 0) return 0;

    Rot cam = ba_local_view(ctx);
    float rad = (float)((double)cam.yaw * 0.017453292519943295);
    double sn = (double)libc_sinf(rad), cs = (double)libc_cosf(rad);
    double vx = (double)str * cs - (double)fwd * sn;
    double vz = (double)fwd * cs + (double)str * sn;
    double ty = libc_atan2(-vx, vz) * 57.29577951308232;
    if (ty < 0.0) ty += 360.0;

    if (!allow_diag) {
        if (locked_dir >= 5 && locked_dir <= 8 && ba_ang_dist(ty, ba_dir_travel_yaw(locked_dir)) <= 62.0)
            return locked_dir;
        if (ty > 315.0 || ty <= 45.0)  return 7;
        if (ty > 45.0  && ty <= 135.0) return 8;
        if (ty > 135.0 && ty <= 225.0) return 5;
        return 6;
    }

    if (locked_dir >= 1 && locked_dir <= 8 && ba_ang_dist(ty, ba_dir_travel_yaw(locked_dir)) <= 32.0)
        return locked_dir;
    if (ty > 337.5 || ty <=  22.5) return 7;
    if (ty <=  67.5)               return 2;
    if (ty <= 112.5)               return 8;
    if (ty <= 157.5)               return 3;
    if (ty <= 202.5)               return 5;
    if (ty <= 247.5)               return 4;
    if (ty <= 292.5)               return 6;
    return 1;
}

// =========================================================================
// Exact Support-Block & Target-Face Aim Finder (for Legit Silent & Dynamic GodBridge)
// =========================================================================

struct BaFaceTarget {
    bool     valid;
    BlockPos sup;
    unsigned side;    // 2=N(-Z), 3=S(+Z), 4=W(-X), 5=E(+X)
    Vec3     aim_pt;
};

static Vec3 ba_make_face_aim_pt(BlockPos sup, unsigned side, Vec3 player_pos) {
    double jitter_lat = 0.0, jitter_y = 0.0;
    if (bridge_assist_randomise == 1) {
        jitter_lat = (ba_rand01() - 0.5) * 0.06;
        jitter_y   = (ba_rand01() - 0.5) * 0.08;
    }
    double y = (double)sup.y + clamp_d(0.62 + jitter_y, 0.45, 0.80);
    double x = (double)sup.x + 0.5;
    double z = (double)sup.z + 0.5;
    if (side == 5) { // +X face
        x = (double)sup.x + 1.0;
        z = clamp_d(player_pos.z + jitter_lat, (double)sup.z + 0.18, (double)sup.z + 0.82);
    } else if (side == 4) { // -X face
        x = (double)sup.x;
        z = clamp_d(player_pos.z + jitter_lat, (double)sup.z + 0.18, (double)sup.z + 0.82);
    } else if (side == 3) { // +Z face
        z = (double)sup.z + 1.0;
        x = clamp_d(player_pos.x + jitter_lat, (double)sup.x + 0.18, (double)sup.x + 0.82);
    } else if (side == 2) { // -Z face
        z = (double)sup.z;
        x = clamp_d(player_pos.x + jitter_lat, (double)sup.x + 0.18, (double)sup.x + 0.82);
    }
    return vec3_make(x, y, z);
}

static double ba_dist_to_face(Vec3 pos, BlockPos sup, unsigned side) {
    if (side == 5) return ((double)sup.x + 1.0) - pos.x;
    if (side == 4) return pos.x - (double)sup.x;
    if (side == 3) return ((double)sup.z + 1.0) - pos.z;
    if (side == 2) return pos.z - (double)sup.z;
    return 0.0; // top face (side == 1): already directly over target
}

// Returns true if stepping off (sup, side) drops at least 2 blocks (real cliff/void vs 1-block step-down!)
static bool ba_face_has_drop2(Ctx *ctx, BlockPos sup, unsigned side) {
    if (side < 2) return true;
    int nx = sup.x + (side == 5 ? 1 : (side == 4 ? -1 : 0));
    int nz = sup.z + (side == 3 ? 1 : (side == 2 ? -1 : 0));
    return ba_is_air_at(ctx->jvm, ctx->world, (double)nx, (double)(sup.y - 1), (double)nz);
}

// Unified Keep Y vs Stair-Up / Tower decision:
//   Keep Y ON:  flat jump-bridging while moving; vertical tower ONLY when standing still + holding Space
//   Keep Y OFF: smooth stair-up / tower when physically holding Space in active context
static inline bool ba_allow_tower_top(bool on_ground, bool phys_jump, bool moving, bool ctx_ok, bool auto_jump) {
    if (on_ground || !phys_jump || auto_jump) return false;
    if (bridge_assist_keep_y_setting.value != 0) {
        return !moving && ctx_ok;
    }
    return ctx_ok;
}

static bool ba_find_placement_face_at_y(Ctx *ctx, int dir, int py, bool allow_air_wide, BaFaceTarget *out) {
    out->valid = false;
    void *jvm = ctx->jvm;
    void *world = ctx->world;
    Vec3 pos = java_get_entity_pos_x(jvm, ctx->player);
    int bx = (int)libc_floor(pos.x);
    int bz = (int)libc_floor(pos.z);

    bool cur_air = ba_is_air_at(jvm, world, (double)bx, (double)py, (double)bz);

    // Case 1: Already stepped or jumped over the ledge onto an AIR cell -> find solid support neighbor
    if (cur_air) {
        static const int kDx[4] = {  1, -1,  0,  0 };
        static const int kDz[4] = {  0,  0,  1, -1 };
        // Side on neighbor pointing BACK into (bx, bz): neighbor at (+1,0) -> its -X face (4)
        static const unsigned kBackSide[4] = { 4, 5, 2, 3 };

        // Prioritize the exact opposite of travel direction first
        int pref_dx = 0, pref_dz = 0;
        if (dir == 6)      pref_dx = -1;
        else if (dir == 8) pref_dx =  1;
        else if (dir == 7) pref_dz = -1;
        else if (dir == 5) pref_dz =  1;
        if (pref_dx != 0 || pref_dz != 0) {
            int sx = bx + pref_dx, sz = bz + pref_dz;
            if (!ba_is_air_at(jvm, world, (double)sx, (double)py, (double)sz)) {
                out->sup    = BlockPos{sx, py, sz};
                out->side   = ba_cardinal_to_side(dir);
                out->aim_pt = ba_make_face_aim_pt(out->sup, out->side, pos);
                out->valid  = true;
                return true;
            }
        }

        double best_d = 1e9;
        for (int i = 0; i < 4; i++) {
            int sx = bx + kDx[i], sz = bz + kDz[i];
            if (ba_is_air_at(jvm, world, (double)sx, (double)py, (double)sz)) continue;
            double d = ba_dist2d(pos.x, pos.z, (double)sx + 0.5, (double)sz + 0.5);
            if (d < best_d) {
                best_d = d;
                out->sup    = BlockPos{sx, py, sz};
                out->side   = kBackSide[i];
                out->aim_pt = ba_make_face_aim_pt(out->sup, out->side, pos);
                out->valid  = true;
            }
        }
        if (out->valid) return true;

        // Ground & air diagonal corner support: when stepping diagonally off a block corner (e.g. (0,0) -> (1.05,1.05)),
        // all 4 cardinal neighbors of (bx,bz) are AIR while the diagonal corner (bx+/-1, bz+/-1) is SOLID!
        static const int kDiagX[4] = { -1,  1, -1,  1 };
        static const int kDiagZ[4] = { -1, -1,  1,  1 };
        best_d = 1e9;
        for (int i = 0; i < 4; i++) {
            int sx = bx + kDiagX[i], sz = bz + kDiagZ[i];
            if (ba_is_air_at(jvm, world, (double)sx, (double)py, (double)sz)) continue;
            double d = ba_dist2d(pos.x, pos.z, (double)sx + 0.5, (double)sz + 0.5);
            if (d >= best_d) continue;
            // Pick the exposed face whose plane is further behind player so a 45 deg ray intersects INSIDE [0,1]!
            int step_x = bx - sx; // +1 if player is +X of corner, -1 if -X
            int step_z = bz - sz; // +1 if player is +Z of corner, -1 if -Z
            bool x_free = ba_is_air_at(jvm, world, (double)(sx + step_x), (double)py, (double)sz);
            bool z_free = ba_is_air_at(jvm, world, (double)sx, (double)py, (double)(sz + step_z));
            if (!x_free && !z_free) continue;
            unsigned sx_side = (step_x > 0) ? 5u : 4u;
            unsigned sz_side = (step_z > 0) ? 3u : 2u;
            double over_x = (step_x > 0) ? (pos.x - ((double)sx + 1.0)) : ((double)sx - pos.x);
            double over_z = (step_z > 0) ? (pos.z - ((double)sz + 1.0)) : ((double)sz - pos.z);
            unsigned pick = (x_free && z_free) ? ((over_x >= over_z) ? sx_side : sz_side)
                                               : (x_free ? sx_side : sz_side);
            best_d      = d;
            out->sup    = BlockPos{sx, py, sz};
            out->side   = pick;
            out->aim_pt = ba_make_face_aim_pt(out->sup, out->side, pos);
            out->valid  = true;
        }
        if (out->valid || !allow_air_wide) return out->valid;

        // Airborne wide catch: player jumped 1-2 blocks out over air -> find nearest leading bridge edge
        if (pref_dx != 0 || pref_dz != 0) {
            int sx = bx + pref_dx * 2, sz = bz + pref_dz * 2;
            if (!ba_is_air_at(jvm, world, (double)sx, (double)py, (double)sz) &&
                ba_is_air_at(jvm, world, (double)(sx - pref_dx), (double)py, (double)(sz - pref_dz))) {
                out->sup    = BlockPos{sx, py, sz};
                out->side   = ba_cardinal_to_side(dir);
                out->aim_pt = ba_make_face_aim_pt(out->sup, out->side, pos);
                out->valid  = true;
                return true;
            }
        }

        // Diagonal/radius-2 airborne search for nearest solid block with an exposed side facing the player
        best_d = 1e9;
        unsigned pref_side = (dir >= 5 && dir <= 8) ? ba_cardinal_to_side(dir) : 0u;
        for (int ox = -2; ox <= 2; ox++) {
            for (int oz = -2; oz <= 2; oz++) {
                if (ox == 0 && oz == 0) continue;
                int sx = bx + ox, sz = bz + oz;
                if (ba_is_air_at(jvm, world, (double)sx, (double)py, (double)sz)) continue;
                double cx = (double)sx + 0.5, cz = (double)sz + 0.5;
                double d = ba_dist2d(pos.x, pos.z, cx, cz);
                if (d > 3.9 || d >= best_d) continue;
                // Choose exposed face pointing most directly toward player (preferring travel face if exposed)
                double dxp = pos.x - cx, dzp = pos.z - cz;
                unsigned s1 = (abs_d(dxp) >= abs_d(dzp)) ? (dxp >= 0.0 ? 5u : 4u) : (dzp >= 0.0 ? 3u : 2u);
                unsigned s2 = (abs_d(dxp) >= abs_d(dzp)) ? (dzp >= 0.0 ? 3u : 2u) : (dxp >= 0.0 ? 5u : 4u);
                unsigned pick = 0;
                if (pref_side >= 2) {
                    int nx = sx + (pref_side == 5 ? 1 : (pref_side == 4 ? -1 : 0));
                    int nz = sz + (pref_side == 3 ? 1 : (pref_side == 2 ? -1 : 0));
                    bool facing_player = (pref_side == 5 && dxp > 0.3) || (pref_side == 4 && dxp < -0.3) ||
                                         (pref_side == 3 && dzp > 0.3) || (pref_side == 2 && dzp < -0.3);
                    if (facing_player && ba_is_air_at(jvm, world, (double)nx, (double)py, (double)nz)) {
                        pick = pref_side;
                    }
                }
                for (int t = 0; t < 2 && pick == 0; t++) {
                    unsigned cand = (t == 0) ? s1 : s2;
                    int nx = sx + (cand == 5 ? 1 : (cand == 4 ? -1 : 0));
                    int nz = sz + (cand == 3 ? 1 : (cand == 2 ? -1 : 0));
                    if (ba_is_air_at(jvm, world, (double)nx, (double)py, (double)nz)) pick = cand;
                }
                if (pick != 0) {
                    best_d      = d;
                    out->sup    = BlockPos{sx, py, sz};
                    out->side   = pick;
                    out->aim_pt = ba_make_face_aim_pt(out->sup, out->side, pos);
                    out->valid  = true;
                }
            }
        }
        return out->valid;
    }

    // Case 2: Standing/flying above solid (bx, py, bz) -> place on its face pointing into the next AIR cell
    if (dir >= 5 && dir <= 8) {
        Vec3 ahead = ba_offset_pos(vec3_make((double)bx, (double)py, (double)bz), 1, dir);
        if (ba_is_air_at(jvm, world, ahead.x, ahead.y, ahead.z)) {
            out->sup    = BlockPos{bx, py, bz};
            out->side   = ba_cardinal_to_side(dir);
            out->aim_pt = ba_make_face_aim_pt(out->sup, out->side, pos);
            out->valid  = true;
            return true;
        }
        return false;
    }

    // Diagonal directions (1..4): prioritize current block's own exposed faces FIRST (works off straight island edges
    // AND mid-diagonal bridges), then handle inner corners where both cardinal neighbors are solid and only diagonal is air!
    if (dir >= 1 && dir <= 4) {
        int dx = (dir == 1 || dir == 4) ? 1 : -1;
        int dz = (dir == 1 || dir == 2) ? 1 : -1;
        bool air_x = ba_is_air_at(jvm, world, (double)(bx + dx), (double)py, (double)bz);
        bool air_z = ba_is_air_at(jvm, world, (double)bx, (double)py, (double)(bz + dz));
        bool air_d = ba_is_air_at(jvm, world, (double)(bx + dx), (double)py, (double)(bz + dz));
        double fx = pos.x - (double)bx, fz = pos.z - (double)bz;
        double dist_x = (dx > 0) ? (1.0 - fx) : fx;
        double dist_z = (dz > 0) ? (1.0 - fz) : fz;

        if (air_x && air_z) {
            out->sup    = BlockPos{bx, py, bz};
            out->side   = (dist_x <= dist_z) ? ((dx > 0) ? 5u : 4u) : ((dz > 0) ? 3u : 2u);
            out->aim_pt = ba_make_face_aim_pt(out->sup, out->side, pos);
            out->valid  = true;
            return true;
        }
        if (air_x) {
            out->sup    = BlockPos{bx, py, bz};
            out->side   = (dx > 0) ? 5u : 4u;
            out->aim_pt = ba_make_face_aim_pt(out->sup, out->side, pos);
            out->valid  = true;
            return true;
        }
        if (air_z) {
            out->sup    = BlockPos{bx, py, bz};
            out->side   = (dz > 0) ? 3u : 2u;
            out->aim_pt = ba_make_face_aim_pt(out->sup, out->side, pos);
            out->valid  = true;
            return true;
        }
        // Inner corner: both (bx+dx, bz) and (bx, bz+dz) are solid, only (bx+dx, bz+dz) is air
        if (air_d) {
            if (dist_x <= dist_z) {
                out->sup  = BlockPos{bx + dx, py, bz};
                out->side = (dz > 0) ? 3u : 2u;
            } else {
                out->sup  = BlockPos{bx, py, bz + dz};
                out->side = (dx > 0) ? 5u : 4u;
            }
            out->aim_pt = ba_make_face_aim_pt(out->sup, out->side, pos);
            out->valid  = true;
            return true;
        }
    }
    return false;
}

static bool ba_find_placement_face(Ctx *ctx, int dir, BaFaceTarget *out) {
    Vec3 pos = java_get_entity_pos_x(ctx->jvm, ctx->player);
    int py = (int)libc_floor(ba_placement_y(ctx->jvm, pos.y));
    return ba_find_placement_face_at_y(ctx, dir, py, false, out);
}

// Jump-aware placement finder: preserves bridge_y across jump apex, supports flat mid-air bridging AND top-face stair-up!
static bool ba_find_placement_face_bridge(Ctx *ctx, int dir, int bridge_y, bool allow_tower_top, BaFaceTarget *out) {
    out->valid = false;
    void *jvm = ctx->jvm;
    Vec3 pos = java_get_entity_pos_x(jvm, ctx->player);
    bool on_ground = java_get_entity_on_ground(jvm, ctx->player) != 0;
    int cur_py = (int)libc_floor(ba_placement_y(jvm, pos.y));

    if (on_ground) {
        return ba_find_placement_face_at_y(ctx, dir, cur_py, false, out);
    }

    double feet_y = ba_feet_y(jvm, pos.y);
    int bx = (int)libc_floor(pos.x);
    int bz = (int)libc_floor(pos.z);

    // 1. Airborne stair-up / tower: if player physically holds Space above a solid block and has cleared Y+1 AABB
    if (allow_tower_top && feet_y >= (double)bridge_y + 2.02 &&
        !ba_is_air_at(jvm, ctx->world, (double)bx, (double)bridge_y, (double)bz) &&
        ba_is_air_at(jvm, ctx->world, (double)bx, (double)(bridge_y + 1), (double)bz)) {
        out->sup = BlockPos{bx, bridge_y, bz};
        out->side = 1u; // TOP face
        double tx = clamp_d(pos.x, (double)bx + 0.22, (double)bx + 0.78);
        double tz = clamp_d(pos.z, (double)bz + 0.22, (double)bz + 0.78);
        out->aim_pt = vec3_make(tx, (double)bridge_y + 1.0, tz);
        out->valid = true;
        return true;
    }

    // 2. Flat jump bridging: keep tracking bridge_y even while feet rise to bridge_y + 2.25 at jump apex!
    if (ba_find_placement_face_at_y(ctx, dir, bridge_y, true, out)) {
        return true;
    }
    if (cur_py != bridge_y && ba_find_placement_face_at_y(ctx, dir, cur_py, true, out)) {
        return true;
    }
    // 3. Airborne descent clutch fallback: if falling/missed a block, catch bridge_y - 1 before falling into void!
    Vec3 mot = java_get_entity_motion_x(jvm, ctx->player);
    if (mot.y < -0.05 || feet_y < (double)bridge_y + 1.05) {
        if (bridge_y - 1 != cur_py && ba_find_placement_face_at_y(ctx, dir, bridge_y - 1, true, out)) {
            return true;
        }
    }
    return false;
}

static bool ba_looking_at_exact_face(Ctx *ctx, BlockPos sup, unsigned side) {
    void *jvm = ctx->jvm;
    void *hit = java_get_minecraft_object_mouse_over(jvm, ctx->minecraft);
    if (!hit) return false;
    bool ok = false;
    if (java_get_moving_object_position_type_ordinal(jvm, hit) == 1) {
        BlockPos hp = java_get_moving_object_position_block_pos(jvm, hit);
        unsigned hs = java_get_variant(jvm, hit);
        ok = (hp.x == sup.x && hp.y == sup.y && hp.z == sup.z && hs == side);
    }
    ba_del_local(jvm, hit);
    return ok;
}

static bool ba_looking_at_placement_face(Ctx *ctx, const BaFaceTarget *ft, int dir, bool allow_adj_side, bool check_hitvec_inset) {
    if (!ft || !ft->valid) return false;
    void *jvm = ctx->jvm;
    void *hit = java_get_minecraft_object_mouse_over(jvm, ctx->minecraft);
    if (!hit) return false;
    bool ok = false;
    BlockPos hp = {};
    unsigned hs = 0;
    if (java_get_moving_object_position_type_ordinal(jvm, hit) == 1) {
        hp = java_get_moving_object_position_block_pos(jvm, hit);
        hs = java_get_variant(jvm, hit);
        if (hp.x == ft->sup.x && hp.y == ft->sup.y && hp.z == ft->sup.z && hs == ft->side) {
            ok = true;
        } else if (ft->side >= 2 && hs >= 2 &&
                   (hp.y == ft->sup.y || (allow_adj_side && hp.y == ft->sup.y - 1)) &&
                   abs_d((double)(hp.x - ft->sup.x)) <= (allow_adj_side ? 2.0 : 1.0) &&
                   abs_d((double)(hp.z - ft->sup.z)) <= (allow_adj_side ? 2.0 : 1.0)) {
            // Accept exact forward face on neighbor (jumping/fast stride) OR exposed airborne/diagonal side face
            bool side_ok = (allow_adj_side && (hs == ft->side || !java_get_entity_on_ground(jvm, ctx->player)));
            if (!side_ok && dir >= 1 && dir <= 4) {
                unsigned sx = (dir == 1 || dir == 4) ? 5u : 4u;
                unsigned sz = (dir == 1 || dir == 2) ? 3u : 2u;
                if (hs == sx || hs == sz) side_ok = true;
            }
            if (side_ok) {
                int nx = hp.x + (hs == 5 ? 1 : (hs == 4 ? -1 : 0));
                int nz = hp.z + (hs == 3 ? 1 : (hs == 2 ? -1 : 0));
                if (ba_is_air_at(jvm, ctx->world, (double)nx, (double)hp.y, (double)nz)) {
                    ok = true;
                }
            }
        }
    }
    // Optional HitVec inset check (for Legit Silent normal placement): reject razor-edge 0.015 seam hits!
    if (ok && check_hitvec_inset) {
        void *hv_obj = java_get_moving_object_position_hit_vec(jvm, hit);
        if (hv_obj) {
            Vec3 hv = java_get_vec3_x_coord(jvm, hv_obj);
            ba_del_local(jvm, hv_obj);
            double fx = hv.x - (double)hp.x;
            double fy = hv.y - (double)hp.y;
            double fz = hv.z - (double)hp.z;
            if (hs == 1) {
                if (fx < 0.02 || fx > 0.98 || fz < 0.02 || fz > 0.98) ok = false;
            } else if (hs == 2 || hs == 3) {
                if (fx < 0.02 || fx > 0.98 || fy < 0.02 || fy > 0.98) ok = false;
            } else if (hs == 4 || hs == 5) {
                if (fz < 0.02 || fz > 0.98 || fy < 0.02 || fy > 0.98) ok = false;
            }
        }
    }
    ba_del_local(jvm, hit);
    return ok;
}

// =========================================================================
// Shared Per-Frame GCD Rotation Controller, Native Silent State & Movement Task
// =========================================================================

enum BaRotMode {
    BA_ROT_OFF        = 0,
    BA_ROT_FIXED      = 1,
    BA_ROT_POINT      = 2,
    BA_ROT_GB_DYNAMIC = 3,
    BA_ROT_SNAPBACK   = 4
};

struct BaRotCtrl {
    int      mode;
    float    target_yaw;
    float    target_pitch;
    Vec3     target_pt;
    int      point_dir;
    int      place_bx, place_by, place_bz;
    bool     point_yaw_speed_init;
    bool     point_gate_yaw;       // true for TellyBridge (wait until passed face), false for Legit Silent
    bool     gb_has_face;
    bool     gb_airborne;
    bool     gb_lock_yaw;          // true for GodBridge (never throw diagonal WASD sideways during jump)
    bool     legit_curve;          // true for Legit Silent & Snap-back (S-curve + subtle organic two-axis arc)
    float    ramp_t;               // 0..1 smoothstep ease-in envelope (eliminates frame-1 angular jerk)
    float    arc_bias;             // subtle vertical arc deflection during large yaw turns
    float    aim_y_off;            // dynamic face Y height (0.45..0.65)
    BlockPos gb_sup;
    unsigned gb_side;
    Vec3     gb_aim_pt;
    float    speed;
    float    tolerance;
    bool     scale_axes;
    bool     linear_accel;
};

struct BaMoveTask {
    bool   active;
    bool   completed;
    bool   target_reached;
    bool   restore_input;
    bool   wait_for_ground;
    bool   blocks_update;
    bool   require_supported;
    int    ticks;
    int    tick_limit;
    double target_x, target_z;
    double tolerance;
};

struct BaGodBridge {
    bool   activation_pending;
    int    direction;
    int    pending_dir;
    bool   reversed;
    bool   pending_reversed;
    bool   switching;
    bool   at_edge;
    bool   rot_pending;
    bool   key_idle;
    bool   prev_left_down;
    bool   prev_right_down;
    bool   has_place_pos;
    Vec3   place_pos;
    int    blocks_placed;
    int    bridge_y;
    bool   has_bridge_y;
    double target_x, target_z;
    double pending_x, pending_z;
    int    held_item_id;
    bool   has_target_rot;
    float  target_yaw, target_pitch;
    double move_timer_t;
    double switch_timer_t;
    bool   was_active;
};

struct BaTellyBridge {
    bool   reset_pending;
    bool   bridging_active;
    bool   was_airborne;
    bool   manual_act_complete;
    int    direction;
    int    bridge_level;
    int    manual_blocks;
    int    consec_height_inc;
    int    activation_item_id;
    bool   has_initial_place;
    Vec3   initial_place;
    bool   has_last_aim;
    Vec3   last_aim;
    bool   has_vert_target;
    Vec3   vert_target;
    Vec3   path[16];
    int    path_n;
};

static BaRotCtrl     s_rot = {};
static BaMoveTask    s_task = {};
static BaGodBridge   s_gb = {};
static BaTellyBridge s_tb = {};

// Native Starline Event 0x0d Silent Rotation state & C03 server-sync tracking
static bool s_silent_hold       = false;
static bool s_silent_move_fix   = false;
static bool s_silent_snapback   = false;
static int  s_snapback_ticks    = 0;
static Rot  s_last_sent_rot     = {};
static bool s_has_last_sent_rot = false;
static int  s_silent_sent_ticks = 0;

// Legit Silent & Visible state
static int   s_legit_dir          = 0;
static int   s_legit_hold_ticks   = 0;
static int   s_legit_bridge_y     = 0;
static bool  s_legit_has_bridge_y = false;
static int   s_legit_place_cd     = 0;
static int   s_legit_face_dwell   = 0;
static int   s_legit_held_item_id = 0;
static int   s_legit_vis_item_id  = 0;
static bool  s_legit_vis_active   = false;
static float s_legit_yaw_drift    = 0.0f;
static float s_legit_yaw_goal     = 0.0f;
static float s_legit_y_drift      = 0.0f;
static float s_legit_y_goal       = 0.0f;

static int   s_block_grace_ticks  = 0;

// Smart Slot Switch & Restore state (shared across Silent AND Normal modes!)
static bool  s_has_saved_slot     = false;
static int   s_saved_slot         = -1;
static int   s_switched_to_slot   = -1;
static int   s_restore_delay_ticks = 0;

// Safe Edge, Sprint Control, Damage Pause & Tower Assist state
static bool  s_safe_edge_active      = false;
static int   s_safe_edge_grace_ticks = 0;
static bool  s_suppress_sprint       = false;
static int   s_prev_hurt_time        = 0;
static int   s_damage_pause_ticks    = 0;
static bool  s_tower_active          = false;
static int   s_tower_just_placed_y   = -9999;

extern "C" unsigned char bridge_assist_edge_check(void *jvm, void *game_settings, void *world, void *player);

// Unified Look-Down condition across all 3 modes (uses FreeLook-safe ba_local_view pitch + Min pitch slider + hysteresis!)
static bool ba_look_down_ok(Ctx *ctx, bool is_active) {
    if (bridge_assist_only_when_looking_down == 0) return true;
    float pitch = ba_local_view(ctx).pitch;
    float min_p = clamp_f(bridge_assist_min_pitch_setting.value, 0.0f, 80.0f);
    float thresh = is_active ? clamp_f(min_p - 15.0f, 0.0f, 80.0f) : min_p;
    return pitch >= thresh;
}

// Cancel saved-slot restore immediately if the user manually scrolled/pressed another hotbar key!
static void ba_slot_check_manual_override(Ctx *ctx) {
    if (!s_has_saved_slot || !ctx || !ctx->player) return;
    void *jvm = ctx->jvm;
    void *inv = java_get_entity_player_inventory(jvm, ctx->player);
    if (!inv) return;
    int cur = java_get_inventory_player_current_item(jvm, inv);
    ba_del_local(jvm, inv);
    if (cur != s_switched_to_slot) {
        s_has_saved_slot      = false;
        s_saved_slot          = -1;
        s_switched_to_slot    = -1;
        s_restore_delay_ticks = 0;
        release_owner(bridge_assist_module_descriptor);
    }
}

static void ba_slot_restore_now(Ctx *ctx) {
    if (!s_has_saved_slot) {
        release_owner(bridge_assist_module_descriptor);
        return;
    }
    bool do_restore = (bridge_assist_switch_back_setting.value != 0) &&
                      ctx && ctx->player && ctx->in_game == 1 &&
                      s_saved_slot >= 0 && s_saved_slot <= 8;
    if (do_restore) {
        void *jvm = ctx->jvm;
        void *inv = java_get_entity_player_inventory(jvm, ctx->player);
        if (inv) {
            int cur = java_get_inventory_player_current_item(jvm, inv);
            if (cur == s_switched_to_slot && cur != s_saved_slot) {
                java_set_inventory_player_current_item(jvm, inv, s_saved_slot);
            }
            ba_del_local(jvm, inv);
        }
    }
    s_has_saved_slot      = false;
    s_saved_slot          = -1;
    s_switched_to_slot    = -1;
    s_restore_delay_ticks = 0;
    release_owner(bridge_assist_module_descriptor);
}

static void ba_slot_schedule_restore(Ctx *ctx, bool immediate) {
    if (!s_has_saved_slot) return;
    if (bridge_assist_switch_back_setting.value == 0) {
        s_has_saved_slot      = false;
        s_saved_slot          = -1;
        s_switched_to_slot    = -1;
        s_restore_delay_ticks = 0;
        release_owner(bridge_assist_module_descriptor);
        return;
    }
    if (immediate) {
        ba_slot_restore_now(ctx);
    } else if (s_restore_delay_ticks <= 0) {
        s_restore_delay_ticks = 4;
    }
}

static void ba_slot_tick_restore(Ctx *ctx, const BaKeys *k, bool still_bridging) {
    if (still_bridging) {
        s_restore_delay_ticks = 0;
        return;
    }
    if (!s_has_saved_slot || s_restore_delay_ticks <= 0) return;
    if (bridge_assist_switch_back_setting.value == 0) {
        ba_slot_schedule_restore(ctx, false);
        return;
    }
    // Wait until safely on solid ground (or out of blocks where Safe Edge holds us) before switching back!
    bool on_ground = java_get_entity_on_ground(ctx->jvm, ctx->player) != 0;
    bool safe_spot = (s_hud_total_blocks == 0) ||
                     (on_ground && k && k->gs && bridge_assist_edge_check(ctx->jvm, k->gs, ctx->world, ctx->player) == 0);
    if (!safe_spot) return;
    s_restore_delay_ticks--;
    if (s_restore_delay_ticks <= 0) {
        ba_slot_restore_now(ctx);
    }
}

// Unified Holding-Blocks & Auto-Select resolver across ALL 3 modes (Silent + Normal!):
//   - Scans hotbar 0..8, picks LARGEST valid block stack (preferring prefer_id on refill)
//   - When Holding blocks is OFF & Select blocks == Always (2): switches from ANY non-block item (empty/tool/weapon)
//     the moment bridging triggers, saving the original slot for Switch back!
//   - When actively bridging & current stack depletes: seamlessly refills whenever Select blocks != No (0)!
static bool ba_resolve_block_ready(Ctx *ctx, int prefer_id, bool is_active, bool allow_auto_switch, int *out_held_id) {
    BaHotbarScan scan;
    if (!ba_scan_hotbar_blocks(ctx, prefer_id, &scan)) {
        if (out_held_id) *out_held_id = -1;
        return false;
    }
    if (scan.cur_id > 0) {
        s_block_grace_ticks = 3;
        if (out_held_id) *out_held_id = scan.cur_id;
        return true;
    }

    int target_slot = (prefer_id > 0 && scan.best_pref_slot != -1) ? scan.best_pref_slot : scan.best_any_slot;
    int sel_mode    = bridge_assist_activation_mode; // 0=No, 1=On depletion, 2=Always
    bool req_hold   = (bridge_assist_only_few_ticks_after_landing != 0);

    bool can_switch = false;
    if (target_slot != -1 && sel_mode != 0) {
        if (is_active) {
            can_switch = true; // refill stack seamlessly while actively bridging
        } else if (!req_hold && sel_mode == 2 && allow_auto_switch) {
            can_switch = true; // auto-switch from non-block item when starting to bridge
        }
    }

    if (can_switch) {
        if (claim_release_hotbar_module(bridge_assist_module_descriptor)) {
            void *jvm = ctx->jvm;
            void *inv = java_get_entity_player_inventory(jvm, ctx->player);
            if (inv) {
                if (!s_has_saved_slot && scan.cur_slot >= 0 && scan.cur_slot <= 8 && scan.cur_slot != target_slot) {
                    s_saved_slot     = scan.cur_slot;
                    s_has_saved_slot = true;
                }
                java_set_inventory_player_current_item(jvm, inv, target_slot);
                ba_del_local(jvm, inv);
                s_switched_to_slot    = target_slot;
                s_restore_delay_ticks = 0;

                void *h2 = item_held_hotbar_slot(jvm, ctx->player);
                int id2 = ba_get_valid_block_id_from_item(jvm, h2);
                ba_del_local(jvm, h2);
                if (id2 > 0) {
                    s_hud_holding_block = true;
                    s_block_grace_ticks = 3;
                    if (out_held_id) *out_held_id = id2;
                    return true;
                }
            }
        }
    }

    if (is_active && s_block_grace_ticks > 0) {
        s_block_grace_ticks--;
    }
    if (out_held_id) *out_held_id = -1;
    return false;
}

// Handle running completely out of building blocks while actively bridging:
// engages Safe Edge grace (prevents walking into void), schedules slot restore, and optionally auto-disables module!
static void ba_handle_block_depletion(Ctx *ctx) {
    if (bridge_assist_safe_edge_setting.value != 0) {
        s_safe_edge_grace_ticks = 14;
        s_safe_edge_active      = true;
    }
    ba_slot_schedule_restore(ctx, false);
    if (bridge_assist_auto_disable_setting.value != 0 && ctx && ctx->module_manager) {
        queue_module_toggle(ctx->module_manager, bridge_assist_module_descriptor, 0);
    }
}

// Verify the server has ALREADY received an aligned C03 rotation on the previous tick before sending C08 placement!
// Prevents placing blocks before head rotation reaches the server (packet-order / pre-place consistency).
static bool ba_rot_synced_for_place(Ctx *ctx, bool silent, float max_dyaw, float max_dpitch) {
    if (silent) {
        if (!is_silent_rotation_active() || s_silent_sent_ticks < 1) return false;
    }
    if (!s_has_last_sent_rot) return !silent;
    Rot cur = get_entity_rotation(ctx->jvm, ctx->player);
    float dy = abs_f(wrap_angle(cur.yaw - s_last_sent_rot.yaw));
    float dp = abs_f(cur.pitch - s_last_sent_rot.pitch);
    return (dy <= max_dyaw && dp <= max_dpitch);
}

// Ownership & click gating
static bool     s_bridging_owns_rc   = false;
static bool     s_bridging_owns_move = false;
static int      s_our_place_clicks   = 0;
static bool     s_keys_dirty         = false;
static unsigned s_last_mode          = 0;
static unsigned char s_last_silent   = 1;
static bool     s_ba_inited          = false;

// Visible-camera manual mouse-flick detector (unused when Silent is ON!)
static bool  s_has_expected_rot = false;
static Rot   s_expected_rot = {};
static float s_manual_deg_accum = 0.0f;
static float s_manual_hist[6] = {};
static int   s_manual_hist_idx = 0;

// Fallback edge-sneak post-tick restore state
static bool s_fallback_sneak_active = false;
static bool s_fallback_sneak_was_down = false;

// Manual block-placement click hint (for visible-camera 45 deg activation)
static int    s_hint_dir = 0;
static Vec3   s_hint_blk = {};
static double s_hint_time = 0.0;

extern "C" bool bridge_assist_is_actively_bridging(void) {
    return (bridge_assist_module_descriptor[0x14] == 1) && (s_bridging_owns_rc || s_task.active || s_tower_active);
}

extern "C" bool bridge_assist_owns_movement(void) {
    return (bridge_assist_module_descriptor[0x14] == 1) && (s_bridging_owns_move || s_task.active);
}

extern "C" bool bridge_assist_holds_rotation(void) {
    return (bridge_assist_module_descriptor[0x14] == 1) &&
           (s_silent_hold || s_rot.mode != BA_ROT_OFF || s_bridging_owns_rc || s_task.active || s_tower_active);
}

extern "C" bool bridge_assist_wants_safe_edge(void) {
    return (bridge_assist_module_descriptor[0x14] == 1) &&
           (bridge_assist_safe_edge_setting.value != 0) &&
           (s_safe_edge_active || s_safe_edge_grace_ticks > 0);
}

extern "C" bool bridge_assist_suppresses_sprint(void) {
    return (bridge_assist_module_descriptor[0x14] == 1) && s_suppress_sprint;
}

// Apply Sprint Control setting (0=Keep, 1=Off, 2=Jump Only) cleanly during Legit / GodBridge
static void ba_apply_sprint_control(Ctx *ctx, const BaKeys *k, bool active, bool is_telly) {
    unsigned sm = bridge_assist_sprint_mode_setting.value;
    if (!active || is_telly || sm == 0u) {
        s_suppress_sprint = false;
        return;
    }
    bool on_ground = java_get_entity_on_ground(ctx->jvm, ctx->player) != 0;
    bool suppress  = (sm == 1u) || (sm == 2u && on_ground);
    s_suppress_sprint = suppress;
    if (suppress) {
        java_call_entity_set_sprinting(ctx->jvm, ctx->player, 0);
        if (k && k->sprint) {
            ba_set_key(ctx->jvm, k->sprint, false);
            s_keys_dirty = true;
        }
    }
}

// Damage Pause tracker: briefly yields bridging on incoming PvP hit so knockback / clutch control stays in player hands
static bool ba_damage_pause_active(Ctx *ctx, bool is_bridging) {
    int ht = java_get_entity_living_base_hurt_time(ctx->jvm, ctx->player);
    bool fresh_hit = (ht > 0 && ht >= s_prev_hurt_time && ht >= 7);
    s_prev_hurt_time = ht;
    if (bridge_assist_damage_pause_setting.value == 0) {
        s_damage_pause_ticks = 0;
        return false;
    }
    if (fresh_hit && is_bridging) {
        s_damage_pause_ticks = 6;
    }
    if (s_damage_pause_ticks > 0) {
        s_damage_pause_ticks--;
        return true;
    }
    return false;
}

// Combat-priority yield: ONLY triggers when physical Attack (Left-Click) is pressed!
// (Holding a sword/weapon no longer blocks auto-switching to blocks when starting to bridge!)
static bool ba_combat_yield_active(Ctx *ctx, void *gs_opt) {
    if (!ctx || !ctx->player || !ctx->minecraft) return false;
    void *jvm = ctx->jvm;
    void *gs = gs_opt ? gs_opt : get_game_settings(jvm, ctx->minecraft);
    bool atk_down = false;
    if (gs) {
        void *ak = java_get_game_settings_attack_key(jvm, gs);
        if (ak) {
            atk_down = (java_get_key_binding_key_code(jvm, ak) != 0);
            ba_del_local(jvm, ak);
        }
        if (!gs_opt) ba_del_local(jvm, gs);
    }
    return atk_down;
}

// =========================================================================
// Event 0x0d: Native Starline Silent Rotation + Smart Move Fix Claim
// =========================================================================
extern "C" void bridge_assist_rotation_override(char *h) {
    if (!h) return;
    if (s_silent_hold) {
        h[8] = 1; // keep local camera locked to silent_rotation_current; rotate server entity only
        h[9] = s_silent_move_fix ? 1 : 0; // force moveFix off when GodBridge/Telly owns WASD directly
    }
}

static void ba_rot_release(void) {
    s_rot.mode = BA_ROT_OFF;
}

static void ba_silent_engage(bool move_fix) {
    if (!ba_silent_enabled()) return;
    s_silent_hold     = true;
    s_silent_move_fix = move_fix;
    s_silent_snapback = false;
    s_snapback_ticks  = 0;
}

static void ba_silent_begin_snapback(void) {
    if (s_silent_hold && is_silent_rotation_active()) {
        bool is_legit = (bridge_assist_mode_setting.value == 0);
        s_silent_snapback  = true;
        s_silent_move_fix  = true; // remap user WASD cleanly while smoothly snapping server yaw back
        s_snapback_ticks   = is_legit ? 24 : 18;
        s_rot.mode         = BA_ROT_SNAPBACK;
        s_rot.speed        = is_legit ? 7.8f : 9.8f;
        s_rot.tolerance    = 0.25f;
        s_rot.scale_axes   = false;
        s_rot.linear_accel = true;
        s_rot.legit_curve  = is_legit;
        s_rot.ramp_t       = 0.0f;
        s_rot.arc_bias     = is_legit ? ((ba_rand01() < 0.5 ? -1.0f : 1.0f) * (2.0f + (float)ba_rand01() * 2.0f)) : 0.0f;
    } else {
        s_silent_hold     = false;
        s_silent_move_fix = false;
        s_silent_snapback = false;
        s_snapback_ticks  = 0;
        ba_rot_release();
    }
}

static void ba_silent_hard_release(void) {
    s_silent_hold       = false;
    s_silent_move_fix   = false;
    s_silent_snapback   = false;
    s_snapback_ticks    = 0;
    s_silent_sent_ticks = 0;
    ba_rot_release();
}

static void ba_silent_tick_snapback(Ctx *ctx) {
    if (!s_silent_snapback) return;
    if (!is_silent_rotation_active() || !ba_silent_enabled() || ba_combat_yield_active(ctx, nullptr)) {
        ba_silent_hard_release();
        return;
    }
    s_snapback_ticks--;
    Rot srv = get_entity_rotation(ctx->jvm, ctx->player);
    Rot cam = (free_look_active == 1) ? free_look_saved_camera : get_silent_rotation();
    float dy = abs_f(wrap_angle(cam.yaw - srv.yaw));
    float dp = abs_f(cam.pitch - srv.pitch);
    if ((dy <= 4.0f && dp <= 4.0f) || s_snapback_ticks <= 0) {
        ba_silent_hard_release();
    }
}

static void ba_rot_set_fixed(float yaw, float pitch, float speed, float tol, bool scale_axes) {
    bool new_turn = (s_rot.mode != BA_ROT_FIXED) || (abs_f(wrap_angle(yaw - s_rot.target_yaw)) > 35.0f);
    s_rot.mode         = BA_ROT_FIXED;
    s_rot.target_yaw   = yaw;
    s_rot.target_pitch = clamp_f(pitch, -89.9f, 89.9f);
    s_rot.speed        = clamp_f(speed, 2.0f, 12.0f);
    s_rot.tolerance    = tol;
    s_rot.scale_axes   = scale_axes;
    s_rot.linear_accel = true;
    s_rot.legit_curve  = false;
    s_rot.arc_bias     = 0.0f;
    if (new_turn) s_rot.ramp_t = 0.0f;
}

static void ba_rot_set_point(Vec3 target, float speed, int dir, Vec3 place_pos, bool gate_yaw) {
    int pbx = (int)libc_floor(place_pos.x);
    int pby = (int)libc_floor(place_pos.y);
    int pbz = (int)libc_floor(place_pos.z);
    bool same_blk = (s_rot.mode == BA_ROT_POINT && s_rot.point_gate_yaw == gate_yaw &&
                     s_rot.place_bx == pbx && s_rot.place_by == pby && s_rot.place_bz == pbz && s_rot.point_dir == dir);
    s_rot.mode           = BA_ROT_POINT;
    s_rot.target_pt      = target;
    s_rot.speed          = clamp_f(speed, 2.0f, 12.0f);
    s_rot.tolerance      = 0.0f;
    s_rot.scale_axes     = false;
    s_rot.linear_accel   = true;
    s_rot.legit_curve    = false;
    s_rot.arc_bias       = 0.0f;
    s_rot.point_gate_yaw = gate_yaw;
    if (!same_blk) {
        s_rot.point_dir = dir;
        s_rot.place_bx  = pbx;
        s_rot.place_by  = pby;
        s_rot.place_bz  = pbz;
        s_rot.point_yaw_speed_init = false;
        s_rot.ramp_t = 0.0f;
    }
}

static void ba_rot_set_gb_dynamic(float yaw, float base_pitch, float speed,
                                  const BaFaceTarget *ft, bool airborne, bool lock_yaw,
                                  bool legit_curve, float aim_y_off) {
    bool new_turn = (s_rot.mode != BA_ROT_GB_DYNAMIC) || (abs_f(wrap_angle(yaw - s_rot.target_yaw)) > 35.0f);
    float min_spd = airborne ? 11.0f : (legit_curve ? 5.2f : 6.2f);
    s_rot.mode         = BA_ROT_GB_DYNAMIC;
    s_rot.target_yaw   = yaw;
    s_rot.target_pitch = clamp_f(base_pitch, -89.9f, 89.9f);
    s_rot.speed        = clamp_f(speed < min_spd ? min_spd : speed, min_spd, 12.0f);
    s_rot.tolerance    = airborne ? 0.08f : 0.15f;
    s_rot.scale_axes   = false;
    s_rot.linear_accel = true;
    s_rot.gb_airborne  = airborne;
    s_rot.gb_lock_yaw  = lock_yaw;
    s_rot.legit_curve  = legit_curve;
    s_rot.aim_y_off    = clamp_f(aim_y_off, 0.42f, 0.68f);
    if (new_turn) {
        s_rot.ramp_t   = airborne ? 0.65f : 0.0f;
        s_rot.arc_bias = (legit_curve && !airborne && bridge_assist_randomise == 1)
                         ? ((ba_rand01() < 0.5 ? -1.0f : 1.0f) * (2.2f + (float)ba_rand01() * 2.2f))
                         : 0.0f;
    }
    if (ft && ft->valid) {
        s_rot.gb_has_face = true;
        s_rot.gb_sup      = ft->sup;
        s_rot.gb_side     = ft->side;
        s_rot.gb_aim_pt   = ft->aim_pt;
    } else {
        s_rot.gb_has_face = false;
    }
}

static void ba_task_cancel(void) {
    s_task.active = false;
    s_task.completed = true;
    s_task.blocks_update = false;
}

static void ba_task_submit(double tx, double tz, bool block_upd, bool restore_in, bool wait_gnd,
                           bool req_supported, double tol, int tick_limit) {
    s_task.active            = true;
    s_task.completed         = false;
    s_task.target_reached    = false;
    s_task.restore_input     = restore_in;
    s_task.wait_for_ground   = wait_gnd;
    s_task.blocks_update     = block_upd;
    s_task.require_supported = req_supported;
    s_task.ticks             = 0;
    s_task.tick_limit        = tick_limit;
    s_task.target_x          = tx;
    s_task.target_z          = tz;
    s_task.tolerance         = tol;
}

static void ba_mouse_hist_reset(void) {
    s_manual_deg_accum = 0.0f;
    for (int i = 0; i < 6; i++) s_manual_hist[i] = 0.0f;
    s_manual_hist_idx = 0;
}

static float ba_mouse_hist_sum(void) {
    float sum = s_manual_deg_accum;
    for (int i = 0; i < 6; i++) sum += s_manual_hist[i];
    return sum;
}

static void ba_mouse_hist_commit_tick(void) {
    s_manual_hist[s_manual_hist_idx] = s_manual_deg_accum;
    s_manual_hist_idx = (s_manual_hist_idx + 1) % 6;
    s_manual_deg_accum = 0.0f;
}

static void ba_gb_clear_active_fields(void) {
    s_gb.activation_pending = true;
    s_gb.pending_dir        = 0;
    s_gb.pending_reversed   = false;
    s_gb.switching          = false;
    s_gb.at_edge            = false;
    s_gb.rot_pending        = false;
    s_gb.key_idle           = true;
    s_gb.prev_left_down     = false;
    s_gb.prev_right_down    = false;
    s_gb.held_item_id       = 0;
    s_gb.has_target_rot     = false;
    s_gb.bridge_y           = 0;
    s_gb.has_bridge_y       = false;
    s_gb.was_active         = false;
    s_gb.move_timer_t       = time_now();
    s_gb.switch_timer_t     = s_gb.move_timer_t;
}

static void ba_gb_reset_state(void) {
    __builtin_memset(&s_gb, 0, sizeof(s_gb));
    ba_gb_clear_active_fields();
}

static void ba_tb_clear_active_fields(void) {
    s_tb.reset_pending       = true;
    s_tb.bridging_active     = false;
    s_tb.was_airborne        = false;
    s_tb.manual_act_complete = false;
    s_tb.bridge_level        = 0;
    s_tb.consec_height_inc   = 0;
    s_tb.activation_item_id  = 0;
    s_tb.has_last_aim        = false;
    s_tb.has_vert_target     = false;
    s_tb.path_n              = 0;
}

static void ba_tb_reset_state(void) {
    __builtin_memset(&s_tb, 0, sizeof(s_tb));
    s_tb.reset_pending = true;
}

static void ba_release_all_controls(Ctx *ctx, bool restore_physical, bool allow_snapback) {
    ba_task_cancel();
    s_bridging_owns_rc   = false;
    s_bridging_owns_move = false;
    s_our_place_clicks   = 0;
    if (ctx && ctx->minecraft && s_keys_dirty) {
        BaKeys k;
        if (ba_keys_acquire(ctx, &k)) {
            if (restore_physical) ba_restore_physical_keys(ctx->jvm, &k);
            else                  ba_release_all_keys(ctx->jvm, &k);
            ba_keys_release(ctx, &k);
        }
        s_keys_dirty = false;
    }
    if (allow_snapback && ba_silent_enabled() && s_silent_hold && is_silent_rotation_active()) {
        ba_silent_begin_snapback();
    } else {
        ba_silent_hard_release();
    }
}

// Check if a horizontal footprint (half-width h) at (nx, nz) has solid block support at py
static bool ba_pos_has_support(void *jvm, void *world, double nx, double py, double nz, double h) {
    if (!ba_is_air_at(jvm, world, nx - h, py, nz - h)) return true;
    if (!ba_is_air_at(jvm, world, nx + h, py, nz - h)) return true;
    if (!ba_is_air_at(jvm, world, nx - h, py, nz + h)) return true;
    if (!ba_is_air_at(jvm, world, nx + h, py, nz + h)) return true;
    return false;
}

// Physics-exact 9-state WASD optimizer using Minecraft's horizontal_motion + optional ledge support check
static void ba_task_tick(Ctx *ctx, const BaKeys *k) {
    if (!s_task.active) return;
    void *jvm = ctx->jvm;
    Vec3 pos = java_get_entity_pos_x(jvm, ctx->player);
    bool on_ground = java_get_entity_on_ground(jvm, ctx->player) != 0;

    double rem_x = s_task.target_x - pos.x;
    double rem_z = s_task.target_z - pos.z;
    bool reached = (abs_d(rem_x) <= s_task.tolerance && abs_d(rem_z) <= s_task.tolerance);

    if (reached) {
        s_task.target_reached = true;
        if (!s_task.wait_for_ground || on_ground) {
            s_task.completed = true;
        }
    } else if (s_task.target_reached && (!s_task.wait_for_ground || on_ground)) {
        s_task.completed = true;
    }

    if (s_task.tick_limit > 0) {
        s_task.ticks++;
        if (s_task.ticks >= s_task.tick_limit) {
            s_task.completed = true;
        }
    }

    if (s_task.completed) {
        s_task.active = false;
        s_task.blocks_update = false;
        if (s_task.restore_input) {
            ba_restore_physical_keys(jvm, k);
        } else {
            ba_release_move_keys(jvm, k);
            if (k->sneak) ba_set_key(jvm, k->sneak, java_get_key_binding_key_code(jvm, k->sneak) != 0);
        }
        return;
    }

    Rot rot = get_entity_rotation(jvm, ctx->player);
    Vec3 mot = java_get_entity_motion_x(jvm, ctx->player);
    bool phys_sneak = k->sneak && (java_get_key_binding_key_code(jvm, k->sneak) != 0);
    bool sprinting  = java_call_entity_is_sprinting(jvm, ctx->player) != 0;
    double py = ba_placement_y(jvm, pos.y);

    float accel = on_ground ? java_get_entity_living_base_land_movement_factor(jvm, ctx->player)
                            : (sprinting ? 0.026f : 0.020f);
    if (accel <= 0.001f) accel = on_ground ? 0.10f : 0.02f;

    int best_fwd = 0, best_str = 0;
    double best_d = 1e9;
    bool found_supported = false;

    for (int f = -1; f <= 1; f++) {
        for (int s = -1; s <= 1; s++) {
            Vec3 push = (f == 0 && s == 0) ? vec3_make(0.0, 0.0, 0.0)
                                           : horizontal_motion(rot, (float)f, (float)s, accel);
            double nx = pos.x + mot.x + push.x;
            double nz = pos.z + mot.z + push.z;
            if (s_task.require_supported && on_ground && !ba_pos_has_support(jvm, ctx->world, nx, py, nz, 0.16)) {
                continue;
            }
            double d = ba_dist2d(s_task.target_x, s_task.target_z, nx, nz);
            if (!found_supported || d < best_d) {
                found_supported = true;
                best_d = d;
                best_fwd = f;
                best_str = s;
            }
        }
    }

    bool need_sneak = phys_sneak;
    if (s_task.require_supported && on_ground && !found_supported) {
        need_sneak = true;
        float sneak_accel = accel * 0.30f;
        best_d = 1e9;
        for (int f = -1; f <= 1; f++) {
            for (int s = -1; s <= 1; s++) {
                Vec3 push = (f == 0 && s == 0) ? vec3_make(0.0, 0.0, 0.0)
                                               : horizontal_motion(rot, (float)f, (float)s, sneak_accel);
                double d = ba_dist2d(s_task.target_x, s_task.target_z, pos.x + mot.x + push.x, pos.z + mot.z + push.z);
                if (d < best_d) {
                    best_d = d;
                    best_fwd = f;
                    best_str = s;
                }
            }
        }
    }

    if (k->sneak) ba_set_key(jvm, k->sneak, need_sneak);
    ba_set_key(jvm, k->fwd,   best_fwd > 0);
    ba_set_key(jvm, k->back,  best_fwd < 0);
    ba_set_key(jvm, k->left,  best_str > 0);
    ba_set_key(jvm, k->right, best_str < 0);
    s_keys_dirty = true;
}

// Trigger an immediate same-tick block placement (zero 1-tick pressTime lag!)
static void ba_trigger_place_click(Ctx *ctx) {
    if (!ctx || !ctx->minecraft) return;
    s_our_place_clicks = 1;
    java_call_minecraft_right_click_mouse(ctx->jvm, ctx->minecraft);
    s_our_place_clicks = 0;
}

// =========================================================================
// Event 1 (Per-Frame): Smooth OpenVape-1000Hz GCD Rotation Controller
// =========================================================================
extern "C" void bridge_assist_frame(FrameEvt *h) {
    if (!h || !h->ctx) return;
    Ctx *ctx = h->ctx;
    if (ctx->in_game != 1 || !ctx->player || !ctx->world) {
        s_has_expected_rot = false;
        return;
    }

    bool silent = ba_silent_enabled();
    unsigned mode = bridge_assist_mode_setting.value;
    if (mode == 0 && !silent && s_rot.mode == BA_ROT_OFF) {
        s_has_expected_rot = false;
        return;
    }

    Rot cur = get_entity_rotation(ctx->jvm, ctx->player);

    // Manual mouse-flick tracking is ONLY needed in visible-camera mode (suppressed during Silent & FreeLook!)
    if (!silent && free_look_active != 1 && s_has_expected_rot) {
        float mdy = wrap_angle(cur.yaw - s_expected_rot.yaw);
        float mdp = cur.pitch - s_expected_rot.pitch;
        float mag = abs_f(mdy) + abs_f(mdp);
        if (mag > 0.35f && mag < 180.0f) {
            s_manual_deg_accum += mag;
        }
    } else if (silent || free_look_active == 1) {
        s_has_expected_rot = false;
    }

    if (s_rot.mode == BA_ROT_OFF) {
        s_expected_rot = cur;
        s_has_expected_rot = !silent && (free_look_active != 1);
        return;
    }

    // Critical Silent Guard: never rotate entity until Event 0x0d has locked silent_rotation_active_flag == 1
    // (guarantees ZERO single-frame local camera twitch!)
    if (silent && !is_silent_rotation_active()) {
        return;
    }

    float step_deg = mouse_sensitivity_step;
    if (step_deg <= 0.0001f) {
        s_expected_rot = cur;
        s_has_expected_rot = !silent && (free_look_active != 1);
        return;
    }

    bool allow_yaw = true;
    bool allow_pitch = true;
    float tgt_yaw   = s_rot.target_yaw;
    float tgt_pitch = s_rot.target_pitch;

    if (s_rot.mode == BA_ROT_SNAPBACK) {
        if (!is_silent_rotation_active()) {
            ba_silent_hard_release();
            return;
        }
        Rot cam = (free_look_active == 1) ? free_look_saved_camera : get_silent_rotation();
        tgt_yaw   = cam.yaw;
        tgt_pitch = clamp_f(cam.pitch, -89.9f, 89.9f);
    } else if (s_rot.mode == BA_ROT_POINT) {
        Vec3 p_cur  = java_get_entity_pos_x(ctx->jvm, ctx->player);
        Vec3 p_prev = java_get_entity_prev_pos_x(ctx->jvm, ctx->player);
        Vec3 eye    = vec3_lerp(p_prev, p_cur, (double)clamp_f(h->partial, 0.0f, 1.0f));
        eye.y = ba_eye_y(ctx->jvm, eye.y);
        Rot look = rot_look_at(eye, s_rot.target_pt);
        float yaw_diff = abs_f(wrap_angle(look.yaw - cur.yaw));
        tgt_yaw   = look.yaw;
        tgt_pitch = (s_rot.point_gate_yaw && yaw_diff > 90.0f) ? 89.5f : clamp_f(look.pitch, -89.9f, 89.9f);
        s_rot.target_yaw   = tgt_yaw;
        s_rot.target_pitch = tgt_pitch;

        if (s_rot.point_gate_yaw) {
            allow_yaw = ba_passed_placement_face(ctx->jvm, ctx->player, s_rot.point_dir,
                                                 s_rot.place_bx, s_rot.place_by, s_rot.place_bz);
            if (allow_yaw && !s_rot.point_yaw_speed_init) {
                s_rot.speed = ba_dir_rot_speed(cur.yaw, s_rot.point_dir);
                s_rot.point_yaw_speed_init = true;
            }
        }
    } else if (s_rot.mode == BA_ROT_GB_DYNAMIC) {
        // Exact runTick ray-plane dynamic face aiming (powers Dynamic GodBridge, Legit Silent, AND Jump/Tower!).
        // Uses exact p_cur (matching MC's getMouseOver(1.0F) ray origin — ZERO +0.5*mot overshoot!)
        if (s_rot.gb_has_face) {
            Vec3 p_cur = java_get_entity_pos_x(ctx->jvm, ctx->player);
            Vec3 mot   = java_get_entity_motion_x(ctx->jvm, ctx->player);
            Vec3 eye   = p_cur;
            eye.y = ba_eye_y(ctx->jvm, p_cur.y);

            if (s_rot.gb_side == 1) {
                // Airborne top-face placement (stair-up / tower):
                bool centered = (p_cur.x >= (double)s_rot.gb_sup.x + 0.14 && p_cur.x <= (double)s_rot.gb_sup.x + 0.86 &&
                                 p_cur.z >= (double)s_rot.gb_sup.z + 0.14 && p_cur.z <= (double)s_rot.gb_sup.z + 0.86);
                if (centered) {
                    tgt_pitch = 88.5f;
                } else {
                    Rot look = rot_look_at(eye, s_rot.gb_aim_pt);
                    if (s_rot.gb_lock_yaw && !s_rot.gb_airborne) {
                        float dyaw_off = limit_rotation_delta(-18.0f, 18.0f, wrap_angle(look.yaw - tgt_yaw));
                        tgt_yaw   = tgt_yaw + dyaw_off;
                        tgt_pitch = clamp_f(look.pitch, 68.0f, 89.2f);
                    } else {
                        tgt_yaw   = look.yaw;
                        tgt_pitch = clamp_f(look.pitch, 68.0f, 89.2f);
                    }
                }
            } else {
                float rad = (float)((double)tgt_yaw * 0.017453292519943295);
                double ux = -(double)libc_sinf(rad);
                double uz =  (double)libc_cosf(rad);
                double lat_pad = s_rot.gb_airborne ? 0.10 : 0.06;

                double s_face  = -1.0;
                double hit_lat = 0.0;
                double lat_lo  = 0.0, lat_hi = 0.0;
                if (s_rot.gb_side == 5 && abs_d(ux) > 0.15) {
                    s_face  = ((double)s_rot.gb_sup.x + 1.0 - p_cur.x) / ux;
                    hit_lat = p_cur.z + s_face * uz;
                    lat_lo  = (double)s_rot.gb_sup.z + lat_pad;
                    lat_hi  = (double)s_rot.gb_sup.z + (1.0 - lat_pad);
                } else if (s_rot.gb_side == 4 && abs_d(ux) > 0.15) {
                    s_face  = ((double)s_rot.gb_sup.x - p_cur.x) / ux;
                    hit_lat = p_cur.z + s_face * uz;
                    lat_lo  = (double)s_rot.gb_sup.z + lat_pad;
                    lat_hi  = (double)s_rot.gb_sup.z + (1.0 - lat_pad);
                } else if (s_rot.gb_side == 3 && abs_d(uz) > 0.15) {
                    s_face  = ((double)s_rot.gb_sup.z + 1.0 - p_cur.z) / uz;
                    hit_lat = p_cur.x + s_face * ux;
                    lat_lo  = (double)s_rot.gb_sup.x + lat_pad;
                    lat_hi  = (double)s_rot.gb_sup.x + (1.0 - lat_pad);
                } else if (s_rot.gb_side == 2 && abs_d(uz) > 0.15) {
                    s_face  = ((double)s_rot.gb_sup.z - p_cur.z) / uz;
                    hit_lat = p_cur.x + s_face * ux;
                    lat_lo  = (double)s_rot.gb_sup.x + lat_pad;
                    lat_hi  = (double)s_rot.gb_sup.x + (1.0 - lat_pad);
                }
                bool lat_ok = (hit_lat >= lat_lo && hit_lat <= lat_hi);
                double aim_y = (double)s_rot.gb_sup.y + (double)(s_rot.gb_airborne ? 0.50f : (s_rot.aim_y_off > 0.1f ? s_rot.aim_y_off : 0.55f));

                if (s_face > 0.01 && s_face < 3.8 && lat_ok) {
                    // Player has crossed the face plane and locked yaw hits inside the face: adjust ONLY pitch!
                    double dy = eye.y - aim_y;
                    tgt_pitch = clamp_f((float)(libc_atan2(dy, s_face) * 57.29577951308232), 38.0f, 89.3f);
                } else if (s_rot.gb_airborne && (s_face > 0.005 || ba_is_air_at(ctx->jvm, ctx->world, p_cur.x, (double)s_rot.gb_sup.y, p_cur.z))) {
                    // Airborne GodBridge / Legit jump: unlock yaw directly onto face center so mid-air jumps ALWAYS place!
                    // (GodBridge movement keys dynamically project along bridge direction relative to actual srv_yaw!)
                    Vec3 mid_pt = s_rot.gb_aim_pt;
                    mid_pt.y = aim_y;
                    Rot look = rot_look_at(eye, mid_pt);
                    tgt_yaw   = look.yaw;
                    tgt_pitch = clamp_f(look.pitch, 35.0f, 89.3f);
                } else if (s_face > 0.015 && s_face < 3.8) {
                    // Ground lateral miss: clamp yaw tweak and compute exact pitch along clamped yaw
                    Rot look = rot_look_at(eye, s_rot.gb_aim_pt);
                    if (s_rot.gb_lock_yaw) {
                        float dyaw_off = limit_rotation_delta(-22.0f, 22.0f, wrap_angle(look.yaw - tgt_yaw));
                        tgt_yaw = tgt_yaw + dyaw_off;
                        float rad2 = (float)((double)tgt_yaw * 0.017453292519943295);
                        double ux2 = -(double)libc_sinf(rad2), uz2 = (double)libc_cosf(rad2);
                        double s2 = -1.0;
                        if (s_rot.gb_side == 5 && abs_d(ux2) > 0.15)      s2 = ((double)s_rot.gb_sup.x + 1.0 - p_cur.x) / ux2;
                        else if (s_rot.gb_side == 4 && abs_d(ux2) > 0.15) s2 = ((double)s_rot.gb_sup.x - p_cur.x) / ux2;
                        else if (s_rot.gb_side == 3 && abs_d(uz2) > 0.15) s2 = ((double)s_rot.gb_sup.z + 1.0 - p_cur.z) / uz2;
                        else if (s_rot.gb_side == 2 && abs_d(uz2) > 0.15) s2 = ((double)s_rot.gb_sup.z - p_cur.z) / uz2;
                        if (s2 > 0.015 && s2 < 3.8) {
                            tgt_pitch = clamp_f((float)(libc_atan2(eye.y - aim_y, s2) * 57.29577951308232), 45.0f, 89.2f);
                        } else {
                            tgt_pitch = clamp_f(look.pitch, 45.0f, 89.2f);
                        }
                    } else {
                        // Legit Silent on ground: clamp yaw tweak to +/-35 deg and compute exact pitch along clamped yaw
                        float dyaw_off = limit_rotation_delta(-35.0f, 35.0f, wrap_angle(look.yaw - tgt_yaw));
                        tgt_yaw = tgt_yaw + dyaw_off;
                        float rad2 = (float)((double)tgt_yaw * 0.017453292519943295);
                        double ux2 = -(double)libc_sinf(rad2), uz2 = (double)libc_cosf(rad2);
                        double s2 = -1.0;
                        if (s_rot.gb_side == 5 && abs_d(ux2) > 0.15)      s2 = ((double)s_rot.gb_sup.x + 1.0 - p_cur.x) / ux2;
                        else if (s_rot.gb_side == 4 && abs_d(ux2) > 0.15) s2 = ((double)s_rot.gb_sup.x - p_cur.x) / ux2;
                        else if (s_rot.gb_side == 3 && abs_d(uz2) > 0.15) s2 = ((double)s_rot.gb_sup.z + 1.0 - p_cur.z) / uz2;
                        else if (s_rot.gb_side == 2 && abs_d(uz2) > 0.15) s2 = ((double)s_rot.gb_sup.z - p_cur.z) / uz2;
                        if (s2 > 0.015 && s2 < 3.8) {
                            tgt_pitch = clamp_f((float)(libc_atan2(eye.y - aim_y, s2) * 57.29577951308232), 55.0f, 89.2f);
                        } else {
                            tgt_pitch = clamp_f(look.pitch, 55.0f, 89.2f);
                        }
                    }
                } else {
                    // Still behind the face plane (haven't stepped over edge yet): pre-aim pitch for next-tick crossing
                    double nx = p_cur.x + mot.x, nz = p_cur.z + mot.z;
                    double ny_eye = eye.y + (s_rot.gb_airborne ? mot.y : 0.0);
                    double s_pred = -1.0;
                    if (s_rot.gb_side == 5 && abs_d(ux) > 0.15)      s_pred = ((double)s_rot.gb_sup.x + 1.0 - nx) / ux;
                    else if (s_rot.gb_side == 4 && abs_d(ux) > 0.15) s_pred = ((double)s_rot.gb_sup.x - nx) / ux;
                    else if (s_rot.gb_side == 3 && abs_d(uz) > 0.15) s_pred = ((double)s_rot.gb_sup.z + 1.0 - nz) / uz;
                    else if (s_rot.gb_side == 2 && abs_d(uz) > 0.15) s_pred = ((double)s_rot.gb_sup.z - nz) / uz;
                    if (s_pred > 0.02 && s_pred < 2.8) {
                        double dy = ny_eye - aim_y;
                        tgt_pitch = clamp_f((float)(libc_atan2(dy, s_pred) * 57.29577951308232), 52.0f, 88.5f);
                    } else {
                        tgt_pitch = s_rot.gb_airborne ? 82.0f : 83.5f;
                    }
                }
            }
        } else {
            tgt_pitch = 82.5f;
        }
    }

    Rot pending = get_silent_rotation_offset();
    float pred_yaw   = cur.yaw + pending.yaw;
    float pred_pitch = cur.pitch + pending.pitch;

    float rem_yaw   = wrap_angle(tgt_yaw - pred_yaw);
    float eff_pitch = clamp_f(tgt_pitch, -89.9f, 89.9f);
    // Subtle organic vertical arc during large yaw swings in Legit Silent / Snap-back (decays to 0 before arrival!)
    if (s_rot.legit_curve && s_rot.arc_bias != 0.0f) {
        float ay_init = abs_f(rem_yaw);
        if (ay_init > 14.0f) {
            float w = clamp_f((ay_init - 14.0f) / 70.0f, 0.0f, 1.0f);
            float sin_w = w * (1.0f - 0.5f * w) * 2.0f; // smooth bell peaking mid-turn
            eff_pitch = clamp_f(eff_pitch + s_rot.arc_bias * sin_w, -89.5f, 89.5f);
        }
    }
    float rem_pitch = eff_pitch - pred_pitch;

    // 1000 Hz sensitivity-independent sub-step integration with S-curve smoothstep ease-in / ease-out
    float dt = clamp_f((float)h->dt, 0.001f, 0.05f);
    float spd_mult = clamp_f(bridge_assist_rot_speed_setting.value, 0.5f, 2.0f);
    float rem_ms = dt * 1000.0f * spd_mult;
    if (rem_ms > 100.0f) rem_ms = 100.0f;
    float base_u = s_rot.speed * 0.25f;
    bool fast_air = (s_rot.mode == BA_ROT_GB_DYNAMIC && s_rot.gb_airborne);
    float ramp_inv = fast_air ? (1.0f / 8.0f) : (s_rot.legit_curve ? (1.0f / 42.0f) : (1.0f / 20.0f));
    float out_win  = fast_air ? 1.2f : (s_rot.legit_curve ? 10.0f : 4.5f);
    float lin_k    = fast_air ? 0.08f : 0.05f;

    float dyaw = 0.0f, dpitch = 0.0f;
    int guard = 0;
    while (rem_ms > 0.001f && guard++ < 100) {
        float slice_ms = (rem_ms > 1.0f) ? 1.0f : rem_ms;
        rem_ms -= slice_ms;

        if (s_rot.ramp_t < 1.0f) {
            s_rot.ramp_t += slice_ms * ramp_inv;
            if (s_rot.ramp_t > 1.0f) s_rot.ramp_t = 1.0f;
        }
        float rt = s_rot.ramp_t;
        float ease_in = fast_air ? (0.65f + 0.35f * rt) : (0.28f + 0.72f * (rt * rt * (3.0f - 2.0f * rt)));

        float ay = abs_f(rem_yaw);
        float ap = abs_f(rem_pitch);
        bool move_y = allow_yaw && (ay > s_rot.tolerance);
        bool move_p = allow_pitch && (ap > s_rot.tolerance);
        if (!move_y && !move_p) break;

        if (move_y) {
            float su = base_u;
            if (s_rot.scale_axes && ap > 0.05f) {
                float ratio = ay / ap;
                if (ratio < 1.0f) su *= ratio;
            }
            if (s_rot.linear_accel) su += ay * lin_k;
            float ease_out = 1.0f;
            if (ay < out_win) {
                float t = ay / out_win;
                ease_out = 0.35f + 0.65f * t * (2.0f - t);
            }
            float max_deg = su * ease_in * ease_out * 0.15f * slice_ms;
            float step = limit_rotation_delta(-max_deg, max_deg, rem_yaw);
            dyaw    += step;
            rem_yaw -= step;
        }
        if (move_p) {
            float su = base_u;
            if (s_rot.scale_axes && ay > 0.05f) {
                float ratio = ap / ay;
                if (ratio < 1.0f) su *= ratio;
            }
            if (s_rot.linear_accel) su += ap * lin_k;
            float ease_out = 1.0f;
            if (ap < out_win) {
                float t = ap / out_win;
                ease_out = 0.35f + 0.65f * t * (2.0f - t);
            }
            float max_deg = su * ease_in * ease_out * 0.15f * slice_ms;
            float step = limit_rotation_delta(-max_deg, max_deg, rem_pitch);
            dpitch    += step;
            rem_pitch -= step;
        }
    }

    float next_p = cur.pitch + pending.pitch + dpitch;
    if (next_p > 89.9f)  dpitch -= (next_p - 89.9f);
    if (next_p < -89.9f) dpitch -= (next_p + 89.9f);

    float tot_y = pending.yaw;
    float tot_p = pending.pitch;
    // Always claim rotation priority 250 whenever Bridge Assist is actively holding an angle (even when dyaw/dpitch == 0)
    // so lower-priority modules (e.g. Aim Assist at 100) cannot slip in on zero-delta frames!
    bool has_prio = update_rotation_priority_peak(250) != 0;
    if (has_prio && (dyaw != 0.0f || dpitch != 0.0f)) {
        apply_silent_rotation(Rot{dyaw, dpitch});
        tot_y += dyaw;
        tot_p += dpitch;
    }

    float applied_dx = (abs_f(tot_y) >= step_deg) ? (libc_truncf(tot_y / step_deg) * step_deg) : 0.0f;
    float applied_dy = (abs_f(tot_p) >= step_deg) ? (libc_truncf(tot_p / step_deg) * step_deg) : 0.0f;
    s_expected_rot = Rot{cur.yaw + applied_dx, clamp_f(cur.pitch + applied_dy, -90.0f, 90.0f)};
    s_has_expected_rot = !silent;
}

// =========================================================================
// Shared Edge-Check & Fallback Edge-Sneak Helper
// =========================================================================

extern "C" unsigned char bridge_assist_edge_check(void *jvm, void *game_settings, void *world, void *player) {
    Box box = java_get_axis_aligned_bb_min_x(jvm, java_get_entity_bounding_box(jvm, player));
    Vec3 feet = vec3_make((box.x0 + box.x1) * 0.5, box.y0 + -0.01, (box.z0 + box.z1) * 0.5);
    Vec3 motion = java_get_entity_motion_x(jvm, player);

    double margin = bridge_assist_edge_margin;
    if (bridge_assist_randomise == 1) {
        margin -= walk_update(bridge_assist_rng_states, rot_make_floats(0.0f, random_range_bound_0_15_in_bridge_assist), 5.0);
        if (0.0 > margin) margin = 0.0;
    }

    void *forward_key = java_get_game_settings_forward_key(jvm, game_settings);
    void *back_key    = java_get_game_settings_back_key(jvm, game_settings);
    void *left_key    = java_get_game_settings_left_key(jvm, game_settings);
    void *right_key   = java_get_game_settings_right_key(jvm, game_settings);
    float forward = is_key_down(jvm, forward_key) ? 1.0f : 0.0f;
    if (is_key_down(jvm, back_key)) forward += -1.0f;
    float strafe = is_key_down(jvm, left_key) ? 1.0f : 0.0f;
    if (is_key_down(jvm, right_key)) strafe += -1.0f;
    ba_del_local(jvm, forward_key);
    ba_del_local(jvm, back_key);
    ba_del_local(jvm, left_key);
    ba_del_local(jvm, right_key);

    Rot rotation = get_entity_rotation(jvm, player);
    Vec3 push = horizontal_motion(rotation, forward, strafe, java_get_entity_living_base_land_movement_factor(jvm, player));
    Vec3 next = vec3_add(feet, vec3_add(motion, push));

    int x0 = (int)libc_floor(next.x - margin);
    int z0 = (int)libc_floor(next.z - margin);
    int y  = (int)libc_floor(next.y);
    double x1_floor = libc_floor(next.x + margin);
    double z1_floor = libc_floor(margin + next.z);

    if (!ba_is_air_at(jvm, world, (double)x0, (double)y, (double)z0)) return 0;
    int z1 = (int)z1_floor;
    if (z0 != z1 && !ba_is_air_at(jvm, world, (double)x0, (double)y, (double)z1)) return 0;
    int x1 = (int)x1_floor;
    if (x0 == x1) return 1;
    if (!ba_is_air_at(jvm, world, (double)x1, (double)y, (double)z0)) return 0;
    if (z0 == z1) return 1;
    return ba_is_air_at(jvm, world, (double)x1, (double)y, (double)z1) ? 1 : 0;
}

static void ba_run_edge_sneak_fallback(Ctx *ctx, const BaKeys *k) {
    void *jvm = ctx->jvm;
    if (!k->sneak) return;

    bool phys_sneak = java_get_key_binding_key_code(jvm, k->sneak) != 0;
    s_fallback_sneak_was_down = phys_sneak;
    s_fallback_sneak_active = false;

    if (!ba_look_down_ok(ctx, bridge_assist_sneak_held_by_us == 1) || !ba_trigger_held(jvm, k)) {
        if (bridge_assist_sneak_held_by_us == 1) {
            java_set_key_binding_pressed(jvm, k->sneak, phys_sneak ? 1 : 0);
            bridge_assist_sneak_held_by_us = 0;
        }
        return;
    }

    if (!ba_silent_enabled()) {
        float fwd = 0.0f;
        if (k->fwd  && java_get_key_binding_key_code(jvm, k->fwd))  fwd += 1.0f;
        if (k->back && java_get_key_binding_key_code(jvm, k->back)) fwd -= 1.0f;
        if (fwd > 0.0f) {
            if (bridge_assist_sneak_held_by_us == 1) {
                java_set_key_binding_pressed(jvm, k->sneak, phys_sneak ? 1 : 0);
                bridge_assist_sneak_held_by_us = 0;
            }
            return;
        }
    }

    bool on_ground = java_get_entity_on_ground(jvm, ctx->player) != 0;
    bool at_edge = on_ground && (bridge_assist_edge_check(jvm, k->gs, ctx->world, ctx->player) != 0);

    if (at_edge) {
        java_set_key_binding_pressed(jvm, k->sneak, 1);
        bridge_assist_sneak_held_by_us = 1;
        s_fallback_sneak_active = true;
        float delay = bridge_assist_release_delay;
        if (bridge_assist_randomise == 1) {
            delay += walk_update(bridge_assist_rng_states_second,
                                 rot_make_floats(random_range_bound_neg_0_5, random_range_bound_0_5_in_bridge_assist), 30.0);
        }
        bridge_assist_release_timer = delay > 0.0f ? delay : 1.0f;
    } else if (bridge_assist_sneak_held_by_us == 1) {
        bridge_assist_release_timer -= 1.0f;
        if (bridge_assist_release_timer <= 0.0f) {
            java_set_key_binding_pressed(jvm, k->sneak, phys_sneak ? 1 : 0);
            bridge_assist_sneak_held_by_us = 0;
        } else {
            s_fallback_sneak_active = true;
        }
    }
}

// =========================================================================
// Dedicated Stationary Vertical Tower Assist (0=Off, 1=Vanilla, 2=Fast)
// =========================================================================
static bool ba_tower_assist_tick(Ctx *ctx, const BaKeys *k, bool allow_silent_aim, bool parent_active, int *io_held_id) {
    unsigned tmode = bridge_assist_tower_setting.value;
    bool was_tower = s_tower_active;
    if (tmode == 0u) {
        s_tower_active = false;
        s_tower_just_placed_y = -9999;
        if (was_tower && !parent_active) {
            s_bridging_owns_rc = false;
            if (s_silent_hold && !s_silent_snapback) ba_silent_begin_snapback();
            ba_slot_schedule_restore(ctx, false);
        }
        return false;
    }

    void *jvm = ctx->jvm;
    bool phys_jump = k->jump && (java_get_key_binding_key_code(jvm, k->jump) != 0);
    bool phys_rc   = k->use  && (java_get_key_binding_key_code(jvm, k->use)  != 0);
    bool moving    = ba_any_phys_move(jvm, k);

    // Require standing still + holding Space + explicit tower intent (in Always trigger: RC, deep look-down, or already active)
    bool trig_ok = ba_trigger_held(jvm, k);
    bool intent_ok = parent_active || was_tower || (ba_trigger_mode() != 0u) || phys_rc || (ba_local_view(ctx).pitch >= 65.0f);
    if (moving || !phys_jump || !trig_ok || !intent_ok || !ba_look_down_ok(ctx, was_tower)) {
        s_tower_active = false;
        s_tower_just_placed_y = -9999;
        if (was_tower && !parent_active) {
            s_bridging_owns_rc = false;
            if (s_silent_hold && !s_silent_snapback) ba_silent_begin_snapback();
            ba_slot_schedule_restore(ctx, false);
        }
        return false;
    }

    int pref = io_held_id ? *io_held_id : 0;
    int held_id = -1;
    if (!ba_resolve_block_ready(ctx, pref, was_tower, true, &held_id)) {
        if (was_tower && s_hud_total_blocks == 0) {
            ba_handle_block_depletion(ctx);
        }
        s_tower_active = false;
        s_tower_just_placed_y = -9999;
        if (was_tower && !parent_active) {
            s_bridging_owns_rc = false;
            if (s_silent_hold && !s_silent_snapback) ba_silent_begin_snapback();
        }
        return false;
    }
    if (io_held_id && held_id > 0) *io_held_id = held_id;

    Vec3 pos = java_get_entity_pos_x(jvm, ctx->player);
    Vec3 mot = java_get_entity_motion_x(jvm, ctx->player);
    bool on_ground = java_get_entity_on_ground(jvm, ctx->player) != 0;
    double feet_y = ba_feet_y(jvm, pos.y);
    int bx = (int)libc_floor(pos.x);
    int bz = (int)libc_floor(pos.z);
    int fy_i = (int)libc_floor(feet_y);

    // Locate the highest solid support block directly beneath feet
    int sup_y = -9999;
    for (int dy = 1; dy <= 2; dy++) {
        int cy = fy_i - dy;
        if (!ba_is_air_at(jvm, ctx->world, (double)bx, (double)cy, (double)bz)) {
            sup_y = cy;
            break;
        }
    }
    if (sup_y == -9999) {
        s_tower_active = false;
        if (was_tower && !parent_active) {
            s_bridging_owns_rc = false;
            if (s_silent_hold && !s_silent_snapback) ba_silent_begin_snapback();
            ba_slot_schedule_restore(ctx, false);
        }
        return false;
    }

    s_tower_active = true;
    s_bridging_owns_rc = true;
    BaFaceTarget ft = {};
    ft.sup    = BlockPos{bx, sup_y, bz};
    ft.side   = 1u;
    ft.aim_pt = vec3_make(clamp_d(pos.x, (double)bx + 0.25, (double)bx + 0.75),
                          (double)sup_y + 1.0,
                          clamp_d(pos.z, (double)bz + 0.25, (double)bz + 0.75));
    ft.valid  = true;

    // Suppress sneak if triggered by Hold Sneak so jump height is unimpeded
    if (ba_trigger_is_sneak() && k->sneak) {
        ba_set_key(jvm, k->sneak, false);
        s_keys_dirty = true;
    }

    if (allow_silent_aim) {
        ba_silent_engage(true);
        s_bridging_owns_rc = true;
        float srv_yaw = get_entity_rotation(jvm, ctx->player).yaw;
        ba_rot_set_gb_dynamic(srv_yaw, 88.5f, 11.5f, &ft, !on_ground, false, false, 0.50f);
    }

    // Fast Tower: zero jump-delay takeoff when on ground
    if (tmode == 2u && on_ground) {
        Vec3 nm = mot;
        nm.y = 0.42;
        java_set_entity_motion_x(jvm, ctx->player, nm);
    }

    // Place top block the instant feet clear the Y+1 cell!
    bool air_above = ba_is_air_at(jvm, ctx->world, (double)bx, (double)(sup_y + 1), (double)bz);
    if (!on_ground && air_above && feet_y >= (double)sup_y + 2.005) {
        bool synced = !allow_silent_aim || ba_rot_synced_for_place(ctx, true, 30.0f, 32.0f);
        if (synced && ba_looking_at_exact_face(ctx, ft.sup, 1u)) {
            ba_trigger_place_click(ctx);
            s_tower_just_placed_y = sup_y + 1;
            s_legit_bridge_y      = sup_y + 1;
            s_legit_has_bridge_y  = true;
            s_gb.bridge_y         = sup_y + 1;
            s_gb.has_bridge_y     = true;
        }
    }

    // Fast Tower: gentle apex settle right onto the newly placed block (saves 2-3 idle hover ticks!)
    if (tmode == 2u && !on_ground && s_tower_just_placed_y != -9999 &&
        !ba_is_air_at(jvm, ctx->world, (double)bx, (double)s_tower_just_placed_y, (double)bz) &&
        feet_y >= (double)s_tower_just_placed_y + 1.0 && mot.y > 0.0 && mot.y < 0.22) {
        Vec3 nm = mot;
        nm.y = -0.0784;
        java_set_entity_motion_x(jvm, ctx->player, nm);
        s_tower_just_placed_y = -9999;
    }

    return true;
}

// =========================================================================
// Mode 0 (Silent): Free-Camera Auto-Sneak + Silent GCD Edge-Aim + Auto-Place
// =========================================================================
static void ba_legit_silent_tick(Ctx *ctx, const BaKeys *k) {
    void *jvm = ctx->jvm;
    s_bridging_owns_move = false;
    s_safe_edge_active   = false;

    bool phys_sneak = k->sneak && (java_get_key_binding_key_code(jvm, k->sneak) != 0);
    bool phys_jump  = k->jump  && (java_get_key_binding_key_code(jvm, k->jump)  != 0);
    bool phys_rc    = k->use   && (java_get_key_binding_key_code(jvm, k->use)   != 0);
    bool was_active = (s_legit_hold_ticks > 0) || s_tower_active;

    // Combat-priority yield (Attack key pressed) OR Damage Pause: immediately yield and restore slot!
    if (ba_combat_yield_active(ctx, k->gs) || ba_damage_pause_active(ctx, was_active)) {
        s_legit_hold_ticks = 0;
        s_legit_face_dwell = 0;
        s_legit_place_cd   = 0;
        s_tower_active     = false;
        s_suppress_sprint  = false;
        ba_release_all_controls(ctx, true, false);
        if (bridge_assist_sneak_held_by_us == 1 && k->sneak) {
            java_set_key_binding_pressed(jvm, k->sneak, phys_sneak ? 1 : 0);
            bridge_assist_sneak_held_by_us = 0;
        }
        ba_slot_schedule_restore(ctx, true);
        return;
    }

    // Dedicated stationary vertical Tower Assist
    if (ba_tower_assist_tick(ctx, k, true, was_active, &s_legit_held_item_id)) {
        s_legit_hold_ticks = 4;
        ba_apply_sprint_control(ctx, k, true, false);
        return;
    }

    bool trig_ok      = ba_trigger_held(jvm, k);
    bool look_down_ok = ba_look_down_ok(ctx, was_active);
    bool cliff_req    = ba_cliff_check_required(jvm, k);

    Vec3 pos = java_get_entity_pos_x(jvm, ctx->player);
    Vec3 mot = java_get_entity_motion_x(jvm, ctx->player);
    bool on_ground = java_get_entity_on_ground(jvm, ctx->player) != 0;
    int cur_py = (int)libc_floor(ba_placement_y(jvm, pos.y));

    // Track actual solid bridge Y so jumping up past Y+2.0 never loses the bridge surface!
    if (on_ground && !ba_is_air_at(jvm, ctx->world, libc_floor(pos.x), (double)cur_py, libc_floor(pos.z))) {
        s_legit_bridge_y = cur_py;
        s_legit_has_bridge_y = true;
    } else if (!s_legit_has_bridge_y) {
        s_legit_bridge_y = cur_py;
        s_legit_has_bridge_y = true;
    }

    int dir = ba_silent_input_dir(ctx, k, true, s_legit_dir);
    if (dir != 0) s_legit_dir = dir;
    int eff_dir = (dir != 0) ? dir : s_legit_dir;
    if (eff_dir == 0 && !on_ground && phys_jump && (phys_rc || ba_trigger_mode() != 0u)) {
        eff_dir = ba_cardinal_dir(ba_local_view(ctx).yaw);
    }

    bool moving = (dir != 0);
    bool allow_tower = ba_allow_tower_top(on_ground, phys_jump, moving, (s_legit_hold_ticks > 0 || phys_rc || ba_trigger_mode() != 0u), false);

    // Pre-probe placement face BEFORE block switch so Always trigger only auto-switches when actually approaching a cliff edge!
    BaFaceTarget ft = {};
    bool want_place = false;
    double edge_dist = 1.0;
    bool can_probe = trig_ok && look_down_ok && (moving || allow_tower || (!on_ground && s_legit_hold_ticks > 0 && eff_dir != 0));
    if (can_probe && eff_dir != 0) {
        if (ba_find_placement_face_bridge(ctx, eff_dir, s_legit_bridge_y, allow_tower, &ft) && ft.valid) {
            if (ft.side == 1) {
                want_place = true;
                edge_dist  = 0.0;
            } else {
                double dist      = ba_dist_to_face(pos, ft.sup, ft.side);
                double dist_next = ba_dist_to_face(vec3_add(pos, mot), ft.sup, ft.side);
                edge_dist        = dist;
                if (s_legit_hold_ticks > 0) {
                    want_place = (dist <= 0.85);
                } else if (!on_ground) {
                    want_place = (dist <= 0.45) || (dist_next <= 0.20 && dist_next < dist);
                } else {
                    bool real_cliff = !cliff_req || ba_face_has_drop2(ctx, ft.sup, ft.side);
                    if (!real_cliff) {
                        want_place = (dist <= 0.02);
                    } else {
                        double edge_buf = clamp_d((double)bridge_assist_edge_margin, 0.0, 0.25) * 0.5;
                        want_place = (dist <= 0.22 + edge_buf) || (dist_next <= 0.10 + edge_buf && dist_next < dist);
                    }
                }
            }
        }
    }

    // Unified block check + smart auto-select (switches immediately from ANY non-block item on trigger or edge approach!)
    int held_id = -1;
    bool explicit_trig_switch = trig_ok && look_down_ok && (ba_trigger_mode() != 0u);
    bool want_auto_blk = explicit_trig_switch || want_place;
    bool has_block = ba_resolve_block_ready(ctx, s_legit_held_item_id, was_active, want_auto_blk, &held_id);
    if (has_block && held_id > 0) {
        s_legit_held_item_id = held_id;
    } else if (!has_block && was_active && s_hud_total_blocks == 0) {
        s_legit_hold_ticks = 0;
        s_legit_face_dwell = 0;
        s_bridging_owns_rc = false;
        s_suppress_sprint  = false;
        ba_release_all_controls(ctx, true, true);
        ba_handle_block_depletion(ctx);
        return;
    }
    if (!has_block) want_place = false;

    if (s_legit_place_cd > 0) s_legit_place_cd--;

    // Smooth subtle human-like yaw & aim-Y drift (stays well within +/-22.5 deg pack_flags octant!)
    if (bridge_assist_randomise == 1) {
        if (abs_f(s_legit_yaw_goal - s_legit_yaw_drift) < 0.25f) {
            s_legit_yaw_goal = (float)((ba_rand01() - 0.5) * 8.0);
        }
        s_legit_yaw_drift += (s_legit_yaw_goal - s_legit_yaw_drift) * 0.12f;
        if (abs_f(s_legit_y_goal - s_legit_y_drift) < 0.01f) {
            s_legit_y_goal = (float)((ba_rand01() - 0.5) * 0.18);
        }
        s_legit_y_drift += (s_legit_y_goal - s_legit_y_drift) * 0.14f;
    } else {
        s_legit_yaw_drift = 0.0f;
        s_legit_y_drift   = 0.0f;
    }

    bool placed_this_tick = false;
    if (want_place) {
        ba_silent_engage(true); // moveFix = true so user's W/A/S/D follows local camera seamlessly!
        s_bridging_owns_rc = true;
        s_legit_hold_ticks = on_ground ? 6 : 12;

        bool is_diag       = (eff_dir >= 1 && eff_dir <= 4);
        bool urgent_catch  = (!on_ground) || (edge_dist <= (is_diag ? -0.10 : -0.18));
        bool diag_cont     = (is_diag && was_active && edge_dist <= -0.05);
        float max_dy = (!on_ground) ? 32.0f : (urgent_catch ? 12.0f : 6.0f);
        float max_dp = (!on_ground) ? 34.0f : (urgent_catch ? 14.0f : 8.0f);
        bool rot_synced = ba_rot_synced_for_place(ctx, true, max_dy, max_dp);
        bool aimed_now  = ba_looking_at_placement_face(ctx, &ft, eff_dir, !on_ground || is_diag, !urgent_catch);
        if (aimed_now) {
            if (s_legit_face_dwell < 10) s_legit_face_dwell++;
        } else {
            s_legit_face_dwell = 0;
        }

        bool dwell_ok = urgent_catch || diag_cont || (s_legit_face_dwell >= 1);
        bool cd_ok    = urgent_catch || (s_legit_place_cd <= 0);
        if (rot_synced && aimed_now && dwell_ok && cd_ok) {
            ba_trigger_place_click(ctx);
            placed_this_tick = true;
            s_legit_face_dwell = 0;
            if (!on_ground) {
                double fy = ba_feet_y(jvm, pos.y);
                if (allow_tower && ft.side >= 2 && fy >= (double)s_legit_bridge_y + 1.98) {
                    s_legit_place_cd = 0;
                } else {
                    s_legit_place_cd = 1;
                }
            } else if (is_diag) {
                s_legit_place_cd = (bridge_assist_randomise == 1 && ba_rand01() < 0.45) ? 2 : 1;
            } else {
                s_legit_place_cd = (bridge_assist_randomise == 1 && ba_rand01() < 0.40) ? 3 : 2;
            }
            if (ft.side == 1) {
                s_legit_bridge_y = ft.sup.y + 1;
                s_legit_has_bridge_y = true;
            }
            if (!ba_find_placement_face_bridge(ctx, eff_dir, s_legit_bridge_y, allow_tower, &ft)) {
                ft.valid = false;
            }
        }

        // Safe Edge guard on ground if unplaced near edge lip
        if (on_ground && !placed_this_tick && edge_dist <= 0.12) {
            s_safe_edge_active = true;
        }

        float back_yaw = (float)libc_fmod(ba_dir_travel_yaw(eff_dir) + 180.0 + (double)s_legit_yaw_drift + 360.0, 360.0);
        float srv_yaw  = get_entity_rotation(jvm, ctx->player).yaw;
        ba_rot_set_gb_dynamic(back_yaw, ft.side == 1 ? 88.2f : 82.5f,
                              ba_yaw_rot_speed(srv_yaw, back_yaw, 8.5), &ft, !on_ground, false,
                              true, 0.52f + s_legit_y_drift);
    } else if (s_legit_hold_ticks > 0 && has_block && trig_ok && look_down_ok &&
               (dir != 0 || !on_ground) && eff_dir != 0) {
        s_legit_hold_ticks--;
        s_legit_face_dwell = 0;
        ba_silent_engage(true);
        s_bridging_owns_rc = true;
        float back_yaw = (float)libc_fmod(ba_dir_travel_yaw(eff_dir) + 180.0 + (double)s_legit_yaw_drift + 360.0, 360.0);
        float srv_yaw  = get_entity_rotation(jvm, ctx->player).yaw;
        ba_rot_set_gb_dynamic(back_yaw, 82.0f, ba_yaw_rot_speed(srv_yaw, back_yaw, 10.0), nullptr, !on_ground, false,
                              true, 0.52f + s_legit_y_drift);
    } else {
        s_legit_hold_ticks = 0;
        s_legit_face_dwell = 0;
        s_bridging_owns_rc = false;
        if (s_silent_hold && !s_silent_snapback) {
            ba_silent_begin_snapback();
        }
        ba_silent_tick_snapback(ctx);
        if (was_active || (!explicit_trig_switch && s_has_saved_slot)) {
            ba_slot_schedule_restore(ctx, false);
        }
    }

    bool now_bridging = (want_place || s_legit_hold_ticks > 0 || explicit_trig_switch);
    ba_apply_sprint_control(ctx, k, want_place || s_legit_hold_ticks > 0, false);
    ba_slot_tick_restore(ctx, k, now_bridging);

    // Edge auto-sneak protection (runs AFTER instant placement so already-placed edges don't slow you down!)
    if (!has_block || !trig_ok || !look_down_ok) {
        if (bridge_assist_sneak_held_by_us == 1 && k->sneak) {
            java_set_key_binding_pressed(jvm, k->sneak, phys_sneak ? 1 : 0);
            bridge_assist_sneak_held_by_us = 0;
        }
        return;
    }

    bool air_ok = (bridge_assist_also_air_while_falling == 1 && !(0.0 > mot.y));
    bool at_edge = (on_ground || air_ok) && (bridge_assist_edge_check(jvm, k->gs, ctx->world, ctx->player) != 0);
    if (at_edge && on_ground) s_safe_edge_active = true;

    // When Trigger == Hold Sneak, holding Shift triggers bridging AND auto-unsneaks on safe middle-of-block ground!
    bool unsneak_while_trigger = (ba_trigger_is_sneak() && phys_sneak && (want_place || s_legit_hold_ticks > 0 || moving));

    if (at_edge) {
        if (k->sneak) java_set_key_binding_pressed(jvm, k->sneak, 1);
        bridge_assist_sneak_held_by_us = 1;
        s_keys_dirty = true;
        float delay = bridge_assist_release_delay;
        if (bridge_assist_randomise == 1) {
            delay += walk_update(bridge_assist_rng_states_second,
                                 rot_make_floats(random_range_bound_neg_0_5, random_range_bound_0_5_in_bridge_assist), 30.0);
            if (walk_should_change(bridge_assist_rng_states_third,
                                   rot_make_floats(random_range_bound_0_04_in_bridge_assist, random_range_bound_0_08_in_bridge_assist), 60.0))
                delay += random_rotation(rot_make_floats(0.0f, random_range_bound_3_in_bridge_assist));
        }
        bridge_assist_release_timer = delay > 0.0f ? delay : 1.0f;
    } else if (bridge_assist_sneak_held_by_us == 1) {
        bridge_assist_release_timer -= 1.0f;
        if (bridge_assist_release_timer <= 0.0f) {
            if (k->sneak) java_set_key_binding_pressed(jvm, k->sneak, unsneak_while_trigger ? 0 : (phys_sneak ? 1 : 0));
            if (!unsneak_while_trigger) bridge_assist_sneak_held_by_us = 0;
        }
    } else if (unsneak_while_trigger && k->sneak) {
        java_set_key_binding_pressed(jvm, k->sneak, 0);
        bridge_assist_sneak_held_by_us = 1;
        s_keys_dirty = true;
    }
}

// =========================================================================
// Mode 1: Dynamic Precise Face-Aiming GodBridge (8-Dir + Periodic Jump + Silent)
// =========================================================================

static const int kGbDirCycle[8] = { 5, 4, 6, 1, 7, 2, 8, 3 };

static int ba_gb_rotate_dir(int dir, int offset) {
    int idx = 0;
    for (int i = 0; i < 8; i++) {
        if (kGbDirCycle[i] == dir) { idx = i; break; }
    }
    int ni = (idx + offset) % 8;
    if (ni < 0) ni += 8;
    return kGbDirCycle[ni];
}

static bool ba_gb_should_reverse(int dir, float ref_yaw, bool cur_rev) {
    if (dir > 4) {
        double b0 = 0.0, b1 = 0.0;
        if (dir == 6)      { b0 = 135.0; b1 = 45.0;  }
        else if (dir == 8) { b0 = 315.0; b1 = 225.0; }
        else if (dir == 7) { b0 = 225.0; b1 = 135.0; }
        else if (dir == 5) { b0 = 45.0;  b1 = 315.0; }
        double cy = ba_yaw360(ref_yaw);
        return ba_ang_dist(cy, b0) <= ba_ang_dist(cy, b1);
    }
    return !cur_rev;
}

// Offset diagonal spine (0.65/0.35 avoids degenerate block corners!) + safe cardinal lateral line (0.35 side margin!)
static void ba_gb_compute_place_point(double px, double pz, int dir, bool rev, double *ox, double *oz) {
    double fx = libc_floor(px), fz = libc_floor(pz);
    switch (dir) {
    case 1: *ox = fx + (rev ? 0.65 : 0.35); *oz = fz + (rev ? 0.35 : 0.65); break;
    case 2: *ox = fx + (rev ? 0.65 : 0.35); *oz = fz + (rev ? 0.65 : 0.35); break;
    case 3: *ox = fx + (rev ? 0.35 : 0.65); *oz = fz + (rev ? 0.65 : 0.35); break;
    case 4: *ox = fx + (rev ? 0.35 : 0.65); *oz = fz + (rev ? 0.35 : 0.65); break;
    case 6: *ox = fx + 0.65;                *oz = fz + (rev ? 0.65 : 0.35); break;
    case 8: *ox = fx + 0.35;                *oz = fz + (rev ? 0.35 : 0.65); break;
    case 7: *ox = fx + (rev ? 0.35 : 0.65); *oz = fz + 0.65;                break;
    case 5: *ox = fx + (rev ? 0.65 : 0.35); *oz = fz + 0.35;                break;
    default: *ox = fx + 0.50; *oz = fz + 0.50; break;
    }
}

// Cardinal GodBridge diagonal yaw + clamped lateral centerline correction
static float ba_gb_compute_cardinal_yaw(void *jvm, void *player, int dir, bool rev, double tx, double tz) {
    Vec3 pos = java_get_entity_pos_x(jvm, player);
    double rev_y = 0.0, fwd_y = 0.0;
    if (dir == 6) {
        double c = (double)clamp_f((float)(18.0 * (tz - pos.z)), -8.0f, 8.0f);
        rev_y =  135.0 + c;
        fwd_y =   45.0 + c;
    } else if (dir == 8) {
        double c = (double)clamp_f((float)(18.0 * (tz - pos.z)), -8.0f, 8.0f);
        rev_y =  -45.0 - c;
        fwd_y = -135.0 - c;
    } else if (dir == 7) {
        double c = (double)clamp_f((float)(18.0 * (tx - pos.x)), -8.0f, 8.0f);
        rev_y = -135.0 - c;
        fwd_y =  135.0 - c;
    } else if (dir == 5) {
        double c = (double)clamp_f((float)(18.0 * (tx - pos.x)), -8.0f, 8.0f);
        rev_y =   45.0 + c;
        fwd_y =  -45.0 + c;
    }
    return (float)(rev ? rev_y : fwd_y);
}

// Diagonal GodBridge (dirs 1..4) yaw + normalized perpendicular spine feedback
static float ba_gb_compute_diag_yaw(void *jvm, void *player, double pt_x, double pt_z, int dir) {
    Vec3 pos = java_get_entity_pos_x(jvm, player);
    double dx = (dir == 1 || dir == 4) ? 1.0 : -1.0;
    double dz = (dir == 1 || dir == 2) ? 1.0 : -1.0;
    // Signed perpendicular distance in blocks from the diagonal spine through (pt_x, pt_z)
    double perp = (dx * (pos.z - pt_z) - dz * (pos.x - pt_x)) * 0.7071067811865475;
    float off = clamp_f((float)(16.0 * perp), -10.0f, 10.0f);
    float base_y = (dir == 1) ? 135.0f : (dir == 2) ? -135.0f : (dir == 3) ? -45.0f : 45.0f;
    return base_y - off;
}

// Predictive overhang past the solid block edge when the block ahead is STILL air.
// Uses (pos + mot) so normal same-tick placements stay at 0.0 (100% continuous speed!),
// while a lagged/missed block triggers emergency brake at >= 0.25 BEFORE crossing MC's 0.30 fall threshold!
static double ba_gb_edge_overhang(Ctx *ctx, int dir) {
    void *jvm = ctx->jvm;
    Vec3 pos = java_get_entity_pos_x(jvm, ctx->player);
    Vec3 mot = java_get_entity_motion_x(jvm, ctx->player);
    double py = ba_placement_y(jvm, pos.y);
    double nx = pos.x + mot.x;
    double nz = pos.z + mot.z;
    double bx = libc_floor(nx), bz = libc_floor(nz);

    if (dir == 6) {
        if (!ba_is_air_at(jvm, ctx->world, bx, py, bz)) return 0.0;
        if (!ba_is_air_at(jvm, ctx->world, bx - 1.0, py, bz)) return nx - bx;
        return 0.35;
    }
    if (dir == 8) {
        if (!ba_is_air_at(jvm, ctx->world, bx, py, bz)) return 0.0;
        if (!ba_is_air_at(jvm, ctx->world, bx + 1.0, py, bz)) return (bx + 1.0) - nx;
        return 0.35;
    }
    if (dir == 7) {
        if (!ba_is_air_at(jvm, ctx->world, bx, py, bz)) return 0.0;
        if (!ba_is_air_at(jvm, ctx->world, bx, py, bz - 1.0)) return nz - bz;
        return 0.35;
    }
    if (dir == 5) {
        if (!ba_is_air_at(jvm, ctx->world, bx, py, bz)) return 0.0;
        if (!ba_is_air_at(jvm, ctx->world, bx, py, bz + 1.0)) return (bz + 1.0) - nz;
        return 0.35;
    }
    return ba_pos_has_support(jvm, ctx->world, nx, py, nz, 0.24) ? 0.0 : 0.30;
}

static bool ba_gb_is_standing_safe(Ctx *ctx, int dir) {
    void *jvm = ctx->jvm;
    Vec3 pos = java_get_entity_pos_x(jvm, ctx->player);
    bool on_ground = java_get_entity_on_ground(jvm, ctx->player) != 0;
    double py = (on_ground || !s_gb.has_bridge_y) ? ba_placement_y(jvm, pos.y) : (double)s_gb.bridge_y;
    if (!ba_is_air_at(jvm, ctx->world, pos.x, py, pos.z)) return true;
    Vec3 ahead = ba_offset_pos(vec3_make(libc_floor(pos.x), py, libc_floor(pos.z)), 1, dir);
    return !ba_is_air_at(jvm, ctx->world, ahead.x, ahead.y, ahead.z);
}

static void ba_gb_engage_now(Ctx *ctx, const BaKeys *k, Vec3 anchor_blk, int cur_dir, int held_id) {
    void *jvm = ctx->jvm;
    bridge_assist_sneak_held_by_us = 0;

    // Immediately brake forward walk on Tick 0 so Silent W-approach never coasts off the edge during 1-tick silent arm!
    ba_release_move_keys(jvm, k);
    bool on_ground = java_get_entity_on_ground(jvm, ctx->player) != 0;
    bool edge_soon = on_ground && (ba_gb_edge_overhang(ctx, cur_dir) >= 0.08);
    if (k->sneak) ba_set_key(jvm, k->sneak, edge_soon);
    s_keys_dirty = true;

    float srv_yaw = get_entity_rotation(jvm, ctx->player).yaw;
    s_gb.direction = cur_dir;
    s_gb.reversed  = ba_gb_should_reverse(cur_dir, srv_yaw, s_gb.reversed);
    ba_gb_compute_place_point(anchor_blk.x, anchor_blk.z, cur_dir, s_gb.reversed,
                              &s_gb.target_x, &s_gb.target_z);
    s_gb.held_item_id    = held_id;
    s_gb.prev_left_down  = k->left  && (java_get_key_binding_key_code(jvm, k->left) != 0);
    s_gb.prev_right_down = k->right && (java_get_key_binding_key_code(jvm, k->right) != 0);
    s_gb.key_idle        = true;
    s_gb.switching       = false;
    s_gb.bridge_y        = (int)libc_floor(anchor_blk.y);
    s_gb.has_bridge_y    = true;

    if (ba_silent_enabled()) {
        ba_silent_engage(false); // GodBridge directly drives exact diagonal S+A/D (and airborne projected WASD)
    }

    BaFaceTarget ft = {};
    ba_find_placement_face_bridge(ctx, cur_dir, s_gb.bridge_y, false, &ft);
    float ny = (cur_dir < 5)
        ? ba_gb_compute_diag_yaw(jvm, ctx->player, s_gb.target_x, s_gb.target_z, cur_dir)
        : ba_gb_compute_cardinal_yaw(jvm, ctx->player, cur_dir, s_gb.reversed, s_gb.target_x, s_gb.target_z);
    s_gb.target_yaw     = ny;
    s_gb.target_pitch   = 83.0f;
    s_gb.has_target_rot = true;
    ba_rot_set_gb_dynamic(ny, 83.0f, ba_yaw_rot_speed(srv_yaw, ny, 8.0), &ft, !on_ground, true, false, 0.55f);

    s_gb.rot_pending   = on_ground && (ba_ang_dist(ba_yaw360(srv_yaw), ba_yaw360(ny)) > 12.0);
    s_gb.blocks_placed = 0;
    s_gb.has_place_pos = false;
    s_gb.move_timer_t  = time_now();
    s_gb.was_active    = true;
    s_hint_time        = 0.0;
    s_has_expected_rot = false;
    ba_mouse_hist_reset();
    starline_logf("bridge_assist: GodBridge activated dir=%d rev=%d silent=%d", cur_dir, (int)s_gb.reversed, (int)ba_silent_enabled());
}

static bool ba_gb_update_activation(Ctx *ctx, const BaKeys *k) {
    void *jvm = ctx->jvm;
    if (ba_combat_yield_active(ctx, k->gs) || !ba_trigger_held(jvm, k) || !ba_look_down_ok(ctx, false)) {
        s_gb.has_place_pos = false;
        s_gb.blocks_placed = 0;
        return true;
    }

    Vec3 pos = java_get_entity_pos_x(jvm, ctx->player);
    Vec3 mot = java_get_entity_motion_x(jvm, ctx->player);
    double py = ba_placement_y(jvm, pos.y);
    Vec3 pblk = vec3_make(libc_floor(pos.x), py, libc_floor(pos.z));
    bool on_ground = java_get_entity_on_ground(jvm, ctx->player) != 0;
    bool cliff_req = ba_cliff_check_required(jvm, k);
    bool explicit_trig = (ba_trigger_mode() != 0u);

    // Silent Mode: smart drop-depth + edge-proximity (and mid-air jump!) activation + auto-switch from non-block!
    if (ba_silent_enabled()) {
        int dir = ba_silent_input_dir(ctx, k, true, s_gb.direction);
        bool near_edge = false;
        BaFaceTarget ft = {};
        if (dir != 0) {
            if (on_ground && ba_find_placement_face(ctx, dir, &ft) && ft.valid) {
                bool real_cliff  = !cliff_req || ba_face_has_drop2(ctx, ft.sup, ft.side);
                double dist      = ba_dist_to_face(pos, ft.sup, ft.side);
                double dist_next = ba_dist_to_face(vec3_add(pos, mot), ft.sup, ft.side);
                near_edge        = (!real_cliff)
                                 ? (dist <= 0.02)
                                 : ((dist <= 0.24) || (dist_next <= 0.12 && dist_next < dist));
            } else if (!on_ground && ba_find_placement_face_bridge(ctx, dir, (int)py, false, &ft) && ft.valid) {
                double dist = ba_dist_to_face(pos, ft.sup, ft.side);
                near_edge   = (dist <= 0.55);
            }
        }

        int held_id = -1;
        if (!ba_resolve_block_ready(ctx, 0, false, explicit_trig || near_edge, &held_id)) {
            s_gb.has_place_pos = false;
            s_gb.blocks_placed = 0;
            return true;
        }
        if (near_edge && dir != 0) {
            Vec3 anchor = vec3_make((double)ft.sup.x, (double)ft.sup.y, (double)ft.sup.z);
            ba_gb_engage_now(ctx, k, on_ground ? pblk : anchor, dir, held_id);
            return false;
        }
        return true;
    }

    // Visible-camera Mode: Activation blocks (0..4; 0 in On Toggle) + sideHit direction lock + auto-switch!
    float cur_yaw = get_entity_rotation(jvm, ctx->player).yaw;
    bool fresh_hint = (s_hint_dir >= 5 && s_hint_dir <= 8 && (time_now() - s_hint_time) < 0.65 &&
                       abs_d(s_hint_blk.y - py) < 0.5);
    int cur_dir = fresh_hint ? s_hint_dir
                             : ba_cardinal_dir_hysteresis(cur_yaw, s_gb.has_place_pos ? s_gb.direction : 0);
    if (s_gb.direction != 0 && cur_dir != s_gb.direction) {
        s_gb.has_place_pos = false;
        s_gb.blocks_placed = 0;
    }
    s_gb.direction = cur_dir;

    Vec3 one = ba_offset_pos(pblk, 1, cur_dir);
    Vec3 two = ba_offset_pos(pblk, 2, cur_dir);
    int act_req = ba_trigger_is_toggle() ? 0 : (int)(bridge_assist_activation_blocks_setting.value + 0.5f);
    if (act_req < 0) act_req = 0;

    bool phys_back = k->back && (java_get_key_binding_key_code(jvm, k->back) != 0);
    bool near_vis_edge = phys_back && !ba_is_air_at(jvm, ctx->world, pblk.x, pblk.y, pblk.z) &&
                         ba_is_air_at(jvm, ctx->world, one.x, one.y, one.z);

    int held_id = -1;
    if (!ba_resolve_block_ready(ctx, 0, false, explicit_trig || near_vis_edge || (phys_back && s_gb.has_place_pos), &held_id)) {
        s_gb.has_place_pos = false;
        s_gb.blocks_placed = 0;
        return true;
    }

    if (act_req == 0) {
        if (phys_back && !ba_is_air_at(jvm, ctx->world, pblk.x, pblk.y, pblk.z) &&
            ba_is_air_at(jvm, ctx->world, one.x, one.y, one.z)) {
            ba_gb_engage_now(ctx, k, pblk, cur_dir, held_id);
            return false;
        }
        return true;
    }

    if (fresh_hint && !s_gb.has_place_pos && !ba_is_air_at(jvm, ctx->world, s_hint_blk.x, s_hint_blk.y, s_hint_blk.z)) {
        s_gb.place_pos = s_hint_blk;
        s_gb.has_place_pos = true;
        s_hint_time = 0.0;
    }

    if (!s_gb.has_place_pos && on_ground) {
        if (ba_is_air_at(jvm, ctx->world, pblk.x, pblk.y, pblk.z))      { s_gb.place_pos = pblk; s_gb.has_place_pos = true; }
        else if (ba_is_air_at(jvm, ctx->world, one.x, one.y, one.z))    { s_gb.place_pos = one;  s_gb.has_place_pos = true; }
        else if (ba_is_air_at(jvm, ctx->world, two.x, two.y, two.z))    { s_gb.place_pos = two;  s_gb.has_place_pos = true; }
    } else if (s_gb.has_place_pos) {
        if (!ba_is_air_at(jvm, ctx->world, s_gb.place_pos.x, s_gb.place_pos.y, s_gb.place_pos.z)) {
            s_gb.blocks_placed++;
            if (s_gb.blocks_placed >= act_req) {
                ba_gb_engage_now(ctx, k, s_gb.place_pos, cur_dir, held_id);
                return false;
            }
            Vec3 next = ba_offset_pos(s_gb.place_pos, 1, cur_dir);
            if (ba_is_air_at(jvm, ctx->world, next.x, next.y, next.z)) {
                s_gb.place_pos = next;
            } else {
                s_gb.has_place_pos = false;
                s_gb.blocks_placed = 0;
            }
        } else if (ba_has_drifted(s_gb.place_pos, pblk, cur_dir, act_req, s_gb.blocks_placed)) {
            s_gb.has_place_pos = false;
            s_gb.blocks_placed = 0;
        }
    }
    return true;
}

static void ba_gb_update_continuous_input(Ctx *ctx, const BaKeys *k, bool just_placed, float diag_yaw) {
    (void)just_placed;
    void *jvm = ctx->jvm;
    bool on_ground = java_get_entity_on_ground(jvm, ctx->player) != 0;
    bool is_diag   = (s_gb.direction < 5);

    // Pure manual jump: GodBridge NEVER overwrites k->jump (player presses Space freely whenever they want!).
    double overhang = ba_gb_edge_overhang(ctx, s_gb.direction);
    bool emergency_edge = on_ground && (overhang >= 0.25);
    s_gb.at_edge = emergency_edge;

    if (!emergency_edge) {
        s_gb.move_timer_t = time_now();
    } else {
        s_safe_edge_active = true;
    }

    if (emergency_edge) {
        // Emergency-only safety brake (only reached at overhang >= 0.25 if lag delayed placement!)
        ba_release_move_keys(jvm, k);
        if (k->sneak) ba_set_key(jvm, k->sneak, true);
        s_keys_dirty = true;
        return;
    }

    // Full-speed continuous GodBridge stride! (Suppress slow physical sneak when Trigger == Hold Sneak!)
    if (k->sneak) {
        bool keep_sneak = !ba_trigger_is_sneak() &&
                          (java_get_key_binding_key_code(jvm, k->sneak) != 0);
        ba_set_key(jvm, k->sneak, keep_sneak);
    }

    // While airborne (or when yaw temporarily turns straight onto a mid-air face), dynamically project the
    // bridge travel vector onto actual server yaw so the jump trajectory stays 100% straight along the bridge!
    float srv_yaw = get_entity_rotation(jvm, ctx->player).yaw;
    bool use_projected = (!on_ground) || (ba_ang_dist(ba_yaw360(srv_yaw), ba_yaw360(diag_yaw)) > 14.0);
    if (use_projected) {
        double ty_rad = ba_dir_travel_yaw(s_gb.direction) * 0.017453292519943295;
        double tvx = -(double)libc_sinf((float)ty_rad);
        double tvz =  (double)libc_cosf((float)ty_rad);
        double sy_rad = (double)srv_yaw * 0.017453292519943295;
        double ssn = (double)libc_sinf((float)sy_rad);
        double scs = (double)libc_cosf((float)sy_rad);
        double dot_f = tvx * (-ssn) + tvz * scs;
        double dot_s = tvx * scs    + tvz * ssn;
        ba_set_key(jvm, k->fwd,   dot_f >  0.35);
        ba_set_key(jvm, k->back,  dot_f < -0.35);
        ba_set_key(jvm, k->left,  dot_s >  0.35);
        ba_set_key(jvm, k->right, dot_s < -0.35);
    } else {
        ba_set_key(jvm, k->fwd,  false);
        ba_set_key(jvm, k->back, true);
        if (!is_diag) {
            ba_set_key(jvm, k->right, s_gb.reversed);
            ba_set_key(jvm, k->left,  !s_gb.reversed);
        } else {
            ba_set_key(jvm, k->left,  false);
            ba_set_key(jvm, k->right, false);
        }
    }
    s_keys_dirty = true;
}

static void ba_godbridge_tick(Ctx *ctx, const BaKeys *k) {
    void *jvm = ctx->jvm;
    double now = time_now();
    bool silent = ba_silent_enabled();
    s_safe_edge_active = false;

    if (s_gb.activation_pending) {
        if (s_gb.was_active) {
            ba_release_all_controls(ctx, true, true);
            ba_gb_clear_active_fields();
            ba_slot_schedule_restore(ctx, false);
        }
        ba_silent_tick_snapback(ctx);
        s_bridging_owns_rc   = false;
        s_bridging_owns_move = false;

        // Allow Damage Pause / Combat Yield check while idle (keeps hurt_time history fresh!)
        if (ba_combat_yield_active(ctx, k->gs) || ba_damage_pause_active(ctx, s_tower_active)) {
            s_tower_active    = false;
            s_suppress_sprint = false;
            ba_slot_schedule_restore(ctx, true);
            return;
        }

        // Dedicated stationary vertical Tower Assist while GodBridge is standing by
        if (ba_tower_assist_tick(ctx, k, silent, false, &s_gb.held_item_id)) {
            ba_apply_sprint_control(ctx, k, true, false);
            return;
        }

        s_gb.activation_pending = ba_gb_update_activation(ctx, k);
        if (s_gb.activation_pending) {
            bool keep_slot = (ba_trigger_mode() != 0u) && ba_trigger_held(jvm, k) && ba_look_down_ok(ctx, false);
            if (!keep_slot && s_has_saved_slot) {
                ba_slot_schedule_restore(ctx, false);
            }
            ba_slot_tick_restore(ctx, k, keep_slot);
            ba_apply_sprint_control(ctx, k, false, false);
            if (!s_silent_snapback) {
                ba_run_edge_sneak_fallback(ctx, k);
            }
        }
        return;
    }

    s_tower_active       = false;
    s_bridging_owns_rc   = true;
    s_bridging_owns_move = true;

    // Combat-priority yield (Attack key pressed) OR Damage Pause: immediately yield and restore slot!
    if (ba_combat_yield_active(ctx, k->gs) || ba_damage_pause_active(ctx, true)) {
        s_suppress_sprint = false;
        ba_release_all_controls(ctx, true, false);
        ba_gb_clear_active_fields();
        s_gb.activation_pending = true;
        ba_slot_schedule_restore(ctx, true);
        return;
    }

    if (silent) ba_silent_engage(false);

    // Unified block check + seamless hotbar stack refill (largest same-type stack first!)
    int cur_held_id = -1;
    if (!ba_resolve_block_ready(ctx, s_gb.held_item_id, true, true, &cur_held_id)) {
        if (s_block_grace_ticks <= 0) {
            s_gb.activation_pending = true;
            s_gb.was_active = true;
            s_suppress_sprint = false;
            ba_release_all_controls(ctx, true, true);
            if (s_hud_total_blocks == 0) ba_handle_block_depletion(ctx);
            else                         ba_slot_schedule_restore(ctx, false);
            return;
        }
    } else if (cur_held_id > 0) {
        s_gb.held_item_id = cur_held_id;
    }

    // Check exit conditions (respects Trigger + Look down + FreeLook-safe mouse flick!)
    bool cond_ok = ba_trigger_held(jvm, k) && ba_look_down_ok(ctx, true);
    bool keep_going = false;
    if (silent) {
        keep_going = ba_any_phys_move(jvm, k) && cond_ok;
    } else {
        bool phys_back = k->back && (java_get_key_binding_key_code(jvm, k->back) != 0);
        keep_going = phys_back && cond_ok && (free_look_active == 1 || ba_mouse_hist_sum() < 25.0f);
    }

    if (!keep_going) {
        if (!ba_gb_is_standing_safe(ctx, s_gb.direction)) {
            // Keep Safe Edge active while finishing onto solid ground before exiting
            s_safe_edge_active = true;
        } else {
            s_gb.activation_pending = true;
            s_gb.was_active = true;
            s_suppress_sprint = false;
            ba_release_all_controls(ctx, true, true);
            ba_slot_schedule_restore(ctx, false);
            return;
        }
    }

    // Live steering in Silent mode (or A/D turn in visible mode)
    if (silent) {
        int new_dir = ba_silent_input_dir(ctx, k, true, s_gb.direction);
        if (new_dir != 0 && new_dir != s_gb.direction) {
            Vec3 pos = java_get_entity_pos_x(jvm, ctx->player);
            float srv_yaw = get_entity_rotation(jvm, ctx->player).yaw;
            s_gb.direction = new_dir;
            s_gb.reversed  = ba_gb_should_reverse(new_dir, srv_yaw, s_gb.reversed);
            ba_gb_compute_place_point(pos.x, pos.z, new_dir, s_gb.reversed, &s_gb.target_x, &s_gb.target_z);
            float ny_chk = (new_dir < 5)
                ? ba_gb_compute_diag_yaw(jvm, ctx->player, s_gb.target_x, s_gb.target_z, new_dir)
                : ba_gb_compute_cardinal_yaw(jvm, ctx->player, new_dir, s_gb.reversed, s_gb.target_x, s_gb.target_z);
            if (java_get_entity_on_ground(jvm, ctx->player) != 0 &&
                ba_ang_dist(ba_yaw360(srv_yaw), ba_yaw360(ny_chk)) > 15.0) {
                s_gb.rot_pending = true;
            }
        }
    } else {
        // Visible-camera A/D corner steering (edge-triggered)
        bool phys_l = k->left  && (java_get_key_binding_key_code(jvm, k->left) != 0);
        bool phys_r = k->right && (java_get_key_binding_key_code(jvm, k->right) != 0);
        bool lt = s_gb.key_idle ? (phys_l && !s_gb.prev_left_down)  : (!phys_l && s_gb.prev_left_down);
        bool rt = s_gb.key_idle ? (phys_r && !s_gb.prev_right_down) : (!phys_r && s_gb.prev_right_down);
        s_gb.prev_left_down  = phys_l;
        s_gb.prev_right_down = phys_r;
        if (lt || rt) {
            int delta = s_gb.key_idle ? (lt ? 1 : -1) : (lt ? -1 : 1);
            s_gb.key_idle = !s_gb.key_idle;
            Vec3 pos = java_get_entity_pos_x(jvm, ctx->player);
            float srv_yaw = get_entity_rotation(jvm, ctx->player).yaw;
            s_gb.direction = ba_gb_rotate_dir(s_gb.direction, delta);
            s_gb.reversed  = ba_gb_should_reverse(s_gb.direction, srv_yaw, s_gb.reversed);
            ba_gb_compute_place_point(pos.x, pos.z, s_gb.direction, s_gb.reversed, &s_gb.target_x, &s_gb.target_z);
            if (java_get_entity_on_ground(jvm, ctx->player) != 0) {
                s_gb.rot_pending = true;
            }
        }
    }

    // Track actual solid bridge Y on ground so manual jumps NEVER lose the bridge layer at jump apex!
    Vec3 gb_pos = java_get_entity_pos_x(jvm, ctx->player);
    bool on_ground = java_get_entity_on_ground(jvm, ctx->player) != 0;
    int cur_py = (int)libc_floor(ba_placement_y(jvm, gb_pos.y));
    if (on_ground && !ba_is_air_at(jvm, ctx->world, libc_floor(gb_pos.x), (double)cur_py, libc_floor(gb_pos.z))) {
        s_gb.bridge_y = cur_py;
        s_gb.has_bridge_y = true;
    } else if (!s_gb.has_bridge_y) {
        s_gb.bridge_y = cur_py;
        s_gb.has_bridge_y = true;
    }
    bool phys_jump = k->jump && (java_get_key_binding_key_code(jvm, k->jump) != 0);

    // Keep Y controlled manual jump behavior:
    //   Keep Y ON  -> ALWAYS stay flat at bridge_y (mid-air horizontal placement, zero unintended climb!)
    //   Keep Y OFF -> catch horizontal side face at bridge_y first, and at jump apex over solid bridge_y climb +1 Y!
    bool allow_tower = ba_allow_tower_top(on_ground, phys_jump, true, true, false);

    // Find exact target placement face (jump-aware!) and place reliably on ground AND mid-air!
    BaFaceTarget ft = {};
    ba_find_placement_face_bridge(ctx, s_gb.direction, s_gb.bridge_y, allow_tower, &ft);
    bool just_placed = false;
    bool rot_ready_to_place = ba_rot_synced_for_place(ctx, silent, on_ground ? 14.0f : 40.0f, on_ground ? 16.0f : 42.0f);
    if (rot_ready_to_place) {
        bool hit_ok = ft.valid && ba_looking_at_placement_face(ctx, &ft, s_gb.direction, true, false);
        // Airborne fallback raycast acceptance: if player is manually jumping and crosshair is ALREADY on ANY valid
        // exposed side face at bridge_y (or bridge_y-1 on descent) or top face (when Keep Y is OFF), place IMMEDIATELY!
        if (!hit_ok && !on_ground) {
            void *hit = java_get_minecraft_object_mouse_over(jvm, ctx->minecraft);
            if (hit) {
                if (java_get_moving_object_position_type_ordinal(jvm, hit) == 1) {
                    BlockPos hp = java_get_moving_object_position_block_pos(jvm, hit);
                    unsigned hs = java_get_variant(jvm, hit);
                    Vec3 mot = java_get_entity_motion_x(jvm, ctx->player);
                    double dx_h = abs_d((double)hp.x + 0.5 - gb_pos.x);
                    double dz_h = abs_d((double)hp.z + 0.5 - gb_pos.z);
                    if (hs == 1 && allow_tower && hp.y == s_gb.bridge_y &&
                        dx_h <= 1.35 && dz_h <= 1.35 &&
                        ba_is_air_at(jvm, ctx->world, (double)hp.x, (double)(hp.y + 1), (double)hp.z)) {
                        ft.sup   = hp;
                        ft.side  = 1u;
                        ft.valid = true;
                        hit_ok   = true;
                    } else if (hs >= 2 && dx_h <= 2.35 && dz_h <= 2.35 &&
                               (hp.y == s_gb.bridge_y || (mot.y < -0.04 && hp.y == s_gb.bridge_y - 1))) {
                        int nx = hp.x + (hs == 5 ? 1 : (hs == 4 ? -1 : 0));
                        int nz = hp.z + (hs == 3 ? 1 : (hs == 2 ? -1 : 0));
                        if (ba_is_air_at(jvm, ctx->world, (double)nx, (double)hp.y, (double)nz)) {
                            ft.sup   = hp;
                            ft.side  = hs;
                            ft.valid = true;
                            hit_ok   = true;
                        }
                    }
                }
                ba_del_local(jvm, hit);
            }
        }
        if (hit_ok) {
            ba_trigger_place_click(ctx);
            just_placed = true;
            if (ft.side == 1) {
                s_gb.bridge_y = ft.sup.y + 1;
                s_gb.has_bridge_y = true;
            }
            s_gb.move_timer_t = now;
            ba_find_placement_face_bridge(ctx, s_gb.direction, s_gb.bridge_y, allow_tower, &ft);
        }
    }

    // Update dynamic ray-plane face-aiming rotation target
    float srv_yaw = get_entity_rotation(jvm, ctx->player).yaw;
    float ny = (s_gb.direction < 5)
        ? ba_gb_compute_diag_yaw(jvm, ctx->player, s_gb.target_x, s_gb.target_z, s_gb.direction)
        : ba_gb_compute_cardinal_yaw(jvm, ctx->player, s_gb.direction, s_gb.reversed, s_gb.target_x, s_gb.target_z);
    s_gb.target_yaw = ny;
    s_gb.has_target_rot = true;
    ba_rot_set_gb_dynamic(ny, ft.side == 1 ? 88.5f : 83.0f, ba_yaw_rot_speed(srv_yaw, ny, 8.0), &ft, !on_ground,
                          true, false, 0.55f);

    // Apply Sprint Control (Keep / Off / Jump Only)
    ba_apply_sprint_control(ctx, k, true, false);

    // Wait briefly ONLY on ground if Silent isn't armed yet or server yaw is still turning > 12 deg (NEVER stall mid-air!)
    if ((silent && !is_silent_rotation_active()) ||
        (on_ground && s_gb.rot_pending && ba_ang_dist(ba_yaw360(srv_yaw), ba_yaw360(ny)) > 12.0)) {
        ba_release_move_keys(jvm, k);
        s_safe_edge_active = true;
        if (on_ground && ba_gb_edge_overhang(ctx, s_gb.direction) >= 0.10 && k->sneak) {
            ba_set_key(jvm, k->sneak, true);
        }
        s_keys_dirty = true;
        return;
    }
    s_gb.rot_pending = false;

    ba_gb_update_continuous_input(ctx, k, just_placed, ny);
}

// =========================================================================
// Mode 2: TellyBridge (Sprint-Jump + Airborne 180° GCD Flick + Full Silent)
// =========================================================================

static void ba_tb_compute_target_xz(double hx, double hz, int dir, double *ox, double *oz) {
    double fx = libc_floor(hx), fz = libc_floor(hz);
    if (dir == 6)      { *ox = fx + 0.30; *oz = fz + 0.60; }
    else if (dir == 8) { *ox = fx + 0.70; *oz = fz + 0.40; }
    else if (dir == 7) { *ox = fx + 0.40; *oz = fz + 0.30; }
    else if (dir == 5) { *ox = fx + 0.60; *oz = fz + 0.70; }
    else               { *ox = fx + 0.50; *oz = fz + 0.50; }
}

static void ba_tb_compute_launch_rot(float cur_yaw, int dir, float *oyaw, float *opitch) {
    double yaw = ba_yaw360(cur_yaw);
    double pitch = 90.0;
    if (dir == 6)      yaw = 230.0;
    else if (dir == 8) yaw = 50.0;
    else if (dir == 7) yaw = 320.0;
    else if (dir == 5) yaw = 140.0;
    yaw   += (ba_rand01() < 0.5) ? (-ba_rand01() * 4.0) : (ba_rand01() * 4.0);
    pitch += -ba_rand01() * 5.0;
    *oyaw   = (float)yaw;
    *opitch = (float)pitch;
}

static void ba_tb_repeat_last(int target_n) {
    if (s_tb.path_n <= 0) return;
    Vec3 last = s_tb.path[s_tb.path_n - 1];
    if (target_n > 12) target_n = 12;
    s_tb.path_n = target_n;
    for (int i = 0; i < target_n; i++) s_tb.path[i] = last;
}

static Vec3 ba_tb_advance_pos(Vec3 p, int path_sz) {
    if (s_tb.bridge_level != 0 && path_sz == 4) p.y += 1.0;
    else if (s_tb.direction == 6) p.x += 1.0;
    else if (s_tb.direction == 8) p.x -= 1.0;
    else if (s_tb.direction == 7) p.z += 1.0;
    else if (s_tb.direction == 5) p.z -= 1.0;
    return p;
}

static bool ba_tb_next_aim_point(Vec3 *out) {
    if (s_tb.path_n <= 0) return false;
    Vec3 last = s_tb.path[s_tb.path_n - 1];
    if (s_tb.bridge_level != 0 && s_tb.path_n == 4) {
        *out = ba_compute_elevated_aim_point(last, 0.2, s_tb.direction);
    } else {
        *out = ba_compute_placement_aim_point(last, 0.3, 0.2, s_tb.direction);
    }
    return true;
}

static void ba_tb_update_rot_target(Ctx *ctx) {
    Vec3 aim;
    if (!ba_tb_next_aim_point(&aim)) return;
    if (s_rot.mode != BA_ROT_POINT || !s_tb.has_last_aim ||
        libc_floor(s_tb.last_aim.x) != libc_floor(aim.x) ||
        libc_floor(s_tb.last_aim.y) != libc_floor(aim.y) ||
        libc_floor(s_tb.last_aim.z) != libc_floor(aim.z)) {
        s_tb.last_aim = aim;
        s_tb.has_last_aim = true;
        Vec3 place = s_tb.path[s_tb.path_n - 1];
        float spd = ba_dir_rot_speed(get_entity_rotation(ctx->jvm, ctx->player).yaw, s_tb.direction);
        ba_rot_set_point(aim, spd, s_tb.direction, place, true);
    }
}

static bool ba_tb_reached_edge(void *jvm, void *player, Vec3 last_blk) {
    Vec3 pos = java_get_entity_pos_x(jvm, player);
    if (s_tb.direction == 6) return (pos.x - (last_blk.x + 0.80)) >= -0.05;
    if (s_tb.direction == 8) return (pos.x - (last_blk.x + 0.20)) <=  0.05;
    if (s_tb.direction == 7) return (pos.z - (last_blk.z + 0.80)) >= -0.05;
    if (s_tb.direction == 5) return (pos.z - (last_blk.z + 0.20)) <=  0.05;
    return false;
}

static bool ba_tb_passed_edge(void *jvm, void *player) {
    if (s_tb.path_n <= 0) return false;
    Vec3 pos = java_get_entity_pos_x(jvm, player);
    Vec3 last = s_tb.path[s_tb.path_n - 1];
    if (s_tb.direction == 6) return (pos.x - (last.x + 1.0)) < -0.1 && abs_d(pos.z - (last.z + 0.6)) <= 0.15;
    if (s_tb.direction == 8) return (pos.x -  last.x)        >  0.1 && abs_d(pos.z - (last.z + 0.4)) <= 0.15;
    if (s_tb.direction == 7) return (pos.z - (last.z + 1.0)) < -0.1 && abs_d(pos.x - (last.x + 0.4)) <= 0.15;
    if (s_tb.direction == 5) return (pos.z -  last.z)        >  0.1 && abs_d(pos.x - (last.x + 0.6)) <= 0.15;
    return false;
}

static bool ba_tb_ground_clear(Ctx *ctx) {
    void *jvm = ctx->jvm;
    if (!java_get_entity_on_ground(jvm, ctx->player)) return false;
    Vec3 pos = java_get_entity_pos_x(jvm, ctx->player);
    double sx = pos.x, sz = pos.z;
    if (s_tb.direction == 6)      sx += 0.15;
    else if (s_tb.direction == 8) sx -= 0.15;
    else if (s_tb.direction == 7) sz += 0.15;
    else if (s_tb.direction == 5) sz -= 0.15;
    else return true;
    return !ba_is_air_at(jvm, ctx->world, sx, ba_placement_y(jvm, pos.y), sz);
}

static bool ba_tb_looking_at_placement(Ctx *ctx) {
    if (s_tb.path_n <= 0) return false;
    void *jvm = ctx->jvm;
    void *hit = java_get_minecraft_object_mouse_over(jvm, ctx->minecraft);
    if (!hit) return false;
    bool ok = false;
    if (java_get_moving_object_position_type_ordinal(jvm, hit) == 1) {
        BlockPos hp = java_get_moving_object_position_block_pos(jvm, hit);
        Vec3 tgt = s_tb.path[s_tb.path_n - 1];
        if ((int)libc_floor(tgt.x) == hp.x && (int)libc_floor(tgt.y) == hp.y && (int)libc_floor(tgt.z) == hp.z) {
            unsigned side = java_get_variant(jvm, hit);
            bool need_top = (s_tb.bridge_level != 0 && s_tb.path_n == 4);
            unsigned want_side = ba_cardinal_to_side(s_tb.direction);
            ok = need_top ? (side == 1) : (want_side != 0 ? (side == want_side) : (side > 1));
        }
    }
    ba_del_local(jvm, hit);
    return ok;
}

static int ba_tb_rand_height_thresh(void) {
    int cfg = (int)(bridge_assist_telly_y_inc_setting.value + 0.5f);
    if (cfg <= 0) return 0;
    double r = ba_rand01();
    if (r < 0.15) return cfg + 1;
    if (r < 0.25) return cfg - 1;
    return cfg;
}

static void ba_tb_prune_and_extend(Ctx *ctx) {
    void *jvm = ctx->jvm;
    int min_idx = s_tb.path_n - 3;
    if (min_idx < 0) min_idx = 0;
    for (int i = s_tb.path_n - 1; i >= min_idx; i--) {
        if (!ba_is_air_at(jvm, ctx->world, s_tb.path[i].x, s_tb.path[i].y, s_tb.path[i].z)) break;
        s_tb.has_last_aim = false;
        s_tb.path_n--;
    }
    if (s_tb.path_n <= 0) return;

    Vec3 next = ba_tb_advance_pos(s_tb.path[s_tb.path_n - 1], s_tb.path_n);
    if (!ba_is_air_at(jvm, ctx->world, next.x, next.y, next.z)) {
        if (s_tb.path_n >= 6) s_tb.path_n = 0;
        if (s_tb.path_n < 16) s_tb.path[s_tb.path_n++] = next;
        ba_rot_release();
    }
}

static void ba_tb_engage_now(Ctx *ctx, const BaKeys *k, Vec3 anchor_blk, int cur_dir, int held_id) {
    void *jvm = ctx->jvm;
    bridge_assist_sneak_held_by_us = 0;

    Vec3 pos = java_get_entity_pos_x(jvm, ctx->player);
    Vec3 mot = java_get_entity_motion_x(jvm, ctx->player);
    bool on_ground = java_get_entity_on_ground(jvm, ctx->player) != 0;
    double axis_spd = (cur_dir == 6) ? mot.x : (cur_dir == 8) ? -mot.x : (cur_dir == 7) ? mot.z : -mot.z;
    BlockPos anchor_bp = BlockPos{(int)libc_floor(anchor_blk.x), (int)libc_floor(anchor_blk.y), (int)libc_floor(anchor_blk.z)};
    double dist_edge = ba_dist_to_face(pos, anchor_bp, ba_cardinal_to_side(cur_dir));
    // Momentum-preserving direct launch in Silent mode when already running fast toward edge with >=0.18 runway!
    bool fast_launch = ba_silent_enabled() && on_ground && (axis_spd >= 0.20) && (dist_edge >= 0.18);

    s_tb.direction = cur_dir;
    s_tb.path_n    = 1;
    s_tb.path[0]   = anchor_blk;
    s_tb.manual_blocks = 0;
    s_tb.activation_item_id  = held_id;
    s_tb.has_initial_place   = false;
    s_hint_time              = 0.0;
    s_has_expected_rot       = false;
    ba_mouse_hist_reset();

    if (ba_silent_enabled()) ba_silent_engage(false);
    float cy = get_entity_rotation(jvm, ctx->player).yaw;
    float ly, lp;
    ba_tb_compute_launch_rot(cy, cur_dir, &ly, &lp);
    ba_rot_set_fixed(ly, lp, ba_yaw_rot_speed(cy, ly, 8.0), 0.5f, false);

    if (fast_launch) {
        // Carry existing sprint momentum straight off the edge without backing up!
        s_tb.bridging_active     = true;
        s_tb.bridge_level        = 0;
        s_tb.manual_act_complete = false;
        s_tb.was_airborne        = false;
        s_tb.consec_height_inc   = 0;
        if (k->sneak) ba_set_key(jvm, k->sneak, false);
        if (k->sprint) ba_set_key(jvm, k->sprint, true);
        Vec3 off = ba_offset_pos(anchor_blk, 4, cur_dir);
        double tx, tz;
        ba_tb_compute_target_xz(off.x, off.z, cur_dir, &tx, &tz);
        ba_task_submit(tx, tz, false, false, true, false, 0.20, 0);
        s_keys_dirty = true;
    } else {
        // Slow/stopped near edge: brake safely and back up briefly to build clean sprint runway
        ba_release_move_keys(jvm, k);
        bool edge_soon = on_ground && (ba_gb_edge_overhang(ctx, cur_dir) >= 0.08);
        if (k->sneak) ba_set_key(jvm, k->sneak, edge_soon);
        s_keys_dirty = true;
        Vec3 prev_blk = ba_offset_pos(anchor_blk, -1, cur_dir);
        Vec3 base_blk = ba_is_air_at(jvm, ctx->world, prev_blk.x, prev_blk.y, prev_blk.z) ? anchor_blk : prev_blk;
        Vec3 anchor = ba_compute_elevated_aim_point(base_blk, 0.0, cur_dir);
        double tx, tz;
        ba_tb_compute_target_xz(anchor.x, anchor.z, cur_dir, &tx, &tz);
        ba_task_submit(tx, tz, false, false, true, true, 0.16, 35);
        s_tb.manual_act_complete = true;
    }
    starline_logf("bridge_assist: TellyBridge activated dir=%d silent=%d fast=%d item=%d",
                cur_dir, (int)ba_silent_enabled(), (int)fast_launch, held_id);
}

static bool ba_tb_evaluate_activation(Ctx *ctx, const BaKeys *k) {
    void *jvm = ctx->jvm;
    if (ba_combat_yield_active(ctx, k->gs) || !ba_trigger_held(jvm, k) || !ba_look_down_ok(ctx, false)) {
        s_tb.has_initial_place = false;
        s_tb.manual_blocks = 0;
        return true;
    }

    Vec3 pos = java_get_entity_pos_x(jvm, ctx->player);
    double py = ba_placement_y(jvm, pos.y);
    Vec3 pblk = vec3_make(libc_floor(pos.x), py, libc_floor(pos.z));
    bool on_ground = java_get_entity_on_ground(jvm, ctx->player) != 0;
    bool cliff_req = ba_cliff_check_required(jvm, k);
    bool explicit_trig = (ba_trigger_mode() != 0u);

    // Silent Mode: smart drop-depth + edge-proximity activation + auto-switch from non-block!
    if (ba_silent_enabled()) {
        int dir = ba_silent_input_dir(ctx, k, false, s_tb.direction);
        bool trigger = false;
        BaFaceTarget ft = {};
        if (dir != 0 && on_ground && ba_find_placement_face(ctx, dir, &ft) && ft.valid) {
            bool real_cliff  = !cliff_req || ba_face_has_drop2(ctx, ft.sup, ft.side);
            Vec3 mot         = java_get_entity_motion_x(jvm, ctx->player);
            double dist      = ba_dist_to_face(pos, ft.sup, ft.side);
            double dist_next = ba_dist_to_face(vec3_add(pos, mot), ft.sup, ft.side);
            trigger = (!real_cliff)
                    ? (dist <= 0.02)
                    : (dist <= 0.42 || (dist_next <= 0.20 && dist_next < dist));
        }

        int held_id = -1;
        if (!ba_resolve_block_ready(ctx, 0, false, explicit_trig || trigger, &held_id)) {
            s_tb.has_initial_place = false;
            s_tb.manual_blocks = 0;
            return true;
        }
        if (trigger && dir != 0) {
            Vec3 anchor_v = vec3_make((double)ft.sup.x, (double)ft.sup.y, (double)ft.sup.z);
            ba_tb_engage_now(ctx, k, anchor_v, dir, held_id);
            return false;
        }
        return true;
    }

    // Visible-camera Mode
    float cur_yaw = get_entity_rotation(jvm, ctx->player).yaw;
    bool fresh_hint = (s_hint_dir >= 5 && s_hint_dir <= 8 && (time_now() - s_hint_time) < 0.65 &&
                       abs_d(s_hint_blk.y - py) < 0.5);
    int cur_dir = fresh_hint ? s_hint_dir
                             : ba_cardinal_dir_hysteresis(cur_yaw, s_tb.has_initial_place ? s_tb.direction : 0);
    if (s_tb.direction != 0 && cur_dir != s_tb.direction) {
        s_tb.has_initial_place = false;
        s_tb.manual_blocks = 0;
    }
    s_tb.direction = cur_dir;

    Vec3 one = ba_offset_pos(pblk, 1, cur_dir);
    Vec3 two = ba_offset_pos(pblk, 2, cur_dir);
    int act_req = ba_trigger_is_toggle() ? 0 : (int)(bridge_assist_activation_blocks_setting.value + 0.5f);
    if (act_req < 0) act_req = 0;

    bool phys_back = k->back && (java_get_key_binding_key_code(jvm, k->back) != 0);
    bool near_vis_edge = phys_back && !ba_is_air_at(jvm, ctx->world, pblk.x, pblk.y, pblk.z) &&
                         ba_is_air_at(jvm, ctx->world, one.x, one.y, one.z);

    int held_id = -1;
    if (!ba_resolve_block_ready(ctx, 0, false, explicit_trig || near_vis_edge || (phys_back && s_tb.has_initial_place), &held_id)) {
        s_tb.has_initial_place = false;
        s_tb.manual_blocks = 0;
        return true;
    }

    if (act_req == 0) {
        if (phys_back && on_ground && !ba_is_air_at(jvm, ctx->world, pblk.x, pblk.y, pblk.z) &&
            ba_is_air_at(jvm, ctx->world, one.x, one.y, one.z)) {
            ba_tb_engage_now(ctx, k, pblk, cur_dir, held_id);
            return false;
        }
        return true;
    }

    if (fresh_hint && !s_tb.has_initial_place && !ba_is_air_at(jvm, ctx->world, s_hint_blk.x, s_hint_blk.y, s_hint_blk.z)) {
        s_tb.initial_place = s_hint_blk;
        s_tb.has_initial_place = true;
        s_hint_time = 0.0;
    }

    if (!s_tb.has_initial_place && on_ground) {
        if (ba_is_air_at(jvm, ctx->world, pblk.x, pblk.y, pblk.z))   { s_tb.initial_place = pblk; s_tb.has_initial_place = true; }
        else if (ba_is_air_at(jvm, ctx->world, one.x, one.y, one.z)) { s_tb.initial_place = one;  s_tb.has_initial_place = true; }
        else if (ba_is_air_at(jvm, ctx->world, two.x, two.y, two.z)) { s_tb.initial_place = two;  s_tb.has_initial_place = true; }
    } else if (s_tb.has_initial_place) {
        if (!ba_is_air_at(jvm, ctx->world, s_tb.initial_place.x, s_tb.initial_place.y, s_tb.initial_place.z)) {
            s_tb.manual_blocks++;
            if (s_tb.manual_blocks >= act_req) {
                ba_tb_engage_now(ctx, k, s_tb.initial_place, cur_dir, held_id);
                return false;
            }
            Vec3 next = ba_offset_pos(s_tb.initial_place, 1, cur_dir);
            if (ba_is_air_at(jvm, ctx->world, next.x, next.y, next.z)) {
                s_tb.initial_place = next;
            } else {
                s_tb.has_initial_place = false;
                s_tb.manual_blocks = 0;
            }
        } else if (ba_has_drifted(s_tb.initial_place, pblk, cur_dir, act_req, s_tb.manual_blocks)) {
            s_tb.has_initial_place = false;
            s_tb.manual_blocks = 0;
        }
    }
    return true;
}

static void ba_tb_submit_forward(bool initial_move) {
    if (s_tb.path_n <= 0) return;
    int dist = initial_move ? (s_tb.manual_act_complete ? 4 : 3) : 2;
    Vec3 off = ba_offset_pos(s_tb.path[s_tb.path_n - 1], dist, s_tb.direction);
    double tx, tz;
    ba_tb_compute_target_xz(off.x, off.z, s_tb.direction, &tx, &tz);
    ba_task_submit(tx, tz, false, false, true, false, 0.20, 0);
}

static void ba_telly_tick(Ctx *ctx, const BaKeys *k) {
    void *jvm = ctx->jvm;
    bool silent = ba_silent_enabled();
    s_bridging_owns_rc   = s_tb.bridging_active;
    s_bridging_owns_move = (!s_tb.reset_pending);
    s_safe_edge_active   = false;
    s_suppress_sprint    = false;
    s_tower_active       = false;

    if (s_tb.reset_pending) {
        if (s_tb.bridging_active || s_tb.path_n > 0) {
            ba_release_all_controls(ctx, true, true);
            ba_tb_clear_active_fields();
            ba_slot_schedule_restore(ctx, false);
        }
        ba_silent_tick_snapback(ctx);
        s_bridging_owns_rc   = false;
        s_bridging_owns_move = false;

        if (ba_combat_yield_active(ctx, k->gs) || ba_damage_pause_active(ctx, false)) {
            ba_slot_schedule_restore(ctx, true);
            return;
        }

        s_tb.reset_pending = ba_tb_evaluate_activation(ctx, k);
        if (s_tb.reset_pending) {
            bool keep_slot = (ba_trigger_mode() != 0u) && ba_trigger_held(jvm, k) && ba_look_down_ok(ctx, false);
            if (!keep_slot && s_has_saved_slot) {
                ba_slot_schedule_restore(ctx, false);
            }
            ba_slot_tick_restore(ctx, k, keep_slot);
            if (!s_silent_snapback) {
                ba_run_edge_sneak_fallback(ctx, k);
            }
        }
        return;
    }

    // Combat-priority yield (Attack key pressed) OR Damage Pause: immediately yield and restore slot!
    if (ba_combat_yield_active(ctx, k->gs) || ba_damage_pause_active(ctx, true)) {
        ba_release_all_controls(ctx, true, false);
        ba_tb_clear_active_fields();
        s_tb.reset_pending = true;
        ba_slot_schedule_restore(ctx, true);
        return;
    }

    if (silent) ba_silent_engage(false);

    // Unified block check + seamless hotbar stack refill
    int tb_held = -1;
    if (!ba_resolve_block_ready(ctx, s_tb.activation_item_id, true, true, &tb_held)) {
        if (s_block_grace_ticks <= 0) {
            ba_release_all_controls(ctx, true, true);
            s_tb.reset_pending = true;
            if (s_hud_total_blocks == 0) ba_handle_block_depletion(ctx);
            else                         ba_slot_schedule_restore(ctx, false);
            return;
        }
    } else if (tb_held > 0) {
        s_tb.activation_item_id = tb_held;
    }

    if (s_tb.bridging_active && ba_rot_synced_for_place(ctx, silent, 30.0f, 30.0f) && ba_tb_looking_at_placement(ctx)) {
        ba_trigger_place_click(ctx);
        ba_tb_prune_and_extend(ctx);
        if (!java_get_entity_on_ground(jvm, ctx->player)) {
            ba_tb_update_rot_target(ctx);
        }
    }

    // Should-reset safety checks (respects Trigger + Look down + FreeLook!)
    bool move_ok = silent ? ba_any_phys_move(jvm, k)
                          : (k->back && (java_get_key_binding_key_code(jvm, k->back) != 0));
    bool cond_ok = ba_trigger_held(jvm, k) && ba_look_down_ok(ctx, true);
    if (!move_ok || !cond_ok) {
        if (s_tb.bridging_active && !ba_tb_ground_clear(ctx)) {
            // Delay exit until safely on solid ground
        } else {
            ba_release_all_controls(ctx, true, true);
            s_tb.reset_pending = true;
            ba_slot_schedule_restore(ctx, false);
            return;
        }
    }

    if (!silent && free_look_active != 1 && s_tb.bridging_active && ba_mouse_hist_sum() >= 25.0f) {
        ba_release_all_controls(ctx, true, false);
        s_tb.reset_pending = true;
        ba_slot_schedule_restore(ctx, false);
        return;
    }

    // Suppress slow physical sneak while actively TellyBridging with Trigger == Hold Sneak!
    if (ba_trigger_is_sneak() && s_tb.bridging_active && k->sneak) {
        ba_set_key(jvm, k->sneak, false);
        s_keys_dirty = true;
    }

    bool on_ground = java_get_entity_on_ground(jvm, ctx->player) != 0;

    bool waiting_launch_turn = false;
    if (s_tb.bridging_active && on_ground && s_tb.bridge_level == 0 && s_rot.mode == BA_ROT_FIXED) {
        if (silent && !is_silent_rotation_active()) {
            waiting_launch_turn = true;
        } else {
            float cy = get_entity_rotation(jvm, ctx->player).yaw;
            if (ba_ang_dist(ba_yaw360(cy), ba_yaw360(s_rot.target_yaw)) > 18.0) {
                waiting_launch_turn = true;
            }
        }
    }

    if (waiting_launch_turn) {
        ba_release_move_keys(jvm, k);
        if (k->sprint) ba_set_key(jvm, k->sprint, true);
        s_keys_dirty = true;
    } else if (s_task.active) {
        ba_task_tick(ctx, k);
    }

    if (!s_tb.bridging_active && s_task.completed) {
        s_tb.bridging_active = true;
        s_bridging_owns_rc   = true;
    }
    if (!s_tb.bridging_active) return;

    if (!on_ground) s_tb.was_airborne = true;

    ba_tb_prune_and_extend(ctx);

    if (on_ground && (s_tb.manual_act_complete || s_tb.was_airborne)) {
        Vec3 mot = java_get_entity_motion_x(jvm, ctx->player);
        double axis_spd = (s_tb.direction % 2 == 0) ? abs_d(mot.x) : abs_d(mot.z);
        bool has_mot = axis_spd >= 0.1;

        s_tb.bridge_level = (s_tb.manual_act_complete || (!has_mot && ba_tb_passed_edge(jvm, ctx->player))) ? 0 : 1;
        bool was_manual = s_tb.manual_act_complete;
        s_tb.manual_act_complete = false;
        s_tb.has_last_aim        = false;

        bool handled_flat = false;
        if (s_tb.consec_height_inc >= ba_tb_rand_height_thresh() && s_tb.bridge_level == 1) {
            int y_cfg = (int)(bridge_assist_telly_y_inc_setting.value + 0.5f);
            if (y_cfg == 0 && axis_spd >= 0.6) {
                ba_tb_submit_forward(false);
                ba_tb_repeat_last(5);
                s_tb.was_airborne = false;
                s_tb.has_vert_target = false;
                handled_flat = true;
            } else {
                s_tb.bridge_level = 0;
                if (!s_tb.has_vert_target && s_tb.path_n > 0) {
                    s_tb.vert_target = ba_compute_elevated_aim_point(
                        ba_offset_pos(s_tb.path[s_tb.path_n - 1], 1, s_tb.direction), 0.0, s_tb.direction);
                    s_tb.has_vert_target = true;
                    double tx, tz;
                    ba_tb_compute_target_xz(s_tb.vert_target.x, s_tb.vert_target.z, s_tb.direction, &tx, &tz);
                    ba_task_submit(tx, tz, false, false, true, true, 0.16, 30);
                }
                ba_tb_repeat_last(1);
                ba_tb_update_rot_target(ctx);
                return;
            }
        }

        s_tb.has_vert_target = false;
        if (!handled_flat) {
            if (s_tb.bridge_level == 0) {
                float cy = get_entity_rotation(jvm, ctx->player).yaw;
                float ly, lp;
                ba_tb_compute_launch_rot(cy, s_tb.direction, &ly, &lp);
                ba_rot_set_fixed(ly, lp, ba_yaw_rot_speed(cy, ly, 8.0), 0.5f, false);
                ba_set_key(jvm, k->sprint, true);
                s_tb.manual_act_complete = was_manual;
                ba_tb_submit_forward(true);
                s_tb.manual_act_complete = false;
                ba_tb_repeat_last(1);
                s_tb.was_airborne = false;
                s_tb.consec_height_inc = 0;
                s_keys_dirty = true;
            } else {
                ba_tb_submit_forward(false);
                ba_tb_repeat_last(4);
                s_tb.consec_height_inc++;
                s_tb.was_airborne = false;
            }
        }
    }

    if (!on_ground) {
        ba_tb_update_rot_target(ctx);
    }

    if (s_tb.path_n > 0) {
        Vec3 last = s_tb.path[s_tb.path_n - 1];
        Vec3 mot_now = java_get_entity_motion_x(jvm, ctx->player);
        double cur_spd = (s_tb.direction % 2 == 0) ? abs_d(mot_now.x) : abs_d(mot_now.z);
        bool sprinting = java_call_entity_is_sprinting(jvm, ctx->player) != 0;
        bool at_edge = ba_tb_reached_edge(jvm, ctx->player, last);
        if (on_ground && (s_tb.bridge_level != 0 || sprinting || cur_spd >= 0.16) && at_edge) {
            if (k->sneak) ba_set_key(jvm, k->sneak, false);
            ba_set_key(jvm, k->jump, true);
            s_keys_dirty = true;
            return;
        }
        if (on_ground && s_tb.bridge_level == 0 && !sprinting && cur_spd < 0.16 && at_edge) {
            // Avoid freezing at edge forever: step back slightly onto runway to rebuild sprint launch!
            if (!s_task.active) {
                Vec3 prev_blk = ba_offset_pos(last, -1, s_tb.direction);
                Vec3 base_blk = ba_is_air_at(jvm, ctx->world, prev_blk.x, prev_blk.y, prev_blk.z) ? last : prev_blk;
                double tx, tz;
                ba_tb_compute_target_xz(base_blk.x, base_blk.z, s_tb.direction, &tx, &tz);
                ba_task_submit(tx, tz, false, false, true, true, 0.18, 20);
                s_tb.bridging_active = false;
                s_tb.manual_act_complete = true;
            }
            bool danger = (bridge_assist_edge_check(jvm, k->gs, ctx->world, ctx->player) != 0);
            if (k->sneak && danger) ba_set_key(jvm, k->sneak, true);
        }
        if (k->jump && is_key_down(jvm, k->jump)) {
            ba_set_key(jvm, k->jump, false);
            s_keys_dirty = true;
        }
        if (k->sprint && !is_key_down(jvm, k->sprint)) {
            ba_set_key(jvm, k->sprint, true);
            s_keys_dirty = true;
        }
    }
}

// =========================================================================
// Event 9 / Event 10 (NanoVG HUD): Block Counter Pill Below Crosshair
// =========================================================================
extern "C" void bridge_assist_hud_tick(BaHudFlagEvt *hook) {
    if (!hook) return;
    if (bridge_assist_block_hud_setting.value != 0 && s_hud_in_game &&
        (s_hud_want_show || s_hud_alpha > 0.01f)) {
        hook->flags |= 3u;
    }
}

extern "C" void bridge_assist_hud_render(BaHudRenderEvt *h) {
    if (!h || !h->ui || !h->ui->dl) return;
    if (bridge_assist_block_hud_setting.value == 0 || !s_hud_in_game) {
        s_hud_alpha = 0.0f;
        return;
    }

    float dt = clamp_f(h->dt, 0.001f, 0.05f);
    float target_a = s_hud_want_show ? 1.0f : 0.0f;
    s_hud_alpha += (target_a - s_hud_alpha) * clamp_f(dt * 12.0f, 0.0f, 1.0f);
    if (s_hud_alpha < 0.015f) {
        if (!s_hud_want_show) s_hud_alpha = 0.0f;
        return;
    }

    BaUi *ui = h->ui;
    void *nvg = ui->dl;
    float gui_scale = (ui->scale > 0.01f) ? ui->scale : 1.0f;
    float screen_w  = (ui->px_w > 0) ? (float)ui->px_w : (ui->width * gui_scale);
    float screen_h  = (ui->px_h > 0) ? (float)ui->px_h : (ui->height * gui_scale);

    int count = s_hud_total_blocks;
    if (count < 0) count = 0;

    char num_buf[16];
    log_fmt(num_buf, sizeof(num_buf), "%d", count);
    const char *unit_txt = (count == 1) ? " block" : " blocks";

    // Color-coded count: Emerald (>=32), Amber (16..31), Red (1..15), Pulsing bright red (0)
    float cr = 0.30f, cg = 0.88f, cb = 0.52f;
    float num_a = s_hud_alpha;
    if (count == 0) {
        cr = 1.00f; cg = 0.28f; cb = 0.28f;
        float pulse = 0.55f + 0.45f * libc_sinf((float)(ui->t * 8.0));
        num_a *= pulse;
    } else if (count < 16) {
        cr = 0.96f; cg = 0.34f; cb = 0.34f;
    } else if (count < 32) {
        cr = 0.96f; cg = 0.76f; cb = 0.26f;
    }

    nvg_Save(nvg);
    nvg_Scale(nvg, 1.0f / gui_scale, 1.0f / gui_scale);
    set_draw_color(ui, 0);
    nvg_FontSize(nvg, 14.0f);
    nvg_TextAlign(nvg, 17); // NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE (1 | 16)

    BaNvgMeasure m_num = {}, m_unit = {};
    nvg_text_bounds(nvg, 0.0f, 0.0f, num_buf, nullptr, &m_num);
    nvg_text_bounds(nvg, 0.0f, 0.0f, unit_txt, nullptr, &m_unit);

    float pad_x  = 9.0f;
    float pill_w = pad_x + m_num.w + m_unit.w + pad_x;
    float pill_h = 22.0f;
    float px     = (screen_w - pill_w) * 0.5f;
    float py     = screen_h * 0.5f + 22.0f + (1.0f - s_hud_alpha) * 4.0f;
    float rad    = 6.0f;

    // Pure black translucent rounded container (no border, no status dot)
    nvg_BeginPath(nvg);
    nvg_RoundedRectVarying(nvg, px, py, pill_w, pill_h, rad, rad, rad, rad);
    nvg_FillColor(nvg, nvg_rgba_f(0.0f, 0.0f, 0.0f, 0.72f * s_hud_alpha));
    nvg_Fill(nvg);

    // Centered count + unit text
    float tx = px + pad_x;
    float ty = py + pill_h * 0.5f + 0.5f;
    nvg_FillColor(nvg, nvg_rgba_f(cr, cg, cb, num_a));
    nvg_text(nvg, tx, ty, num_buf, nullptr);
    nvg_FillColor(nvg, nvg_rgba_f(0.82f, 0.85f, 0.90f, 0.85f * s_hud_alpha));
    nvg_text(nvg, tx + m_num.w, ty, unit_txt, nullptr);

    nvg_Restore(nvg);
}

// =========================================================================
// Event 5 (Toggle): Clean Enable Reset / Disable Physical Key & Silent Restore
// =========================================================================
extern "C" void bridge_assist_disable(EvHook *hook) {
    if (!hook || hook->ev != bridge_assist_module_descriptor) return;
    Ctx *ctx = hook->ctx;
    if (hook->on == 1) {
        ba_gb_reset_state();
        ba_tb_reset_state();
        ba_silent_hard_release();
        ba_task_cancel();
        ba_mouse_hist_reset();
        s_legit_dir          = 0;
        s_legit_hold_ticks   = 0;
        s_legit_has_bridge_y = false;
        s_legit_place_cd     = 0;
        s_legit_face_dwell   = 0;
        s_legit_held_item_id = 0;
        s_legit_vis_item_id  = 0;
        s_legit_vis_active   = false;
        s_legit_yaw_drift    = 0.0f;
        s_legit_yaw_goal     = 0.0f;
        s_legit_y_drift      = 0.0f;
        s_legit_y_goal       = 0.0f;
        s_has_last_sent_rot  = false;
        s_silent_sent_ticks  = 0;
        s_block_grace_ticks  = 0;
        s_bridging_owns_rc   = false;
        s_bridging_owns_move = false;
        s_our_place_clicks   = 0;
        s_has_expected_rot   = false;
        s_safe_edge_active      = false;
        s_safe_edge_grace_ticks = 0;
        s_suppress_sprint       = false;
        s_prev_hurt_time        = 0;
        s_damage_pause_ticks    = 0;
        s_tower_active          = false;
        s_tower_just_placed_y   = -9999;
        s_has_saved_slot        = false;
        s_saved_slot            = -1;
        s_switched_to_slot      = -1;
        s_restore_delay_ticks   = 0;
        s_last_mode          = bridge_assist_mode_setting.value;
        s_last_silent        = bridge_assist_silent_setting.value;
        return;
    }

    ba_release_all_controls(ctx, true, false);
    ba_slot_restore_now(ctx);
    ba_gb_reset_state();
    ba_tb_reset_state();
    s_legit_dir = 0;
    s_legit_hold_ticks = 0;
    s_legit_has_bridge_y = false;
    s_legit_place_cd = 0;
    s_legit_face_dwell = 0;
    s_legit_held_item_id = 0;
    s_legit_vis_item_id = 0;
    s_legit_vis_active = false;
    s_legit_yaw_drift = 0.0f;
    s_legit_yaw_goal = 0.0f;
    s_legit_y_drift = 0.0f;
    s_legit_y_goal = 0.0f;
    s_has_last_sent_rot = false;
    s_silent_sent_ticks = 0;
    s_block_grace_ticks = 0;
    s_has_expected_rot = false;
    s_fallback_sneak_active = false;
    s_safe_edge_active      = false;
    s_safe_edge_grace_ticks = 0;
    s_suppress_sprint       = false;
    s_damage_pause_ticks    = 0;
    s_tower_active          = false;
    s_tower_just_placed_y   = -9999;
    s_hud_want_show         = false;
    s_hud_alpha             = 0.0f;
    if (bridge_assist_sneak_held_by_us & 1) {
        void *gs = get_game_settings(ctx->jvm, ctx->minecraft);
        void *sneak_key = gs ? java_get_game_settings_sneak_key(ctx->jvm, gs) : nullptr;
        if (sneak_key) {
            java_set_key_binding_pressed(ctx->jvm, sneak_key, java_get_key_binding_key_code(ctx->jvm, sneak_key));
            ba_del_local(ctx->jvm, sneak_key);
        }
        ba_del_local(ctx->jvm, gs);
        bridge_assist_sneak_held_by_us = 0;
    }
}

// =========================================================================
// Event 0x12 (Post-Tick): C03 Sync Capture, Zero-Lag Face Refresh & Mouse Flick
// =========================================================================
extern "C" void bridge_assist_on_late_tick(Hook *hook) {
    if (!hook || !hook->ctx) return;
    Ctx *ctx = hook->ctx;
    unsigned mode = bridge_assist_mode_setting.value;

    // Capture exact rotation just transmitted by World.updateEntities() -> onUpdateWalkingPlayer()!
    if (ctx->in_game == 1 && ctx->player) {
        s_last_sent_rot     = get_entity_rotation(ctx->jvm, ctx->player);
        s_has_last_sent_rot = true;
        if (is_silent_rotation_active()) {
            if (s_silent_sent_ticks < 1000) s_silent_sent_ticks++;
        } else {
            s_silent_sent_ticks = 0;
        }

        // Zero-lag post-movement refresh of BA_ROT_GB_DYNAMIC face target so every render frame between
        // Tick N and Tick N+1 aims at pos_N / on_ground_N (eliminates 1-tick jump & edge aim lag!).
        if (s_rot.mode == BA_ROT_GB_DYNAMIC && ctx->world) {
            bool on_ground = java_get_entity_on_ground(ctx->jvm, ctx->player) != 0;
            s_rot.gb_airborne = !on_ground;
            int ref_dir = 0, ref_by = 0;
            bool allow_tower = false;
            if (mode == 1 && !s_gb.activation_pending && s_gb.direction != 0) {
                ref_dir = s_gb.direction;
                Vec3 p = java_get_entity_pos_x(ctx->jvm, ctx->player);
                int cpy = (int)libc_floor(ba_placement_y(ctx->jvm, p.y));
                if (on_ground && !ba_is_air_at(ctx->jvm, ctx->world, libc_floor(p.x), (double)cpy, libc_floor(p.z))) {
                    s_gb.bridge_y = cpy;
                    s_gb.has_bridge_y = true;
                }
                ref_by = s_gb.has_bridge_y ? s_gb.bridge_y : cpy;
                void *gs = get_game_settings(ctx->jvm, ctx->minecraft);
                void *jk = gs ? get_held_item(ctx->jvm, gs) : nullptr;
                bool phys_j = jk && (java_get_key_binding_key_code(ctx->jvm, jk) != 0);
                ba_del_local(ctx->jvm, jk);
                ba_del_local(ctx->jvm, gs);
                allow_tower = ba_allow_tower_top(on_ground, phys_j, true, true, false);
            } else if (mode == 0 && ba_silent_enabled() && s_legit_dir != 0 && s_legit_hold_ticks > 0 && !s_tower_active) {
                ref_dir = s_legit_dir;
                Vec3 p = java_get_entity_pos_x(ctx->jvm, ctx->player);
                int cpy = (int)libc_floor(ba_placement_y(ctx->jvm, p.y));
                if (on_ground && !ba_is_air_at(ctx->jvm, ctx->world, libc_floor(p.x), (double)cpy, libc_floor(p.z))) {
                    s_legit_bridge_y = cpy;
                    s_legit_has_bridge_y = true;
                }
                ref_by = s_legit_has_bridge_y ? s_legit_bridge_y : cpy;
                BaKeys lk;
                bool phys_j = false, moving = true;
                if (ba_keys_acquire(ctx, &lk)) {
                    phys_j = lk.jump && (java_get_key_binding_key_code(ctx->jvm, lk.jump) != 0);
                    moving = ba_any_phys_move(ctx->jvm, &lk);
                    ba_keys_release(ctx, &lk);
                }
                allow_tower = ba_allow_tower_top(on_ground, phys_j, moving, true, false);
            }
            if (ref_dir != 0) {
                BaFaceTarget ft = {};
                if (ba_find_placement_face_bridge(ctx, ref_dir, ref_by, allow_tower, &ft) && ft.valid) {
                    s_rot.gb_has_face = true;
                    s_rot.gb_sup      = ft.sup;
                    s_rot.gb_side     = ft.side;
                    s_rot.gb_aim_pt   = ft.aim_pt;
                }
            }
        }
    } else {
        s_has_last_sent_rot = false;
        s_silent_sent_ticks = 0;
    }

    if (mode == 0 && !ba_silent_enabled()) {
        return;
    }
    ba_mouse_hist_commit_tick();
    if (s_fallback_sneak_active && ctx->in_game == 1) {
        void *gs = get_game_settings(ctx->jvm, ctx->minecraft);
        void *sk = gs ? java_get_game_settings_sneak_key(ctx->jvm, gs) : nullptr;
        if (sk && !s_fallback_sneak_was_down && !bridge_assist_sneak_held_by_us) {
            java_set_key_binding_pressed(ctx->jvm, sk, 0);
        }
        ba_del_local(ctx->jvm, sk);
        ba_del_local(ctx->jvm, gs);
    }
}

// =========================================================================
// Event 0x11 (Pre-Tick): Master Mode Dispatcher (Legit / GodBridge / Telly)
// =========================================================================
static void ba_refresh_hud_visibility(Ctx *ctx) {
    s_hud_in_game = (ctx && ctx->in_game == 1 && ctx->player != nullptr);
    if (!s_hud_in_game || bridge_assist_block_hud_setting.value == 0) {
        s_hud_want_show = false;
        return;
    }
    s_hud_want_show = bridge_assist_is_actively_bridging() ||
                      s_legit_vis_active ||
                      s_hud_holding_block ||
                      ba_trigger_is_toggle() ||
                      (s_safe_edge_grace_ticks > 0);
}

extern "C" void bridge_assist_tick(Hook *hook) {
    if (!s_ba_inited) {
        ba_gb_reset_state();
        ba_tb_reset_state();
        s_last_mode   = bridge_assist_mode_setting.value;
        s_last_silent = bridge_assist_silent_setting.value;
        s_ba_inited   = true;
    }
    bridge_assist_restrict_placing_edge = 0;
    bridge_assist_placing = 0;
    Ctx *ctx = hook->ctx;
    unsigned mode = bridge_assist_mode_setting.value;
    unsigned char silent = bridge_assist_silent_setting.value;

    // Live mode or Silent switch inside ClickGUI: clean teardown
    if (mode != s_last_mode || silent != s_last_silent) {
        ba_release_all_controls(ctx, true, false);
        ba_slot_restore_now(ctx);
        ba_gb_reset_state();
        ba_tb_reset_state();
        ba_mouse_hist_reset();
        s_legit_dir = 0;
        s_legit_hold_ticks = 0;
        s_legit_has_bridge_y = false;
        s_legit_place_cd = 0;
        s_legit_face_dwell = 0;
        s_legit_held_item_id = 0;
        s_legit_vis_item_id = 0;
        s_legit_vis_active = false;
        s_legit_yaw_drift = 0.0f;
        s_legit_yaw_goal = 0.0f;
        s_legit_y_drift = 0.0f;
        s_legit_y_goal = 0.0f;
        s_has_last_sent_rot = false;
        s_silent_sent_ticks = 0;
        s_block_grace_ticks = 0;
        s_safe_edge_active = false;
        s_safe_edge_grace_ticks = 0;
        s_suppress_sprint = false;
        s_tower_active = false;
        s_last_mode   = mode;
        s_last_silent = silent;
    }

    if (ctx->in_game != 1 || !ctx->player) {
        if (s_silent_hold || s_bridging_owns_rc || s_bridging_owns_move || s_keys_dirty || s_rot.mode != BA_ROT_OFF || s_has_saved_slot) {
            ba_release_all_controls(ctx, true, false);
            ba_gb_reset_state();
            ba_tb_reset_state();
            s_legit_hold_ticks = 0;
            s_legit_has_bridge_y = false;
            s_legit_place_cd = 0;
            s_legit_face_dwell = 0;
            s_legit_vis_active = false;
            s_has_last_sent_rot = false;
            s_silent_sent_ticks = 0;
            s_block_grace_ticks = 0;
            s_safe_edge_active = false;
            s_safe_edge_grace_ticks = 0;
            s_suppress_sprint = false;
            s_tower_active = false;
            s_has_saved_slot = false;
            s_saved_slot = -1;
            s_switched_to_slot = -1;
            release_owner(bridge_assist_module_descriptor);
        }
        s_hud_in_game   = false;
        s_hud_want_show = false;
        return;
    }

    // Per-tick shared maintenance: Safe Edge grace decay, manual hotbar override detection, live block counter scan
    if (s_safe_edge_grace_ticks > 0) s_safe_edge_grace_ticks--;
    ba_slot_check_manual_override(ctx);
    BaHotbarScan live_scan;
    ba_scan_hotbar_blocks(ctx, 0, &live_scan);

    // ---- Mode 1 / Mode 2: GodBridge & TellyBridge ----
    if (mode == 1 || mode == 2) {
        s_legit_vis_active = false;
        BaKeys k;
        if (!ba_keys_acquire(ctx, &k)) { ba_refresh_hud_visibility(ctx); return; }
        if (mode == 1) ba_godbridge_tick(ctx, &k);
        else           ba_telly_tick(ctx, &k);
        ba_keys_release(ctx, &k);
        ba_refresh_hud_visibility(ctx);
        return;
    }

    // ---- Mode 0 + Silent: Free-camera auto-sneak + silent GCD edge-aim + auto-place ----
    if (silent != 0) {
        s_legit_vis_active = false;
        BaKeys k;
        if (!ba_keys_acquire(ctx, &k)) { ba_refresh_hud_visibility(ctx); return; }
        ba_legit_silent_tick(ctx, &k);
        ba_keys_release(ctx, &k);
        ba_refresh_hud_visibility(ctx);
        return;
    }

    // ---- Mode 0 + Visible Camera: Enhanced Legit Bridge Assist (Unified Block Switch, Triggers, Tower & Utilities!) ----
    s_bridging_owns_rc   = false;
    s_bridging_owns_move = false;
    s_safe_edge_active   = false;

    BaKeys k;
    if (!ba_keys_acquire(ctx, &k)) { ba_refresh_hud_visibility(ctx); return; }
    void *jvm = ctx->jvm;
    if (bridge_assist_cooldown_after_sneaking_ticks > 0)
        bridge_assist_cooldown_after_sneaking_ticks -= 1;

    bool phys_sneak = k.sneak && (java_get_key_binding_key_code(jvm, k.sneak) != 0);
    bool was_active = s_legit_vis_active || s_tower_active || (bridge_assist_sneak_held_by_us == 1);

    // Combat-priority yield (Attack key pressed) OR Damage Pause
    if (ba_combat_yield_active(ctx, k.gs) || ba_damage_pause_active(ctx, was_active)) {
        if (bridge_assist_sneak_held_by_us == 1 && k.sneak) {
            java_set_key_binding_pressed(jvm, k.sneak, phys_sneak ? 1 : 0);
            bridge_assist_sneak_held_by_us = 0;
        }
        s_tower_active     = false;
        s_legit_vis_active = false;
        s_suppress_sprint  = false;
        ba_slot_schedule_restore(ctx, true);
        ba_keys_release(ctx, &k);
        ba_refresh_hud_visibility(ctx);
        return;
    }

    // Stationary Tower Assist in Visible Mode (triggers when looking down + holding Space)
    if (ba_tower_assist_tick(ctx, &k, false, was_active, &s_legit_vis_item_id)) {
        s_legit_vis_active = true;
        ba_apply_sprint_control(ctx, &k, true, false);
        ba_keys_release(ctx, &k);
        ba_refresh_hud_visibility(ctx);
        return;
    }

    bool trig_ok      = ba_trigger_held(jvm, &k);
    bool look_down_ok = ba_look_down_ok(ctx, was_active);
    bool not_fwd_ok   = (bridge_assist_only_while_not_rising == 0) ||
                        (java_get_entity_living_base_move_forward(jvm, ctx->player) <= 0.0f);
    bool conditions_ok = trig_ok && look_down_ok && not_fwd_ok;

    // Check edge state before block resolution so Always trigger only auto-switches when at/approaching an edge!
    bool on_ground = java_get_entity_on_ground(jvm, ctx->player) != 0;
    Vec3 mot = java_get_entity_motion_x(jvm, ctx->player);
    bool air_ok = (bridge_assist_also_air_while_falling == 1 && !(0.0 > mot.y));
    bool at_edge_now = conditions_ok && (on_ground || air_ok) &&
                       (bridge_assist_edge_check(jvm, k.gs, ctx->world, ctx->player) != 0);

    // Unified block check + smart auto-select (switches from ANY non-block item on trigger or edge approach!)
    bool explicit_trig = conditions_ok && (ba_trigger_mode() != 0u);
    int held_id = -1;
    bool has_block = ba_resolve_block_ready(ctx, s_legit_vis_item_id, was_active, explicit_trig || at_edge_now, &held_id);
    if (has_block && held_id > 0) {
        s_legit_vis_item_id = held_id;
    } else if (!has_block) {
        if (was_active && s_hud_total_blocks == 0) {
            ba_handle_block_depletion(ctx);
        }
        conditions_ok = false;
    }

    if (!conditions_ok) {
        if (bridge_assist_sneak_held_by_us == 1 && k.sneak) {
            java_set_key_binding_pressed(jvm, k.sneak, phys_sneak ? 1 : 0);
        }
        bridge_assist_sneak_held_by_us = 0;
        s_legit_vis_active = false;
        s_suppress_sprint  = false;
        if (was_active || s_has_saved_slot) {
            ba_slot_schedule_restore(ctx, false);
        }
        ba_slot_tick_restore(ctx, &k, false);
        ba_keys_release(ctx, &k);
        ba_refresh_hud_visibility(ctx);
        return;
    }

    bridge_assist_placing = (bridge_assist_activation_mode != 0);
    bool trigger_sneak_mode = ba_trigger_is_sneak();

    if (at_edge_now && on_ground) {
        s_safe_edge_active = true;
    }

    enum { KEEP, CHECK_EDGE, COUNT_DOWN } action;
    if (k.sneak && is_key_down(jvm, k.sneak)) {
        if (trigger_sneak_mode) {
            if (java_get_entity_living_base_move_forward(jvm, ctx->player) >= 0.0f || bridge_assist_cooldown_after_sneaking_ticks <= 0)
                action = KEEP;
            else
                action = CHECK_EDGE;
        } else if (on_ground) {
            action = CHECK_EDGE;
        } else if (air_ok) {
            action = CHECK_EDGE;
        } else {
            action = COUNT_DOWN;
        }
    } else {
        if (!on_ground && !air_ok) {
            s_legit_vis_active = explicit_trig;
            ba_apply_sprint_control(ctx, &k, explicit_trig, false);
            ba_slot_tick_restore(ctx, &k, explicit_trig);
            ba_keys_release(ctx, &k);
            ba_refresh_hud_visibility(ctx);
            return;
        }
        if (!at_edge_now) {
            // When Trigger == Hold Sneak and safely mid-block, unsneak so player moves at full bridging speed!
            if (trigger_sneak_mode && phys_sneak && k.sneak) {
                java_set_key_binding_pressed(jvm, k.sneak, 0);
                bridge_assist_sneak_held_by_us = 1;
                s_keys_dirty = true;
            }
            s_legit_vis_active = explicit_trig;
            ba_apply_sprint_control(ctx, &k, explicit_trig, false);
            if (!explicit_trig && s_has_saved_slot) ba_slot_schedule_restore(ctx, false);
            ba_slot_tick_restore(ctx, &k, explicit_trig);
            ba_keys_release(ctx, &k);
            ba_refresh_hud_visibility(ctx);
            return;
        }
        if (k.sneak) java_set_key_binding_pressed(jvm, k.sneak, 1);
        bridge_assist_sneak_held_by_us = 1;
        s_keys_dirty = true;
        action = KEEP;
    }

    if (action == CHECK_EDGE && at_edge_now)
        action = KEEP;

    if (action != KEEP) {
        bridge_assist_release_timer += -1.0f;
        if (!(bridge_assist_release_timer > 0.0f)) {
            if (k.sneak) java_set_key_binding_pressed(jvm, k.sneak, trigger_sneak_mode ? 0 : (phys_sneak ? 1 : 0));
            if (!trigger_sneak_mode) bridge_assist_sneak_held_by_us = 0;
            float delay = bridge_assist_release_delay;
            if (bridge_assist_randomise == 1) {
                delay += walk_update(bridge_assist_rng_states_second, rot_make_floats(random_range_bound_neg_0_5, random_range_bound_0_5_in_bridge_assist), 30.0);
                if (walk_should_change(bridge_assist_rng_states_third, rot_make_floats(random_range_bound_0_04_in_bridge_assist, random_range_bound_0_08_in_bridge_assist), 60.0))
                    delay += random_rotation(rot_make_floats(0.0f, random_range_bound_3_in_bridge_assist));
            }
            bridge_assist_release_timer = delay > 0.0f ? delay : 1.0f;
            s_legit_vis_active = explicit_trig;
            ba_apply_sprint_control(ctx, &k, explicit_trig, false);
            if (!explicit_trig && s_has_saved_slot) ba_slot_schedule_restore(ctx, false);
            ba_slot_tick_restore(ctx, &k, explicit_trig);
            ba_keys_release(ctx, &k);
            ba_refresh_hud_visibility(ctx);
            return;
        }
    }

    s_legit_vis_active = true;
    bridge_assist_sneak_held_by_us = 1;
    bridge_assist_restrict_placing_edge = bridge_assist_edge_only_placing;
    ba_apply_sprint_control(ctx, &k, true, false);
    ba_slot_tick_restore(ctx, &k, true);
    ba_keys_release(ctx, &k);
    ba_refresh_hud_visibility(ctx);
}

// =========================================================================
// Event 0x0e (Right-Click Hook): Block Misplaced Raw Clicks / Legit Edge Check
// =========================================================================
static bool aimed_at_edge_below(Ctx *ctx) {
    void *hit = java_get_minecraft_object_mouse_over(ctx->jvm, ctx->minecraft);
    if (!hit) return false;
    bool basic_ok = (java_get_moving_object_position_type_ordinal(ctx->jvm, hit) == 1) &&
                    (java_get_variant(ctx->jvm, hit) >= 2) &&
                    (java_get_entity_on_ground(ctx->jvm, ctx->player) != 0);
    if (!basic_ok) { ba_del_local(ctx->jvm, hit); return false; }

    void *game_settings = get_game_settings(ctx->jvm, ctx->minecraft);
    void *back_key  = java_get_game_settings_back_key(ctx->jvm, game_settings);
    void *left_key  = java_get_game_settings_left_key(ctx->jvm, game_settings);
    void *right_key = java_get_game_settings_right_key(ctx->jvm, game_settings);
    bool keys_ok = is_key_down(ctx->jvm, back_key) && !is_key_down(ctx->jvm, left_key) && !is_key_down(ctx->jvm, right_key);
    ba_del_local(ctx->jvm, back_key);
    ba_del_local(ctx->jvm, left_key);
    ba_del_local(ctx->jvm, right_key);
    ba_del_local(ctx->jvm, game_settings);
    if (!keys_ok) { ba_del_local(ctx->jvm, hit); return false; }

    float yaw = abs_f((float)libc_fmod(get_entity_rotation(ctx->jvm, ctx->player).yaw, 90.0));
    if (30.0f > yaw || yaw > 60.0f) { ba_del_local(ctx->jvm, hit); return false; }

    Vec3 pos = java_get_entity_pos_x(ctx->jvm, ctx->player);
    if (java_variant(ctx->jvm)) pos = vec3_add_eye_height_sneak(pos);
    void *hv = java_get_moving_object_position_hit_vec(ctx->jvm, hit);
    Vec3 hit_pos = java_get_vec3_x_coord(ctx->jvm, hv);
    ba_del_local(ctx->jvm, hv);

    double dy = hit_pos.y - pos.y;
    if (abs_d(hit_pos.x - pos.x) > 1.0 || -1.0 > dy || dy > 0.0 || abs_d(hit_pos.z - pos.z) > 1.0) {
        ba_del_local(ctx->jvm, hit);
        return false;
    }

    Vec3 new_block = java_get_adjacent_block_position(ctx->jvm, hit);
    ba_del_local(ctx->jvm, hit);
    bool inside_z = new_block.z < pos.z && pos.z < new_block.z + 1.0;
    bool inside_x = new_block.x < pos.x && pos.x < new_block.x + 1.0;
    double frac_x = abs_d(libc_fmod(hit_pos.x, 1.0));
    double frac_z = libc_fmod(hit_pos.z, 1.0);
    double edge = inside_x && inside_z ? 0.25 : 0.15;
    double far = 1.0 - edge;
    if (!(far < frac_x) && !(frac_x < edge)) return true;
    frac_z = abs_d(frac_z);
    return !(far < frac_z) && !(frac_z < edge);
}

extern "C" void bridge_assist_place(PlaceEvt *h) {
    if (!h || h->is_left) return;

    // During active auto-placing (any Silent mode or GodBridge/TellyBridge), block raw physical right-click holds
    if (s_bridging_owns_rc) {
        if (s_our_place_clicks > 0) {
            s_our_place_clicks--;
            return;
        }
        h->cancel = 1;
        return;
    }

    // In visible-camera pending warm-start state: capture exact sideHit direction & adjacent block coordinate!
    if (bridge_assist_mode_setting.value != 0 && !ba_silent_enabled()) {
        Ctx *ctx = h->ctx;
        if (ctx && ctx->minecraft && ctx->player) {
            void *held = item_held_hotbar_slot(ctx->jvm, ctx->player);
            int hid = ba_get_valid_block_id_from_item(ctx->jvm, held);
            ba_del_local(ctx->jvm, held);
            if (hid > 0) {
                void *hit = java_get_minecraft_object_mouse_over(ctx->jvm, ctx->minecraft);
                if (hit) {
                    if (java_get_moving_object_position_type_ordinal(ctx->jvm, hit) == 1) {
                        unsigned side = java_get_variant(ctx->jvm, hit);
                        int hdir = (side == 2) ? 5 : (side == 3) ? 7 : (side == 4) ? 8 : (side == 5) ? 6 : 0;
                        if (hdir != 0) {
                            Vec3 adj = java_get_adjacent_block_position(ctx->jvm, hit);
                            s_hint_dir  = hdir;
                            s_hint_blk  = vec3_make(libc_floor(adj.x), libc_floor(adj.y), libc_floor(adj.z));
                            s_hint_time = time_now();
                        }
                    }
                    ba_del_local(ctx->jvm, hit);
                }
            }
        }
        return;
    }

    // Legacy visible-camera Legit mode behavior
    if (bridge_assist_mode_setting.value == 0 && !ba_silent_enabled()) {
        if (bridge_assist_cooldown_after_sneaking_ticks == 20)
            return;
        Ctx *ctx = h->ctx;
        if (bridge_assist_restrict_placing_edge == 1 && aimed_at_edge_below(ctx)) {
            h->cancel = 1;
            return;
        }
        void *held = item_held_hotbar_slot(ctx->jvm, ctx->player);
        if (block_entity_id(ctx->jvm, held))
            bridge_assist_cooldown_after_sneaking_ticks = 20;
        ba_del_local(ctx->jvm, held);
    }
}
