// Live World/Match Player List + Official Hypixel API v2 (BedWars & SkyWars) Stats Client.
#pragma once

#define PLIST_MAX_PLAYERS 128
#define PLIST_CACHE_MAX   64

struct PlayerListEntry {
    char name[24];
    char uuid_hex[36];      // 32-char lowercase hex UUID without dashes (empty if unknown)
    int  ping;              // tab-list ping in ms (-1 if unknown)
    float dist;             // distance in blocks if loaded in world (-1.0f if not in render range)
    unsigned char in_world; // 1 = loaded entity in current world
    unsigned char is_self;  // 1 = local player
};

enum {
    HSTATS_IDLE    = 0,
    HSTATS_LOADING = 1,
    HSTATS_OK      = 2,
    HSTATS_NICKED  = 3,
    HSTATS_ERROR   = 4
};

struct HypixelPlayerStats {
    char key_name[24];      // lookup key (lowercase or exact username)
    char display_name[24];
    char uuid_hex[36];
    char rank[20];          // e.g. "MVP++", "MVP+", "VIP+", "NON"
    int  status;            // HSTATS_*
    char error_msg[96];

    float network_level;

    // BedWars stats
    int   bw_stars;
    long long bw_wins;
    long long bw_losses;
    long long bw_final_kills;
    long long bw_final_deaths;
    long long bw_beds_broken;
    long long bw_beds_lost;
    long long bw_winstreak;
    unsigned char bw_has_winstreak;
    float bw_fkdr;
    float bw_wlr;
    float bw_win_rate;      // 0..100 %
    float bw_bblr;

    // SkyWars stats
    int   sw_level;
    long long sw_wins;
    long long sw_losses;
    long long sw_kills;
    long long sw_deaths;
    long long sw_heads;
    long long sw_winstreak;
    unsigned char sw_has_winstreak;
    float sw_kdr;
    float sw_wlr;
    float sw_win_rate;      // 0..100 %
    float sw_kills_per_game;
};

#ifdef __cplusplus
extern "C" {
#endif

// Called on the MC Client/Render thread each frame (throttled internally for player scan; drains command queue immediately).
void PlayerList_Tick(void *jvm, void *minecraft, void *world, void *local_player);

// Force an immediate re-scan on the next Tick.
void PlayerList_RequestRefresh(void);

// Snapshot current match/world player roster into caller buffer. Returns count written.
int PlayerList_GetPlayers(PlayerListEntry *out_buf, int max_count);

// Queue an in-game chat command (e.g. "/report <name>") to be sent safely on the MC client thread.
void PlayerList_QueueCommand(const char *cmd);

// Hypixel API Key management (persisted in %APPDATA%\Starline\hypixel_apikey.txt)
void PlayerList_GetApiKey(char *out_buf, int cap);
void PlayerList_SetApiKey(const char *key);

// Query Hypixel API v2 stats asynchronously (or return cached result; pass force_refresh=1 to re-fetch).
void PlayerList_QueryStats(const char *player_name, const char *uuid_hex, int force_refresh);

// Lookup cached / in-flight stats for a player by username. Returns true if an entry exists.
bool PlayerList_GetCachedStats(const char *player_name, HypixelPlayerStats *out_stats);

#ifdef __cplusplus
}
#endif
