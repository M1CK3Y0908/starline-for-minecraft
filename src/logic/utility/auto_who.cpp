// AutoWho — Automatically sends /who or analyzes player list on lobby/game join.
// Ported from OpenB4 AutoWhoModule.java.
// Category: Utility (4)
#include "starline/engine.h"
#include "starline/jids.h"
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

extern "C" Module auto_who_module_descriptor;

// ---- Settings Definitions ----
extern "C" ToggleSetting auto_who_artificial_setting = { {}, "Artificial", 0, 0, {} };
extern "C" ToggleSetting auto_who_hide_message_setting = { {}, "Hide message", 0, 0, {} };
extern "C" ToggleSetting auto_who_run_bedwars_in_game_setting = { {}, "Run BedWars in game", 0, 0, {} };

// ---- GUI and Registration ----
extern "C" void auto_who_gui(void *gui, void *window) {
    W_label(gui, window, "Main");
    W_bool(window, gui, &auto_who_artificial_setting);
    W_bool(window, gui, &auto_who_hide_message_setting);
    W_bool(window, gui, &auto_who_run_bedwars_in_game_setting);
}

extern "C" void auto_who_register(void *module) {
    R_bool(module, "artificial", &auto_who_artificial_setting);
    R_bool(module, "hide_message", &auto_who_hide_message_setting);
    R_bool(module, "run_bedwars_in_game", &auto_who_run_bedwars_in_game_setting);
}

// ---- Forward Declarations ----
FN(void *, java_get_entity_player_inventory, (void *jvm, void *entity_player));
FN(void *, java_get_inventory_player_main_inventory, (void *jvm, void *inventory_player));
FN(void *, java_call_item_stack_get_item, (void *jvm, void *item_stack));
FN(int, java_call_static_item_get_id_from_item, (void *jvm, void *item));
FN(void *, java_get_world_player_entities, (void *jvm, void *world));
FN(int, java_call_list_size, (void *jvm, void *list));
FN(void *, java_call_list_get, (void *jvm, void *list, int i));
FN(void *, java_call_entity_get_command_sender_name, (void *jvm, void *entity));
FN(void, jni_throw_format, (void *jvm, const char *fmt, ...));
FN(int, libc_snprintf, (char *buf, unsigned long long n, const char *fmt, ...));
FN(int, libc_strncmp, (const char *a, const char *b, unsigned long long n));

static bool s_has_run_in_lobby = false;
static bool s_requested = false;
static long long s_last_request_time = 0;

extern "C" void AutoWho_Request(void) {
    s_requested = true;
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

static void run_who(Ctx *ctx) {
    if (!ctx || !ctx->player || !ctx->jvm) return;
    Jvm *jvm = (Jvm *)ctx->jvm;

    if (!auto_who_artificial_setting.value) {
        send_chat_message(jvm, ctx->player, "/who");
        return;
    }

    // Artificial: build player list from entities in the world
    if (!ctx->world) return;
    void *players = java_get_world_player_entities(ctx->jvm, ctx->world);
    if (!players) return;
    int count = java_call_list_size(ctx->jvm, players);
    if (count <= 0) return;

    JNIEnv *env = jvm->env;
    char buffer[1024];
    int offset = libc_snprintf(buffer, sizeof(buffer),
        auto_who_hide_message_setting.value ? "ONLINE: " : "\xc2\xa7""b\xc2\xa7""lONLINE: \xc2\xa7""r");

    for (int i = 0; i < count; i++) {
        void *p = java_call_list_get(ctx->jvm, players, i);
        if (!p) continue;
        void *nameObj = java_call_entity_get_command_sender_name(ctx->jvm, p);
        if (!nameObj) continue;
        const char *nameStr = (*env)->GetStringUTFChars(env, (jstring)nameObj, nullptr);
        if (nameStr) {
            int written = libc_snprintf(buffer + offset, sizeof(buffer) - offset,
                (i == count - 1) ? "%s" : "%s, ", nameStr);
            if (written > 0 && offset + written < (int)sizeof(buffer)) {
                offset += written;
            }
            (*env)->ReleaseStringUTFChars(env, (jstring)nameObj, nameStr);
        }
    }

    if (!auto_who_hide_message_setting.value) {
        jni_throw_format(jvm, "%s", buffer);
    }
}

static void auto_who_on_tick(Hook *hook) {
    if (!hook || !hook->ctx) return;
    Ctx *ctx = hook->ctx;
    if (!ctx->jvm || !ctx->player || !ctx->in_game) return;

    if (s_requested) {
        s_requested = false;
        run_who(ctx);
        return;
    }

    void *inv = java_get_entity_player_inventory(ctx->jvm, ctx->player);
    if (!inv) return;
    void *arr = java_get_inventory_player_main_inventory(ctx->jvm, inv);
    if (!arr) return;

    JNIEnv *env = ((Jvm *)ctx->jvm)->env;
    jobject st = (*env)->GetObjectArrayElement(env, (jobjectArray)arr, 8);
    if (st) {
        void *item = java_call_item_stack_get_item(ctx->jvm, st);
        int itemId = item ? java_call_static_item_get_id_from_item(ctx->jvm, item) : 0;
        (*env)->DeleteLocalRef(env, st);

        if (itemId == 355 /* Bed */) {
            if (!s_has_run_in_lobby) {
                s_has_run_in_lobby = true;
                run_who(ctx);
            }
        } else {
            s_has_run_in_lobby = false;
        }
    } else {
        s_has_run_in_lobby = false;
    }
}

struct PktHook { char pad0[8]; Ctx *ctx; void *ev; unsigned char on; };

static void auto_who_on_packet(PktHook *hook) {
    if (!hook || !hook->ctx || !hook->ev) return;
    if (!auto_who_hide_message_setting.value) return;

    Jvm *jvm = (Jvm *)hook->ctx;
    JNIEnv *env = jvm->env;
    jobject pkt = (jobject)hook->ev;
    if (!pkt) return;

    jclass pktCls = (*env)->GetObjectClass(env, pkt);
    if (!pktCls) return;

    // Check if packet is S02PacketChat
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
                        if (libc_strncmp(s, "ONLINE: ", 8) == 0) {
                            // Suppress message
                            hook->on = 0; // drop/cancel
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

static void auto_who_on_toggle(ToggleHook *hook) {
    if (!hook || hook->ev != &auto_who_module_descriptor) return;
    s_has_run_in_lobby = false;
    s_requested = false;
}

extern "C" Module auto_who_module_descriptor = {
    "AutoWho",                                  // name (+0x00)
    "Auto sends /who or analyzes player list.", // desc (+0x08)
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
        /* 0: on_tick */       {(Handler)auto_who_on_tick, (void *)10000},
        /* 1 */                {nullptr, nullptr},
        /* 2: on_packet_in */  {(Handler)auto_who_on_packet, (void *)10000},
        /* 3 */                {nullptr, nullptr},
        /* 4 */                {nullptr, nullptr},
        /* 5: on_toggle */     {(Handler)auto_who_on_toggle, nullptr},
        /* 6..26 */            {nullptr, nullptr}
    },
    (void (*)(void *, void *))auto_who_gui,     // gui_cb (+0x1f8)
    (void (*)(void *))auto_who_register,        // register_settings (+0x200)
    nullptr                                     // aux (+0x208)
};
