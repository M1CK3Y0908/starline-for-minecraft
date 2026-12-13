// BedWars — Hypixel BedWars threat item detection, one-shot alerts, and team filtering.
// Ported and optimized from OpenB4 BedWarsModule.java.
// Category: Utility (4)
#include "starline/engine.h"
#include "starline/jids.h"
#include "bed_wars.h"
#include "auto_who.h"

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

extern "C" Module bed_wars_module_descriptor;

// ---- Settings Definitions ----
extern "C" SliderSetting bed_wars_alert_interval_setting = {
    {}, "Alert interval", "%.1fs", 0.5f, 1.0f, 0.0f, 30.0f, 3.0f, 3.0f, {}
};
extern "C" SliderSetting bed_wars_closest_enemy_setting = {
    {}, "Closest enemy", "%.0f", 1.0f, 1.0f, 0.0f, 10.0f, 3.0f, 3.0f, {}
};
extern "C" ToggleSetting bed_wars_ignore_teammates_setting = { {}, "Ignore teammates", 1, 1, {} };
extern "C" ToggleSetting bed_wars_send_party_chat_setting = { {}, "Send party chat", 0, 0, {} };
extern "C" ToggleSetting bed_wars_should_ping_setting = { {}, "Should ping", 1, 1, {} };
extern "C" ToggleSetting bed_wars_show_in_notifs_setting = { {}, "Show in notifications", 1, 1, {} };
extern "C" ToggleSetting bed_wars_show_in_chat_setting = { {}, "Show in chat", 1, 1, {} };
extern "C" SliderSetting bed_wars_notif_duration_setting = {
    {}, "Notification duration", "%.1fs", 0.5f, 1.0f, 1.0f, 15.0f, 5.0f, 5.0f, {}
};

extern "C" ToggleSetting bed_wars_bow_setting = { {}, "Bow", 1, 1, {} };
extern "C" ToggleSetting bed_wars_diamond_armor_setting = { {}, "Diamond armor", 1, 1, {} };
extern "C" ToggleSetting bed_wars_dream_defender_setting = { {}, "Dream defender", 1, 1, {} };
extern "C" ToggleSetting bed_wars_ender_pearl_setting = { {}, "Ender pearl", 1, 1, {} };
extern "C" ToggleSetting bed_wars_enchants_setting = { {}, "Enchants", 1, 1, {} };
extern "C" ToggleSetting bed_wars_fireball_setting = { {}, "Fireball", 1, 1, {} };
extern "C" ToggleSetting bed_wars_knockback_stick_setting = { {}, "Knockback stick", 1, 1, {} };
extern "C" ToggleSetting bed_wars_magic_milk_setting = { {}, "Magic milk", 1, 1, {} };
extern "C" ToggleSetting bed_wars_obsidian_setting = { {}, "Obsidian", 1, 1, {} };
extern "C" ToggleSetting bed_wars_potions_setting = { {}, "Potions", 1, 1, {} };
extern "C" ToggleSetting bed_wars_invisible_players_setting = { {}, "Invisible players", 1, 1, {} };
extern "C" ToggleSetting bed_wars_water_bucket_setting = { {}, "Water bucket", 1, 1, {} };

// ---- GUI and Registration ----
extern "C" void bed_wars_gui(void *gui, void *window) {
    W_label(gui, window, "General");
    W_slider(window, gui, &bed_wars_alert_interval_setting);
    W_slider(window, gui, &bed_wars_closest_enemy_setting);
    W_bool(window, gui, &bed_wars_ignore_teammates_setting);
    W_bool(window, gui, &bed_wars_should_ping_setting);
    W_bool(window, gui, &bed_wars_send_party_chat_setting);
    W_bool(window, gui, &bed_wars_show_in_notifs_setting);
    W_bool(window, gui, &bed_wars_show_in_chat_setting);
    W_slider(window, gui, &bed_wars_notif_duration_setting);

    W_label(gui, window, "Alerts");
    W_bool(window, gui, &bed_wars_fireball_setting);
    W_bool(window, gui, &bed_wars_ender_pearl_setting);
    W_bool(window, gui, &bed_wars_bow_setting);
    W_bool(window, gui, &bed_wars_knockback_stick_setting);
    W_bool(window, gui, &bed_wars_diamond_armor_setting);
    W_bool(window, gui, &bed_wars_obsidian_setting);
    W_bool(window, gui, &bed_wars_invisible_players_setting);
    W_bool(window, gui, &bed_wars_potions_setting);
    W_bool(window, gui, &bed_wars_magic_milk_setting);
    W_bool(window, gui, &bed_wars_water_bucket_setting);
    W_bool(window, gui, &bed_wars_dream_defender_setting);
    W_bool(window, gui, &bed_wars_enchants_setting);
}

extern "C" void bed_wars_register(void *module) {
    R_num(module, "alert_interval", &bed_wars_alert_interval_setting);
    R_num(module, "closest_enemy", &bed_wars_closest_enemy_setting);
    R_bool(module, "ignore_teammates", &bed_wars_ignore_teammates_setting);
    R_bool(module, "should_ping", &bed_wars_should_ping_setting);
    R_bool(module, "send_party_chat", &bed_wars_send_party_chat_setting);
    R_bool(module, "show_in_notifications", &bed_wars_show_in_notifs_setting);
    R_bool(module, "show_in_chat", &bed_wars_show_in_chat_setting);
    R_num(module, "notification_duration", &bed_wars_notif_duration_setting);

    R_bool(module, "fireball", &bed_wars_fireball_setting);
    R_bool(module, "ender_pearl", &bed_wars_ender_pearl_setting);
    R_bool(module, "bow", &bed_wars_bow_setting);
    R_bool(module, "knockback_stick", &bed_wars_knockback_stick_setting);
    R_bool(module, "diamond_armor", &bed_wars_diamond_armor_setting);
    R_bool(module, "obsidian", &bed_wars_obsidian_setting);
    R_bool(module, "invisible_players", &bed_wars_invisible_players_setting);
    R_bool(module, "potions", &bed_wars_potions_setting);
    R_bool(module, "magic_milk", &bed_wars_magic_milk_setting);
    R_bool(module, "water_bucket", &bed_wars_water_bucket_setting);
    R_bool(module, "dream_defender", &bed_wars_dream_defender_setting);
    R_bool(module, "enchants", &bed_wars_enchants_setting);
}

// ---- Forward Declarations ----
struct Vec3d { double x, y, z; };

FN(void *, java_get_world_player_entities, (void *jvm, void *world));
FN(int, java_call_list_size, (void *jvm, void *list));
FN(void *, java_call_list_get, (void *jvm, void *list, int i));
FN(int, java_call_object_hash_code, (void *jvm, void *object));
FN(void *, java_get_entity_uuid, (void *jvm, void *entity));
FN(long long, java_jni_call_long_method_uuid_get_most_significant_bits, (void *jvm, void *uuid));
FN(long long, java_jni_call_long_method_uuid_get_least_significant_bits, (void *jvm, void *uuid));
FN(int, java_get_entity_ticks_existed, (void *jvm, void *entity));
FN(unsigned char, java_get_entity_is_dead, (void *jvm, void *entity));
FN(unsigned char, java_call_entity_player_is_invisible_to_player, (void *jvm, void *entity_player, void *viewer));
FN(Vec3d, java_get_entity_pos_x, (void *jvm, void *entity));
FN(void *, java_call_entity_get_command_sender_name, (void *jvm, void *entity));
FN(void *, java_call_entity_get_formatted_command_sender_name, (void *jvm, void *entity));
FN(void *, java_call_ichat_component_get_formatted_text, (void *jvm, void *object));
FN(int, java_call_static_item_get_id_from_item, (void *jvm, void *item));
FN(unsigned char, item_sword, (void *jvm, void *item));
FN(unsigned char, entity_flags_has, (void *jvm, void *entity, int mode));
FN(void, jni_throw_format, (void *jvm, const char *fmt, ...));
FN(long long, libc_time64, (void *t));
FN(double, libc_sqrt, (double x));
FN(int, libc_snprintf, (char *buf, unsigned long long n, const char *fmt, ...));
FN(void *, java_call_entity_player_get_equipment_in_slot, (void *jvm, void *entity_player, int slot));
FN(void *, java_call_item_stack_get_item, (void *jvm, void *item_stack));
FN(void *, java_call_item_stack_get_enchantment_tag_list, (void *jvm, void *item_stack));
FN(int, java_call_nbttag_list_tag_count, (void *jvm, void *nbt_tag_list));
FN(bool, teams_is_same_team, (Ctx *ctx, void *other));
FN(bool, teams_is_player_in_tab, (Ctx *ctx, void *other));
FN(void, BedESP_OnMatchStart, ());
extern "C" void Starline_PushNotification(int kind, const char *tag, const char *text, float duration_sec);

enum { FLAG_TEAMMATE = 1, FLAG_BOT = 2 };

// One-shot alert bit flags (each player + threat triggers once per game/world)
enum AlertType {
    ALERT_FIREBALL = 0,
    ALERT_ENDER_PEARL,
    ALERT_BOW,
    ALERT_BOW_POWER,
    ALERT_BOW_PUNCH,
    ALERT_KB_STICK,
    ALERT_DIAMOND_ARMOR,
    ALERT_ENCHANT_PROT,
    ALERT_ENCHANT_SHARP,
    ALERT_OBSIDIAN,
    ALERT_INVIS,
    ALERT_POTION_INVIS,
    ALERT_POTION_JUMP,
    ALERT_POTION_SPEED,
    ALERT_POTION_OTHER,
    ALERT_MAGIC_MILK,
    ALERT_WATER_BUCKET,
    ALERT_DREAM_DEFENDER,
    ALERT_COUNT
};

struct PlayerAlert {
    unsigned long long uuidHi;
    unsigned long long uuidLo;
    unsigned int sentMask;
};

#define MAX_TRACKED_PLAYERS 64
static PlayerAlert s_alerts[MAX_TRACKED_PLAYERS];
static int s_alert_count = 0;
static int s_last_world_hash = 0;
static long long s_last_ping_time = 0;
static long long s_last_party_time = 0;
static volatile unsigned char s_reset_pending = 0;

static void reset_alerts() {
    s_alert_count = 0;
    s_last_ping_time = 0;
    s_last_party_time = 0;
}

static PlayerAlert *get_player_alert(unsigned long long hi, unsigned long long lo) {
    for (int i = 0; i < s_alert_count; i++) {
        if (s_alerts[i].uuidHi == hi && s_alerts[i].uuidLo == lo)
            return &s_alerts[i];
    }
    if (s_alert_count < MAX_TRACKED_PLAYERS) {
        PlayerAlert *pa = &s_alerts[s_alert_count++];
        pa->uuidHi = hi;
        pa->uuidLo = lo;
        pa->sentMask = 0;
        return pa;
    }
    // Overwrite oldest slot if full
    PlayerAlert *pa = &s_alerts[0];
    pa->uuidHi = hi;
    pa->uuidLo = lo;
    pa->sentMask = 0;
    return pa;
}

static bool str_contains(const char *hay, const char *needle) {
    if (!hay || !needle || !*needle) return false;
    for (int i = 0; hay[i]; i++) {
        int j = 0;
        while (needle[j] && hay[i + j] == needle[j]) j++;
        if (!needle[j]) return true;
    }
    return false;
}

// Strip Minecraft §x formatting codes (UTF-8 0xC2 0xA7 <char>) for clean /pc messages
static void strip_color_codes(const char *src, char *dst, int dstCap) {
    int out = 0;
    for (int i = 0; src[i] && out < dstCap - 1; ) {
        if ((unsigned char)src[i] == 0xc2 && (unsigned char)src[i + 1] == 0xa7 && src[i + 2] != 0) {
            i += 3;
            continue;
        }
        dst[out++] = src[i++];
    }
    dst[out] = 0;
}

static int get_enchant_count(void *jvm_ptr, void *stack) {
    if (!stack) return 0;
    JNIEnv *env = ((Jvm *)jvm_ptr)->env;
    void *nbt = java_call_item_stack_get_enchantment_tag_list(jvm_ptr, stack);
    if (!nbt) return 0;
    int count = java_call_nbttag_list_tag_count(jvm_ptr, nbt);
    (*env)->DeleteLocalRef(env, (jobject)nbt);
    return count;
}

static void send_chat_message(Jvm *jvm, void *player, const char *msg) {
    JNIEnv *env = jvm->env;
    jclass playerClass = (*env)->GetObjectClass(env, (jobject)player);
    if (!playerClass) return;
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
    if (!playerClass) return;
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

static char distance_color(double d) {
    if (d <= 25.0) return 'c';
    if (d <= 50.0) return '6';
    if (d <= 75.0) return 'e';
    if (d <= 125.0) return 'a';
    return '2';
}

extern "C" bool StreamProof_IsActive(void);
extern "C" bool StreamProof_ShouldMuteAudio(void);

// One-shot alert: fires at most ONCE per (player UUID, AlertType) until world change / match start / toggle.
static bool trigger_alert_once(Ctx *ctx, PlayerAlert *pa, const char *displayName, const char *plainName,
                               double dist, AlertType type, const char *verb, const char *itemName, char colCode) {
    unsigned int bit = 1u << (unsigned int)type;
    if (pa->sentMask & bit)
        return false;
    pa->sentMask |= bit;

    bool sp_active = StreamProof_IsActive();
    if (bed_wars_show_in_chat_setting.value && !sp_active) {
        char dcol = distance_color(dist);
        jni_throw_format(ctx->jvm,
            "\xc2\xa7""7[\xc2\xa7""cBedWars\xc2\xa7""7] \xc2\xa7""r%s \xc2\xa7""7%s \xc2\xa7%c%s \xc2\xa7""7[\xc2\xa7%c%.0fm\xc2\xa7""7]",
            displayName, verb, colCode, itemName, dcol, dist);
    }

    if (bed_wars_show_in_notifs_setting.value || (sp_active && bed_wars_show_in_chat_setting.value)) {
        char nbuf[192];
        libc_snprintf(nbuf, sizeof(nbuf), "%s %s %s [%.0fm]", plainName, verb, itemName, dist);
        Starline_PushNotification(6 /* STARLINE_NOTE_BEDWARS */, "BEDWARS", nbuf, bed_wars_notif_duration_setting.value);
    }

    long long now = libc_time64(nullptr);
    if (bed_wars_should_ping_setting.value && !StreamProof_ShouldMuteAudio() && (now - s_last_ping_time >= 1)) {
        play_sound_ping((Jvm *)ctx->jvm, ctx->player);
        s_last_ping_time = now;
    }

    if (bed_wars_send_party_chat_setting.value && (now - s_last_party_time >= 1)) {
        char pcBuf[160];
        libc_snprintf(pcBuf, sizeof(pcBuf), "/pc %s %s %s [%.0fm]", plainName, verb, itemName, dist);
        send_chat_message((Jvm *)ctx->jvm, ctx->player, pcBuf);
        s_last_party_time = now;
    }
    return true;
}

static void get_player_names(Ctx *ctx, void *p, char *displayOut, int displayCap, char *plainOut, int plainCap) {
    JNIEnv *env = ((Jvm *)ctx->jvm)->env;
    displayOut[0] = 0;
    plainOut[0] = 0;

    void *comp = java_call_entity_get_formatted_command_sender_name(ctx->jvm, p);
    if (comp) {
        void *fmt = java_call_ichat_component_get_formatted_text(ctx->jvm, comp);
        if (fmt) {
            const char *utf = (*env)->GetStringUTFChars(env, (jstring)fmt, nullptr);
            if (utf) {
                int k = 0;
                while (utf[k] && k < displayCap - 1) { displayOut[k] = utf[k]; k++; }
                displayOut[k] = 0;
                (*env)->ReleaseStringUTFChars(env, (jstring)fmt, utf);
            }
            (*env)->DeleteLocalRef(env, (jobject)fmt);
        }
        (*env)->DeleteLocalRef(env, (jobject)comp);
    }

    void *nameObj = java_call_entity_get_command_sender_name(ctx->jvm, p);
    if (nameObj) {
        const char *utf = (*env)->GetStringUTFChars(env, (jstring)nameObj, nullptr);
        if (utf) {
            int k = 0;
            while (utf[k] && k < plainCap - 1) { plainOut[k] = utf[k]; k++; }
            plainOut[k] = 0;
            (*env)->ReleaseStringUTFChars(env, (jstring)nameObj, utf);
        }
        (*env)->DeleteLocalRef(env, (jobject)nameObj);
    }

    if (!displayOut[0] && plainOut[0]) {
        int k = 0;
        while (plainOut[k] && k < displayCap - 1) { displayOut[k] = plainOut[k]; k++; }
        displayOut[k] = 0;
    } else if (displayOut[0] && !plainOut[0]) {
        strip_color_codes(displayOut, plainOut, plainCap);
    }
}

static void bed_wars_on_tick(Hook *hook) {
    if (!hook || !hook->ctx) return;
    Ctx *ctx = hook->ctx;
    if (!ctx->jvm || !ctx->player || !ctx->in_game || !ctx->world) return;
    Jvm *jvm = (Jvm *)ctx->jvm;
    JNIEnv *env = jvm->env;

    // Reset one-shot alert cache on world change or Hypixel match start
    int worldHash = java_call_object_hash_code(ctx->jvm, ctx->world);
    if (worldHash != s_last_world_hash || __atomic_exchange_n(&s_reset_pending, 0, __ATOMIC_SEQ_CST)) {
        s_last_world_hash = worldHash;
        reset_alerts();
    }

    void *players = java_get_world_player_entities(ctx->jvm, ctx->world);
    if (!players) return;
    int count = java_call_list_size(ctx->jvm, players);
    if (count <= 0) {
        (*env)->DeleteLocalRef(env, (jobject)players);
        return;
    }

    Vec3d myPos = java_get_entity_pos_x(ctx->jvm, ctx->player);

    for (int i = 0; i < count; i++) {
        void *p = java_call_list_get(ctx->jvm, players, i);
        if (!p) continue;

        // 1. Strictly ignore local player using JNI IsSameObject (raw pointer compare fails in JNI!)
        if ((*env)->IsSameObject(env, (jobject)ctx->player, (jobject)p)) {
            (*env)->DeleteLocalRef(env, (jobject)p);
            continue;
        }

        // 2. Skip dead entities, AntiBot bots, and non-Tab NPCs (Hypixel shopkeepers / Watchdog)
        if (java_get_entity_is_dead(ctx->jvm, p) ||
            entity_flags_has(ctx->jvm, p, FLAG_BOT) ||
            !teams_is_player_in_tab(ctx, p)) {
            (*env)->DeleteLocalRef(env, (jobject)p);
            continue;
        }

        // 3. Team check: honor FLAG_TEAMMATE AND direct Hypixel team detection (works even if Teams module is off)
        bool isTeammate = entity_flags_has(ctx->jvm, p, FLAG_TEAMMATE) || teams_is_same_team(ctx, p);
        if (bed_wars_ignore_teammates_setting.value && isTeammate) {
            (*env)->DeleteLocalRef(env, (jobject)p);
            continue;
        }

        // 4. Lookup per-UUID one-shot tracking record
        void *uuid = java_get_entity_uuid(ctx->jvm, p);
        if (!uuid) {
            (*env)->DeleteLocalRef(env, (jobject)p);
            continue;
        }
        unsigned long long hi = (unsigned long long)java_jni_call_long_method_uuid_get_most_significant_bits(ctx->jvm, uuid);
        unsigned long long lo = (unsigned long long)java_jni_call_long_method_uuid_get_least_significant_bits(ctx->jvm, uuid);
        (*env)->DeleteLocalRef(env, (jobject)uuid);

        PlayerAlert *pa = get_player_alert(hi, lo);

        Vec3d pPos = java_get_entity_pos_x(ctx->jvm, p);
        double dx = myPos.x - pPos.x;
        double dy = myPos.y - pPos.y;
        double dz = myPos.z - pPos.z;
        double dist = libc_sqrt(dx * dx + dy * dy + dz * dz);

        char displayName[96];
        char plainName[64];
        get_player_names(ctx, p, displayName, sizeof(displayName), plainName, sizeof(plainName));
        if (!plainName[0]) {
            (*env)->DeleteLocalRef(env, (jobject)p);
            continue;
        }

        // 5. Held ItemStack inspection (slot 0 = held item in 1.8.9 EntityPlayer.getEquipmentInSlot)
        void *heldStack = java_call_entity_player_get_equipment_in_slot(ctx->jvm, p, 0);
        if (heldStack) {
            void *heldItem = java_call_item_stack_get_item(ctx->jvm, heldStack);
            if (heldItem) {
                int heldId = java_call_static_item_get_id_from_item(ctx->jvm, heldItem);

                if (bed_wars_fireball_setting.value && heldId == 385 /* Fire Charge */) {
                    trigger_alert_once(ctx, pa, displayName, plainName, dist, ALERT_FIREBALL, "is holding", "Fireball", '6');
                } else if (bed_wars_ender_pearl_setting.value && heldId == 368 /* Ender Pearl */) {
                    trigger_alert_once(ctx, pa, displayName, plainName, dist, ALERT_ENDER_PEARL, "is holding", "Ender Pearl", '3');
                } else if (bed_wars_bow_setting.value && heldId == 261 /* Bow */) {
                    int ench = get_enchant_count(ctx->jvm, heldStack);
                    if (ench >= 2) {
                        trigger_alert_once(ctx, pa, displayName, plainName, dist, ALERT_BOW_PUNCH, "is holding", "Punch Bow", '6');
                    } else if (ench == 1) {
                        trigger_alert_once(ctx, pa, displayName, plainName, dist, ALERT_BOW_POWER, "is holding", "Power Bow", '6');
                    } else {
                        trigger_alert_once(ctx, pa, displayName, plainName, dist, ALERT_BOW, "is holding", "Bow", '6');
                    }
                } else if (bed_wars_knockback_stick_setting.value && heldId == 280 /* Stick */ && get_enchant_count(ctx->jvm, heldStack) > 0) {
                    trigger_alert_once(ctx, pa, displayName, plainName, dist, ALERT_KB_STICK, "is holding", "Knockback Stick", '6');
                } else if (bed_wars_obsidian_setting.value && heldId == 49 /* Obsidian */) {
                    trigger_alert_once(ctx, pa, displayName, plainName, dist, ALERT_OBSIDIAN, "is holding", "Obsidian", 'd');
                } else if (bed_wars_water_bucket_setting.value && heldId == 326 /* Water Bucket */) {
                    trigger_alert_once(ctx, pa, displayName, plainName, dist, ALERT_WATER_BUCKET, "is holding", "Water Bucket", 'b');
                } else if (bed_wars_magic_milk_setting.value && heldId == 335 /* Milk Bucket */) {
                    trigger_alert_once(ctx, pa, displayName, plainName, dist, ALERT_MAGIC_MILK, "is holding", "Magic Milk", 'f');
                } else if (bed_wars_dream_defender_setting.value && heldId == 383 /* Spawn Egg */) {
                    trigger_alert_once(ctx, pa, displayName, plainName, dist, ALERT_DREAM_DEFENDER, "is holding", "Dream Defender", 'f');
                } else if (bed_wars_potions_setting.value && heldId == 373 /* Potion */) {
                    int meta = jvm->ids->ItemStack_metadata
                        ? (*env)->GetIntField(env, (jobject)heldStack, jvm->ids->ItemStack_metadata)
                        : 0;
                    int potionKind = meta & 0xF;
                    if (potionKind == 14) {
                        trigger_alert_once(ctx, pa, displayName, plainName, dist, ALERT_POTION_INVIS, "is holding", "Invis Potion", 'd');
                    } else if (potionKind == 11) {
                        trigger_alert_once(ctx, pa, displayName, plainName, dist, ALERT_POTION_JUMP, "is holding", "Jump Potion", 'a');
                    } else if (potionKind == 2) {
                        trigger_alert_once(ctx, pa, displayName, plainName, dist, ALERT_POTION_SPEED, "is holding", "Speed Potion", 'b');
                    } else {
                        trigger_alert_once(ctx, pa, displayName, plainName, dist, ALERT_POTION_OTHER, "is holding", "Potion", 'd');
                    }
                } else if (bed_wars_enchants_setting.value && !isTeammate && item_sword(ctx->jvm, heldItem) && get_enchant_count(ctx->jvm, heldStack) > 0) {
                    trigger_alert_once(ctx, pa, displayName, plainName, dist, ALERT_ENCHANT_SHARP, "has purchased", "Sharpness", 'b');
                }
                (*env)->DeleteLocalRef(env, (jobject)heldItem);
            }
            (*env)->DeleteLocalRef(env, (jobject)heldStack);
        }

        // 6. Armor inspection (slot 2 = Leggings: Diamond Armor & Protection enchant)
        if (bed_wars_diamond_armor_setting.value || bed_wars_enchants_setting.value) {
            void *legs = java_call_entity_player_get_equipment_in_slot(ctx->jvm, p, 2);
            if (legs) {
                if (bed_wars_diamond_armor_setting.value) {
                    void *item = java_call_item_stack_get_item(ctx->jvm, legs);
                    if (item) {
                        if (java_call_static_item_get_id_from_item(ctx->jvm, item) == 312 /* Diamond Leggings */) {
                            trigger_alert_once(ctx, pa, displayName, plainName, dist, ALERT_DIAMOND_ARMOR, "has purchased", "Diamond Armor", 'b');
                        }
                        (*env)->DeleteLocalRef(env, (jobject)item);
                    }
                }
                if (bed_wars_enchants_setting.value && !isTeammate && get_enchant_count(ctx->jvm, legs) > 0) {
                    trigger_alert_once(ctx, pa, displayName, plainName, dist, ALERT_ENCHANT_PROT, "has purchased", "Protection", 'b');
                }
                (*env)->DeleteLocalRef(env, (jobject)legs);
            }
        }

        // 7. Invisible players inspection (matches OpenB4: invisible + ticksExisted >= 100 + team formatted name)
        if (bed_wars_invisible_players_setting.value) {
            if (java_get_entity_ticks_existed(ctx->jvm, p) >= 100 &&
                java_call_entity_player_is_invisible_to_player(ctx->jvm, p, ctx->player) &&
                str_contains(displayName, " ")) {
                trigger_alert_once(ctx, pa, displayName, plainName, dist, ALERT_INVIS, "is now", "Invisible", 'b');
            }
        }

        (*env)->DeleteLocalRef(env, (jobject)p);
    }

    (*env)->DeleteLocalRef(env, (jobject)players);
}

struct PktHook {
    char pad0[8];
    Jvm *jvm;               // +0x08 JVM handle
    void *ev;               // +0x10 packet object
    long long time;         // +0x18
    int seq;                // +0x20
    int verdict;            // +0x24
};

// Cached S02PacketChat field/method IDs to avoid per-packet reflection overhead
static jclass s_s02_cls = nullptr;
static jfieldID s_s02_fid_chat = nullptr;
static jmethodID s_comp_mid_unfmt = nullptr;
static bool s_s02_checked = false;

static void bed_wars_on_packet(PktHook *hook) {
    if (!hook || !hook->jvm || !hook->ev) return;
    Jvm *jvm = hook->jvm;
    JNIEnv *env = jvm->env;
    jobject pkt = (jobject)hook->ev;
    if (!pkt) return;

    jclass pktCls = (*env)->GetObjectClass(env, pkt);
    if (!pktCls) return;

    // Fast path: once we've seen S02PacketChat, skip all non-chat packets immediately
    if (s_s02_cls && !(*env)->IsInstanceOf(env, pkt, s_s02_cls)) {
        (*env)->DeleteLocalRef(env, pktCls);
        return;
    }

    jfieldID fid_chat = s_s02_fid_chat;
    if (!fid_chat) {
        fid_chat = (*env)->GetFieldID(env, pktCls, "chatComponent", "Lnet/minecraft/util/IChatComponent;");
        if (!fid_chat) {
            (*env)->ExceptionClear(env);
            fid_chat = (*env)->GetFieldID(env, pktCls, "field_148919_a", "Lnet/minecraft/util/IChatComponent;");
            if (!fid_chat) {
                (*env)->ExceptionClear(env);
                // Only check obfuscated "a" if signature matches IChatComponent (unique to S02PacketChat in 1.8.9)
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
    }

    if (fid_chat) {
        jobject comp = (*env)->GetObjectField(env, pkt, fid_chat);
        if (comp) {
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
            if (mid_unfmt) {
                jstring js = (jstring)(*env)->CallObjectMethod(env, comp, mid_unfmt);
                if (js) {
                    const char *s = (*env)->GetStringUTFChars(env, js, nullptr);
                    if (s) {
                        // Exact Hypixel BedWars match start lines (mirrors OpenB4 START_LINES)
                        if (str_contains(s, "Protect your bed") ||
                            str_contains(s, "Destroy the enemy bed") ||
                            str_contains(s, "Select an ultimate") ||
                            str_contains(s, "Collect Lucky Blocks") ||
                            str_contains(s, "Become a Soul Collector") ||
                            str_contains(s, "All generators are maxed!") ||
                            str_contains(s, "Every few seconds brings a new")) {
                            __atomic_store_n(&s_reset_pending, 1, __ATOMIC_SEQ_CST);
                            BedESP_OnMatchStart();
                            AutoWho_Request();
                        }
                        (*env)->ReleaseStringUTFChars(env, js, s);
                    }
                    (*env)->DeleteLocalRef(env, js);
                }
            }
            (*env)->DeleteLocalRef(env, comp);
        }
    }
    (*env)->DeleteLocalRef(env, pktCls);
}

struct ToggleHook { char pad0[8]; Ctx *ctx; void *ev; unsigned char on; };

static void bed_wars_on_toggle(ToggleHook *hook) {
    if (!hook || hook->ev != &bed_wars_module_descriptor) return;
    reset_alerts();
}

static void bed_wars_on_shutdown(ToggleHook *hook) {
    reset_alerts();
    if (s_s02_cls && hook && hook->ctx && hook->ctx->jvm) {
        JNIEnv *env = ((Jvm *)hook->ctx->jvm)->env;
        if (env && *env) (*env)->DeleteGlobalRef(env, s_s02_cls);
    }
    s_s02_cls = nullptr;
    s_s02_fid_chat = nullptr;
    s_s02_checked = false;
    s_comp_mid_unfmt = nullptr;
}

extern "C" Module bed_wars_module_descriptor = {
    "BedWars",                                  // name (+0x00)
    "BedWars threat item alerts & defense.",    // desc (+0x08)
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
        /* 0: on_tick */       {(Handler)bed_wars_on_tick, (void *)10000},
        /* 1 */                {nullptr, nullptr},
        /* 2: on_packet_in */  {(Handler)bed_wars_on_packet, (void *)10000},
        /* 3 */                {nullptr, nullptr},
        /* 4 */                {nullptr, nullptr},
        /* 5: on_toggle */     {(Handler)bed_wars_on_toggle, nullptr},
        /* 6..25 */            {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
                               {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
                               {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
                               {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
                               {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
        /* 26: on_shutdown */  {(Handler)bed_wars_on_shutdown, nullptr}
    },
    (void (*)(void *, void *))bed_wars_gui,     // gui_cb (+0x1f8)
    (void (*)(void *))bed_wars_register,        // register_settings (+0x200)
    nullptr                                     // aux (+0x208)
};
