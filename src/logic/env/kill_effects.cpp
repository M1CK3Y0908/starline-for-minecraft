// Kill Effects — Spawns procedural 3D lightning bolts + vanilla lightning, 3D particle bursts,
// ascending soul vortexes, frost shatter shards, shockwave rings, and MC sounds when players are killed.
//
// Multi-signal kill detection (reliable across Vanilla, Forge, Lunar, Hypixel, Practice, and CN servers):
//   1. Direct entity death on tick (health <= 0 or isDead != 0)
//   2. Inbound S19PacketEntityStatus (logicOpcode == 3 = entity death event)
//   3. Inbound S02PacketChat (cross-mapping MCP/SRG/Obf "Leu;", rank-prefix tolerant, EN + CN kill keywords)
//   4. Instant despawn / respawn-teleport detection for BedWars/SkyWars/Duels servers that cancel vanilla death
//   5. Outbound C02PacketUseEntity tracking (Event 3) so "Only my kills" works accurately without Aim Assist
// Category: Environment (5)
#include "starline/engine.h"
#include "starline/jids.h"
#include "starline/gl_slots.h"
#include "starline/world_hooks.h"
#include "kill_effects.h"

extern "C" EnvModule kill_effects_module_descriptor;

FN(double, time_now, ());
FN(float, libc_sinf, (float v));
FN(double, libc_sqrt, (double v));
FN(int, libc_snprintf, (char *buf, unsigned long long n, const char *fmt, ...));
FN(unsigned long long, libc_strlen, (const char *s));
FN(void *, java_get_world_player_entities, (void *jvm, void *world));
FN(int, java_call_list_size, (void *jvm, void *list));
FN(void *, java_call_list_get, (void *jvm, void *list, int i));
FN(EnvVec3, java_get_entity_pos_x, (void *jvm, void *entity));
FN(int, entity_flags_get, (void *jvm, void *entity));
FN(unsigned char, java_get_entity_is_dead, (void *jvm, void *entity));
FN(int, java_get_entity_living_base_hurt_time, (void *jvm, void *entity));
FN(float, java_call_entity_living_base_get_health, (void *jvm, void *entity));
FN(jstring, java_call_entity_get_command_sender_name, (void *jvm, void *entity));
FN(void *, get_refill_state, ());
extern "C" void starline_logf(const char *fmt, ...);

// ---- Enum Labels ----
static const char *const kKillEffectModes[5] = {
    "Lightning", "Blood Burst", "Soul Vortex", "Frost Shatter", "Lightning + Vortex"
};
static const char *const kKillEffectSounds[5] = {
    "None", "Thunder", "Anvil", "Level Up", "Explode"
};

// ---- Settings ----
extern "C" EnumSetting   kill_effects_mode_setting = {
    {}, "Effect", 5, 0, kKillEffectModes, 0, 0, 0, {}
};
extern "C" ColorSetting  kill_effects_color_setting = {
    "Effect color", ENV_DEF_R, ENV_DEF_G, ENV_DEF_B, ENV_DEF_R, ENV_DEF_G, ENV_DEF_B
};
extern "C" EnumSetting   kill_effects_sound_setting = {
    {}, "Sound", 5, 0, kKillEffectSounds, 1, 1, 0, {}
};
extern "C" ToggleSetting kill_effects_only_mine_setting = { {}, "Only my kills", 1, 1, {} };
extern "C" SliderSetting kill_effects_range_setting = {
    {}, "Range", "%.0f blocks", 2.0f, 1.0f, 8.0f, 64.0f, 32.0f, 32.0f, {}
};

// ---- GUI & Registration ----
extern "C" void kill_effects_gui(void *gui, void *window) {
    W_label(gui, window, "Main");
    W_enumw(window, gui, &kill_effects_mode_setting);
    W_color(window, gui, &kill_effects_color_setting);
    W_enumw(window, gui, &kill_effects_sound_setting);
    W_label(gui, window, "Filter");
    W_bool(window, gui, &kill_effects_only_mine_setting);
    W_slider(window, gui, &kill_effects_range_setting);
}

extern "C" void kill_effects_register(void *module) {
    R_enum(module, "effect", &kill_effects_mode_setting);
    R_key(module, "effect_color", &kill_effects_color_setting);
    R_enum(module, "sound", &kill_effects_sound_setting);
    R_bool(module, "only_my_kills", &kill_effects_only_mine_setting);
    R_num(module, "range", &kill_effects_range_setting);
}

extern "C" void kill_effects_status(char *out) {
    if (!out) return;
    unsigned m = kill_effects_mode_setting.value;
    if (m < 5) libc_snprintf(out, 0x20, "%s", kKillEffectModes[m]);
    else out[0] = 0;
}

// ---- Math & String Helpers (zero-CRT) ----
static inline float ke_cosf(float x) { return libc_sinf(x + 1.57079632679f); }
static inline float ke_clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline char ke_lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
static inline bool ke_is_ident_char(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

static bool ke_ieq(const char *a, const char *b) {
    if (!a || !b) return false;
    while (*a && *b) {
        if (ke_lower(*a) != ke_lower(*b)) return false;
        a++; b++;
    }
    return *a == 0 && *b == 0;
}

static bool ke_icontains(const char *hay, const char *needle) {
    if (!hay || !needle || !*needle) return false;
    for (int i = 0; hay[i]; i++) {
        int j = 0;
        while (needle[j] && hay[i + j] && ke_lower(hay[i + j]) == ke_lower(needle[j])) j++;
        if (!needle[j]) return true;
    }
    return false;
}

static bool ke_contains_raw(const char *hay, const char *needle) {
    if (!hay || !needle || !*needle) return false;
    for (int i = 0; hay[i]; i++) {
        int j = 0;
        while (needle[j] && hay[i + j] == needle[j]) j++;
        if (!needle[j]) return true;
    }
    return false;
}

// Find a Minecraft username as a whole word (bounded by non-identifier chars), case-insensitive.
static int ke_find_whole_name(const char *text, const char *name) {
    if (!text || !name || !name[0]) return -1;
    int nlen = (int)libc_strlen(name);
    if (nlen < 2) return -1;
    for (int i = 0; text[i]; i++) {
        if (i > 0 && ke_is_ident_char((unsigned char)text[i - 1])) continue;
        int j = 0;
        while (j < nlen && text[i + j] && ke_lower(text[i + j]) == ke_lower(name[j])) j++;
        if (j == nlen && !ke_is_ident_char((unsigned char)text[i + nlen])) {
            return i;
        }
    }
    return -1;
}

static void ke_strip_mc_codes(const char *src, char *dst, int cap) {
    int out = 0;
    for (int i = 0; src && src[i] && out + 1 < cap; i++) {
        unsigned char c = (unsigned char)src[i];
        // UTF-8 '§' = 0xC2 0xA7 followed by 1 format char
        if (c == 0xC2u && (unsigned char)src[i + 1] == 0xA7u) {
            i += 2;
            if (!src[i]) break;
            continue;
        }
        if (c == 0xA7u) {
            i += 1;
            if (!src[i]) break;
            continue;
        }
        dst[out++] = (char)c;
    }
    dst[out] = 0;
}

static bool ke_get_entity_clean_name(Jvm *jvm, void *ent, char *out, int cap) {
    out[0] = 0;
    if (!jvm || !jvm->env || !ent) return false;
    JNIEnv *env = jvm->env;
    jstring js = java_call_entity_get_command_sender_name(jvm, ent);
    if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); return false; }
    if (!js) return false;
    const char *utf = (*env)->GetStringUTFChars(env, js, nullptr);
    if (utf) {
        ke_strip_mc_codes(utf, out, cap);
        (*env)->ReleaseStringUTFChars(env, js, utf);
    }
    (*env)->DeleteLocalRef(env, js);
    return out[0] != 0;
}

// ---- Cached Packet JNI IDs (freed cleanly in kill_effects_on_shutdown) ----
static jclass    s_s02_cls         = nullptr;
static jfieldID  s_s02_fid_chat    = nullptr;
static jmethodID s_comp_mid_unfmt  = nullptr;
static bool      s_s02_checked     = false;

static jfieldID  s_s19_fid_opcode  = nullptr;
static bool      s_s19_checked     = false;

static jfieldID  s_c02_fid_ent_id  = nullptr;
static bool      s_c02_checked     = false;

// ---- Tracked Players & Cross-Thread Queues ----
#define MAX_TRACKED_PLAYERS 64
#define MAX_PENDING_KILLS   12
#define MAX_RECENT_ATTACKS  16

struct TrackedPlayer {
    char    name[32];
    int     entity_id;
    EnvVec3 pos;
    EnvVec3 prev_pos;
    float   last_health;
    double  last_seen;
    double  last_combat;
    double  last_attacked;
    double  last_hurt;
    double  last_trigger;
    bool    was_alive;
    bool    has_prev_pos;
    bool    seen_this_tick;
    bool    active;
};

struct PendingKill {
    double x, y, z;
    volatile int ready;
};

struct RecentAttack {
    int    entity_id;
    double time;
};

static TrackedPlayer s_tracked[MAX_TRACKED_PLAYERS] = {};
static PendingKill   s_pending[MAX_PENDING_KILLS]   = {};
static RecentAttack  s_attacks[MAX_RECENT_ATTACKS]  = {};
static int           s_attack_cursor                = 0;
static char          s_my_name[32]                  = {};
static EnvVec3       s_my_pos                       = {};
static double        s_my_pos_time                  = 0.0;

static void record_recent_attack(int entity_id, double now) {
    if (entity_id <= 0) return;
    for (int i = 0; i < MAX_RECENT_ATTACKS; i++) {
        if (s_attacks[i].entity_id == entity_id) {
            s_attacks[i].time = now;
            return;
        }
    }
    int slot = s_attack_cursor % MAX_RECENT_ATTACKS;
    s_attack_cursor++;
    s_attacks[slot].entity_id = entity_id;
    s_attacks[slot].time = now;
}

static double get_recent_attack_time(int entity_id) {
    if (entity_id <= 0) return 0.0;
    for (int i = 0; i < MAX_RECENT_ATTACKS; i++) {
        if (s_attacks[i].entity_id == entity_id) return s_attacks[i].time;
    }
    return 0.0;
}

static TrackedPlayer *find_or_alloc_tracked(const char *name) {
    int free_idx = -1;
    int oldest_idx = 0;
    double oldest_t = 1e30;
    for (int i = 0; i < MAX_TRACKED_PLAYERS; i++) {
        if (s_tracked[i].active) {
            if (ke_ieq(s_tracked[i].name, name)) return &s_tracked[i];
            if (s_tracked[i].last_seen < oldest_t) {
                oldest_t = s_tracked[i].last_seen;
                oldest_idx = i;
            }
        } else if (free_idx == -1) {
            free_idx = i;
        }
    }
    int idx = (free_idx != -1) ? free_idx : oldest_idx;
    TrackedPlayer *tp = &s_tracked[idx];
    __builtin_memset(tp, 0, sizeof(*tp));
    int k = 0;
    for (; name[k] && k < 31; k++) tp->name[k] = name[k];
    tp->name[k] = 0;
    tp->active = true;
    tp->was_alive = true;
    tp->last_health = 20.0f;
    return tp;
}

static TrackedPlayer *find_tracked_by_entity_id(int entity_id) {
    if (entity_id <= 0) return nullptr;
    for (int i = 0; i < MAX_TRACKED_PLAYERS; i++) {
        if (s_tracked[i].active && s_tracked[i].entity_id == entity_id) {
            return &s_tracked[i];
        }
    }
    return nullptr;
}

static void enqueue_pending_kill(double x, double y, double z) {
    for (int i = 0; i < MAX_PENDING_KILLS; i++) {
        if (__atomic_load_n(&s_pending[i].ready, __ATOMIC_ACQUIRE) == 0) {
            s_pending[i].x = x;
            s_pending[i].y = y;
            s_pending[i].z = z;
            __atomic_store_n(&s_pending[i].ready, 1, __ATOMIC_RELEASE);
            return;
        }
    }
}

// ---- 3D Particle, Shockwave Ring & Procedural Lightning Bolt System ----
#define MAX_KE_PARTICLES 160
#define MAX_KE_RINGS     14
#define MAX_KE_BOLTS     6
#define BOLT_SEGS        13
#define BOLT_BRANCHES    3
#define BRANCH_SEGS      5

struct KeParticle {
    double x, y, z;
    float  vx, vy, vz;
    float  r, g, b;
    float  size;
    float  age, max_age;
    float  gravity;
    int    style; // 0 = burst shard, 1 = rising vortex wisp
    float  angle, radius, spin_speed;
    double origin_x, origin_z;
    bool   active;
};

struct KeRing {
    double x, y, z;
    float  r, g, b;
    float  max_radius;
    float  rise_speed;
    float  age, max_age;
    bool   active;
};

struct KeBolt {
    double x, y, z;
    float  r, g, b;
    float  age, max_age;
    float  pts[BOLT_SEGS + 1][3];                   // local offsets from (x,y,z)
    float  br[BOLT_BRANCHES][BRANCH_SEGS + 1][3];   // side fork offsets
    bool   active;
};

static KeParticle   s_parts[MAX_KE_PARTICLES] = {};
static KeRing       s_rings[MAX_KE_RINGS]     = {};
static KeBolt       s_bolts[MAX_KE_BOLTS]     = {};
static double       s_last_render_t           = 0.0;
static unsigned int s_ke_rng                  = 0x9E3779B9u;

static float ke_rand01() {
    s_ke_rng = s_ke_rng * 1664525u + 1013904223u;
    return (float)((s_ke_rng >> 8) & 0xFFFFu) / 65535.0f;
}

static void add_ring(double x, double y, double z, float r, float g, float b, float max_rad, float rise, float dur) {
    int slot = 0;
    float max_age_ratio = -1.0f;
    for (int i = 0; i < MAX_KE_RINGS; i++) {
        if (!s_rings[i].active) { slot = i; break; }
        float ratio = s_rings[i].age / s_rings[i].max_age;
        if (ratio > max_age_ratio) { max_age_ratio = ratio; slot = i; }
    }
    KeRing *rg = &s_rings[slot];
    rg->x = x; rg->y = y; rg->z = z;
    rg->r = r; rg->g = g; rg->b = b;
    rg->max_radius = max_rad;
    rg->rise_speed = rise;
    rg->age = 0.0f;
    rg->max_age = dur;
    rg->active = true;
}

static KeParticle *alloc_particle() {
    int slot = 0;
    float max_ratio = -1.0f;
    for (int i = 0; i < MAX_KE_PARTICLES; i++) {
        if (!s_parts[i].active) return &s_parts[i];
        float ratio = s_parts[i].age / s_parts[i].max_age;
        if (ratio > max_ratio) { max_ratio = ratio; slot = i; }
    }
    return &s_parts[slot];
}

static void add_lightning_bolt(double x, double y, double z, float r, float g, float b) {
    int slot = 0;
    float max_ratio = -1.0f;
    for (int i = 0; i < MAX_KE_BOLTS; i++) {
        if (!s_bolts[i].active) { slot = i; break; }
        float ratio = s_bolts[i].age / s_bolts[i].max_age;
        if (ratio > max_ratio) { max_ratio = ratio; slot = i; }
    }
    KeBolt *bt = &s_bolts[slot];
    bt->x = x; bt->y = y; bt->z = z;
    bt->r = r; bt->g = g; bt->b = b;
    bt->age = 0.0f;
    bt->max_age = 0.58f;
    bt->active = true;

    const float total_h = 26.0f;
    float cur_x = (ke_rand01() - 0.5f) * 2.4f;
    float cur_z = (ke_rand01() - 0.5f) * 2.4f;
    for (int s = 0; s <= BOLT_SEGS; s++) {
        float frac = (float)s / (float)BOLT_SEGS; // 0 = sky, 1 = impact
        float yy = total_h * (1.0f - frac);
        if (s == BOLT_SEGS) {
            bt->pts[s][0] = 0.0f;
            bt->pts[s][1] = 0.1f;
            bt->pts[s][2] = 0.0f;
        } else if (s == 0) {
            bt->pts[s][0] = cur_x;
            bt->pts[s][1] = yy;
            bt->pts[s][2] = cur_z;
        } else {
            float damp = 1.0f - frac * 0.65f;
            cur_x = cur_x * (1.0f - frac * 0.25f) + (ke_rand01() - 0.5f) * 2.2f * damp;
            cur_z = cur_z * (1.0f - frac * 0.25f) + (ke_rand01() - 0.5f) * 2.2f * damp;
            bt->pts[s][0] = cur_x;
            bt->pts[s][1] = yy;
            bt->pts[s][2] = cur_z;
        }
    }

    for (int bi = 0; bi < BOLT_BRANCHES; bi++) {
        int start_seg = 2 + bi * 3;
        if (start_seg >= BOLT_SEGS - 1) start_seg = BOLT_SEGS - 2;
        float bx = bt->pts[start_seg][0];
        float by = bt->pts[start_seg][1];
        float bz = bt->pts[start_seg][2];
        float ang = ke_rand01() * 6.2831853f;
        float dir_x = ke_cosf(ang);
        float dir_z = libc_sinf(ang);
        bt->br[bi][0][0] = bx;
        bt->br[bi][0][1] = by;
        bt->br[bi][0][2] = bz;
        for (int k = 1; k <= BRANCH_SEGS; k++) {
            bx += dir_x * (0.45f + ke_rand01() * 0.65f) + (ke_rand01() - 0.5f) * 0.5f;
            by -= 0.85f + ke_rand01() * 0.75f;
            bz += dir_z * (0.45f + ke_rand01() * 0.65f) + (ke_rand01() - 0.5f) * 0.5f;
            bt->br[bi][k][0] = bx;
            bt->br[bi][k][1] = by;
            bt->br[bi][k][2] = bz;
        }
    }
}

static void trigger_kill_effect(Jvm *jvm, void *world, double x, double y, double z) {
    unsigned mode = kill_effects_mode_setting.value;
    if (mode > 4) mode = 0;
    float cr = ke_clampf(kill_effects_color_setting.r, 0.0f, 1.0f);
    float cg = ke_clampf(kill_effects_color_setting.g, 0.0f, 1.0f);
    float cb = ke_clampf(kill_effects_color_setting.b, 0.0f, 1.0f);

    // 1. Lightning Strike (procedural 3D jagged bolt + sparks + vanilla Minecraft EntityLightningBolt)
    if (mode == 0 || mode == 4) {
        world_env_spawn_lightning(jvm, world, x, y, z, false);
        add_lightning_bolt(x, y, z, cr, cg, cb);
        add_ring(x, y + 0.15, z, cr, cg, cb, 4.2f, 0.0f, 0.65f);
        add_ring(x, y + 0.25, z, 0.92f, 0.96f, 1.0f, 2.4f, 0.2f, 0.42f);
        for (int i = 0; i < 20; i++) {
            KeParticle *p = alloc_particle();
            float ang = ke_rand01() * 6.2831853f;
            float spd = 2.0f + ke_rand01() * 4.5f;
            p->x = x + (double)((ke_rand01() - 0.5f) * 0.35f);
            p->y = y + 0.35 + (double)(ke_rand01() * 0.8f);
            p->z = z + (double)((ke_rand01() - 0.5f) * 0.35f);
            p->vx = ke_cosf(ang) * spd;
            p->vy = 2.2f + ke_rand01() * 4.2f;
            p->vz = libc_sinf(ang) * spd;
            float m = 0.45f + ke_rand01() * 0.55f;
            p->r = cr * (1.0f - m) + 1.0f * m;
            p->g = cg * (1.0f - m) + 1.0f * m;
            p->b = cb * (1.0f - m) + 1.0f * m;
            p->size = 0.055f + ke_rand01() * 0.06f;
            p->age = 0.0f;
            p->max_age = 0.45f + ke_rand01() * 0.35f;
            p->gravity = 9.8f;
            p->style = 0;
            p->active = true;
        }
    }

    // 2. Blood Burst (crimson explosive shards with gravity)
    if (mode == 1) {
        add_ring(x, y + 0.12, z, 0.88f, 0.10f, 0.14f, 2.8f, 0.0f, 0.55f);
        for (int i = 0; i < 38; i++) {
            KeParticle *p = alloc_particle();
            float ang = ke_rand01() * 6.2831853f;
            float spd = 1.6f + ke_rand01() * 4.2f;
            p->x = x + (double)((ke_rand01() - 0.5f) * 0.4f);
            p->y = y + 0.8 + (double)((ke_rand01() - 0.5f) * 0.8f);
            p->z = z + (double)((ke_rand01() - 0.5f) * 0.4f);
            p->vx = ke_cosf(ang) * spd;
            p->vy = 1.8f + ke_rand01() * 4.0f;
            p->vz = libc_sinf(ang) * spd;
            float shade = 0.72f + ke_rand01() * 0.28f;
            p->r = 0.92f * shade;
            p->g = 0.07f * shade;
            p->b = 0.10f * shade;
            p->size = 0.075f + ke_rand01() * 0.08f;
            p->age = 0.0f;
            p->max_age = 0.75f + ke_rand01() * 0.55f;
            p->gravity = 11.5f;
            p->style = 0;
            p->active = true;
        }
    }

    // 3. Soul Vortex (ethereal rising spiral in Effect color)
    if (mode == 2 || mode == 4) {
        add_ring(x, y + 0.15, z, cr, cg, cb, 2.2f, 2.8f, 1.15f);
        add_ring(x, y + 0.55, z, cr, cg, cb, 1.6f, 3.6f, 0.95f);
        for (int i = 0; i < 40; i++) {
            KeParticle *p = alloc_particle();
            float ang = ((float)i / 40.0f) * 6.2831853f * 3.0f + ke_rand01() * 0.5f;
            float rad = 0.35f + ke_rand01() * 0.95f;
            p->origin_x = x;
            p->origin_z = z;
            p->angle = ang;
            p->radius = rad;
            p->spin_speed = 4.2f + ke_rand01() * 3.4f;
            p->x = x + (double)(ke_cosf(ang) * rad);
            p->y = y + 0.15 + (double)(ke_rand01() * 0.7f);
            p->z = z + (double)(libc_sinf(ang) * rad);
            p->vx = 0.0f;
            p->vy = 2.4f + ke_rand01() * 2.8f;
            p->vz = 0.0f;
            float tint = 0.85f + ke_rand01() * 0.15f;
            p->r = ke_clampf(cr * tint + 0.08f, 0.0f, 1.0f);
            p->g = ke_clampf(cg * tint + 0.08f, 0.0f, 1.0f);
            p->b = ke_clampf(cb * tint + 0.08f, 0.0f, 1.0f);
            p->size = 0.085f + ke_rand01() * 0.07f;
            p->age = 0.0f;
            p->max_age = 1.0f + ke_rand01() * 0.55f;
            p->gravity = 0.0f;
            p->style = 1;
            p->active = true;
        }
    }

    // 4. Frost Shatter (crystalline icy shards + twin expanding shockwaves)
    if (mode == 3) {
        add_ring(x, y + 0.12, z, cr, cg, cb, 3.4f, 0.0f, 0.55f);
        add_ring(x, y + 0.85, z, 0.82f, 0.95f, 1.0f, 2.4f, 0.4f, 0.48f);
        for (int i = 0; i < 38; i++) {
            KeParticle *p = alloc_particle();
            float ang = ke_rand01() * 6.2831853f;
            float spd = 2.4f + ke_rand01() * 5.0f;
            p->x = x + (double)((ke_rand01() - 0.5f) * 0.5f);
            p->y = y + 0.9 + (double)((ke_rand01() - 0.5f) * 1.1f);
            p->z = z + (double)((ke_rand01() - 0.5f) * 0.5f);
            p->vx = ke_cosf(ang) * spd;
            p->vy = 1.2f + ke_rand01() * 3.4f;
            p->vz = libc_sinf(ang) * spd;
            float mix = ke_rand01();
            p->r = cr * (1.0f - mix) + 0.78f * mix;
            p->g = cg * (1.0f - mix) + 0.94f * mix;
            p->b = cb * (1.0f - mix) + 1.00f * mix;
            p->size = 0.075f + ke_rand01() * 0.09f;
            p->age = 0.0f;
            p->max_age = 0.70f + ke_rand01() * 0.45f;
            p->gravity = 7.5f;
            p->style = 0;
            p->active = true;
        }
    }

    // 5. Audio Feedback
    unsigned snd = kill_effects_sound_setting.value;
    if (snd == 1)      world_env_play_sound(jvm, world, x, y, z, "ambient.weather.thunder", 2.4f, 0.95f, false);
    else if (snd == 2) world_env_play_sound(jvm, world, x, y, z, "random.anvil_land",       0.85f, 1.15f, false);
    else if (snd == 3) world_env_play_sound(jvm, world, x, y, z, "random.levelup",          1.0f, 1.05f, false);
    else if (snd == 4) world_env_play_sound(jvm, world, x, y, z, "random.explode",          0.95f, 1.10f, false);
}

// ---- Tick Handler (Event 0): Track Players, Detect Deaths / Respawns / Despawns, Drain Pending ----
static void kill_effects_on_tick(EnvTickEvt *hook) {
    if (!hook || !hook->ctx) return;
    Ctx *ctx = hook->ctx;
    if (!ctx->jvm || !ctx->world || !ctx->player) return;
    Jvm *jvm = (Jvm *)ctx->jvm;
    JNIEnv *env = jvm->env;

    double now = time_now();
    EnvVec3 myPos = java_get_entity_pos_x(ctx->jvm, ctx->player);
    s_my_pos = myPos;
    s_my_pos_time = now;
    ke_get_entity_clean_name(jvm, ctx->player, s_my_name, sizeof(s_my_name));

    // Drain any packet-confirmed kills (chat or S19 death status) on the main client thread
    for (int i = 0; i < MAX_PENDING_KILLS; i++) {
        if (__atomic_exchange_n(&s_pending[i].ready, 0, __ATOMIC_ACQ_REL) == 1) {
            trigger_kill_effect(jvm, ctx->world, s_pending[i].x, s_pending[i].y, s_pending[i].z);
        }
    }

    for (int i = 0; i < MAX_TRACKED_PLAYERS; i++) {
        s_tracked[i].seen_this_tick = false;
    }

    void *list = java_get_world_player_entities(ctx->jvm, ctx->world);
    if (!list) return;
    void *cur_target = get_refill_state();
    int n = java_call_list_size(ctx->jvm, list);
    double range = (double)kill_effects_range_setting.value;
    double range_sq = range * range;

    for (int i = 0; i < n; i++) {
        void *ent = java_call_list_get(ctx->jvm, list, i);
        if (!ent) continue;
        if ((*env)->IsSameObject(env, (jobject)ctx->player, (jobject)ent)) {
            (*env)->DeleteLocalRef(env, (jobject)ent);
            continue;
        }

        int eid = 0;
        if (jvm->ids && jvm->ids->Entity_entityId) {
            eid = (int)(*env)->GetIntField(env, (jobject)ent, jvm->ids->Entity_entityId);
            if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); eid = 0; }
        }
        double atk_t = get_recent_attack_time(eid);
        bool attacked_recently = (atk_t > 0.0 && (now - atk_t) <= 10.0);

        int eflags = entity_flags_get(ctx->jvm, ent);
        // Skip bots UNLESS we directly attacked them (allows PvP practice bots to trigger effects too!)
        if ((eflags & 2) && !attacked_recently) {
            (*env)->DeleteLocalRef(env, (jobject)ent);
            continue;
        }

        char pname[32];
        if (!ke_get_entity_clean_name(jvm, ent, pname, sizeof(pname))) {
            (*env)->DeleteLocalRef(env, (jobject)ent);
            continue;
        }

        EnvVec3 pos = java_get_entity_pos_x(ctx->jvm, ent);
        float hp = java_call_entity_living_base_get_health(ctx->jvm, ent);
        unsigned char dead = java_get_entity_is_dead(ctx->jvm, ent);
        int hurt = java_get_entity_living_base_hurt_time(ctx->jvm, ent);
        bool is_target = (cur_target != nullptr && (*env)->IsSameObject(env, (jobject)ent, (jobject)cur_target));
        (*env)->DeleteLocalRef(env, (jobject)ent);

        double dx = pos.x - myPos.x, dy = pos.y - myPos.y, dz = pos.z - myPos.z;
        double d2 = dx * dx + dy * dy + dz * dz;

        TrackedPlayer *tp = find_or_alloc_tracked(pname);
        if (eid > 0) tp->entity_id = eid;

        // Detect instant respawn-teleport (BedWars/SkyWars/Duels servers that teleport victim to spawn on lethal hit)
        if (tp->has_prev_pos && tp->was_alive) {
            double jx = pos.x - tp->pos.x, jy = pos.y - tp->pos.y, jz = pos.z - tp->pos.z;
            double jump_d2 = jx * jx + jy * jy + jz * jz;
            if (jump_d2 > 576.0) { // > 24 blocks in a single tick
                bool recent_fight = (tp->last_attacked > 0.0 && (now - tp->last_attacked) <= 3.0) ||
                                    ((now - tp->last_combat) <= 2.2 && (now - tp->last_hurt) <= 1.8);
                bool lethal_hint = (hp >= 18.0f && tp->last_health < 16.0f) || (tp->pos.y < 12.0);
                double odx = tp->pos.x - myPos.x, ody = tp->pos.y - myPos.y, odz = tp->pos.z - myPos.z;
                double old_d2 = odx * odx + ody * ody + odz * odz;
                if (recent_fight && lethal_hint && old_d2 <= range_sq && (now - tp->last_trigger) > 2.0) {
                    tp->last_trigger = now;
                    trigger_kill_effect(jvm, ctx->world, tp->pos.x, tp->pos.y, tp->pos.z);
                }
            }
        }

        tp->prev_pos = tp->pos;
        tp->pos = pos;
        tp->has_prev_pos = true;
        tp->seen_this_tick = true;
        tp->last_seen = now;

        if (atk_t > tp->last_attacked) tp->last_attacked = atk_t;
        if (hurt > 0) tp->last_hurt = now;
        if (attacked_recently || is_target || (hurt > 0 && d2 <= 100.0)) {
            tp->last_combat = now;
        }

        bool alive_now = (hp > 0.0f && dead == 0);
        if (tp->was_alive && !alive_now) {
            bool mine_ok = (kill_effects_only_mine_setting.value == 0) ||
                           ((now - tp->last_combat) <= 10.0) ||
                           (tp->last_attacked > 0.0 && (now - tp->last_attacked) <= 10.0);
            if (mine_ok && d2 <= range_sq && (now - tp->last_trigger) > 2.0) {
                tp->last_trigger = now;
                trigger_kill_effect(jvm, ctx->world, pos.x, pos.y, pos.z);
            }
        }
        tp->was_alive = alive_now;
        tp->last_health = hp;
    }
    (*env)->DeleteLocalRef(env, (jobject)list);

    // Detect instant despawn / spectator removal right after combat (common on BedWars/Practice/CN servers)
    for (int i = 0; i < MAX_TRACKED_PLAYERS; i++) {
        TrackedPlayer *tp = &s_tracked[i];
        if (!tp->active) continue;

        if (!tp->seen_this_tick && tp->was_alive && (now - tp->last_seen) <= 0.25) {
            bool directly_fought = (tp->last_attacked > 0.0 && (now - tp->last_attacked) <= 2.8);
            bool lethal_state = (tp->last_health <= 10.0f) || ((now - tp->last_hurt) <= 1.2) || (tp->pos.y < 10.0);
            double odx = tp->pos.x - myPos.x, ody = tp->pos.y - myPos.y, odz = tp->pos.z - myPos.z;
            double old_d2 = odx * odx + ody * ody + odz * odz;
            // Must be well inside render distance (< 40 blocks) so walking out of chunk view never false-triggers
            double max_despawn_sq = (range < 40.0 ? range : 40.0);
            max_despawn_sq *= max_despawn_sq;
            if (directly_fought && lethal_state && old_d2 <= max_despawn_sq && (now - tp->last_trigger) > 2.0) {
                tp->last_trigger = now;
                tp->was_alive = false;
                trigger_kill_effect(jvm, ctx->world, tp->pos.x, tp->pos.y, tp->pos.z);
            }
        }

        // Expire stale tracked players after 14 seconds
        if ((now - tp->last_seen) > 14.0) {
            tp->active = false;
        }
    }
}

// ---- Packet Handlers (Event 2 Inbound: S19 Entity Death + S02 Chat Kill; Event 3 Outbound: C02 Attack) ----
struct KePktHook { char pad0[8]; Jvm *jvm; jobject pkt; };

static bool ke_is_kill_chat_message(const char *clean) {
    // Reject obvious player chat lines ("<Name> ..." or "Name: ...") unless tagged FINAL KILL
    if (clean[0] == '<') return false;
    if ((ke_contains_raw(clean, ": ") || ke_contains_raw(clean, "\xEF\xBC\x9A")) &&
        !ke_icontains(clean, "final kill")) {
        return false;
    }

    static const char *const kEnKeywords[] = {
        " was slain by ", " was killed by ", " was knocked ", " was thrown ",
        " was pushed ", " was shot by ", " was blown up ", " was burnt ",
        " was burned ", " was eliminated ", " was stomped ", " was slapped ",
        " was doomed ", " into the void", " fell into the void", " fell to their death",
        " final kill", " killed ", " slain by ", " eliminated ", " died"
    };
    for (int i = 0; i < (int)(sizeof(kEnKeywords) / sizeof(kEnKeywords[0])); i++) {
        if (ke_icontains(clean, kEnKeywords[i])) return true;
    }

    // Common Chinese Minecraft PvP / BedWars / SkyWars / Practice kill keywords (UTF-8)
    static const char *const kCnKeywords[] = {
        "\xE5\x87\xBB\xE6\x9D\x80", // 击杀
        "\xE6\x9D\x80\xE6\xAD\xBB", // 杀死
        "\xE6\x8E\xA8\xE5\x85\xA5", // 推入
        "\xE6\x89\x93\xE4\xB8\x8B", // 打下
        "\xE8\x99\x9A\xE7\xA9\xBA", // 虚空
        "\xE7\xBB\x88\xE7\xBB\x93", // 终结
        "\xE5\x87\xBB\xE8\xB4\xA5", // 击败
        "\xE6\xB7\x98\xE6\xB1\xB0", // 淘汰
        "\xE5\xB0\x84\xE6\x9D\x80", // 射杀
        "\xE7\x82\xB8\xE6\xAD\xBB", // 炸死
        "\xE9\x98\xB5\xE4\xBA\xA1", // 阵亡
        "\xE6\xAD\xBB\xE4\xBA\xA1"  // 死亡
    };
    for (int i = 0; i < (int)(sizeof(kCnKeywords) / sizeof(kCnKeywords[0])); i++) {
        if (ke_contains_raw(clean, kCnKeywords[i])) return true;
    }

    // Generic fallback: "... by <name>"
    return ke_icontains(clean, " by ");
}

static void kill_effects_on_packet_in(KePktHook *hook) {
    if (!hook || !hook->jvm || !hook->pkt) return;
    Jvm *jvm = hook->jvm;
    JNIEnv *env = jvm->env;
    jobject pkt = hook->pkt;
    if (!env || !jvm->ids) return;

    // 1. Fast path: S19PacketEntityStatus (opcode == 3 -> entity died!)
    if (jvm->ids->S19PacketEntityStatus &&
        (*env)->IsInstanceOf(env, pkt, jvm->ids->S19PacketEntityStatus)) {
        if (!s_s19_checked) {
            s_s19_checked = true;
            jclass c = jvm->ids->S19PacketEntityStatus;
            const char *names[3] = { "logicOpcode", "field_149163_b", (jvm->ids->names == 0) ? "b" : nullptr };
            for (int i = 0; i < 3; i++) {
                if (!names[i]) continue;
                jfieldID f = (*env)->GetFieldID(env, c, names[i], "B");
                if (f) { s_s19_fid_opcode = f; break; }
                (*env)->ExceptionClear(env);
            }
        }
        if (s_s19_fid_opcode && jvm->ids->S19PacketEntityStatus_entityId) {
            jbyte op = (*env)->GetByteField(env, pkt, s_s19_fid_opcode);
            if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); return; }
            if (op == 3) {
                int eid = (int)(*env)->GetIntField(env, pkt, jvm->ids->S19PacketEntityStatus_entityId);
                if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); return; }
                TrackedPlayer *tp = find_tracked_by_entity_id(eid);
                double now = time_now();
                if (tp && (now - tp->last_seen) <= 4.0 && (now - tp->last_trigger) > 2.0) {
                    bool mine_ok = (kill_effects_only_mine_setting.value == 0) ||
                                   ((now - tp->last_combat) <= 10.0) ||
                                   (tp->last_attacked > 0.0 && (now - tp->last_attacked) <= 10.0);
                    double range = (double)kill_effects_range_setting.value;
                    double dx = tp->pos.x - s_my_pos.x, dy = tp->pos.y - s_my_pos.y, dz = tp->pos.z - s_my_pos.z;
                    bool in_range = (s_my_pos_time <= 0.0) || ((dx * dx + dy * dy + dz * dz) <= range * range);
                    if (mine_ok && in_range) {
                        tp->last_trigger = now;
                        tp->was_alive = false;
                        enqueue_pending_kill(tp->pos.x, tp->pos.y, tp->pos.z);
                    }
                }
            }
        }
        return;
    }

    // 2. S02PacketChat kill message confirmation (cached class + cross-mapping MCP / SRG / Obf "Leu;")
    if (s_s02_cls && !(*env)->IsInstanceOf(env, pkt, s_s02_cls)) {
        return;
    }

    jfieldID fid_chat = s_s02_fid_chat;
    if (!fid_chat) {
        jclass pktCls = (*env)->GetObjectClass(env, pkt);
        if (!pktCls) return;
        fid_chat = (*env)->GetFieldID(env, pktCls, "chatComponent", "Lnet/minecraft/util/IChatComponent;");
        if (!fid_chat) {
            (*env)->ExceptionClear(env);
            fid_chat = (*env)->GetFieldID(env, pktCls, "field_148919_a", "Lnet/minecraft/util/IChatComponent;");
            if (!fid_chat) {
                (*env)->ExceptionClear(env);
                if (jvm->ids->names == 0) {
                    fid_chat = (*env)->GetFieldID(env, pktCls, "a", "Leu;");
                    if (!fid_chat) (*env)->ExceptionClear(env);
                }
            }
        }
        if (fid_chat && !s_s02_checked) {
            s_s02_checked = true;
            s_s02_fid_chat = fid_chat;
            s_s02_cls = (jclass)(*env)->NewGlobalRef(env, pktCls);
        }
        (*env)->DeleteLocalRef(env, pktCls);
        if (!fid_chat) return;
    }

    jobject comp = (*env)->GetObjectField(env, pkt, fid_chat);
    if ((*env)->ExceptionCheck(env) || !comp) { (*env)->ExceptionClear(env); return; }

    jmethodID mid_unfmt = s_comp_mid_unfmt;
    if (!mid_unfmt) {
        jclass compCls = (*env)->GetObjectClass(env, comp);
        if (compCls) {
            mid_unfmt = (*env)->GetMethodID(env, compCls, "getUnformattedText", "()Ljava/lang/String;");
            if (!mid_unfmt) {
                (*env)->ExceptionClear(env);
                mid_unfmt = (*env)->GetMethodID(env, compCls, "func_150260_c", "()Ljava/lang/String;");
                if (!mid_unfmt) {
                    (*env)->ExceptionClear(env);
                    mid_unfmt = (*env)->GetMethodID(env, compCls, "c", "()Ljava/lang/String;");
                    if (!mid_unfmt) (*env)->ExceptionClear(env);
                }
            }
            if (mid_unfmt) s_comp_mid_unfmt = mid_unfmt;
            (*env)->DeleteLocalRef(env, compCls);
        }
    }
    if (!mid_unfmt) { (*env)->DeleteLocalRef(env, comp); return; }

    jstring js = (jstring)(*env)->CallObjectMethod(env, comp, mid_unfmt);
    (*env)->DeleteLocalRef(env, comp);
    if ((*env)->ExceptionCheck(env) || !js) { (*env)->ExceptionClear(env); return; }

    const char *raw = (*env)->GetStringUTFChars(env, js, nullptr);
    if (raw) {
        char clean[320];
        ke_strip_mc_codes(raw, clean, sizeof(clean));
        (*env)->ReleaseStringUTFChars(env, js, raw);

        if (libc_strlen(clean) >= 6 && ke_is_kill_chat_message(clean)) {
            int my_pos_idx = s_my_name[0] ? ke_find_whole_name(clean, s_my_name) : -1;
            double now = time_now();
            double range = (double)kill_effects_range_setting.value;
            double range_sq = range * range;

            // Find the best matching recently-seen tracked player whose name appears in this kill message
            TrackedPlayer *best_tp = nullptr;
            double best_seen = -1.0;
            for (int i = 0; i < MAX_TRACKED_PLAYERS; i++) {
                TrackedPlayer *tp = &s_tracked[i];
                if (!tp->active || !tp->name[0]) continue;
                if (s_my_name[0] && ke_ieq(tp->name, s_my_name)) continue;
                if ((now - tp->last_seen) > 10.0 || (now - tp->last_trigger) <= 2.0) continue;

                int v_idx = ke_find_whole_name(clean, tp->name);
                if (v_idx < 0) continue;

                // When "Only my kills" is enabled, confirm we either appear in the kill line (at a different slot)
                // or directly fought them in the last 10 seconds
                bool my_name_in_line = (my_pos_idx >= 0 && my_pos_idx != v_idx);
                bool recent_combat = ((now - tp->last_combat) <= 10.0) ||
                                     (tp->last_attacked > 0.0 && (now - tp->last_attacked) <= 10.0);
                if (kill_effects_only_mine_setting.value == 1 && !my_name_in_line && !recent_combat) {
                    continue;
                }

                // Prefer the victim when both names appear ("<victim> killed by <killer>" or "<killer> 击杀了 <victim>"):
                // if my_name_in_line, the OTHER tracked player matched is unambiguously the victim!
                double dx = tp->pos.x - s_my_pos.x, dy = tp->pos.y - s_my_pos.y, dz = tp->pos.z - s_my_pos.z;
                if (s_my_pos_time > 0.0 && (dx * dx + dy * dy + dz * dz) > range_sq * 2.25) continue;

                if (tp->last_seen > best_seen) {
                    best_seen = tp->last_seen;
                    best_tp = tp;
                }
            }

            if (best_tp) {
                best_tp->last_trigger = now;
                best_tp->was_alive = false;
                enqueue_pending_kill(best_tp->pos.x, best_tp->pos.y, best_tp->pos.z);
            }
        }
    }
    (*env)->DeleteLocalRef(env, js);
}

// Event 3 (Outbound): Record exact entityId of every player we attack via C02PacketUseEntity
static void kill_effects_on_packet_out(KePktHook *hook) {
    if (!hook || !hook->jvm || !hook->pkt) return;
    Jvm *jvm = hook->jvm;
    JNIEnv *env = jvm->env;
    jobject pkt = hook->pkt;
    if (!env || !jvm->ids || !jvm->ids->C02PacketUseEntity) return;
    if (!(*env)->IsInstanceOf(env, pkt, jvm->ids->C02PacketUseEntity)) return;

    if (!s_c02_checked) {
        s_c02_checked = true;
        jclass c = jvm->ids->C02PacketUseEntity;
        const char *names[3] = { "entityId", "field_149567_a", (jvm->ids->names == 0) ? "a" : nullptr };
        for (int i = 0; i < 3; i++) {
            if (!names[i]) continue;
            jfieldID f = (*env)->GetFieldID(env, c, names[i], "I");
            if (f) { s_c02_fid_ent_id = f; break; }
            (*env)->ExceptionClear(env);
        }
    }
    if (!s_c02_fid_ent_id) return;

    int eid = (int)(*env)->GetIntField(env, pkt, s_c02_fid_ent_id);
    if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); return; }
    if (eid > 0) {
        double now = time_now();
        record_recent_attack(eid, now);
        TrackedPlayer *tp = find_tracked_by_entity_id(eid);
        if (tp) {
            tp->last_attacked = now;
            tp->last_combat = now;
        }
    }
}

// ---- 3D Particle, Lightning Bolt & Shockwave Renderer (Event 6) ----
typedef void (APIENTRY *fn_glEnable)(unsigned);
typedef void (APIENTRY *fn_glDisable)(unsigned);
typedef unsigned char (APIENTRY *fn_glIsEnabled)(unsigned);
typedef void (APIENTRY *fn_glGetIntegerv)(unsigned, int *);
typedef void (APIENTRY *fn_glActiveTexture)(unsigned);
typedef void (APIENTRY *fn_glUseProgram)(unsigned);
typedef void (APIENTRY *fn_glDepthMask)(unsigned char);
typedef void (APIENTRY *fn_glBlendFunc)(unsigned, unsigned);
typedef void (APIENTRY *fn_glLineWidth)(float);
typedef void (APIENTRY *fn_glBegin)(unsigned);
typedef void (APIENTRY *fn_glEnd)();
typedef void (APIENTRY *fn_glVertex3f)(float, float, float);
typedef void (APIENTRY *fn_glColor4f)(float, float, float, float);

static void draw_mini_cube(float cx, float cy, float cz, float hs) {
    fn_glVertex3f v3 = (fn_glVertex3f)pGlVertex3f;
    float x0 = cx - hs, x1 = cx + hs;
    float y0 = cy - hs, y1 = cy + hs;
    float z0 = cz - hs, z1 = cz + hs;
    v3(x0, y1, z0); v3(x1, y1, z0); v3(x1, y1, z1); v3(x0, y1, z1);
    v3(x0, y0, z0); v3(x0, y0, z1); v3(x1, y0, z1); v3(x1, y0, z0);
    v3(x0, y0, z1); v3(x1, y0, z1); v3(x1, y1, z1); v3(x0, y1, z1);
    v3(x0, y0, z0); v3(x0, y1, z0); v3(x1, y1, z0); v3(x1, y0, z0);
    v3(x0, y0, z0); v3(x0, y0, z1); v3(x0, y1, z1); v3(x0, y1, z0);
    v3(x1, y0, z0); v3(x1, y1, z0); v3(x1, y1, z1); v3(x1, y0, z1);
}

static void draw_bolt_strip(const float (*pts)[3], int count, float bx, float by, float bz) {
    fn_glBegin begin = (fn_glBegin)pGlBegin;
    fn_glEnd end = (fn_glEnd)pGlEnd;
    fn_glVertex3f v3 = (fn_glVertex3f)pGlVertex3f;
    begin(0x0003 /* GL_LINE_STRIP */);
    for (int i = 0; i < count; i++) {
        v3(bx + pts[i][0], by + pts[i][1], bz + pts[i][2]);
    }
    end();
}

static void kill_effects_on_render_3d(EnvRender3DEvt *ev) {
    if (!ev || !pGlEnable || !pGlDisable || !pGlBegin || !pGlEnd || !pGlVertex3f || !pGlColor4f || !pGlDepthMask)
        return;

    bool any_active = false;
    for (int i = 0; i < MAX_KE_PARTICLES && !any_active; i++) if (s_parts[i].active) any_active = true;
    for (int i = 0; i < MAX_KE_RINGS && !any_active; i++)     if (s_rings[i].active) any_active = true;
    for (int i = 0; i < MAX_KE_BOLTS && !any_active; i++)     if (s_bolts[i].active) any_active = true;

    double now = time_now();
    float dt = (s_last_render_t > 0.0) ? (float)(now - s_last_render_t) : 0.016f;
    s_last_render_t = now;
    if (dt < 0.0f || dt > 0.15f) dt = 0.016f;
    if (!any_active) return;

    // Carefully save OpenGL state (including active shader program & MC lightmap unit 1!)
    int prev_prog = 0;
    int prev_active_tex = 0x84C0;
    int prev_dmask = 1;
    unsigned char prev_depth    = pGlIsEnabled ? ((fn_glIsEnabled)pGlIsEnabled)(0x0B71) : 0;
    unsigned char prev_cull     = pGlIsEnabled ? ((fn_glIsEnabled)pGlIsEnabled)(0x0B44) : 0;
    unsigned char prev_tex0     = pGlIsEnabled ? ((fn_glIsEnabled)pGlIsEnabled)(0x0DE1) : 0;
    unsigned char prev_tex1     = 0;
    unsigned char prev_alpha    = pGlIsEnabled ? ((fn_glIsEnabled)pGlIsEnabled)(0x0BC0) : 0;
    unsigned char prev_lighting = pGlIsEnabled ? ((fn_glIsEnabled)pGlIsEnabled)(0x0B50) : 0;
    unsigned char prev_fog      = pGlIsEnabled ? ((fn_glIsEnabled)pGlIsEnabled)(0x0B60) : 0;

    if (pGlGetIntegerv) {
        ((fn_glGetIntegerv)pGlGetIntegerv)(0x8B8D /* GL_CURRENT_PROGRAM */, &prev_prog);
        ((fn_glGetIntegerv)pGlGetIntegerv)(0x84E0 /* GL_ACTIVE_TEXTURE */, &prev_active_tex);
        ((fn_glGetIntegerv)pGlGetIntegerv)(0x0B72 /* GL_DEPTH_WRITEMASK */, &prev_dmask);
    }

    if (prev_prog != 0 && pGlUseProgram) ((fn_glUseProgram)pGlUseProgram)(0);
    if (pGlActiveTexture) {
        ((fn_glActiveTexture)pGlActiveTexture)(0x84C1 /* GL_TEXTURE1 */);
        if (pGlIsEnabled) prev_tex1 = ((fn_glIsEnabled)pGlIsEnabled)(0x0DE1);
        ((fn_glDisable)pGlDisable)(0x0DE1);
        ((fn_glActiveTexture)pGlActiveTexture)(0x84C0 /* GL_TEXTURE0 */);
    }

    ((fn_glEnable)pGlEnable)(0x0B71);   // GL_DEPTH_TEST
    ((fn_glDepthMask)pGlDepthMask)(0);
    ((fn_glDisable)pGlDisable)(0x0B44); // GL_CULL_FACE
    ((fn_glDisable)pGlDisable)(0x0DE1); // GL_TEXTURE_2D
    ((fn_glDisable)pGlDisable)(0x0BC0); // GL_ALPHA_TEST
    ((fn_glDisable)pGlDisable)(0x0B50); // GL_LIGHTING
    ((fn_glDisable)pGlDisable)(0x0B60); // GL_FOG
    ((fn_glEnable)pGlEnable)(0x0BE2);   // GL_BLEND
    if (pGlBlendFunc) ((fn_glBlendFunc)pGlBlendFunc)(0x0302, 0x0303);

    // 1. Update & Draw Procedural 3D Lightning Bolts (glowing colored shell + white-hot core + forks)
    for (int i = 0; i < MAX_KE_BOLTS; i++) {
        KeBolt *bt = &s_bolts[i];
        if (!bt->active) continue;
        bt->age += dt;
        if (bt->age >= bt->max_age) { bt->active = false; continue; }

        float life = 1.0f - (bt->age / bt->max_age);
        // Quick flicker pulse on strike
        float flicker = 0.78f + 0.22f * libc_sinf(bt->age * 55.0f);
        float a = life * life * flicker;
        float bx = (float)(bt->x - ev->cam.x);
        float by = (float)(bt->y - ev->cam.y);
        float bz = (float)(bt->z - ev->cam.z);

        // Soft vertical energy beam column at impact
        if (a > 0.05f) {
            float col_r = 0.22f + (1.0f - life) * 0.55f;
            ((fn_glColor4f)pGlColor4f)(bt->r, bt->g, bt->b, a * 0.22f);
            ((fn_glBegin)pGlBegin)(0x0007 /* GL_QUADS */);
            for (int k = 0; k < 4; k++) {
                float a0 = (float)k * 1.5707963f;
                float a1 = a0 + 1.5707963f;
                float x0 = bx + ke_cosf(a0) * col_r, z0 = bz + libc_sinf(a0) * col_r;
                float x1 = bx + ke_cosf(a1) * col_r, z1 = bz + libc_sinf(a1) * col_r;
                ((fn_glVertex3f)pGlVertex3f)(x0, by, z0);
                ((fn_glVertex3f)pGlVertex3f)(x1, by, z1);
                ((fn_glVertex3f)pGlVertex3f)(x1, by + 24.0f, z1);
                ((fn_glVertex3f)pGlVertex3f)(x0, by + 24.0f, z0);
            }
            ((fn_glEnd)pGlEnd)();
        }

        // Outer wide colored glow bolt
        if (pGlLineWidth) ((fn_glLineWidth)pGlLineWidth)(6.5f);
        ((fn_glColor4f)pGlColor4f)(bt->r, bt->g, bt->b, a * 0.42f);
        draw_bolt_strip(bt->pts, BOLT_SEGS + 1, bx, by, bz);

        // Mid vivid colored bolt + side branches
        if (pGlLineWidth) ((fn_glLineWidth)pGlLineWidth)(3.0f);
        ((fn_glColor4f)pGlColor4f)(ke_clampf(bt->r * 1.25f + 0.15f, 0.0f, 1.0f),
                                   ke_clampf(bt->g * 1.25f + 0.15f, 0.0f, 1.0f),
                                   ke_clampf(bt->b * 1.25f + 0.15f, 0.0f, 1.0f), a * 0.85f);
        draw_bolt_strip(bt->pts, BOLT_SEGS + 1, bx, by, bz);
        for (int bi = 0; bi < BOLT_BRANCHES; bi++) {
            draw_bolt_strip(bt->br[bi], BRANCH_SEGS + 1, bx, by, bz);
        }

        // White-hot inner core
        if (pGlLineWidth) ((fn_glLineWidth)pGlLineWidth)(1.4f);
        ((fn_glColor4f)pGlColor4f)(1.0f, 1.0f, 1.0f, ke_clampf(a * 1.15f, 0.0f, 1.0f));
        draw_bolt_strip(bt->pts, BOLT_SEGS + 1, bx, by, bz);
    }

    // 2. Update & Draw 3D Particles
    ((fn_glBegin)pGlBegin)(0x0007 /* GL_QUADS */);
    for (int i = 0; i < MAX_KE_PARTICLES; i++) {
        KeParticle *p = &s_parts[i];
        if (!p->active) continue;
        p->age += dt;
        if (p->age >= p->max_age) { p->active = false; continue; }

        if (p->style == 0) {
            p->vy -= p->gravity * dt;
            p->vx *= (1.0f - 1.4f * dt);
            p->vz *= (1.0f - 1.4f * dt);
            p->x += (double)(p->vx * dt);
            p->y += (double)(p->vy * dt);
            p->z += (double)(p->vz * dt);
        } else {
            p->angle += p->spin_speed * dt;
            p->radius += 0.35f * dt;
            p->x = p->origin_x + (double)(ke_cosf(p->angle) * p->radius);
            p->z = p->origin_z + (double)(libc_sinf(p->angle) * p->radius);
            p->y += (double)(p->vy * dt);
        }

        float life = 1.0f - (p->age / p->max_age);
        float alpha = life * life * 0.92f;
        float hs = p->size * (0.45f + 0.55f * life);
        ((fn_glColor4f)pGlColor4f)(p->r, p->g, p->b, alpha);
        draw_mini_cube((float)(p->x - ev->cam.x), (float)(p->y - ev->cam.y), (float)(p->z - ev->cam.z), hs);
    }
    ((fn_glEnd)pGlEnd)();

    // 3. Update & Draw Expanding Shockwave / Halo Rings
    if (pGlLineWidth) ((fn_glLineWidth)pGlLineWidth)(2.4f);
    for (int i = 0; i < MAX_KE_RINGS; i++) {
        KeRing *rg = &s_rings[i];
        if (!rg->active) continue;
        rg->age += dt;
        if (rg->age >= rg->max_age) { rg->active = false; continue; }
        rg->y += (double)(rg->rise_speed * dt);

        float t = rg->age / rg->max_age;
        float ease = 1.0f - (1.0f - t) * (1.0f - t);
        float rad = 0.25f + ease * rg->max_radius;
        float alpha = (1.0f - t) * 0.88f;
        float rx = (float)(rg->x - ev->cam.x);
        float ry = (float)(rg->y - ev->cam.y);
        float rz = (float)(rg->z - ev->cam.z);

        ((fn_glColor4f)pGlColor4f)(rg->r, rg->g, rg->b, alpha);
        ((fn_glBegin)pGlBegin)(0x0002 /* GL_LINE_LOOP */);
        const int SEGS = 32;
        for (int s = 0; s < SEGS; s++) {
            float a = ((float)s / (float)SEGS) * 6.2831853f;
            ((fn_glVertex3f)pGlVertex3f)(rx + ke_cosf(a) * rad, ry, rz + libc_sinf(a) * rad);
        }
        ((fn_glEnd)pGlEnd)();
    }

    // Restore all saved OpenGL states cleanly
    if (pGlLineWidth) ((fn_glLineWidth)pGlLineWidth)(1.0f);
    ((fn_glDepthMask)pGlDepthMask)(prev_dmask ? 1 : 0);
    if (!prev_depth)    ((fn_glDisable)pGlDisable)(0x0B71);
    if (prev_cull)      ((fn_glEnable)pGlEnable)(0x0B44);
    if (prev_alpha)     ((fn_glEnable)pGlEnable)(0x0BC0);
    if (prev_lighting)  ((fn_glEnable)pGlEnable)(0x0B50);
    if (prev_fog)       ((fn_glEnable)pGlEnable)(0x0B60);
    if (prev_tex0)      ((fn_glEnable)pGlEnable)(0x0DE1);
    if (pGlActiveTexture) {
        ((fn_glActiveTexture)pGlActiveTexture)(0x84C1 /* GL_TEXTURE1 */);
        if (prev_tex1) ((fn_glEnable)pGlEnable)(0x0DE1);
        ((fn_glActiveTexture)pGlActiveTexture)((unsigned)prev_active_tex);
    }
    if (prev_prog != 0 && pGlUseProgram) ((fn_glUseProgram)pGlUseProgram)((unsigned)prev_prog);
    ((fn_glColor4f)pGlColor4f)(1.0f, 1.0f, 1.0f, 1.0f);
}

static void clear_kill_effects_state() {
    for (int i = 0; i < MAX_TRACKED_PLAYERS; i++) s_tracked[i].active = false;
    for (int i = 0; i < MAX_PENDING_KILLS; i++)   __atomic_store_n(&s_pending[i].ready, 0, __ATOMIC_SEQ_CST);
    for (int i = 0; i < MAX_RECENT_ATTACKS; i++)  { s_attacks[i].entity_id = 0; s_attacks[i].time = 0.0; }
    for (int i = 0; i < MAX_KE_PARTICLES; i++)    s_parts[i].active = false;
    for (int i = 0; i < MAX_KE_RINGS; i++)        s_rings[i].active = false;
    for (int i = 0; i < MAX_KE_BOLTS; i++)        s_bolts[i].active = false;
    s_my_pos_time = 0.0;
}

static void kill_effects_on_toggle(EnvToggleEvt *hook) {
    if (!hook || hook->ev != &kill_effects_module_descriptor) return;
    clear_kill_effects_state();
    s_last_render_t = time_now();
}

static void kill_effects_on_shutdown(EnvToggleEvt *hook) {
    clear_kill_effects_state();
    if (s_s02_cls && hook && hook->ctx && hook->ctx->jvm) {
        JNIEnv *env = ((Jvm *)hook->ctx->jvm)->env;
        if (env && *env) (*env)->DeleteGlobalRef(env, s_s02_cls);
    }
    s_s02_cls = nullptr;
    s_s02_fid_chat = nullptr;
    s_comp_mid_unfmt = nullptr;
    s_s02_checked = false;
    s_s19_fid_opcode = nullptr;
    s_s19_checked = false;
    s_c02_fid_ent_id = nullptr;
    s_c02_checked = false;
}

extern "C" EnvModule kill_effects_module_descriptor = {
    "Kill Effects",
    "Visual and audio effects when killing players.",
    5, // category = 5 (Environment)
    0,
    {0, 0, 0},
    0,
    0,
    0,
    {0},
    {0},
    0.0f,
    {0},
    0,
    {0},
    {
        /* 0: on_tick */       {(EnvHandler)kill_effects_on_tick, (void *)10000},
        /* 1 */                {nullptr, nullptr},
        /* 2: on_packet_in */  {(EnvHandler)kill_effects_on_packet_in, (void *)10000},
        /* 3: on_packet_out */ {(EnvHandler)kill_effects_on_packet_out, (void *)10000},
        /* 4 */                {nullptr, nullptr},
        /* 5: on_toggle */     {(EnvHandler)kill_effects_on_toggle, nullptr},
        /* 6: on_render_3d */  {(EnvHandler)kill_effects_on_render_3d, (void *)10000},
        /* 7..25 */            {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
                               {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
                               {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
                               {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
                               {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
        /* 26: on_shutdown */  {(EnvHandler)kill_effects_on_shutdown, nullptr}
    },
    (void (*)(void *, void *))kill_effects_gui,
    (void (*)(void *))kill_effects_register,
    (void (*)(void *))kill_effects_status
};
