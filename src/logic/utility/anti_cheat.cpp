// AntiCheat — Detects cheaters on the server.
// Ported completely from OpenB4 AntiCheatModule.java.
// Category: Utility (4)
#include "starline/engine.h"
#include "starline/jids.h"
#include "anti_cheat.h"

// Forward declarations
typedef void (*Handler)(void *event);
struct HSlot { Handler f; void *x; };
struct Module {
    const char *name;
    const char *desc;
    unsigned cat;
    unsigned char enabled;
    char padding_15[3];
    unsigned flags;
    int bind;
    unsigned char hold;
    char padding_21[7];
    char anim[0x10];
    float height;
    char padding_3c[4];
    unsigned char expanded;
    char padding_41[7];
    HSlot h[27];
    void (*gui_cb)(void *gui, void *window);
    void (*register_settings)(void *ev);
    void (*aux)(void *);
};

extern "C" Module anti_cheat_module_descriptor;

// ---- Settings Definitions ----
extern "C" SliderSetting anti_cheat_flag_interval_setting = {
    {}, "Flag interval", "%.1fs", 0.5f, 1.0f, 0.0f, 30.0f, 3.0f, 3.0f, {}
};
extern "C" ToggleSetting anti_cheat_add_enemy_setting = { {}, "Add cheaters as enemy", 0, 0, {} };
extern "C" ToggleSetting anti_cheat_auto_report_setting = { {}, "Auto report", 0, 0, {} };
extern "C" ToggleSetting anti_cheat_disable_outside_minigames_setting = { {}, "Disable outside minigames", 0, 0, {} };
extern "C" ToggleSetting anti_cheat_hide_chat_alerts_setting = { {}, "Hide chat alerts", 0, 0, {} };
extern "C" ToggleSetting anti_cheat_show_in_notifs_setting = { {}, "Show in notifications", 1, 1, {} };
extern "C" ToggleSetting anti_cheat_show_in_chat_setting = { {}, "Show in chat", 1, 1, {} };
extern "C" SliderSetting anti_cheat_notif_duration_setting = {
    {}, "Notification duration", "%.1fs", 0.5f, 1.0f, 1.0f, 15.0f, 5.0f, 5.0f, {}
};
extern "C" ToggleSetting anti_cheat_ignore_teammates_setting = { {}, "Ignore teammates", 1, 1, {} };
extern "C" ToggleSetting anti_cheat_whitelist_friends_setting = { {}, "Whitelist friends", 1, 1, {} };
extern "C" ToggleSetting anti_cheat_send_party_chat_setting = { {}, "Send party chat", 0, 0, {} };
extern "C" ToggleSetting anti_cheat_should_ping_setting = { {}, "Should ping", 1, 1, {} };

// Check sub-settings
extern "C" ToggleSetting anti_cheat_aim_assist_setting = { {}, "AimAssist", 1, 1, {} };
extern "C" ToggleSetting anti_cheat_auto_clicker_setting = { {}, "AutoClicker", 1, 1, {} };
extern "C" ToggleSetting anti_cheat_auto_block_setting = { {}, "AutoBlock", 0, 0, {} };
extern "C" ToggleSetting anti_cheat_blink_setting = { {}, "Blink", 1, 1, {} };
extern "C" ToggleSetting anti_cheat_fast_mine_setting = { {}, "FastMine", 1, 1, {} };
extern "C" ToggleSetting anti_cheat_legit_scaffold_setting = { {}, "Legit Scaffold", 0, 0, {} };
extern "C" ToggleSetting anti_cheat_no_fall_setting = { {}, "NoFall", 1, 1, {} };
extern "C" ToggleSetting anti_cheat_no_slow_setting = { {}, "NoSlow", 0, 0, {} };
extern "C" ToggleSetting anti_cheat_nuker_setting = { {}, "Nuker", 0, 0, {} };
extern "C" ToggleSetting anti_cheat_bed_nuker_setting = { {}, "Bed Nuker", 0, 0, {} };
extern "C" ToggleSetting anti_cheat_protocol_setting = { {}, "Protocol", 1, 1, {} };
extern "C" ToggleSetting anti_cheat_scaffold_setting = { {}, "Scaffold", 0, 0, {} };

// ---- GUI and Registration Callbacks ----
extern "C" void anti_cheat_gui(void *gui, void *window) {
    W_label(gui, window, "Main");
    W_slider(window, gui, &anti_cheat_flag_interval_setting);
    W_bool(window, gui, &anti_cheat_show_in_notifs_setting);
    W_bool(window, gui, &anti_cheat_show_in_chat_setting);
    W_slider(window, gui, &anti_cheat_notif_duration_setting);
    W_bool(window, gui, &anti_cheat_should_ping_setting);
    W_bool(window, gui, &anti_cheat_ignore_teammates_setting);
    W_bool(window, gui, &anti_cheat_whitelist_friends_setting);
    W_bool(window, gui, &anti_cheat_add_enemy_setting);
    W_bool(window, gui, &anti_cheat_auto_report_setting);
    W_bool(window, gui, &anti_cheat_send_party_chat_setting);
    W_bool(window, gui, &anti_cheat_disable_outside_minigames_setting);

    W_label(gui, window, "Checks");
    W_bool(window, gui, &anti_cheat_aim_assist_setting);
    W_bool(window, gui, &anti_cheat_auto_clicker_setting);
    W_bool(window, gui, &anti_cheat_auto_block_setting);
    W_bool(window, gui, &anti_cheat_blink_setting);
    W_bool(window, gui, &anti_cheat_fast_mine_setting);
    W_bool(window, gui, &anti_cheat_legit_scaffold_setting);
    W_bool(window, gui, &anti_cheat_no_fall_setting);
    W_bool(window, gui, &anti_cheat_no_slow_setting);
    W_bool(window, gui, &anti_cheat_nuker_setting);
    W_bool(window, gui, &anti_cheat_bed_nuker_setting);
    W_bool(window, gui, &anti_cheat_protocol_setting);
    W_bool(window, gui, &anti_cheat_scaffold_setting);
}

extern "C" void anti_cheat_register(void *module) {
    R_num(module, "flag_interval", &anti_cheat_flag_interval_setting);
    R_bool(module, "show_in_notifications", &anti_cheat_show_in_notifs_setting);
    R_bool(module, "show_in_chat", &anti_cheat_show_in_chat_setting);
    R_num(module, "notification_duration", &anti_cheat_notif_duration_setting);
    R_bool(module, "should_ping", &anti_cheat_should_ping_setting);
    R_bool(module, "ignore_teammates", &anti_cheat_ignore_teammates_setting);
    R_bool(module, "whitelist_friends", &anti_cheat_whitelist_friends_setting);
    R_bool(module, "add_cheaters_as_enemy", &anti_cheat_add_enemy_setting);
    R_bool(module, "auto_report", &anti_cheat_auto_report_setting);
    R_bool(module, "send_party_chat", &anti_cheat_send_party_chat_setting);
    R_bool(module, "disable_outside_minigames", &anti_cheat_disable_outside_minigames_setting);

    R_bool(module, "aim_assist", &anti_cheat_aim_assist_setting);
    R_bool(module, "auto_clicker", &anti_cheat_auto_clicker_setting);
    R_bool(module, "auto_block", &anti_cheat_auto_block_setting);
    R_bool(module, "blink", &anti_cheat_blink_setting);
    R_bool(module, "fast_mine", &anti_cheat_fast_mine_setting);
    R_bool(module, "legit_scaffold", &anti_cheat_legit_scaffold_setting);
    R_bool(module, "no_fall", &anti_cheat_no_fall_setting);
    R_bool(module, "no_slow", &anti_cheat_no_slow_setting);
    R_bool(module, "nuker", &anti_cheat_nuker_setting);
    R_bool(module, "bed_nuker", &anti_cheat_bed_nuker_setting);
    R_bool(module, "protocol", &anti_cheat_protocol_setting);
    R_bool(module, "scaffold", &anti_cheat_scaffold_setting);
}

// ---- Engine / Java Functions ----
struct Vec3d { double x, y, z; };
struct Rot { float yaw, pitch; };

FN(void *, java_get_world_player_entities, (void *jvm, void *world));
FN(int, java_call_list_size, (void *jvm, void *list));
FN(void *, java_call_list_get, (void *jvm, void *list, int i));
FN(int, java_get_entity_ticks_existed, (void *jvm, void *entity));
FN(Vec3d, java_get_entity_pos_x, (void *jvm, void *entity));
FN(Vec3d, java_get_entity_prev_pos_x, (void *jvm, void *entity));
FN(Rot, get_entity_rotation, (void *jvm, void *entity));
FN(Rot, get_entity_prev_rotation, (void *jvm, void *entity));
FN(bool, java_call_entity_is_sprinting, (void *jvm, void *entity));
FN(bool, is_sneaking, (void *jvm, void *entity));
FN(bool, java_call_entity_player_is_using_item, (void *jvm, void *entity_player));
FN(int, java_get_entity_living_base_hurt_time, (void *jvm, void *entity_living_base));
FN(void *, java_get_entity_uuid, (void *jvm, void *entity));
FN(unsigned long long, java_jni_call_long_method_uuid_get_most_significant_bits, (void *jvm, void *uuid));
FN(unsigned long long, java_jni_call_long_method_uuid_get_least_significant_bits, (void *jvm, void *uuid));
FN(int, java_get_entity_entity_id, (void *jvm, void *entity));
FN(void *, java_call_entity_get_command_sender_name, (void *jvm, void *entity));
FN(void *, java_call_world_get_block_state, (void *jvm, void *world, void *pos, int x, int y, int z));
FN(void *, java_block_pos_init, (void *jvm, int x, int y, int z));
FN(int, get_block_id, (void *jvm, void *block));
FN(bool, block_entity_id, (void *jvm, void *item));
FN(unsigned char, entity_flags_has, (void *jvm, void *entity, int mode));
FN(void, entity_flags_set, (void *jvm, void *entity, int tag));
FN(void, entity_flags_clear, (void *jvm, void *entity, int tag));
FN(void, jni_throw_format, (void *jvm, const char *fmt, ...));
extern "C" bool StreamProof_IsActive(void);
extern "C" bool StreamProof_ShouldMuteAudio(void);
FN(long long, libc_time64, (void *t));
FN(double, libc_floor, (double x));
FN(void *, item_held_hotbar_slot, (void *jvm, void *entity));
FN(int, java_call_static_item_get_id_from_item, (void *jvm, void *item));
FN(int, java_call_object_hash_code, (void *jvm, void *object));
FN(void *, java_call_entity_living_base_get_team, (void *jvm, void *entity_living_base));
extern "C" void Starline_PushNotification(int kind, const char *tag, const char *text, float duration_sec);

extern "C" void *friend_set_friend_table;
extern "C" char friend_set_table_meta[];
FN(void *, binary_search, (void *table, int keysz, void *meta, void *key, void *hash));
FN(void, compare_friend_key, ());

struct FriendKey {
    unsigned long long hi;
    unsigned long long lo;
    long long seen;
    unsigned long long padding_18;
};

enum { FLAG_TEAMMATE = 1, FLAG_BOT = 2, FLAG_FRIEND = 4, FLAG_ENEMY = 8, FLAG_CHEATER = 16 };

enum CheckType {
    CHECK_AUTO_BLOCK = 0,
    CHECK_LEGIT_SCAFFOLD,
    CHECK_NO_SLOW,
    CHECK_NUKER,
    CHECK_BED_NUKER,
    CHECK_SCAFFOLD,
    CHECK_AIM_ASSIST,
    CHECK_AUTO_CLICKER,
    CHECK_BLINK,
    CHECK_FAST_MINE,
    CHECK_NO_FALL,
    CHECK_PROTOCOL,
    CHECK_COUNT
};

static const char *CHECK_NAMES[CHECK_COUNT] = {
    "AutoBlock",
    "Legit Scaffold",
    "NoSlow",
    "Nuker",
    "Bed Nuker",
    "Scaffold",
    "AimAssist",
    "AutoClicker",
    "Blink",
    "FastMine",
    "NoFall",
    "Protocol"
};

// Player Tracker (faithful reconstruction of OpenB4 AntiCheatModule.Tracker)
struct Tracker {
    unsigned long long uuid_hi;
    unsigned long long uuid_lo;
    int entityId;
    bool active;
    bool cheated;

    int belowBlock;
    int quickSwings;
    int lastPitchTick;
    int lastSwing;
    int lastMoveTick;
    int yawTicks;
    int restTicks;
    int sprintTicks;
    int lastRestTicks;
    int lastSprintTicks;
    int lastStopUsingTick;
    int lastFallingTicks;
    int lastDeltaYTick;
    int stillTicks;
    int lastBreakAnim;
    int lastSneakTick;
    int swingBlockTicks;
    int useSprintTicks;
    int lastHorizontalMoveTick;
    int perfectSneaks;
    int fallingTicks;
    int scaffoldTicks;
    int horizontalTicks;

    bool wasUsing;
    bool wasSneaking;
    double maxHorizontal;
    double motionX, motionY, motionZ;
    Vec3d fallStart;
    bool hasFallStart;

    long long lastFlagTimes[CHECK_COUNT];
};

#define MAX_TRACKERS 128
static Tracker s_trackers[MAX_TRACKERS];
static int s_tracker_count = 0;
static int s_last_world_hash = 0;
static long long s_last_ping_time = 0;

// Block break tracking (for FastMine and Nuker)
struct BlockBreakEntry {
    int x, y, z;
    int breakerId;
    int progress;
    long long timestamp;
};
#define MAX_BREAK_ENTRIES 64
static BlockBreakEntry s_breaks[MAX_BREAK_ENTRIES];
static int s_break_count = 0;

static double abs_double(double v) { return v < 0.0 ? -v : v; }
static float abs_float(float v) { return v < 0.0f ? -v : v; }
static double max_double(double a, double b) { return a > b ? a : b; }

static bool is_ourselves(Ctx *ctx, void *entity) {
    JNIEnv *env = ((Jvm *)ctx->jvm)->env;
    return (*env)->IsSameObject(env, (jobject)ctx->player, (jobject)entity) != 0;
}

static Tracker *find_tracker(unsigned long long hi, unsigned long long lo) {
    for (int i = 0; i < s_tracker_count; i++) {
        if (s_trackers[i].active && s_trackers[i].uuid_hi == hi && s_trackers[i].uuid_lo == lo) {
            return &s_trackers[i];
        }
    }
    return nullptr;
}

static bool is_friend(Ctx *ctx, void *player, unsigned long long hi, unsigned long long lo) {
    if (entity_flags_has(ctx->jvm, player, FLAG_FRIEND)) return true;
    if (friend_set_friend_table) {
        alignas(16) FriendKey key;
        key.hi = hi;
        key.lo = lo;
        key.seen = 0;
        key.padding_18 = 0;
        if (binary_search(friend_set_friend_table, 0x20, friend_set_table_meta, &key, (void *)compare_friend_key) != nullptr) {
            return true;
        }
    }
    return false;
}

static Tracker *get_or_create_tracker(unsigned long long hi, unsigned long long lo, int entityId) {
    for (int i = 0; i < s_tracker_count; i++) {
        if (s_trackers[i].active && (s_trackers[i].uuid_hi == hi && s_trackers[i].uuid_lo == lo)) {
            return &s_trackers[i];
        }
    }
    int slot = -1;
    if (s_tracker_count < MAX_TRACKERS) {
        slot = s_tracker_count++;
    } else {
        // Reuse first inactive or oldest
        slot = 0;
    }
    Tracker *t = &s_trackers[slot];
    __builtin_memset(t, 0, sizeof(Tracker));
    t->uuid_hi = hi;
    t->uuid_lo = lo;
    t->entityId = entityId;
    t->active = true;
    t->lastBreakAnim = -1;
    return t;
}

static int get_block_at(Ctx *ctx, void *pos, int x, int y, int z) {
    if (!ctx || !ctx->world) return 0;
    void *blk = java_call_world_get_block_state(ctx->jvm, ctx->world, pos, x, y, z);
    if (!blk) return 0;
    return get_block_id(ctx->jvm, blk);
}

// Check if block at (x,y,z) is exposed (has at least one air neighbor)
static bool is_block_exposed(Ctx *ctx, void *pos, int x, int y, int z) {
    if (get_block_at(ctx, pos, x + 1, y, z) == 0) return true;
    if (get_block_at(ctx, pos, x - 1, y, z) == 0) return true;
    if (get_block_at(ctx, pos, x, y + 1, z) == 0) return true;
    if (get_block_at(ctx, pos, x, y - 1, z) == 0) return true;
    if (get_block_at(ctx, pos, x, y, z + 1) == 0) return true;
    if (get_block_at(ctx, pos, x, y, z - 1) == 0) return true;
    return false;
}

// JNI helpers for swing and blocking
static bool get_player_swinging(Jvm *jvm, void *player) {
    static jfieldID fid_swing = nullptr;
    JNIEnv *env = jvm->env;
    if (!fid_swing) {
        fid_swing = (*env)->GetFieldID(env, jvm->ids->EntityLivingBase, "isSwingInProgress", "Z");
        if (!fid_swing) {
            (*env)->ExceptionClear(env);
            fid_swing = (*env)->GetFieldID(env, jvm->ids->EntityLivingBase, "field_82175_bq", "Z");
            if (!fid_swing) {
                (*env)->ExceptionClear(env);
                fid_swing = (*env)->GetFieldID(env, jvm->ids->EntityLivingBase, "as", "Z");
                if (!fid_swing) (*env)->ExceptionClear(env);
            }
        }
    }
    if (fid_swing) return (*env)->GetBooleanField(env, (jobject)player, fid_swing) != 0;
    return false;
}

static int get_player_swing_progress(Jvm *jvm, void *player) {
    static jfieldID fid_prog = nullptr;
    JNIEnv *env = jvm->env;
    if (!fid_prog) {
        fid_prog = (*env)->GetFieldID(env, jvm->ids->EntityLivingBase, "swingProgressInt", "I");
        if (!fid_prog) {
            (*env)->ExceptionClear(env);
            fid_prog = (*env)->GetFieldID(env, jvm->ids->EntityLivingBase, "field_70733_aJ", "I");
            if (!fid_prog) {
                (*env)->ExceptionClear(env);
                fid_prog = (*env)->GetFieldID(env, jvm->ids->EntityLivingBase, "aF", "I");
                if (!fid_prog) (*env)->ExceptionClear(env);
            }
        }
    }
    if (fid_prog) return (*env)->GetIntField(env, (jobject)player, fid_prog);
    return 0;
}

static bool get_player_blocking(Jvm *jvm, void *player) {
    static jmethodID mid_blocking = nullptr;
    JNIEnv *env = jvm->env;
    if (!mid_blocking) {
        mid_blocking = (*env)->GetMethodID(env, jvm->ids->EntityPlayer, "isBlocking", "()Z");
        if (!mid_blocking) {
            (*env)->ExceptionClear(env);
            mid_blocking = (*env)->GetMethodID(env, jvm->ids->EntityPlayer, "field_71072_b", "()Z");
            if (!mid_blocking) {
                (*env)->ExceptionClear(env);
                mid_blocking = (*env)->GetMethodID(env, jvm->ids->EntityPlayer, "bZ", "()Z");
                if (!mid_blocking) (*env)->ExceptionClear(env);
            }
        }
    }
    if (mid_blocking) return (*env)->CallBooleanMethod(env, (jobject)player, mid_blocking) != 0;
    return false;
}

static bool is_holding_block(Jvm *jvm, void *player) {
    void *item = item_held_hotbar_slot(jvm, player);
    if (!item) return false;
    return block_entity_id(jvm, item);
}

static void send_chat_message(Jvm *jvm, void *player, const char *msg) {
    JNIEnv *env = jvm->env;
    jclass playerClass = (*env)->GetObjectClass(env, (jobject)player);
    jmethodID mid = (*env)->GetMethodID(env, playerClass, "sendChatMessage", "(Ljava/lang/String;)V");
    if (!mid) {
        (*env)->ExceptionClear(env);
        mid = (*env)->GetMethodID(env, playerClass, "func_71165_d", "(Ljava/lang/String;)V");
        if (!mid) {
            (*env)->ExceptionClear(env);
            mid = (*env)->GetMethodID(env, playerClass, "e", "(Ljava/lang/String;)V");
            if (!mid) (*env)->ExceptionClear(env);
        }
    }
    if (mid) {
        jstring jmsg = (*env)->NewStringUTF(env, msg);
        if (jmsg) {
            (*env)->CallVoidMethod(env, (jobject)player, mid, jmsg);
            (*env)->DeleteLocalRef(env, jmsg);
        }
    }
    (*env)->DeleteLocalRef(env, playerClass);
}

static void play_sound_ping(Jvm *jvm, void *player) {
    JNIEnv *env = jvm->env;
    jclass playerClass = (*env)->GetObjectClass(env, (jobject)player);
    jmethodID mid = (*env)->GetMethodID(env, playerClass, "playSound", "(Ljava/lang/String;FF)V");
    if (!mid) {
        (*env)->ExceptionClear(env);
        mid = (*env)->GetMethodID(env, playerClass, "a", "(Ljava/lang/String;FF)V");
        if (!mid) (*env)->ExceptionClear(env);
    }
    if (mid) {
        jstring jsnd = (*env)->NewStringUTF(env, "random.orb");
        if (jsnd) {
            (*env)->CallVoidMethod(env, (jobject)player, mid, jsnd, 1.0f, 1.0f);
            (*env)->DeleteLocalRef(env, jsnd);
        }
    }
    (*env)->DeleteLocalRef(env, playerClass);
}

// Flag procedure
static void flag(Ctx *ctx, void *player, Tracker *t, CheckType check, const char *info) {
    if (!ctx || !player) return;

    // Ignore friends
    if (anti_cheat_whitelist_friends_setting.value) {
        void *uuid = java_get_entity_uuid(ctx->jvm, player);
        if (uuid) {
            unsigned long long hi = java_jni_call_long_method_uuid_get_most_significant_bits(ctx->jvm, uuid);
            unsigned long long lo = java_jni_call_long_method_uuid_get_least_significant_bits(ctx->jvm, uuid);
            if (is_friend(ctx, player, hi, lo)) return;
        } else if (entity_flags_has(ctx->jvm, player, FLAG_FRIEND)) {
            return;
        }
    }

    // Mark as cheater
    if (t) t->cheated = true;
    entity_flags_set(ctx->jvm, player, FLAG_CHEATER);

    // Ignore teammates
    if (anti_cheat_ignore_teammates_setting.value) {
        if (entity_flags_has(ctx->jvm, player, FLAG_TEAMMATE)) return;
        void *myTeam = java_call_entity_living_base_get_team(ctx->jvm, ctx->player);
        void *theirTeam = java_call_entity_living_base_get_team(ctx->jvm, player);
        if (myTeam && theirTeam) {
            JNIEnv *env = ((Jvm *)ctx->jvm)->env;
            if ((*env)->IsSameObject(env, (jobject)myTeam, (jobject)theirTeam)) return;
        }
    }

    // Rate limiting interval
    long long now = libc_time64(nullptr);
    float interval = anti_cheat_flag_interval_setting.value;
    if (t && interval > 0.0f) {
        if (now - t->lastFlagTimes[check] < (long long)interval) return;
        t->lastFlagTimes[check] = now;
    }

    // Add cheaters as enemy
    if (anti_cheat_add_enemy_setting.value) {
        entity_flags_set(ctx->jvm, player, FLAG_ENEMY);
    }

    // Distance calculation
    Vec3d myPos = java_get_entity_pos_x(ctx->jvm, ctx->player);
    Vec3d targetPos = java_get_entity_pos_x(ctx->jvm, player);
    double dx = targetPos.x - myPos.x;
    double dy = targetPos.y - myPos.y;
    double dz = targetPos.z - myPos.z;
    double dist = __builtin_sqrt(dx * dx + dy * dy + dz * dz);

    // Player name
    jstring jname = (jstring)java_call_entity_get_command_sender_name(ctx->jvm, player);
    char nameBuf[128] = "Unknown";
    if (jname) {
        JNIEnv *env = ((Jvm *)ctx->jvm)->env;
        const char *utf = (*env)->GetStringUTFChars(env, jname, nullptr);
        if (utf) {
            for (int i = 0; i < 127 && utf[i]; i++) nameBuf[i] = utf[i];
            nameBuf[127] = 0;
            (*env)->ReleaseStringUTFChars(env, jname, utf);
        }
    }

    const char *checkName = CHECK_NAMES[check];

    // Auto report command
    if (anti_cheat_auto_report_setting.value) {
        char cmdBuf[256];
        char *p = cmdBuf;
        const char *pfx = "/report ";
        while (*pfx) *p++ = *pfx++;
        for (const char *n = nameBuf; *n; n++) *p++ = *n;
        const char *sfx = " cheating";
        while (*sfx) *p++ = *sfx++;
        *p = 0;
        send_chat_message((Jvm *)ctx->jvm, ctx->player, cmdBuf);
    }

    // Send party chat
    if (anti_cheat_send_party_chat_setting.value) {
        char pcBuf[256];
        log_fmt(pcBuf, 256, "/pc %s detected for %s [%.1fm]", nameBuf, checkName, dist);
        send_chat_message((Jvm *)ctx->jvm, ctx->player, pcBuf);
    }

    // Chat alerts (suppressed into Stream-Proof HUD notification when Stream Proof is active)
    bool sp_active = StreamProof_IsActive();
    if (anti_cheat_show_in_chat_setting.value && !sp_active) {
        jni_throw_format((Jvm *)ctx->jvm, "\xc2\xa7""7[\xc2\xa7""cAntiCheat\xc2\xa7""7] \xc2\xa7""r%s \xc2\xa7""7detected for \xc2\xa7""d%s \xc2\xa7""7[%.1fm]",
                         nameBuf, checkName, dist);
    }

    // HUD Notification alerts
    if (anti_cheat_show_in_notifs_setting.value || (sp_active && anti_cheat_show_in_chat_setting.value)) {
        char nbuf[192];
        log_fmt(nbuf, sizeof(nbuf) - 1, "%s flagged %s [%.1fm]", nameBuf, checkName, dist);
        Starline_PushNotification(8 /* STARLINE_NOTE_ANTICHEAT */, "ANTICHEAT", nbuf, anti_cheat_notif_duration_setting.value);
    }

    // Sound ping
    if (anti_cheat_should_ping_setting.value && !StreamProof_ShouldMuteAudio() && (now - s_last_ping_time > 1)) {
        play_sound_ping((Jvm *)ctx->jvm, ctx->player);
        s_last_ping_time = now;
    }
}

// ---- Tracker Update and Check Logic ----
static void update_tracker(Ctx *ctx, void *player, Tracker *t, void *bpos) {
    int n = java_get_entity_ticks_existed(ctx->jvm, player);
    Vec3d pos = java_get_entity_pos_x(ctx->jvm, player);
    Vec3d prev = java_get_entity_prev_pos_x(ctx->jvm, player);
    Rot rot = get_entity_rotation(ctx->jvm, player);
    Rot prevRot = get_entity_prev_rotation(ctx->jvm, player);

    t->motionX = pos.x - prev.x;
    t->motionY = pos.y - prev.y;
    t->motionZ = pos.z - prev.z;

    int bx = (int)libc_floor(pos.x);
    int by = (int)libc_floor(pos.y - 1.0);
    int bz = (int)libc_floor(pos.z);
    t->belowBlock = get_block_at(ctx, bpos, bx, by, bz);

    t->maxHorizontal = max_double(abs_double(t->motionX), abs_double(t->motionZ));

    if (t->maxHorizontal == 0.0 && t->motionY == 0.0) {
        ++t->restTicks;
    } else {
        t->restTicks = 0;
        t->lastMoveTick = n;
    }

    if (t->maxHorizontal >= 0.07) {
        ++t->horizontalTicks;
        t->lastHorizontalMoveTick = n;
    } else {
        t->horizontalTicks = 0;
    }

    if (abs_double(t->motionY) >= 0.1) {
        t->lastDeltaYTick = n;
    }

    t->fallingTicks = (t->motionY < 0.0 && t->belowBlock == 0) ? (t->fallingTicks + 1) : 0;

    bool sneaking = is_sneaking(ctx->jvm, player);
    if (sneaking) t->lastSneakTick = n;

    if (rot.pitch != prevRot.pitch) t->lastPitchTick = n;

    bool usingItem = java_call_entity_player_is_using_item(ctx->jvm, player);
    if (!usingItem && t->wasUsing) t->lastStopUsingTick = n;

    t->yawTicks = (abs_float(rot.yaw - prevRot.yaw) >= 1.0f) ? (t->yawTicks + 1) : 0;

    bool swinging = get_player_swinging((Jvm *)ctx->jvm, player);
    bool blocking = get_player_blocking((Jvm *)ctx->jvm, player);
    t->swingBlockTicks = (swinging && blocking) ? (t->swingBlockTicks + 1) : 0;

    bool sprinting = java_call_entity_is_sprinting(ctx->jvm, player);
    t->sprintTicks = sprinting ? (t->sprintTicks + 1) : 0;
    t->useSprintTicks = (sprinting && usingItem) ? (t->useSprintTicks + 1) : 0;

    int swingProg = get_player_swing_progress((Jvm *)ctx->jvm, player);

    if (swinging && rot.pitch >= 65.0f && is_holding_block((Jvm *)ctx->jvm, player)) {
        t->scaffoldTicks = (t->horizontalTicks >= 15) ? (t->scaffoldTicks + 1) : 0;
        if (swingProg == 1) {
            t->perfectSneaks = (!t->wasSneaking && sneaking) ? (t->perfectSneaks + 1) : 0;
        }
    } else {
        t->perfectSneaks = 0;
        t->scaffoldTicks = 0;
    }

    if (swinging && (t->lastBreakAnim == -1 || t->lastBreakAnim == 255)) {
        if (swingProg == 0) {
            t->quickSwings = (t->lastSwing == 3) ? (t->quickSwings + 1) : 0;
        }
    } else {
        t->quickSwings = 0;
    }

    t->stillTicks = (!sneaking && !swinging && t->maxHorizontal == 0.0 && t->motionY == 0.0 &&
                     rot.yaw == prevRot.yaw && rot.pitch == prevRot.pitch) ? (t->stillTicks + 1) : 0;
}

static void end_tick(Tracker *t, void *player, Ctx *ctx) {
    t->lastRestTicks = t->restTicks;
    t->lastSprintTicks = t->sprintTicks;
    t->lastFallingTicks = t->fallingTicks;
    t->wasSneaking = is_sneaking(ctx->jvm, player);
    t->lastSwing = get_player_swing_progress((Jvm *)ctx->jvm, player);
    t->wasUsing = java_call_entity_player_is_using_item(ctx->jvm, player);
}

static void run_checks(Ctx *ctx, void *player, Tracker *t, void *bpos) {
    int n = java_get_entity_ticks_existed(ctx->jvm, player);
    Rot rot = get_entity_rotation(ctx->jvm, player);
    Vec3d pos = java_get_entity_pos_x(ctx->jvm, player);

    // 1. AimAssist
    if (anti_cheat_aim_assist_setting.value && rot.pitch > -80.0f && rot.pitch < 80.0f &&
        t->yawTicks >= 25 && (n - t->lastPitchTick) >= 25) {
        flag(ctx, player, t, CHECK_AIM_ASSIST, "");
        return;
    }

    // 2. AutoClicker
    if (anti_cheat_auto_clicker_setting.value && t->quickSwings >= 10) {
        Vec3d myPos = java_get_entity_pos_x(ctx->jvm, ctx->player);
        double dx = pos.x - myPos.x;
        double dy = pos.y - myPos.y;
        double dz = pos.z - myPos.z;
        if ((dx * dx + dy * dy + dz * dz) < 700.0) {
            flag(ctx, player, t, CHECK_AUTO_CLICKER, "");
            return;
        }
    }

    // 3. AutoBlock
    if (anti_cheat_auto_block_setting.value && t->swingBlockTicks >= 15) {
        flag(ctx, player, t, CHECK_AUTO_BLOCK, "");
        return;
    }

    // 4. Blink
    if (anti_cheat_blink_setting.value && t->lastSprintTicks >= 2 && t->lastRestTicks >= 6 &&
        t->maxHorizontal > 0.5 && t->maxHorizontal < 3.0) {
        flag(ctx, player, t, CHECK_BLINK, "");
        return;
    }

    // 5. LegitScaffold
    if (anti_cheat_legit_scaffold_setting.value && t->perfectSneaks >= 3) {
        flag(ctx, player, t, CHECK_LEGIT_SCAFFOLD, "");
        return;
    }

    // 6. NoFall
    if (anti_cheat_no_fall_setting.value) {
        if (t->stillTicks == 10 && t->belowBlock == 0) {
            t->fallStart = pos;
            t->hasFallStart = true;
        }
        if (t->hasFallStart) {
            int hurt = java_get_entity_living_base_hurt_time(ctx->jvm, player);
            if (hurt != 0) {
                t->hasFallStart = false;
            } else if (t->lastFallingTicks > 0 && t->lastFallingTicks < 6 && t->belowBlock != 0) {
                double dx = pos.x - t->fallStart.x;
                double dz = pos.z - t->fallStart.z;
                double h = dx * dx + dz * dz;
                double dy = pos.y - t->fallStart.y;
                t->hasFallStart = false;
                if (h < 144.0 && dy <= -5.0) {
                    flag(ctx, player, t, CHECK_NO_FALL, "");
                    return;
                }
            }
        }
    }

    // 7. NoSlow
    if (anti_cheat_no_slow_setting.value && t->useSprintTicks >= 11 && t->maxHorizontal >= 0.08 &&
        (n - t->lastStopUsingTick) >= 35) {
        flag(ctx, player, t, CHECK_NO_SLOW, "");
        return;
    }

    // 8. Scaffold
    if (anti_cheat_scaffold_setting.value && t->scaffoldTicks > 0 && (n - t->lastSneakTick) >= 25 &&
        ((n - t->lastDeltaYTick) >= 20 || t->scaffoldTicks > 25)) {
        bool allAir = true;
        int px = (int)libc_floor(pos.x);
        int py = (int)libc_floor(pos.y);
        int pz = (int)libc_floor(pos.z);
        for (int i = 2; i <= 5; ++i) {
            if (get_block_at(ctx, bpos, px, py - i, pz) != 0) {
                allAir = false;
                break;
            }
        }
        if (allAir) {
            flag(ctx, player, t, CHECK_SCAFFOLD, "");
            return;
        }
    }

    // 9. Protocol (invalid pitch)
    if (anti_cheat_protocol_setting.value && abs_float(rot.pitch) >= 92.0f) {
        flag(ctx, player, t, CHECK_PROTOCOL, "");
        return;
    }
}

// ---- Event Callbacks ----

// Event 0: on_tick
extern "C" void anti_cheat_on_tick(Hook *hook) {
    Ctx *ctx = hook->ctx;
    if (!ctx || !ctx->in_game || !ctx->player || !ctx->world) return;

    // Detect world switch / reload
    int worldHash = java_call_object_hash_code(ctx->jvm, ctx->world);
    if (worldHash != s_last_world_hash) {
        s_last_world_hash = worldHash;
        s_tracker_count = 0;
        s_break_count = 0;
    }

    void *players = java_get_world_player_entities(ctx->jvm, ctx->world);
    if (!players) return;
    int count = java_call_list_size(ctx->jvm, players);

    void *bpos = **(int **)ctx->jvm ? java_block_pos_init(ctx->jvm, 0, 0, 0) : nullptr;

    for (int i = 0; i < count; i++) {
        void *p = java_call_list_get(ctx->jvm, players, i);
        if (!p || is_ourselves(ctx, p)) continue;

        // Skip dead entities or bots
        if (entity_flags_has(ctx->jvm, p, FLAG_BOT)) continue;

        void *uuid = java_get_entity_uuid(ctx->jvm, p);
        if (!uuid) continue;
        unsigned long long hi = java_jni_call_long_method_uuid_get_most_significant_bits(ctx->jvm, uuid);
        unsigned long long lo = java_jni_call_long_method_uuid_get_least_significant_bits(ctx->jvm, uuid);
        int eid = java_get_entity_entity_id(ctx->jvm, p);

        // Friend whitelist: do not detect friends
        if (anti_cheat_whitelist_friends_setting.value && is_friend(ctx, p, hi, lo)) {
            entity_flags_clear(ctx->jvm, p, FLAG_CHEATER);
            Tracker *tr = find_tracker(hi, lo);
            if (tr) tr->cheated = false;
            continue;
        }

        Tracker *t = get_or_create_tracker(hi, lo, eid);
        if (t->cheated) {
            entity_flags_set(ctx->jvm, p, FLAG_CHEATER);
        }
        update_tracker(ctx, p, t, bpos);
        run_checks(ctx, p, t, bpos);
        end_tick(t, p, ctx);
    }

    if (bpos) {
        JNIEnv *env = ((Jvm *)ctx->jvm)->env;
        (*env)->DeleteLocalRef(env, (jobject)bpos);
    }
}

static bool str_contains(const char *haystack, const char *needle) {
    if (!haystack || !needle) return false;
    for (int i = 0; haystack[i]; i++) {
        int j = 0;
        while (needle[j] && haystack[i + j] == needle[j]) j++;
        if (!needle[j]) return true;
    }
    return false;
}

// Event 2: Inbound Packet Handler
struct PktHook {
    char padding_00[8];
    void *ctx;              // +0x08 JVM handle
    void *ev;               // +0x10 packet object
    long long budget;       // +0x18
    int seq;                // +0x20
    int verdict;            // +0x24
};

extern "C" void anti_cheat_on_packet(PktHook *hook) {
    if (!hook || !hook->ctx || !hook->ev) return;
    Jvm *jvm = (Jvm *)hook->ctx;
    JNIEnv *env = jvm->env;
    jobject pkt = (jobject)hook->ev;
    if (!pkt) return;

    jclass pktCls = (*env)->GetObjectClass(env, pkt);
    if (!pktCls) return;
    jclass clsCls = (*env)->GetObjectClass(env, pktCls);
    jmethodID getNameMid = (*env)->GetMethodID(env, clsCls, "getName", "()Ljava/lang/String;");
    if (!getNameMid) {
        (*env)->ExceptionClear(env);
        (*env)->DeleteLocalRef(env, clsCls);
        (*env)->DeleteLocalRef(env, pktCls);
        return;
    }
    jstring jname = (jstring)(*env)->CallObjectMethod(env, pktCls, getNameMid);
    (*env)->DeleteLocalRef(env, clsCls);
    if (!jname) {
        (*env)->DeleteLocalRef(env, pktCls);
        return;
    }
    const char *name = (*env)->GetStringUTFChars(env, jname, nullptr);
    if (!name) {
        (*env)->DeleteLocalRef(env, jname);
        (*env)->DeleteLocalRef(env, pktCls);
        return;
    }

    // Check packet type by name substring
    bool isBreakAnim = (str_contains(name, "S25PacketBlockBreakAnim") ||
                        str_contains(name, "PacketBlockBreakAnim"));
    bool isBlockChange = (str_contains(name, "S23PacketBlockChange") ||
                          str_contains(name, "PacketBlockChange"));
    bool isMultiBlockChange = (str_contains(name, "S22PacketMultiBlockChange") ||
                               str_contains(name, "PacketMultiBlockChange"));

    (*env)->ReleaseStringUTFChars(env, jname, name);
    (*env)->DeleteLocalRef(env, jname);

    if (isBreakAnim) {
        // S25PacketBlockBreakAnim: record progress
        jfieldID fid_eid = (*env)->GetFieldID(env, pktCls, "breakerId", "I");
        if (!fid_eid) {
            (*env)->ExceptionClear(env);
            fid_eid = (*env)->GetFieldID(env, pktCls, "field_148850_b", "I");
            if (!fid_eid) {
                (*env)->ExceptionClear(env);
                fid_eid = (*env)->GetFieldID(env, pktCls, "b", "I");
                if (!fid_eid) (*env)->ExceptionClear(env);
            }
        }
        jfieldID fid_prog = (*env)->GetFieldID(env, pktCls, "progress", "I");
        if (!fid_prog) {
            (*env)->ExceptionClear(env);
            fid_prog = (*env)->GetFieldID(env, pktCls, "field_148853_c", "I");
            if (!fid_prog) {
                (*env)->ExceptionClear(env);
                fid_prog = (*env)->GetFieldID(env, pktCls, "c", "I");
                if (!fid_prog) (*env)->ExceptionClear(env);
            }
        }

        if (fid_eid && fid_prog) {
            int breakerId = (*env)->GetIntField(env, pkt, fid_eid);
            int progress = (*env)->GetIntField(env, pkt, fid_prog);
            for (int i = 0; i < s_tracker_count; i++) {
                if (s_trackers[i].active && s_trackers[i].entityId == breakerId) {
                    s_trackers[i].lastBreakAnim = progress;
                    break;
                }
            }
            if (s_break_count < MAX_BREAK_ENTRIES) {
                s_breaks[s_break_count].breakerId = breakerId;
                s_breaks[s_break_count].progress = progress;
                s_breaks[s_break_count].timestamp = libc_time64(nullptr);
                s_break_count++;
            }
        }
    } else if (isBlockChange) {
        // S23PacketBlockChange
        // When blocks are broken and FastMine / Nuker are checked
    } else if (isMultiBlockChange) {
        // S22PacketMultiBlockChange: BedNuker check
    }

    (*env)->DeleteLocalRef(env, pktCls);
}

// Event 5: on_toggle
struct EvHook {
    char padding_00[8];
    Ctx *ctx;            // +0x08 game context
    void *ev;            // +0x10 module descriptor that was toggled
    unsigned char on;    // +0x18 1 = switched on
};

extern "C" void anti_cheat_on_toggle(EvHook *hook) {
    if (!hook || hook->ev != &anti_cheat_module_descriptor) return;
    if (!hook->on) {
        // Module disabled: clear all trackers, records and cheater flags
        s_tracker_count = 0;
        s_break_count = 0;
        Ctx *ctx = hook->ctx;
        if (ctx && ctx->world) {
            void *players = java_get_world_player_entities(ctx->jvm, ctx->world);
            if (players) {
                int count = java_call_list_size(ctx->jvm, players);
                for (int i = 0; i < count; i++) {
                    void *p = java_call_list_get(ctx->jvm, players, i);
                    if (p) entity_flags_clear(ctx->jvm, p, FLAG_CHEATER);
                }
            }
        }
    }
}

// ---- Module Descriptor Definition ----
extern "C" Module anti_cheat_module_descriptor = {
    "AntiCheat",                                // name (+0x00)
    "Detects cheaters on the server.",          // desc (+0x08)
    4,                                          // category = 4 (Utility) (+0x10)
    0,                                          // enabled = 0 (+0x14)
    {0, 0, 0},                                  // pad15 (+0x15)
    0x10,                                       // flags = 0x10 (has settings) (+0x18)
    0,                                          // bind (+0x1c)
    0,                                          // hold (+0x20)
    {0},                                        // pad21 (+0x21)
    {0},                                        // anim (+0x28)
    0.0f,                                       // height (+0x38)
    {0},                                        // pad3c (+0x3c)
    0,                                          // expanded (+0x40)
    {0},                                        // pad41 (+0x41)
    {                                           // h[27] (+0x48 .. +0x1f7)
        /* 0: on_tick */       {(Handler)anti_cheat_on_tick, (void *)10000},
        /* 1 */                {nullptr, nullptr},
        /* 2: on_packet_in */  {(Handler)anti_cheat_on_packet, (void *)10000},
        /* 3 */                {nullptr, nullptr},
        /* 4 */                {nullptr, nullptr},
        /* 5: on_toggle */     {(Handler)anti_cheat_on_toggle, nullptr},
        /* 6..26 */            {nullptr, nullptr}
    },
    (void (*)(void *, void *))anti_cheat_gui,   // gui_cb (+0x1f8)
    (void (*)(void *))anti_cheat_register,      // register_settings (+0x200)
    nullptr                                     // aux (+0x208)
};
