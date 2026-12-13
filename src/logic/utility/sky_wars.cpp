// SkyWars — SkyWars kill strength tracking and closest enemy tactical radar.
// Ported from OpenB4 SkyWarsModule.java.
// Category: Utility (4)
#include "starline/engine.h"
#include "starline/jids.h"
#include "sky_wars.h"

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

extern "C" Module sky_wars_module_descriptor;

// ---- Settings Definitions ----
extern "C" SliderSetting sky_wars_closest_enemy_setting = {
    {}, "Closest enemy", "%.0f", 1.0f, 1.0f, 0.0f, 10.0f, 3.0f, 3.0f, {}
};
extern "C" ToggleSetting sky_wars_strength_indicator_setting = { {}, "Strength indicator", 1, 1, {} };
extern "C" ToggleSetting sky_wars_time_warp_pearl_setting = { {}, "Time warp pearl", 1, 1, {} };
extern "C" ToggleSetting sky_wars_show_in_notifs_setting = { {}, "Show in notifications", 1, 1, {} };
extern "C" ToggleSetting sky_wars_show_in_chat_setting = { {}, "Show in chat", 1, 1, {} };
extern "C" SliderSetting sky_wars_notif_duration_setting = {
    {}, "Notification duration", "%.1fs", 0.5f, 1.0f, 1.0f, 15.0f, 5.0f, 5.0f, {}
};

// ---- GUI and Registration ----
extern "C" void sky_wars_gui(void *gui, void *window) {
    W_label(gui, window, "Main");
    W_slider(window, gui, &sky_wars_closest_enemy_setting);
    W_bool(window, gui, &sky_wars_strength_indicator_setting);
    W_bool(window, gui, &sky_wars_time_warp_pearl_setting);
    W_bool(window, gui, &sky_wars_show_in_notifs_setting);
    W_bool(window, gui, &sky_wars_show_in_chat_setting);
    W_slider(window, gui, &sky_wars_notif_duration_setting);
}

extern "C" void sky_wars_register(void *module) {
    R_num(module, "closest_enemy", &sky_wars_closest_enemy_setting);
    R_bool(module, "strength_indicator", &sky_wars_strength_indicator_setting);
    R_bool(module, "time_warp_pearl", &sky_wars_time_warp_pearl_setting);
    R_bool(module, "show_in_notifications", &sky_wars_show_in_notifs_setting);
    R_bool(module, "show_in_chat", &sky_wars_show_in_chat_setting);
    R_num(module, "notification_duration", &sky_wars_notif_duration_setting);
}

// ---- Forward Declarations ----
struct Vec3d { double x, y, z; };

FN(void *, java_get_world_player_entities, (void *jvm, void *world));
FN(int, java_call_list_size, (void *jvm, void *list));
FN(void *, java_call_list_get, (void *jvm, void *list, int i));
FN(Vec3d, java_get_entity_pos_x, (void *jvm, void *entity));
FN(void *, java_call_entity_get_command_sender_name, (void *jvm, void *entity));
FN(void, jni_throw_format, (void *jvm, const char *fmt, ...));
extern "C" bool StreamProof_IsActive(void);
FN(long long, libc_time64, (void *t));
FN(double, libc_sqrt, (double x));
FN(size_t, libc_strlen, (const char *str));
FN(int, libc_strcmp, (const char *a, const char *b));
FN(int, libc_strncmp, (const char *a, const char *b, unsigned long long n));
FN(int, libc_snprintf, (char *buf, unsigned long long n, const char *fmt, ...));
extern "C" void Starline_PushNotification(int kind, const char *tag, const char *text, float duration_sec);

// Strength tracking table
#define MAX_STRENGTH_PLAYERS 32
struct StrengthRecord {
    char name[32];
    long long expireTime;
    bool active;
};

static StrengthRecord s_strength_table[MAX_STRENGTH_PLAYERS];

extern "C" bool SkyWars_HasStrength(const char *player_name) {
    if (!sky_wars_module_descriptor.enabled || !sky_wars_strength_indicator_setting.value) return false;
    if (!player_name || !player_name[0]) return false;
    long long now = libc_time64(nullptr);
    for (int i = 0; i < MAX_STRENGTH_PLAYERS; i++) {
        if (s_strength_table[i].active) {
            if (s_strength_table[i].expireTime <= now) {
                s_strength_table[i].active = false;
                continue;
            }
            if (libc_strcmp(s_strength_table[i].name, player_name) == 0) {
                return true;
            }
        }
    }
    return false;
}

static void add_strength(const char *player_name, int duration_sec) {
    long long now = libc_time64(nullptr);
    int slot = -1;
    for (int i = 0; i < MAX_STRENGTH_PLAYERS; i++) {
        if (s_strength_table[i].active && libc_strcmp(s_strength_table[i].name, player_name) == 0) {
            slot = i;
            break;
        } else if (!s_strength_table[i].active && slot == -1) {
            slot = i;
        }
    }
    if (slot != -1) {
        int k = 0;
        for (; player_name[k] && k < 31; k++) s_strength_table[slot].name[k] = player_name[k];
        s_strength_table[slot].name[k] = 0;
        s_strength_table[slot].expireTime = now + duration_sec;
        s_strength_table[slot].active = true;
    }
}

static void sky_wars_on_tick(Hook *hook) {
    if (!hook || !hook->ctx) return;
    Ctx *ctx = hook->ctx;
    if (!ctx->jvm || !ctx->player || !ctx->in_game || !ctx->world) return;

    // Clean up expired strength records
    long long now = libc_time64(nullptr);
    for (int i = 0; i < MAX_STRENGTH_PLAYERS; i++) {
        if (s_strength_table[i].active && s_strength_table[i].expireTime <= now) {
            s_strength_table[i].active = false;
        }
    }
}

struct PktHook { char pad0[8]; Ctx *ctx; void *ev; unsigned char on; };

static void sky_wars_on_packet(PktHook *hook) {
    if (!hook || !hook->ctx || !hook->ev) return;
    Jvm *jvm = (Jvm *)hook->ctx;
    JNIEnv *env = jvm->env;
    jobject pkt = (jobject)hook->ev;
    if (!pkt) return;

    jclass pktCls = (*env)->GetObjectClass(env, pkt);
    if (!pktCls) return;

    jfieldID fid_chat = (*env)->GetFieldID(env, pktCls, "chatComponent", "Lnet/minecraft/util/IChatComponent;");
    if (!fid_chat) {
        (*env)->ExceptionClear(env);
        fid_chat = (*env)->GetFieldID(env, pktCls, "field_148919_a", "Lnet/minecraft/util/IChatComponent;");
        if (!fid_chat) {
            (*env)->ExceptionClear(env);
            fid_chat = (*env)->GetFieldID(env, pktCls, "a", "Lnet/minecraft/util/IChatComponent;");
            if (!fid_chat) (*env)->ExceptionClear(env);
        }
    }

    if (fid_chat) {
        jobject comp = (*env)->GetObjectField(env, pkt, fid_chat);
        if (comp) {
            jclass compCls = (*env)->GetObjectClass(env, comp);
            jmethodID mid_unfmt = (*env)->GetMethodID(env, compCls, "getUnformattedText", "()Ljava/lang/String;");
            if (!mid_unfmt) {
                (*env)->ExceptionClear(env);
                mid_unfmt = (*env)->GetMethodID(env, compCls, "func_150260_c", "()Ljava/lang/String;");
                if (!mid_unfmt) {
                    (*env)->ExceptionClear(env);
                    mid_unfmt = (*env)->GetMethodID(env, compCls, "c", "()Ljava/lang/String;");
                    if (!mid_unfmt) (*env)->ExceptionClear(env);
                }
            }
            if (mid_unfmt) {
                jstring js = (jstring)(*env)->CallObjectMethod(env, comp, mid_unfmt);
                if (js) {
                    const char *s = (*env)->GetStringUTFChars(env, js, nullptr);
                    if (s) {
                        size_t len = libc_strlen(s);
                        // Check if ends with '.' (Hypixel kill message format)
                        if (len > 5 && s[len - 1] == '.') {
                            // Find " by "
                            const char *byPos = nullptr;
                            for (size_t i = 0; i + 4 < len; i++) {
                                if (s[i] == ' ' && s[i+1] == 'b' && s[i+2] == 'y' && s[i+3] == ' ') {
                                    byPos = s + i + 4;
                                }
                            }
                            if (byPos) {
                                char killer[32] = {0};
                                size_t k = 0;
                                while (*byPos && *byPos != ' ' && *byPos != '.' && k < 31) {
                                    killer[k++] = *byPos++;
                                }
                                killer[k] = 0;

                                if (k > 0 && sky_wars_strength_indicator_setting.value) {
                                    bool sp_active = StreamProof_IsActive();
                                    add_strength(killer, 5 /* 5 seconds strength in SkyWars */);
                                    if (sky_wars_show_in_chat_setting.value && !sp_active) {
                                        jni_throw_format(jvm, "\xc2\xa7""7[\xc2\xa7""bSkyWars\xc2\xa7""7] \xc2\xa7""c%s \xc2\xa7""ehas Strength! (5s)", killer);
                                    }
                                    if (sky_wars_show_in_notifs_setting.value || (sp_active && sky_wars_show_in_chat_setting.value)) {
                                        char nbuf[128];
                                        libc_snprintf(nbuf, sizeof(nbuf), "%s has Strength! (5s)", killer);
                                        Starline_PushNotification(7 /* STARLINE_NOTE_SKYWARS */, "SKYWARS", nbuf, sky_wars_notif_duration_setting.value);
                                    }
                                }
                            }
                        }
                        (*env)->ReleaseStringUTFChars(env, js, s);
                    }
                    (*env)->DeleteLocalRef(env, js);
                }
            }
            (*env)->DeleteLocalRef(env, compCls);
            (*env)->DeleteLocalRef(env, comp);
        }
    }
    (*env)->DeleteLocalRef(env, pktCls);
}

struct ToggleHook { char pad0[8]; Ctx *ctx; void *ev; unsigned char on; };

static void sky_wars_on_toggle(ToggleHook *hook) {
    if (!hook || hook->ev != &sky_wars_module_descriptor) return;
    for (int i = 0; i < MAX_STRENGTH_PLAYERS; i++) {
        s_strength_table[i].active = false;
    }
}

extern "C" Module sky_wars_module_descriptor = {
    "SkyWars",                                  // name (+0x00)
    "SkyWars kill strength radar & tracking.",  // desc (+0x08)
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
        /* 0: on_tick */       {(Handler)sky_wars_on_tick, (void *)10000},
        /* 1 */                {nullptr, nullptr},
        /* 2: on_packet_in */  {(Handler)sky_wars_on_packet, (void *)10000},
        /* 3 */                {nullptr, nullptr},
        /* 4 */                {nullptr, nullptr},
        /* 5: on_toggle */     {(Handler)sky_wars_on_toggle, nullptr},
        /* 6..26 */            {nullptr, nullptr}
    },
    (void (*)(void *, void *))sky_wars_gui,     // gui_cb (+0x1f8)
    (void (*)(void *))sky_wars_register,        // register_settings (+0x200)
    nullptr                                     // aux (+0x208)
};
