// Teams - treat players of your team as teammates (optimized for Hypixel).
//
// Primary check (Hypixel BedWars / SkyWars / Duels / MegaWalls):
//   Compares ScorePlayerTeam color prefix (namePrefixSPT) directly between local player
//   and target player (with Tab-list NetworkPlayerInfo.getPlayerTeam fallback on 1.8.9),
//   filtering out empty/default white/gray and Hypixel lobby rank / Pit level prefixes.
// Fallback check:
//   Symmetric Tab / formatted display name color-code comparison (ignoring default 'f'/'r'/'7'),
//   plus manual colour-list selection ("team_colors").
//
// Also exports `teams_is_same_team(Ctx*, void*)` and `teams_is_player_in_tab(Ctx*, void*)`
// so modules like BedWars can filter teammates even if the Teams module toggle is off.
//
// Callbacks (descriptor slots +0x48 / +0x98 / +0x1e8):
//   teams_on_tick      every tick: tag teammates
//   teams_on_toggle    module switched off: untag everyone
//   teams_on_shutdown  module unloaded: free the colour list
#include "starline/engine.h"
#include "starline/jids.h"

// ---- settings ----
extern "C" unsigned char teams_match_self_color_value;   // "match_self_color"
extern "C" void *teams_colour_table;                     // the ticked colours (sorted list of 0..15)
extern "C" char key_colour_vector_header[];

// ---- module state ----
extern "C" char teams_module_descriptor[];

struct EventHook {
    char padding_00[8];
    Ctx *ctx;            // +0x08 game context
    void *ev;            // +0x10 module descriptor that was toggled
    unsigned char on;    // +0x18 1 = switched on
};

// ---- game / engine functions ----
FN(void *, java_call_minecraft_get_net_handler, (void *jvm, void *minecraft));
FN(void *, java_get_net_handler_play_client, (void *jvm, void *net_handler_play_client));    // the tab list (uuid -> info)
FN(void *, java_get_entity_uuid, (void *jvm, void *entity));
FN(void *, java_call_map_get, (void *jvm, void *object, void *key));
FN(void *, java_get_network_player_info_display_name, (void *jvm, void *network_player_info));
FN(void *, java_call_ichat_component_get_formatted_text, (void *jvm, void *object));
FN(void *, java_call_entity_get_formatted_command_sender_name, (void *jvm, void *entity));
FN(unsigned short, name_prefix_code, (void *jvm, void *object));       // first colour code in a text
FN(void *, java_call_network_player_info_get_player_team, (void *jvm, void *network_player_info));
FN(void *, java_call_entity_living_base_get_team, (void *jvm, void *entity_living_base));
FN(void *, java_jni_is_instance_of_score_player_team, (void *jvm, void *candidate));
FN(jstring, java_get_score_player_team, (void *jvm, void *score_player_team));
FN(unsigned short, name_last_code, (void *jvm, void *object));         // the team's colour code
FN(unsigned short, entity_name_colour, (void *jvm, void *entity));     // colour code of the name tag
FN(void *, java_get_world_player_entities, (void *jvm, void *world));
FN(int, java_call_list_size, (void *jvm, void *list));
FN(void *, java_call_list_get, (void *jvm, void *list, int i));
FN(void, entity_flags_set, (void *jvm, void *entity, int on));
FN(void, entity_flags_clear, (void *jvm, void *entity, int on));
FN(void *, binary_search, (void *table, int n, void *key, void *val, void *cb));
FN(void, compare_signed_chars, ());
FN(void, libc_free, (void *ptr));

enum { FLAG_TEAMMATE = 1, COLOUR_RESET = 'r' };

static bool str_eq(const char *a, const char *b) {
    if (!a || !b) return false;
    while (*a && *b) {
        if (*a != *b) return false;
        a++;
        b++;
    }
    return *a == *b;
}

static bool str_has(const char *hay, const char *needle) {
    if (!hay || !needle || !*needle) return false;
    for (int i = 0; hay[i]; i++) {
        int j = 0;
        while (needle[j] && hay[i + j] == needle[j]) j++;
        if (!needle[j]) return true;
    }
    return false;
}

static bool is_ourselves(Ctx *ctx, void *entity) {
    JNIEnv *env = ((Jvm *)ctx->jvm)->env;
    return (*env)->IsSameObject(env, (jobject)ctx->player, (jobject)entity) != 0;
}

// Get NetworkPlayerInfo from Tab list (1.8.9 only). Caller must DeleteLocalRef if non-null.
static jobject get_tab_info(Ctx *ctx, void *tab_list, void *entity) {
    if (!tab_list || !entity) return nullptr;
    JNIEnv *env = ((Jvm *)ctx->jvm)->env;
    void *uuid = java_get_entity_uuid(ctx->jvm, entity);
    if (!uuid) return nullptr;
    jobject info = (jobject)java_call_map_get(ctx->jvm, tab_list, uuid);
    (*env)->DeleteLocalRef(env, (jobject)uuid);
    return info;
}

static jobject get_tab_list(Ctx *ctx) {
    if (!ctx || !ctx->jvm || !ctx->minecraft) return nullptr;
    if (!**(int **)ctx->jvm) return nullptr; // 1.7.10 has no playerInfoMap
    JNIEnv *env = ((Jvm *)ctx->jvm)->env;
    void *net_handler = java_call_minecraft_get_net_handler(ctx->jvm, ctx->minecraft);
    if (!net_handler) return nullptr;
    jobject tab_list = (jobject)java_get_net_handler_play_client(ctx->jvm, net_handler);
    (*env)->DeleteLocalRef(env, (jobject)net_handler);
    return tab_list;
}

// Check if a player exists in the 1.8.9 Tab list (filters out Hypixel shop NPCs & fake entities).
extern "C" bool teams_is_player_in_tab(Ctx *ctx, void *entity) {
    if (!ctx || !ctx->jvm || !entity) return false;
    if (!**(int **)ctx->jvm) return true; // 1.7.10 fallback
    JNIEnv *env = ((Jvm *)ctx->jvm)->env;
    jobject tab_list = get_tab_list(ctx);
    if (!tab_list) return true; // cannot determine -> don't falsely block
    jobject info = get_tab_info(ctx, tab_list, entity);
    bool present = (info != nullptr);
    if (info) (*env)->DeleteLocalRef(env, info);
    (*env)->DeleteLocalRef(env, tab_list);
    return present;
}

// Filter out prefixes that represent Hypixel lobbies, ranks, Pit levels, or uncolored defaults.
// Note: Hypixel BedWars White ("§f§lW §f") and Gray/Silver ("§7§lS §7") have length > 3 and pass!
// Hypixel SkyWars Teams ("§a" / "§c") pass!
static bool is_invalid_hypixel_team_prefix(const char *p) {
    if (!p || !p[0]) return true;

    // Bare single color code for default/lobby non-rank: "§7", "§f", "§r" (UTF-8: 0xC2 0xA7 <ch>)
    if ((unsigned char)p[0] == 0xc2 && (unsigned char)p[1] == 0xa7 && p[2] != 0 && p[3] == 0) {
        char c = p[2];
        if (c == '7' || c == 'f' || c == 'F' || c == 'r' || c == 'R')
            return true;
    }

    // Hypixel lobby rank prefixes
    if (str_has(p, "[VIP") || str_has(p, "[MVP") || str_has(p, "[YOUTUBE") ||
        str_has(p, "[HELPER") || str_has(p, "[MOD") || str_has(p, "[ADMIN") ||
        str_has(p, "[GM") || str_has(p, "[PIG")) {
        return true;
    }

    // Hypixel Pit level bracket e.g. "§7[§e120§7] " (contains digits inside [...])
    bool in_bracket = false;
    for (int i = 0; p[i]; i++) {
        if (p[i] == '[') {
            in_bracket = true;
        } else if (p[i] == ']') {
            in_bracket = false;
        } else if (in_bracket && p[i] >= '0' && p[i] <= '9') {
            // Skip color code digit immediately following § (0xC2 0xA7)
            if (!(i >= 2 && (unsigned char)p[i - 2] == 0xc2 && (unsigned char)p[i - 1] == 0xa7)) {
                return true;
            }
        }
    }

    return false;
}

// Extract ScorePlayerTeam.colorPrefix (namePrefixSPT) into outBuf.
// Returns true if a valid ScorePlayerTeam was resolved.
static bool get_team_prefix(Ctx *ctx, void *tab_list, void *entity, char *outBuf, int outCap, unsigned short *outColor) {
    outBuf[0] = 0;
    if (outColor) *outColor = 0;
    if (!ctx || !ctx->jvm || !entity) return false;
    JNIEnv *env = ((Jvm *)ctx->jvm)->env;

    void *team = java_call_entity_living_base_get_team(ctx->jvm, entity);
    if (!team && tab_list) {
        jobject info = get_tab_info(ctx, tab_list, entity);
        if (info) {
            team = java_call_network_player_info_get_player_team(ctx->jvm, info);
            (*env)->DeleteLocalRef(env, info);
        }
    }
    if (!team) return false;

    void *spt = java_jni_is_instance_of_score_player_team(ctx->jvm, team);
    if (!spt) {
        (*env)->DeleteLocalRef(env, (jobject)team);
        return false;
    }

    if (outColor) {
        *outColor = name_last_code(ctx->jvm, spt);
    }

    jstring jprefix = java_get_score_player_team(ctx->jvm, spt);
    if (jprefix) {
        const char *utf = (*env)->GetStringUTFChars(env, jprefix, nullptr);
        if (utf) {
            int k = 0;
            while (utf[k] && k < outCap - 1) {
                outBuf[k] = utf[k];
                k++;
            }
            outBuf[k] = 0;
            (*env)->ReleaseStringUTFChars(env, jprefix, utf);
        }
        (*env)->DeleteLocalRef(env, jprefix);
    }
    (*env)->DeleteLocalRef(env, (jobject)team);
    return true;
}

// Symmetric display-name colour extraction (used only as fallback when ScorePlayerTeam is absent).
static unsigned short get_symmetric_color(Ctx *ctx, void *tab_list, void *entity) {
    JNIEnv *env = ((Jvm *)ctx->jvm)->env;
    if (tab_list) {
        jobject info = get_tab_info(ctx, tab_list, entity);
        if (info) {
            void *disp = java_get_network_player_info_display_name(ctx->jvm, info);
            if (disp) {
                void *fmt = java_call_ichat_component_get_formatted_text(ctx->jvm, disp);
                unsigned short code = fmt ? name_prefix_code(ctx->jvm, fmt) : 0;
                if (fmt) (*env)->DeleteLocalRef(env, (jobject)fmt);
                (*env)->DeleteLocalRef(env, (jobject)disp);
                (*env)->DeleteLocalRef(env, info);
                if (code) return code;
            } else {
                (*env)->DeleteLocalRef(env, info);
            }
        }
    }
    void *comp = java_call_entity_get_formatted_command_sender_name(ctx->jvm, entity);
    if (comp) {
        void *fmt = java_call_ichat_component_get_formatted_text(ctx->jvm, comp);
        unsigned short code = fmt ? name_prefix_code(ctx->jvm, fmt) : 0;
        if (fmt) (*env)->DeleteLocalRef(env, (jobject)fmt);
        (*env)->DeleteLocalRef(env, (jobject)comp);
        if (code) return code;
    }
    return entity_name_colour(ctx->jvm, entity);
}

static bool is_valid_fallback_color(unsigned short c) {
    if (!c || c == 'f' || c == 'F' || c == 'r' || c == 'R' || c == '7')
        return false;
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

struct OwnTeamCache {
    bool hasTeam;
    bool validHypixelPrefix;
    char prefix[64];
    unsigned short teamColor;
    unsigned short fallbackColor;
};

static void build_own_cache(Ctx *ctx, void *tab_list, OwnTeamCache *out) {
    out->hasTeam = false;
    out->validHypixelPrefix = false;
    out->prefix[0] = 0;
    out->teamColor = 0;
    out->fallbackColor = 0;

    out->hasTeam = get_team_prefix(ctx, tab_list, ctx->player, out->prefix, sizeof(out->prefix), &out->teamColor);
    if (out->hasTeam && !is_invalid_hypixel_team_prefix(out->prefix)) {
        out->validHypixelPrefix = true;
    }
    out->fallbackColor = get_symmetric_color(ctx, tab_list, ctx->player);
}

static bool check_same_team_cached(Ctx *ctx, void *tab_list, const OwnTeamCache *own, void *other, unsigned short *outOtherColor) {
    char otherPrefix[64];
    unsigned short otherTeamColor = 0;
    bool otherHasTeam = get_team_prefix(ctx, tab_list, other, otherPrefix, sizeof(otherPrefix), &otherTeamColor);

    if (outOtherColor) {
        *outOtherColor = otherHasTeam && otherTeamColor ? otherTeamColor : entity_name_colour(ctx->jvm, other);
    }

    // 1. Primary Hypixel check: exact ScorePlayerTeam.colorPrefix comparison (mirrors OpenB4 Hypixel.sameTeam).
    if (own->hasTeam && otherHasTeam) {
        bool otherValid = !is_invalid_hypixel_team_prefix(otherPrefix);
        if (own->validHypixelPrefix && otherValid) {
            return str_eq(own->prefix, otherPrefix);
        }
        // If either side has a lobby rank / Pit / empty prefix, never falsely mark as teammate.
        return false;
    }

    // 2. Fallback for servers without ScorePlayerTeam: symmetric non-default color code match.
    if (is_valid_fallback_color(own->fallbackColor)) {
        unsigned short otherCol = get_symmetric_color(ctx, tab_list, other);
        if (outOtherColor && otherCol) *outOtherColor = otherCol;
        if (is_valid_fallback_color(otherCol) && otherCol == own->fallbackColor) {
            return true;
        }
    }
    return false;
}

// Exported helper so BedWars / AntiCheat / other modules can check Hypixel teammates directly,
// even when the Teams module itself is toggled off.
extern "C" bool teams_is_same_team(Ctx *ctx, void *other) {
    if (!ctx || !ctx->jvm || !ctx->player || !other) return false;
    if (is_ourselves(ctx, other)) return false;

    JNIEnv *env = ((Jvm *)ctx->jvm)->env;
    jobject tab_list = get_tab_list(ctx);
    OwnTeamCache own;
    build_own_cache(ctx, tab_list, &own);
    bool same = check_same_team_cached(ctx, tab_list, &own, other, nullptr);
    if (tab_list) (*env)->DeleteLocalRef(env, tab_list);
    return same;
}

extern "C" void teams_on_tick(Hook *hook) {
    Ctx *ctx = hook->ctx;
    if (!ctx || !ctx->jvm || !ctx->player || !ctx->world)
        return;

    JNIEnv *env = ((Jvm *)ctx->jvm)->env;
    jobject tab_list = get_tab_list(ctx);
    OwnTeamCache own;
    build_own_cache(ctx, tab_list, &own);

    void *players = java_get_world_player_entities(ctx->jvm, ctx->world);
    if (players) {
        int count = java_call_list_size(ctx->jvm, players);
        for (int i = 0; i < count; i++) {
            void *other = java_call_list_get(ctx->jvm, players, i);
            if (!other) continue;
            if (is_ourselves(ctx, other)) {
                (*env)->DeleteLocalRef(env, (jobject)other);
                continue;
            }

            unsigned short colour = 0;
            bool is_teammate = false;
            if (teams_match_self_color_value == 1) {
                is_teammate = check_same_team_cached(ctx, tab_list, &own, other, &colour);
            } else {
                colour = entity_name_colour(ctx->jvm, other);
            }

            if (!is_teammate && teams_colour_table != nullptr) {
                // Colour code character -> number 0..15 ('0'..'9' -> 0..9, 'a'..'f' -> 10..15).
                if ((colour >= '0' && colour <= '9') || (colour >= 'a' && colour <= 'f')) {
                    signed char code = (signed char)colour;
                    char index = (char)((code >= 'a' ? 0xa9 : 0xd0) + code);
                    if (binary_search(teams_colour_table, 1, key_colour_vector_header, &index, (void *)compare_signed_chars)) {
                        is_teammate = true;
                    }
                }
            }

            if (is_teammate)
                entity_flags_set(ctx->jvm, other, FLAG_TEAMMATE);
            else
                entity_flags_clear(ctx->jvm, other, FLAG_TEAMMATE);

            (*env)->DeleteLocalRef(env, (jobject)other);
        }
        (*env)->DeleteLocalRef(env, (jobject)players);
    }

    if (tab_list) (*env)->DeleteLocalRef(env, tab_list);
}

// On disable: untag everyone.
extern "C" void teams_on_toggle(EventHook *hook) {
    if (hook->ev != teams_module_descriptor || hook->on)
        return;
    Ctx *ctx = hook->ctx;
    if (!ctx || !ctx->world)
        return;
    JNIEnv *env = ((Jvm *)ctx->jvm)->env;
    void *players = java_get_world_player_entities(ctx->jvm, ctx->world);
    if (!players) return;
    for (int i = 0; i < java_call_list_size(ctx->jvm, players); i++) {
        void *other = java_call_list_get(ctx->jvm, players, i);
        if (!other) continue;
        if (!is_ourselves(ctx, other))
            entity_flags_clear(ctx->jvm, other, FLAG_TEAMMATE);
        (*env)->DeleteLocalRef(env, (jobject)other);
    }
    (*env)->DeleteLocalRef(env, (jobject)players);
}

extern "C" void teams_on_shutdown(Hook *hook) {
    libc_free(teams_colour_table);
    // Clear the list's begin and end pointers.
    *(__int128 *)&teams_colour_table = 0;
}
