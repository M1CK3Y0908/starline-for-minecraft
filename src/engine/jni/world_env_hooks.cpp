// World Environment, Weather, and Engine Hook Infrastructure.
// Provides lazy-cached cross-mapping (MCP / SRG / Obfuscated) JNI accessors for
// Minecraft 1.8.9 world time, weather, lightning, gamma, fog, and world packets,
// plus a hook dispatch table wired into java_natives_world.cpp & java_natives_frame.cpp.
#include "starline/world_hooks.h"

FN(int, java_call_object_hash_code, (void *jvm, void *object));
FN(void *, get_game_settings, (Jvm *jvm, void *minecraft));
FN(void *, java_get_minecraft, (Jvm *jvm, void *minecraft)); // Minecraft.entityRenderer

// ---- Cached JNI IDs (lazily resolved on first use; safe across MCP / SRG / Obf) ----
struct WorldEnvJni {
    bool world_resolved;
    jfieldID  World_rainingStrength;
    jfieldID  World_prevRainingStrength;
    jfieldID  World_thunderingStrength;
    jfieldID  World_prevThunderingStrength;
    jfieldID  World_worldInfo;
    jfieldID  World_provider;
    jmethodID World_getWorldTime;
    jmethodID World_setWorldTime;
    jmethodID World_getTotalWorldTime;
    jmethodID World_getWorldInfo;
    jmethodID World_addWeatherEffect;
    jmethodID World_playSound;

    bool worldinfo_resolved;
    jfieldID  WorldInfo_worldTime;
    jmethodID WorldInfo_setRaining;
    jmethodID WorldInfo_setThundering;
    jmethodID WorldInfo_isRaining;
    jmethodID WorldInfo_isThundering;

    bool provider_resolved;
    jmethodID WorldProvider_getDimensionId;

    bool gamesettings_resolved;
    jfieldID  GameSettings_gammaSetting;

    bool renderer_resolved;
    jfieldID  EntityRenderer_fogColorRed;
    jfieldID  EntityRenderer_fogColorGreen;
    jfieldID  EntityRenderer_fogColorBlue;

    bool lightning_resolved;
    jclass    EntityLightningBolt_cls;
    jmethodID EntityLightningBolt_init;

    // Packet classes & fields (lazily discovered from live packet instances or classloader)
    jclass    S03_cls;
    jfieldID  S03_totalWorldTime;
    jfieldID  S03_worldTime;
    bool      S03_resolved;

    jclass    S2B_cls;
    jfieldID  S2B_state;
    jfieldID  S2B_value;
    bool      S2B_resolved;

    jclass    S2C_cls;
    bool      S2C_resolved;

    jclass    S01_cls;
    jclass    S07_cls;
    bool      S01_S07_resolved;
};

static WorldEnvJni g_wjni = {};
static WorldEnvOverride g_env_override = {};

#define MAX_WORLD_HOOKS 16
static const WorldHookCallbacks *g_hooks[MAX_WORLD_HOOKS] = {};
static int g_hook_count = 0;
static int g_last_world_hash = 0;

// ---- Small zero-CRT helpers ----
static bool str_contains_local(const char *hay, const char *needle) {
    if (!hay || !needle || !*needle) return false;
    for (int i = 0; hay[i]; i++) {
        int j = 0;
        while (needle[j] && hay[i + j] == needle[j]) j++;
        if (!needle[j]) return true;
    }
    return false;
}

static bool str_eq_local(const char *a, const char *b) {
    if (!a || !b) return false;
    while (*a && *b) {
        if (*a != *b) return false;
        a++; b++;
    }
    return *a == *b;
}

static jfieldID try_field(JNIEnv *env, jclass cls, const char *sig, const char *n0, const char *n1, const char *n2) {
    if (!cls || !sig) return nullptr;
    const char *names[3] = { n0, n1, n2 };
    for (int i = 0; i < 3; i++) {
        if (!names[i]) continue;
        jfieldID fid = (*env)->GetFieldID(env, cls, names[i], sig);
        if (fid) return fid;
        (*env)->ExceptionClear(env);
    }
    return nullptr;
}

static jmethodID try_method(JNIEnv *env, jclass cls, const char *sig, const char *n0, const char *n1, const char *n2) {
    if (!cls || !sig) return nullptr;
    const char *names[3] = { n0, n1, n2 };
    for (int i = 0; i < 3; i++) {
        if (!names[i]) continue;
        jmethodID mid = (*env)->GetMethodID(env, cls, names[i], sig);
        if (mid) return mid;
        (*env)->ExceptionClear(env);
    }
    return nullptr;
}

// Load a class through the game's LaunchClassLoader (same loader Starline stores in JIds+0x10).
static jclass find_game_class(Jvm *jvm, const char *dotName) {
    if (!jvm || !jvm->env || !jvm->ids || !dotName) return nullptr;
    JNIEnv *env = jvm->env;
    jobject loader = (jobject)jvm->ids->gameClassLoader;
    jmethodID loadMid = (jmethodID)jvm->ids->gameClassLoaderLoadClass;
    if (loader && loadMid) {
        jstring jn = (*env)->NewStringUTF(env, dotName);
        if (jn) {
            jclass cls = (jclass)(*env)->CallObjectMethod(env, loader, loadMid, jn);
            (*env)->DeleteLocalRef(env, jn);
            if ((*env)->ExceptionCheck(env)) {
                (*env)->ExceptionClear(env);
                return nullptr;
            }
            if (cls) {
                jclass gref = (jclass)(*env)->NewGlobalRef(env, cls);
                (*env)->DeleteLocalRef(env, cls);
                return gref;
            }
        }
    }
    // Fallback: convert dots to slashes and try FindClass
    char slash[160];
    int k = 0;
    while (dotName[k] && k < 159) {
        slash[k] = (dotName[k] == '.') ? '/' : dotName[k];
        k++;
    }
    slash[k] = 0;
    jclass cls = (*env)->FindClass(env, slash);
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        return nullptr;
    }
    if (!cls) return nullptr;
    jclass gref = (jclass)(*env)->NewGlobalRef(env, cls);
    (*env)->DeleteLocalRef(env, cls);
    return gref;
}

static bool get_class_name(JNIEnv *env, jclass cls, char *out, int cap) {
    out[0] = 0;
    if (!cls) return false;
    jclass clsCls = (*env)->GetObjectClass(env, cls);
    if (!clsCls) return false;
    jmethodID mid = (*env)->GetMethodID(env, clsCls, "getName", "()Ljava/lang/String;");
    (*env)->DeleteLocalRef(env, clsCls);
    if (!mid) {
        (*env)->ExceptionClear(env);
        return false;
    }
    jstring jn = (jstring)(*env)->CallObjectMethod(env, cls, mid);
    if (!jn) {
        (*env)->ExceptionClear(env);
        return false;
    }
    const char *utf = (*env)->GetStringUTFChars(env, jn, nullptr);
    if (utf) {
        int k = 0;
        while (utf[k] && k < cap - 1) { out[k] = utf[k]; k++; }
        out[k] = 0;
        (*env)->ReleaseStringUTFChars(env, jn, utf);
    }
    (*env)->DeleteLocalRef(env, jn);
    return out[0] != 0;
}

// ---- Lazy Resolvers ----
static void ensure_world_ids(Jvm *jvm) {
    if (g_wjni.world_resolved || !jvm || !jvm->env || !jvm->ids || !jvm->ids->World) return;
    g_wjni.world_resolved = true;
    JNIEnv *env = jvm->env;
    jclass wc = jvm->ids->World;
    bool obf = (jvm->ids->names == 0);

    g_wjni.World_rainingStrength        = try_field(env, wc, "F", "rainingStrength",        "field_73004_o", obf ? "p" : nullptr);
    g_wjni.World_prevRainingStrength    = try_field(env, wc, "F", "prevRainingStrength",    "field_73003_n", obf ? "o" : nullptr);
    g_wjni.World_thunderingStrength     = try_field(env, wc, "F", "thunderingStrength",     "field_73017_q", obf ? "r" : nullptr);
    g_wjni.World_prevThunderingStrength = try_field(env, wc, "F", "prevThunderingStrength", "field_73018_p", obf ? "q" : nullptr);

    g_wjni.World_worldInfo = try_field(env, wc, "Lnet/minecraft/world/storage/WorldInfo;", "worldInfo", "field_72986_A", nullptr);
    if (!g_wjni.World_worldInfo && obf) {
        g_wjni.World_worldInfo = try_field(env, wc, "Lato;", "x", nullptr, nullptr);
    }
    g_wjni.World_provider = try_field(env, wc, "Lnet/minecraft/world/WorldProvider;", "provider", "field_73011_w", nullptr);
    if (!g_wjni.World_provider && obf) {
        g_wjni.World_provider = try_field(env, wc, "Lanm;", "t", nullptr, nullptr);
    }

    g_wjni.World_getWorldTime      = try_method(env, wc, "()J", "getWorldTime",      "func_72820_D", obf ? "M" : nullptr);
    g_wjni.World_setWorldTime      = try_method(env, wc, "(J)V", "setWorldTime",     "func_72877_b", obf ? "b" : nullptr);
    g_wjni.World_getTotalWorldTime = try_method(env, wc, "()J", "getTotalWorldTime", "func_82737_E", obf ? "K" : nullptr);

    g_wjni.World_getWorldInfo = try_method(env, wc, "()Lnet/minecraft/world/storage/WorldInfo;", "getWorldInfo", "func_72912_H", nullptr);
    if (!g_wjni.World_getWorldInfo && obf) {
        g_wjni.World_getWorldInfo = try_method(env, wc, "()Lato;", "P", nullptr, nullptr);
    }

    g_wjni.World_addWeatherEffect = try_method(env, wc, "(Lnet/minecraft/entity/Entity;)Z", "addWeatherEffect", "func_72942_c", nullptr);
    if (!g_wjni.World_addWeatherEffect && obf) {
        g_wjni.World_addWeatherEffect = try_method(env, wc, "(Lpk;)Z", "c", nullptr, nullptr);
    }

    g_wjni.World_playSound = try_method(env, wc, "(DDDLjava/lang/String;FFZ)V", "playSound", "func_72980_b", obf ? "a" : nullptr);
}

static void ensure_worldinfo_ids(Jvm *jvm, jobject worldInfo) {
    if (g_wjni.worldinfo_resolved || !jvm || !jvm->env || !worldInfo) return;
    g_wjni.worldinfo_resolved = true;
    JNIEnv *env = jvm->env;
    jclass cls = (*env)->GetObjectClass(env, worldInfo);
    if (!cls) return;
    bool obf = (jvm->ids->names == 0);

    g_wjni.WorldInfo_worldTime     = try_field(env, cls, "J", "worldTime", "field_76107_g", obf ? "g" : nullptr);
    g_wjni.WorldInfo_setRaining    = try_method(env, cls, "(Z)V", "setRaining",    "func_76084_b", obf ? "b" : nullptr);
    g_wjni.WorldInfo_setThundering = try_method(env, cls, "(Z)V", "setThundering", "func_76069_a", obf ? "a" : nullptr);
    g_wjni.WorldInfo_isRaining     = try_method(env, cls, "()Z",  "isRaining",     "func_76059_o", obf ? "p" : nullptr);
    g_wjni.WorldInfo_isThundering  = try_method(env, cls, "()Z",  "isThundering",  "func_76061_m", obf ? "n" : nullptr);
    (*env)->DeleteLocalRef(env, cls);
}

static void ensure_provider_ids(Jvm *jvm, jobject provider) {
    if (g_wjni.provider_resolved || !jvm || !jvm->env || !provider) return;
    g_wjni.provider_resolved = true;
    JNIEnv *env = jvm->env;
    jclass cls = (*env)->GetObjectClass(env, provider);
    if (!cls) return;
    bool obf = (jvm->ids->names == 0);
    g_wjni.WorldProvider_getDimensionId = try_method(env, cls, "()I", "getDimensionId", "func_177502_q", obf ? "q" : nullptr);
    (*env)->DeleteLocalRef(env, cls);
}

static void ensure_gamesettings_ids(Jvm *jvm) {
    if (g_wjni.gamesettings_resolved || !jvm || !jvm->env || !jvm->ids || !jvm->ids->GameSettings) return;
    g_wjni.gamesettings_resolved = true;
    JNIEnv *env = jvm->env;
    bool obf = (jvm->ids->names == 0);
    g_wjni.GameSettings_gammaSetting = try_field(env, jvm->ids->GameSettings, "F", "gammaSetting", "field_74333_Y", obf ? "aJ" : nullptr);
}

static void ensure_renderer_ids(Jvm *jvm) {
    if (g_wjni.renderer_resolved || !jvm || !jvm->env || !jvm->ids || !jvm->ids->EntityRenderer) return;
    g_wjni.renderer_resolved = true;
    JNIEnv *env = jvm->env;
    jclass er = jvm->ids->EntityRenderer;
    bool obf = (jvm->ids->names == 0);
    g_wjni.EntityRenderer_fogColorRed   = try_field(env, er, "F", "fogColorRed",   "field_175080_Q", obf ? "R" : nullptr);
    g_wjni.EntityRenderer_fogColorGreen = try_field(env, er, "F", "fogColorGreen", "field_175082_R", obf ? "S" : nullptr);
    g_wjni.EntityRenderer_fogColorBlue  = try_field(env, er, "F", "fogColorBlue",  "field_175081_S", obf ? "T" : nullptr);
}

static void ensure_lightning_ids(Jvm *jvm) {
    if (g_wjni.lightning_resolved || !jvm || !jvm->env) return;
    g_wjni.lightning_resolved = true;
    JNIEnv *env = jvm->env;
    bool obf = (jvm->ids->names == 0);
    jclass cls = nullptr;
    if (obf) {
        cls = find_game_class(jvm, "uv");
        if (!cls) cls = find_game_class(jvm, "ux");
        if (!cls) cls = find_game_class(jvm, "net.minecraft.entity.effect.EntityLightningBolt");
    } else {
        cls = find_game_class(jvm, "net.minecraft.entity.effect.EntityLightningBolt");
        if (!cls) cls = find_game_class(jvm, "uv");
    }
    if (!cls) return;
    g_wjni.EntityLightningBolt_cls = cls;
    g_wjni.EntityLightningBolt_init = try_method(env, cls, "(Lnet/minecraft/world/World;DDD)V", "<init>", nullptr, nullptr);
    if (!g_wjni.EntityLightningBolt_init) {
        g_wjni.EntityLightningBolt_init = try_method(env, cls, "(Ladm;DDD)V", "<init>", nullptr, nullptr);
    }
}

static void ensure_packet_s03(Jvm *jvm) {
    if (g_wjni.S03_resolved || !jvm || !jvm->env) return;
    g_wjni.S03_resolved = true;
    JNIEnv *env = jvm->env;
    bool obf = (jvm->ids->names == 0);
    jclass cls = find_game_class(jvm, obf ? "hu" : "net.minecraft.network.play.server.S03PacketTimeUpdate");
    if (!cls && obf) cls = find_game_class(jvm, "net.minecraft.network.play.server.S03PacketTimeUpdate");
    if (!cls) return;
    g_wjni.S03_cls = cls;
    g_wjni.S03_totalWorldTime = try_field(env, cls, "J", "totalWorldTime", "field_149369_a", obf ? "a" : nullptr);
    g_wjni.S03_worldTime      = try_field(env, cls, "J", "worldTime",      "field_149368_b", obf ? "b" : nullptr);
}

static void ensure_packet_s2b(Jvm *jvm) {
    if (g_wjni.S2B_resolved || !jvm || !jvm->env) return;
    g_wjni.S2B_resolved = true;
    JNIEnv *env = jvm->env;
    bool obf = (jvm->ids->names == 0);
    jclass cls = find_game_class(jvm, obf ? "gm" : "net.minecraft.network.play.server.S2BPacketChangeGameState");
    if (!cls && obf) cls = find_game_class(jvm, "net.minecraft.network.play.server.S2BPacketChangeGameState");
    if (!cls) return;
    g_wjni.S2B_cls = cls;
    g_wjni.S2B_state = try_field(env, cls, "I", "state",          "field_149140_b", obf ? "b" : nullptr);
    g_wjni.S2B_value = try_field(env, cls, "F", "field_149141_c", "value",          obf ? "c" : nullptr);
}

static void ensure_packet_s2c(Jvm *jvm) {
    if (g_wjni.S2C_resolved || !jvm || !jvm->env) return;
    g_wjni.S2C_resolved = true;
    bool obf = (jvm->ids->names == 0);
    jclass cls = find_game_class(jvm, obf ? "fl" : "net.minecraft.network.play.server.S2CPacketSpawnGlobalEntity");
    if (!cls && obf) cls = find_game_class(jvm, "net.minecraft.network.play.server.S2CPacketSpawnGlobalEntity");
    g_wjni.S2C_cls = cls;
}

static void ensure_packet_join_respawn(Jvm *jvm) {
    if (g_wjni.S01_S07_resolved || !jvm || !jvm->env) return;
    g_wjni.S01_S07_resolved = true;
    bool obf = (jvm->ids->names == 0);
    jclass s01 = find_game_class(jvm, obf ? "gt" : "net.minecraft.network.play.server.S01PacketJoinGame");
    if (!s01 && obf) s01 = find_game_class(jvm, "net.minecraft.network.play.server.S01PacketJoinGame");
    jclass s07 = find_game_class(jvm, obf ? "he" : "net.minecraft.network.play.server.S07PacketRespawn");
    if (!s07 && obf) s07 = find_game_class(jvm, "net.minecraft.network.play.server.S07PacketRespawn");
    g_wjni.S01_cls = s01;
    g_wjni.S07_cls = s07;
}

// ---- Public Low-Level World & Environment JNI API ----

extern "C" jobject world_env_get_world_info(Jvm *jvm, void *world) {
    if (!jvm || !jvm->env || !world) return nullptr;
    ensure_world_ids(jvm);
    JNIEnv *env = jvm->env;
    if (g_wjni.World_getWorldInfo) {
        jobject wi = (*env)->CallObjectMethod(env, (jobject)world, g_wjni.World_getWorldInfo);
        if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); return nullptr; }
        return wi;
    }
    if (g_wjni.World_worldInfo) {
        return (*env)->GetObjectField(env, (jobject)world, g_wjni.World_worldInfo);
    }
    return nullptr;
}

extern "C" long long world_env_get_world_time(Jvm *jvm, void *world) {
    if (!jvm || !jvm->env || !world) return 0;
    ensure_world_ids(jvm);
    JNIEnv *env = jvm->env;
    if (g_wjni.World_getWorldTime) {
        jlong t = (*env)->CallLongMethod(env, (jobject)world, g_wjni.World_getWorldTime);
        if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); return 0; }
        return (long long)t;
    }
    jobject wi = world_env_get_world_info(jvm, world);
    if (!wi) return 0;
    ensure_worldinfo_ids(jvm, wi);
    long long t = g_wjni.WorldInfo_worldTime ? (long long)(*env)->GetLongField(env, wi, g_wjni.WorldInfo_worldTime) : 0;
    (*env)->DeleteLocalRef(env, wi);
    return t;
}

extern "C" void world_env_set_world_time(Jvm *jvm, void *world, long long time) {
    if (!jvm || !jvm->env || !world) return;
    ensure_world_ids(jvm);
    JNIEnv *env = jvm->env;
    if (g_wjni.World_setWorldTime) {
        (*env)->CallVoidMethod(env, (jobject)world, g_wjni.World_setWorldTime, (jlong)time);
        if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
        return;
    }
    jobject wi = world_env_get_world_info(jvm, world);
    if (!wi) return;
    ensure_worldinfo_ids(jvm, wi);
    if (g_wjni.WorldInfo_worldTime) {
        (*env)->SetLongField(env, wi, g_wjni.WorldInfo_worldTime, (jlong)time);
    }
    (*env)->DeleteLocalRef(env, wi);
}

extern "C" long long world_env_get_total_world_time(Jvm *jvm, void *world) {
    if (!jvm || !jvm->env || !world) return 0;
    ensure_world_ids(jvm);
    JNIEnv *env = jvm->env;
    if (!g_wjni.World_getTotalWorldTime) return 0;
    jlong t = (*env)->CallLongMethod(env, (jobject)world, g_wjni.World_getTotalWorldTime);
    if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); return 0; }
    return (long long)t;
}

extern "C" int world_env_get_dimension_id(Jvm *jvm, void *world) {
    if (!jvm || !jvm->env || !world) return 0;
    ensure_world_ids(jvm);
    if (!g_wjni.World_provider) return 0;
    JNIEnv *env = jvm->env;
    jobject prov = (*env)->GetObjectField(env, (jobject)world, g_wjni.World_provider);
    if (!prov) return 0;
    ensure_provider_ids(jvm, prov);
    int dim = 0;
    if (g_wjni.WorldProvider_getDimensionId) {
        dim = (int)(*env)->CallIntMethod(env, prov, g_wjni.WorldProvider_getDimensionId);
        if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); dim = 0; }
    }
    (*env)->DeleteLocalRef(env, prov);
    return dim;
}

extern "C" float world_env_get_rain_strength(Jvm *jvm, void *world) {
    if (!jvm || !jvm->env || !world) return 0.0f;
    ensure_world_ids(jvm);
    if (!g_wjni.World_rainingStrength) return 0.0f;
    return (*jvm->env)->GetFloatField(jvm->env, (jobject)world, g_wjni.World_rainingStrength);
}

extern "C" void world_env_set_rain_strength(Jvm *jvm, void *world, float strength) {
    if (!jvm || !jvm->env || !world) return;
    ensure_world_ids(jvm);
    JNIEnv *env = jvm->env;
    if (strength < 0.0f) strength = 0.0f;
    if (strength > 1.0f) strength = 1.0f;
    if (g_wjni.World_rainingStrength)
        (*env)->SetFloatField(env, (jobject)world, g_wjni.World_rainingStrength, strength);
    if (g_wjni.World_prevRainingStrength)
        (*env)->SetFloatField(env, (jobject)world, g_wjni.World_prevRainingStrength, strength);
    world_env_set_raining(jvm, world, strength > 0.01f);
}

extern "C" float world_env_get_thunder_strength(Jvm *jvm, void *world) {
    if (!jvm || !jvm->env || !world) return 0.0f;
    ensure_world_ids(jvm);
    if (!g_wjni.World_thunderingStrength) return 0.0f;
    return (*jvm->env)->GetFloatField(jvm->env, (jobject)world, g_wjni.World_thunderingStrength);
}

extern "C" void world_env_set_thunder_strength(Jvm *jvm, void *world, float strength) {
    if (!jvm || !jvm->env || !world) return;
    ensure_world_ids(jvm);
    JNIEnv *env = jvm->env;
    if (strength < 0.0f) strength = 0.0f;
    if (strength > 1.0f) strength = 1.0f;
    if (g_wjni.World_thunderingStrength)
        (*env)->SetFloatField(env, (jobject)world, g_wjni.World_thunderingStrength, strength);
    if (g_wjni.World_prevThunderingStrength)
        (*env)->SetFloatField(env, (jobject)world, g_wjni.World_prevThunderingStrength, strength);
    world_env_set_thundering(jvm, world, strength > 0.01f);
}

extern "C" void world_env_set_raining(Jvm *jvm, void *world, bool raining) {
    if (!jvm || !jvm->env || !world) return;
    jobject wi = world_env_get_world_info(jvm, world);
    if (!wi) return;
    ensure_worldinfo_ids(jvm, wi);
    JNIEnv *env = jvm->env;
    if (g_wjni.WorldInfo_setRaining) {
        (*env)->CallVoidMethod(env, wi, g_wjni.WorldInfo_setRaining, (jboolean)(raining ? 1 : 0));
        if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    }
    (*env)->DeleteLocalRef(env, wi);
}

extern "C" void world_env_set_thundering(Jvm *jvm, void *world, bool thundering) {
    if (!jvm || !jvm->env || !world) return;
    jobject wi = world_env_get_world_info(jvm, world);
    if (!wi) return;
    ensure_worldinfo_ids(jvm, wi);
    JNIEnv *env = jvm->env;
    if (g_wjni.WorldInfo_setThundering) {
        (*env)->CallVoidMethod(env, wi, g_wjni.WorldInfo_setThundering, (jboolean)(thundering ? 1 : 0));
        if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    }
    (*env)->DeleteLocalRef(env, wi);
}

extern "C" bool world_env_is_raining(Jvm *jvm, void *world) {
    if (world_env_get_rain_strength(jvm, world) > 0.2f) return true;
    jobject wi = world_env_get_world_info(jvm, world);
    if (!wi) return false;
    ensure_worldinfo_ids(jvm, wi);
    JNIEnv *env = jvm->env;
    bool r = false;
    if (g_wjni.WorldInfo_isRaining) {
        r = (*env)->CallBooleanMethod(env, wi, g_wjni.WorldInfo_isRaining) != 0;
        if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); r = false; }
    }
    (*env)->DeleteLocalRef(env, wi);
    return r;
}

extern "C" bool world_env_is_thundering(Jvm *jvm, void *world) {
    if (world_env_get_thunder_strength(jvm, world) > 0.2f) return true;
    jobject wi = world_env_get_world_info(jvm, world);
    if (!wi) return false;
    ensure_worldinfo_ids(jvm, wi);
    JNIEnv *env = jvm->env;
    bool r = false;
    if (g_wjni.WorldInfo_isThundering) {
        r = (*env)->CallBooleanMethod(env, wi, g_wjni.WorldInfo_isThundering) != 0;
        if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); r = false; }
    }
    (*env)->DeleteLocalRef(env, wi);
    return r;
}

extern "C" void world_env_play_sound(Jvm *jvm, void *world, double x, double y, double z,
                                     const char *sound_name, float volume, float pitch, bool distance_delay) {
    if (!jvm || !jvm->env || !world || !sound_name) return;
    ensure_world_ids(jvm);
    if (!g_wjni.World_playSound) return;
    JNIEnv *env = jvm->env;
    jstring js = (*env)->NewStringUTF(env, sound_name);
    if (!js) return;
    (*env)->CallVoidMethod(env, (jobject)world, g_wjni.World_playSound,
                           (jdouble)x, (jdouble)y, (jdouble)z, js,
                           (jfloat)volume, (jfloat)pitch, (jboolean)(distance_delay ? 1 : 0));
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->DeleteLocalRef(env, js);
}

extern "C" bool world_env_spawn_lightning(Jvm *jvm, void *world, double x, double y, double z, bool play_sound) {
    if (!jvm || !jvm->env || !world) return false;
    ensure_world_ids(jvm);
    ensure_lightning_ids(jvm);
    if (!g_wjni.EntityLightningBolt_cls || !g_wjni.EntityLightningBolt_init || !g_wjni.World_addWeatherEffect)
        return false;
    JNIEnv *env = jvm->env;
    jobject bolt = (*env)->NewObject(env, g_wjni.EntityLightningBolt_cls, g_wjni.EntityLightningBolt_init,
                                     (jobject)world, (jdouble)x, (jdouble)y, (jdouble)z);
    if ((*env)->ExceptionCheck(env) || !bolt) {
        (*env)->ExceptionClear(env);
        return false;
    }
    jboolean ok = (*env)->CallBooleanMethod(env, (jobject)world, g_wjni.World_addWeatherEffect, bolt);
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        ok = 0;
    }
    (*env)->DeleteLocalRef(env, bolt);
    if (ok && play_sound) {
        world_env_play_sound(jvm, world, x, y, z, "ambient.weather.thunder", 10.0f, 0.9f, false);
    }
    return ok != 0;
}

extern "C" float world_env_get_gamma(Jvm *jvm, void *minecraft) {
    if (!jvm || !jvm->env || !minecraft) return 0.0f;
    ensure_gamesettings_ids(jvm);
    if (!g_wjni.GameSettings_gammaSetting) return 0.0f;
    void *gs = get_game_settings(jvm, minecraft);
    if (!gs) return 0.0f;
    JNIEnv *env = jvm->env;
    float g = (*env)->GetFloatField(env, (jobject)gs, g_wjni.GameSettings_gammaSetting);
    (*env)->DeleteLocalRef(env, (jobject)gs);
    return g;
}

extern "C" void world_env_set_gamma(Jvm *jvm, void *minecraft, float gamma) {
    if (!jvm || !jvm->env || !minecraft) return;
    ensure_gamesettings_ids(jvm);
    if (!g_wjni.GameSettings_gammaSetting) return;
    void *gs = get_game_settings(jvm, minecraft);
    if (!gs) return;
    JNIEnv *env = jvm->env;
    (*env)->SetFloatField(env, (jobject)gs, g_wjni.GameSettings_gammaSetting, gamma);
    (*env)->DeleteLocalRef(env, (jobject)gs);
}

extern "C" void world_env_set_fog_color(Jvm *jvm, void *minecraft, float r, float g, float b) {
    if (!jvm || !jvm->env || !minecraft) return;
    ensure_renderer_ids(jvm);
    if (!g_wjni.EntityRenderer_fogColorRed) return;
    void *er = java_get_minecraft(jvm, minecraft);
    if (!er) return;
    JNIEnv *env = jvm->env;
    (*env)->SetFloatField(env, (jobject)er, g_wjni.EntityRenderer_fogColorRed, r);
    if (g_wjni.EntityRenderer_fogColorGreen)
        (*env)->SetFloatField(env, (jobject)er, g_wjni.EntityRenderer_fogColorGreen, g);
    if (g_wjni.EntityRenderer_fogColorBlue)
        (*env)->SetFloatField(env, (jobject)er, g_wjni.EntityRenderer_fogColorBlue, b);
    (*env)->DeleteLocalRef(env, (jobject)er);
}

// ---- Packet Inspectors ----

extern "C" bool world_pkt_is_time_update(Jvm *jvm, jobject pkt, long long *out_total_time, long long *out_world_time) {
    if (!jvm || !jvm->env || !pkt) return false;
    ensure_packet_s03(jvm);
    if (!g_wjni.S03_cls) return false;
    JNIEnv *env = jvm->env;
    if (!(*env)->IsInstanceOf(env, pkt, g_wjni.S03_cls)) return false;
    if (out_total_time && g_wjni.S03_totalWorldTime)
        *out_total_time = (long long)(*env)->GetLongField(env, pkt, g_wjni.S03_totalWorldTime);
    if (out_world_time && g_wjni.S03_worldTime)
        *out_world_time = (long long)(*env)->GetLongField(env, pkt, g_wjni.S03_worldTime);
    return true;
}

extern "C" bool world_pkt_is_change_game_state(Jvm *jvm, jobject pkt, int *out_state, float *out_value) {
    if (!jvm || !jvm->env || !pkt) return false;
    ensure_packet_s2b(jvm);
    if (!g_wjni.S2B_cls) return false;
    JNIEnv *env = jvm->env;
    if (!(*env)->IsInstanceOf(env, pkt, g_wjni.S2B_cls)) return false;
    if (out_state && g_wjni.S2B_state)
        *out_state = (int)(*env)->GetIntField(env, pkt, g_wjni.S2B_state);
    if (out_value && g_wjni.S2B_value)
        *out_value = (float)(*env)->GetFloatField(env, pkt, g_wjni.S2B_value);
    return true;
}

extern "C" bool world_pkt_is_spawn_global_entity(Jvm *jvm, jobject pkt) {
    if (!jvm || !jvm->env || !pkt) return false;
    ensure_packet_s2c(jvm);
    if (!g_wjni.S2C_cls) return false;
    return (*jvm->env)->IsInstanceOf(jvm->env, pkt, g_wjni.S2C_cls) != 0;
}

extern "C" bool world_pkt_is_join_or_respawn(Jvm *jvm, jobject pkt) {
    if (!jvm || !jvm->env || !pkt) return false;
    ensure_packet_join_respawn(jvm);
    JNIEnv *env = jvm->env;
    if (g_wjni.S01_cls && (*env)->IsInstanceOf(env, pkt, g_wjni.S01_cls)) return true;
    if (g_wjni.S07_cls && (*env)->IsInstanceOf(env, pkt, g_wjni.S07_cls)) return true;
    return false;
}

// ---- Environment Override Enforcement ----

extern "C" WorldEnvOverride *world_env_get_override(void) {
    return &g_env_override;
}

static void apply_env_overrides(Jvm *jvm, void *minecraft, void *world, bool is_render_pass) {
    WorldEnvOverride *ov = &g_env_override;

    // 1. Time override
    if (world) {
        if (ov->time_enabled) {
            if (!ov->has_saved_time) {
                ov->saved_world_time = world_env_get_world_time(jvm, world);
                ov->has_saved_time = 1;
            }
            // Negative worldTime locks vanilla daylight progression in Minecraft 1.8.9
            long long t = ov->custom_time;
            if (t >= 0) t = -(t == 0 ? 24000LL : t);
            world_env_set_world_time(jvm, world, t);
        } else if (ov->has_saved_time) {
            world_env_set_world_time(jvm, world, ov->saved_world_time);
            ov->has_saved_time = 0;
        }

        // 2. Weather override
        if (ov->weather_enabled && ov->weather_mode != WORLD_WEATHER_VANILLA) {
            if (!ov->has_saved_weather) {
                ov->saved_rain_strength    = world_env_get_rain_strength(jvm, world);
                ov->saved_thunder_strength = world_env_get_thunder_strength(jvm, world);
                ov->has_saved_weather = 1;
            }
            float rain = 0.0f, thunder = 0.0f;
            switch (ov->weather_mode) {
                case WORLD_WEATHER_CLEAR:   rain = 0.0f; thunder = 0.0f; break;
                case WORLD_WEATHER_RAIN:    rain = 1.0f; thunder = 0.0f; break;
                case WORLD_WEATHER_THUNDER: rain = 1.0f; thunder = 1.0f; break;
                case WORLD_WEATHER_CUSTOM:  rain = ov->rain_strength; thunder = ov->thunder_strength; break;
                default: break;
            }
            world_env_set_rain_strength(jvm, world, rain);
            world_env_set_thunder_strength(jvm, world, thunder);
        } else if (ov->has_saved_weather) {
            world_env_set_rain_strength(jvm, world, ov->saved_rain_strength);
            world_env_set_thunder_strength(jvm, world, ov->saved_thunder_strength);
            ov->has_saved_weather = 0;
        }
    }

    // 3. Gamma / Fullbright override
    if (minecraft) {
        if (ov->gamma_enabled) {
            if (!ov->has_saved_gamma) {
                ov->saved_gamma = world_env_get_gamma(jvm, minecraft);
                ov->has_saved_gamma = 1;
            }
            world_env_set_gamma(jvm, minecraft, ov->custom_gamma);
        } else if (ov->has_saved_gamma) {
            world_env_set_gamma(jvm, minecraft, ov->saved_gamma);
            ov->has_saved_gamma = 0;
        }

        // 4. Fog color override (applied during render pass)
        if (is_render_pass && ov->fog_enabled) {
            world_env_set_fog_color(jvm, minecraft, ov->fog_r, ov->fog_g, ov->fog_b);
        }
    }
}

extern "C" void world_env_reset_overrides(Jvm *jvm, void *minecraft, void *world) {
    g_env_override.time_enabled = 0;
    g_env_override.block_time_packets = 0;
    g_env_override.weather_enabled = 0;
    g_env_override.block_weather_packets = 0;
    g_env_override.weather_mode = WORLD_WEATHER_VANILLA;
    g_env_override.gamma_enabled = 0;
    g_env_override.fog_enabled = 0;
    if (jvm) {
        apply_env_overrides(jvm, minecraft, world, false);
    }
}

extern "C" void world_env_hooks_shutdown(JNIEnv *env) {
    if (env) {
        if (g_wjni.EntityLightningBolt_cls) (*env)->DeleteGlobalRef(env, g_wjni.EntityLightningBolt_cls);
        if (g_wjni.S03_cls)                 (*env)->DeleteGlobalRef(env, g_wjni.S03_cls);
        if (g_wjni.S2B_cls)                 (*env)->DeleteGlobalRef(env, g_wjni.S2B_cls);
        if (g_wjni.S2C_cls)                 (*env)->DeleteGlobalRef(env, g_wjni.S2C_cls);
        if (g_wjni.S01_cls)                 (*env)->DeleteGlobalRef(env, g_wjni.S01_cls);
        if (g_wjni.S07_cls)                 (*env)->DeleteGlobalRef(env, g_wjni.S07_cls);
    }
    __builtin_memset(&g_wjni, 0, sizeof(g_wjni));
    __builtin_memset(&g_env_override, 0, sizeof(g_env_override));
    g_hook_count = 0;
    g_last_world_hash = 0;
}

// ---- Hook Registry & Engine Dispatchers ----

extern "C" bool world_hooks_register(const WorldHookCallbacks *cb) {
    if (!cb) return false;
    for (int i = 0; i < g_hook_count; i++) {
        if (g_hooks[i] == cb) return true;
    }
    if (g_hook_count >= MAX_WORLD_HOOKS) return false;
    g_hooks[g_hook_count++] = cb;
    return true;
}

extern "C" void world_hooks_unregister(const WorldHookCallbacks *cb) {
    if (!cb) return;
    for (int i = 0; i < g_hook_count; i++) {
        if (g_hooks[i] == cb) {
            for (int j = i; j + 1 < g_hook_count; j++) g_hooks[j] = g_hooks[j + 1];
            g_hooks[--g_hook_count] = nullptr;
            return;
        }
    }
}

static void check_world_change(Ctx *ctx) {
    if (!ctx || !ctx->jvm || !ctx->world) return;
    int h = java_call_object_hash_code(ctx->jvm, ctx->world);
    if (h != g_last_world_hash) {
        int old_h = g_last_world_hash;
        g_last_world_hash = h;
        // Re-capture baseline time/weather for the new world
        g_env_override.has_saved_time = 0;
        g_env_override.has_saved_weather = 0;
        for (int i = 0; i < g_hook_count; i++) {
            if (g_hooks[i] && g_hooks[i]->on_world_load)
                g_hooks[i]->on_world_load(ctx, h, old_h);
        }
    }
}

extern "C" void world_hooks_dispatch_pre_tick(Ctx *ctx) {
    if (!ctx || !ctx->jvm) return;
    check_world_change(ctx);
    for (int i = 0; i < g_hook_count; i++) {
        if (g_hooks[i] && g_hooks[i]->on_world_pre_tick)
            g_hooks[i]->on_world_pre_tick(ctx);
    }
}

extern "C" void world_hooks_dispatch_post_tick(Ctx *ctx) {
    if (!ctx || !ctx->jvm) return;
    apply_env_overrides((Jvm *)ctx->jvm, ctx->minecraft, ctx->world, false);
    for (int i = 0; i < g_hook_count; i++) {
        if (g_hooks[i] && g_hooks[i]->on_world_post_tick)
            g_hooks[i]->on_world_post_tick(ctx);
    }
}

extern "C" void world_hooks_dispatch_pre_render(Ctx *ctx, float partial_ticks) {
    if (!ctx || !ctx->jvm) return;
    apply_env_overrides((Jvm *)ctx->jvm, ctx->minecraft, ctx->world, true);
    for (int i = 0; i < g_hook_count; i++) {
        if (g_hooks[i] && g_hooks[i]->on_world_pre_render)
            g_hooks[i]->on_world_pre_render(ctx, partial_ticks);
    }
}

extern "C" void world_hooks_dispatch_render_3d(Ctx *ctx, double cam_x, double cam_y, double cam_z, float partial_ticks) {
    if (!ctx || !ctx->jvm) return;
    for (int i = 0; i < g_hook_count; i++) {
        if (g_hooks[i] && g_hooks[i]->on_world_render_3d)
            g_hooks[i]->on_world_render_3d(ctx, cam_x, cam_y, cam_z, partial_ticks);
    }
}

extern "C" void world_hooks_dispatch_block_change(Jvm *jvm, void *world, int x, int y, int z, int block_id) {
    if (!jvm) return;
    for (int i = 0; i < g_hook_count; i++) {
        if (g_hooks[i] && g_hooks[i]->on_block_change)
            g_hooks[i]->on_block_change(jvm, world, x, y, z, block_id);
    }
}

extern "C" void world_hooks_dispatch_chunk_load(Jvm *jvm, void *world, int cx, int cz) {
    if (!jvm) return;
    for (int i = 0; i < g_hook_count; i++) {
        if (g_hooks[i] && g_hooks[i]->on_chunk_load)
            g_hooks[i]->on_chunk_load(jvm, world, cx, cz);
    }
}

extern "C" void world_hooks_dispatch_chunk_unload(Jvm *jvm, void *world, int cx, int cz) {
    if (!jvm) return;
    for (int i = 0; i < g_hook_count; i++) {
        if (g_hooks[i] && g_hooks[i]->on_chunk_unload)
            g_hooks[i]->on_chunk_unload(jvm, world, cx, cz);
    }
}

extern "C" void world_hooks_dispatch_packet(Jvm *jvm, jobject pkt, unsigned char outbound, int *verdict) {
    if (!jvm || !pkt || !verdict) return;

    if (!outbound) {
        WorldEnvOverride *ov = &g_env_override;
        // Built-in server time packet intercept
        if (ov->time_enabled && ov->block_time_packets) {
            long long serverTime = 0;
            if (world_pkt_is_time_update(jvm, pkt, nullptr, &serverTime)) {
                ov->saved_world_time = serverTime;
                ov->has_saved_time = 1;
                *verdict = WORLD_PKT_CANCEL;
            }
        }
        // Built-in server weather packet intercept
        if (ov->weather_enabled && ov->block_weather_packets) {
            int state = 0;
            float val = 0.0f;
            if (world_pkt_is_change_game_state(jvm, pkt, &state, &val)) {
                if (state == WORLD_GAMESTATE_END_RAIN) {
                    ov->saved_rain_strength = 0.0f;
                    ov->has_saved_weather = 1;
                    *verdict = WORLD_PKT_CANCEL;
                } else if (state == WORLD_GAMESTATE_BEGIN_RAIN) {
                    ov->saved_rain_strength = 1.0f;
                    ov->has_saved_weather = 1;
                    *verdict = WORLD_PKT_CANCEL;
                } else if (state == WORLD_GAMESTATE_RAIN_STRENGTH) {
                    ov->saved_rain_strength = val;
                    ov->has_saved_weather = 1;
                    *verdict = WORLD_PKT_CANCEL;
                } else if (state == WORLD_GAMESTATE_THUNDER_STRENGTH) {
                    ov->saved_thunder_strength = val;
                    ov->has_saved_weather = 1;
                    *verdict = WORLD_PKT_CANCEL;
                }
            }
        }

        for (int i = 0; i < g_hook_count; i++) {
            if (g_hooks[i] && g_hooks[i]->on_packet_in)
                g_hooks[i]->on_packet_in(jvm, pkt, verdict);
        }
    } else {
        for (int i = 0; i < g_hook_count; i++) {
            if (g_hooks[i] && g_hooks[i]->on_packet_out)
                g_hooks[i]->on_packet_out(jvm, pkt, verdict);
        }
    }
}
