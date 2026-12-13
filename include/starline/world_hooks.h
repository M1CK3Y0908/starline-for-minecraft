// World Environment, Weather, and Engine Hook API for Starline.
//
// Provides:
//   1. Cross-mapping (1.8.9 MCP / SRG / Obfuscated) JNI helpers for World time,
//      weather (rain, thunder, lightning), gamma/brightness, fog color, dimension,
//      sound, and world/weather packet inspection.
//   2. Ready-to-use `WorldEnvOverride` controller enforced automatically every tick,
//      pre-render, and inbound packet (S03PacketTimeUpdate / S2BPacketChangeGameState),
//      with automatic vanilla state capture & restoration on disable.
//   3. Extensible `WorldHookCallbacks` registry hooked into every world event in the
//      engine (world load/switch, pre/post tick, pre-render, 3D render, block change,
//      chunk load/unload, inbound/outbound packets).
#pragma once
#include "starline/engine.h"
#include "starline/jids.h"

#ifdef __cplusplus
extern "C" {
#endif

// Netty packet verdicts understood by StarlineChannelHandler.onPacket
enum WorldPacketVerdict {
    WORLD_PKT_PASS          = 0,  // normal delivery
    WORLD_PKT_HOLD          = 1,  // queue / delay packet
    WORLD_PKT_CANCEL        = 2,  // drop / cancel packet
    WORLD_PKT_FORCE_THROUGH = 3   // bypass hold queue
};

// Built-in weather override modes
enum WorldWeatherMode {
    WORLD_WEATHER_VANILLA = 0,    // do not override server weather
    WORLD_WEATHER_CLEAR   = 1,    // force clear sky (rain = 0, thunder = 0)
    WORLD_WEATHER_RAIN    = 2,    // force rain (rain = 1, thunder = 0)
    WORLD_WEATHER_THUNDER = 3,    // force thunderstorm (rain = 1, thunder = 1)
    WORLD_WEATHER_CUSTOM  = 4     // use custom rain_strength & thunder_strength
};

// S2BPacketChangeGameState state IDs relevant to world weather
enum WorldGameStateChange {
    WORLD_GAMESTATE_END_RAIN        = 1,
    WORLD_GAMESTATE_BEGIN_RAIN      = 2,
    WORLD_GAMESTATE_RAIN_STRENGTH   = 7,
    WORLD_GAMESTATE_THUNDER_STRENGTH = 8
};

// Live environment override state.
// Any module (e.g. Ambience / Weather / TimeChanger / Fullbright) can mutate this
// struct via world_env_get_override(); engine world hooks enforce it automatically
// and restore the captured server values once disabled.
struct WorldEnvOverride {
    // ---- Time ----
    unsigned char time_enabled;          // 1 = lock client world time to custom_time
    unsigned char block_time_packets;    // 1 = cancel server S03PacketTimeUpdate (still tracks server_time)
    long long     custom_time;           // ticks 0..24000 (1000=Day, 6000=Noon, 13000=Sunset, 18000=Night)

    // ---- Weather ----
    unsigned char weather_enabled;       // 1 = override rain/thunder strength
    unsigned char block_weather_packets; // 1 = cancel server S2BPacketChangeGameState rain/thunder updates
    int           weather_mode;          // WorldWeatherMode (0..4)
    float         rain_strength;         // 0.0f .. 1.0f (used when weather_mode == WORLD_WEATHER_CUSTOM)
    float         thunder_strength;      // 0.0f .. 1.0f (used when weather_mode == WORLD_WEATHER_CUSTOM)

    // ---- Brightness / Gamma ----
    unsigned char gamma_enabled;         // 1 = override GameSettings.gammaSetting
    float         custom_gamma;          // e.g. 10.0f for fullbright

    // ---- Fog Color ----
    unsigned char fog_enabled;           // 1 = override EntityRenderer.fogColorRed/Green/Blue
    float         fog_r;                 // 0.0f .. 1.0f
    float         fog_g;                 // 0.0f .. 1.0f
    float         fog_b;                 // 0.0f .. 1.0f

    // ---- Captured Vanilla State (read-only for modules, managed by engine) ----
    unsigned char has_saved_time;
    long long     saved_world_time;
    unsigned char has_saved_weather;
    float         saved_rain_strength;
    float         saved_thunder_strength;
    unsigned char has_saved_gamma;
    float         saved_gamma;
};

// Callback table for custom world / environment modules.
// Any field may be nullptr if unused.
struct WorldHookCallbacks {
    const char *name;
    void (*on_world_load)(Ctx *ctx, int new_world_hash, int old_world_hash);
    void (*on_world_pre_tick)(Ctx *ctx);
    void (*on_world_post_tick)(Ctx *ctx);
    void (*on_world_pre_render)(Ctx *ctx, float partial_ticks);
    void (*on_world_render_3d)(Ctx *ctx, double cam_x, double cam_y, double cam_z, float partial_ticks);
    void (*on_block_change)(Jvm *jvm, void *world, int x, int y, int z, int block_id);
    void (*on_chunk_load)(Jvm *jvm, void *world, int cx, int cz);
    void (*on_chunk_unload)(Jvm *jvm, void *world, int cx, int cz);
    void (*on_packet_in)(Jvm *jvm, jobject pkt, int *verdict);
    void (*on_packet_out)(Jvm *jvm, jobject pkt, int *verdict);
};

// ---- Hook Registration ----
bool world_hooks_register(const WorldHookCallbacks *cb);
void world_hooks_unregister(const WorldHookCallbacks *cb);

// ---- Environment Override Controller ----
WorldEnvOverride *world_env_get_override(void);
void world_env_reset_overrides(Jvm *jvm, void *minecraft, void *world);

// ---- Low-level World / Time / Weather / Environment JNI API ----
long long world_env_get_world_time(Jvm *jvm, void *world);
void      world_env_set_world_time(Jvm *jvm, void *world, long long time);
long long world_env_get_total_world_time(Jvm *jvm, void *world);
jobject   world_env_get_world_info(Jvm *jvm, void *world); // caller DeleteLocalRef
int       world_env_get_dimension_id(Jvm *jvm, void *world);

float     world_env_get_rain_strength(Jvm *jvm, void *world);
void      world_env_set_rain_strength(Jvm *jvm, void *world, float strength);
float     world_env_get_thunder_strength(Jvm *jvm, void *world);
void      world_env_set_thunder_strength(Jvm *jvm, void *world, float strength);
void      world_env_set_raining(Jvm *jvm, void *world, bool raining);
void      world_env_set_thundering(Jvm *jvm, void *world, bool thundering);
bool      world_env_is_raining(Jvm *jvm, void *world);
bool      world_env_is_thundering(Jvm *jvm, void *world);
bool      world_env_spawn_lightning(Jvm *jvm, void *world, double x, double y, double z, bool play_sound);

float     world_env_get_gamma(Jvm *jvm, void *minecraft);
void      world_env_set_gamma(Jvm *jvm, void *minecraft, float gamma);
void      world_env_set_fog_color(Jvm *jvm, void *minecraft, float r, float g, float b);
void      world_env_play_sound(Jvm *jvm, void *world, double x, double y, double z,
                               const char *sound_name, float volume, float pitch, bool distance_delay);

// ---- World Packet Inspection Helpers (for on_packet_in) ----
bool world_pkt_is_time_update(Jvm *jvm, jobject pkt, long long *out_total_time, long long *out_world_time);
bool world_pkt_is_change_game_state(Jvm *jvm, jobject pkt, int *out_state, float *out_value);
bool world_pkt_is_spawn_global_entity(Jvm *jvm, jobject pkt);
bool world_pkt_is_join_or_respawn(Jvm *jvm, jobject pkt);

// ---- Internal Engine Dispatchers (called from java_natives_world.cpp / java_natives_frame.cpp) ----
void world_hooks_dispatch_pre_tick(Ctx *ctx);
void world_hooks_dispatch_post_tick(Ctx *ctx);
void world_hooks_dispatch_pre_render(Ctx *ctx, float partial_ticks);
void world_hooks_dispatch_render_3d(Ctx *ctx, double cam_x, double cam_y, double cam_z, float partial_ticks);
void world_hooks_dispatch_block_change(Jvm *jvm, void *world, int x, int y, int z, int block_id);
void world_hooks_dispatch_chunk_load(Jvm *jvm, void *world, int cx, int cz);
void world_hooks_dispatch_chunk_unload(Jvm *jvm, void *world, int cx, int cz);
void world_hooks_dispatch_packet(Jvm *jvm, jobject pkt, unsigned char outbound, int *verdict);

#ifdef __cplusplus
}
#endif
