// Name Tags legacy stub — Nametags, Armor, and Held Item are now unified inside Player ESP
// (src/logic/visual/player_esp.cpp). Kept as clean no-op callbacks so legacy descriptors stay inert.
#include "starline/engine.h"
#include "starline/jids.h"

struct EvHook { char padding_00[8]; Ctx *ctx; void *ev; unsigned char on; };
struct RenderEvt { char padding_00[8]; };

extern "C" char name_tags_module_descriptor[];
extern "C" void *name_tags_cached_ref;
FN(void, entity_list_for_render, (void *jvm));

extern "C" void name_tags_disable(EvHook *hook) {
    if (!hook || !hook->ctx) return;
    entity_list_for_render(hook->ctx->jvm);
    if (name_tags_cached_ref) {
        JNIEnv *env = ((Jvm *)hook->ctx->jvm)->env;
        (*env)->DeleteGlobalRef(env, (jobject)name_tags_cached_ref);
        name_tags_cached_ref = nullptr;
    }
}

extern "C" void name_tags_tick(Hook *hook) {
    (void)hook;
}

extern "C" void name_tags_render(RenderEvt *h) {
    (void)h;
}
