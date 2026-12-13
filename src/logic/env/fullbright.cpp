// Fullbright — Gamma-based zero-flicker full brightness with smooth easing & vanilla restore.
// Category: Environment (5)
#include "starline/engine.h"
#include "starline/world_hooks.h"
#include "fullbright.h"

extern "C" EnvModule fullbright_module_descriptor;

FN(int, libc_snprintf, (char *buf, unsigned long long n, const char *fmt, ...));

// ---- Settings ----
extern "C" SliderSetting fullbright_brightness_setting = {
    {}, "Brightness", "%.1f", 0.5f, 1.0f, 1.0f, 15.0f, 10.0f, 10.0f, {}
};
extern "C" ToggleSetting fullbright_smooth_setting = { {}, "Smooth transition", 1, 1, {} };

static float s_cur_gamma = 1.0f;
static bool  s_gamma_inited = false;

// ---- GUI & Registration ----
extern "C" void fullbright_gui(void *gui, void *window) {
    W_label(gui, window, "Main");
    W_slider(window, gui, &fullbright_brightness_setting);
    W_bool(window, gui, &fullbright_smooth_setting);
}

extern "C" void fullbright_register(void *module) {
    R_num(module, "brightness", &fullbright_brightness_setting);
    R_bool(module, "smooth_transition", &fullbright_smooth_setting);
}

extern "C" void fullbright_status(char *out) {
    if (!out) return;
    libc_snprintf(out, 0x20, "%.1f", (double)fullbright_brightness_setting.value);
}

static void fullbright_on_tick(EnvTickEvt *hook) {
    if (!hook || !hook->ctx) return;
    WorldEnvOverride *ov = world_env_get_override();
    if (!ov) return;

    float target = fullbright_brightness_setting.value;
    if (!s_gamma_inited) {
        s_gamma_inited = true;
        if (hook->ctx->jvm && hook->ctx->minecraft) {
            s_cur_gamma = world_env_get_gamma((Jvm *)hook->ctx->jvm, hook->ctx->minecraft);
        } else {
            s_cur_gamma = 1.0f;
        }
    }

    if (fullbright_smooth_setting.value == 1) {
        s_cur_gamma += (target - s_cur_gamma) * 0.25f;
        float diff = target - s_cur_gamma;
        if (diff > -0.05f && diff < 0.05f) s_cur_gamma = target;
    } else {
        s_cur_gamma = target;
    }

    ov->gamma_enabled = 1;
    ov->custom_gamma = s_cur_gamma;
}

static void fullbright_on_toggle(EnvToggleEvt *hook) {
    if (!hook || hook->ev != &fullbright_module_descriptor) return;
    WorldEnvOverride *ov = world_env_get_override();
    if (!ov) return;

    if (hook->on) {
        s_gamma_inited = false;
        if (hook->ctx && hook->ctx->jvm && hook->ctx->minecraft) {
            s_cur_gamma = world_env_get_gamma((Jvm *)hook->ctx->jvm, hook->ctx->minecraft);
            s_gamma_inited = true;
        }
        ov->gamma_enabled = 1;
        ov->custom_gamma = (fullbright_smooth_setting.value == 1) ? s_cur_gamma : fullbright_brightness_setting.value;
    } else {
        ov->gamma_enabled = 0;
        s_gamma_inited = false;
        if (hook->ctx && hook->ctx->jvm && hook->ctx->minecraft) {
            world_hooks_dispatch_post_tick(hook->ctx);
        }
    }
}

static void fullbright_on_shutdown(EnvToggleEvt *hook) {
    WorldEnvOverride *ov = world_env_get_override();
    if (ov) ov->gamma_enabled = 0;
    s_gamma_inited = false;
    if (hook && hook->ctx && hook->ctx->jvm && hook->ctx->minecraft) {
        world_hooks_dispatch_post_tick(hook->ctx);
    }
}

extern "C" EnvModule fullbright_module_descriptor = {
    "Fullbright",
    "Increases world brightness without potions.",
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
        /* 0: on_tick */       {(EnvHandler)fullbright_on_tick, (void *)10000},
        /* 1..4 */             {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
        /* 5: on_toggle */     {(EnvHandler)fullbright_on_toggle, nullptr},
        /* 6..25 */            {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
                               {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
                               {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
                               {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
                               {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
        /* 26: on_shutdown */  {(EnvHandler)fullbright_on_shutdown, nullptr}
    },
    (void (*)(void *, void *))fullbright_gui,
    (void (*)(void *))fullbright_register,
    (void (*)(void *))fullbright_status
};
