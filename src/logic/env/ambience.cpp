// Ambience — Client-side world time & weather controller built on WorldEnvOverride.
// Category: Environment (5)
#include "starline/engine.h"
#include "starline/world_hooks.h"
#include "ambience.h"

extern "C" EnvModule ambience_module_descriptor;

FN(int, libc_snprintf, (char *buf, unsigned long long n, const char *fmt, ...));

// ---- Enum Labels ----
static const char *const kAmbTimeModes[2] = { "Custom", "Cycle" };
static const char *const kAmbWeatherModes[5] = { "Vanilla", "Clear", "Rain", "Thunder", "Custom" };

// ---- Settings ----
extern "C" ToggleSetting ambience_override_time_setting = { {}, "Override time", 1, 1, {} };
extern "C" EnumSetting   ambience_time_mode_setting = {
    {}, "Time mode", 2, 0, kAmbTimeModes, 0, 0, 0, {}
};
extern "C" SliderSetting ambience_time_setting = {
    {}, "Time", "%.0f", 250.0f, 1.0f, 0.0f, 24000.0f, 18000.0f, 18000.0f, {}
};
extern "C" SliderSetting ambience_cycle_speed_setting = {
    {}, "Cycle speed", "%.0f/t", 5.0f, 1.0f, 5.0f, 300.0f, 40.0f, 40.0f, {}
};
extern "C" ToggleSetting ambience_block_time_setting = { {}, "Block server time", 1, 1, {} };

extern "C" EnumSetting   ambience_weather_setting = {
    {}, "Weather", 5, 0, kAmbWeatherModes, 1, 1, 0, {}
};
extern "C" SliderSetting ambience_rain_strength_setting = {
    {}, "Rain strength", "%.2f", 0.05f, 1.0f, 0.0f, 1.0f, 0.6f, 0.6f, {}
};
extern "C" SliderSetting ambience_thunder_strength_setting = {
    {}, "Thunder strength", "%.2f", 0.05f, 1.0f, 0.0f, 1.0f, 0.0f, 0.0f, {}
};
extern "C" ToggleSetting ambience_block_weather_setting = { {}, "Block server weather", 1, 1, {} };

// ---- Runtime State ----
static double s_cycle_time = 18000.0;

// ---- GUI & Registration ----
extern "C" void ambience_gui(void *gui, void *window) {
    W_label(gui, window, "Time");
    W_bool(window, gui, &ambience_override_time_setting);
    if (ambience_override_time_setting.value == 1) {
        W_enumw(window, gui, &ambience_time_mode_setting);
        if (ambience_time_mode_setting.value == 0) {
            W_slider(window, gui, &ambience_time_setting);
        } else {
            W_slider(window, gui, &ambience_cycle_speed_setting);
        }
        W_bool(window, gui, &ambience_block_time_setting);
    }

    W_label(gui, window, "Weather");
    W_enumw(window, gui, &ambience_weather_setting);
    if (ambience_weather_setting.value == 4) {
        W_slider(window, gui, &ambience_rain_strength_setting);
        W_slider(window, gui, &ambience_thunder_strength_setting);
    }
    if (ambience_weather_setting.value != 0) {
        W_bool(window, gui, &ambience_block_weather_setting);
    }
}

extern "C" void ambience_register(void *module) {
    R_bool(module, "override_time", &ambience_override_time_setting);
    R_enum(module, "time_mode", &ambience_time_mode_setting);
    R_num(module, "time", &ambience_time_setting);
    R_num(module, "cycle_speed", &ambience_cycle_speed_setting);
    R_bool(module, "block_server_time", &ambience_block_time_setting);
    R_enum(module, "weather", &ambience_weather_setting);
    R_num(module, "rain_strength", &ambience_rain_strength_setting);
    R_num(module, "thunder_strength", &ambience_thunder_strength_setting);
    R_bool(module, "block_server_weather", &ambience_block_weather_setting);
}

extern "C" void ambience_status(char *out) {
    if (!out) return;
    if (ambience_override_time_setting.value == 1) {
        if (ambience_time_mode_setting.value == 1) {
            libc_snprintf(out, 0x20, "Cycle");
            return;
        }
        int t = (int)ambience_time_setting.value;
        if (t < 4500)       libc_snprintf(out, 0x20, "Day");
        else if (t < 9000)  libc_snprintf(out, 0x20, "Noon");
        else if (t < 14000) libc_snprintf(out, 0x20, "Sunset");
        else if (t < 22000) libc_snprintf(out, 0x20, "Night");
        else                libc_snprintf(out, 0x20, "Dawn");
        return;
    }
    unsigned w = ambience_weather_setting.value;
    if (w < 5) libc_snprintf(out, 0x20, "%s", kAmbWeatherModes[w]);
    else out[0] = 0;
}

static void sync_ambience_override(bool enabled, bool advance_cycle) {
    WorldEnvOverride *ov = world_env_get_override();
    if (!ov) return;

    if (!enabled) {
        ov->time_enabled = 0;
        ov->block_time_packets = 0;
        ov->weather_enabled = 0;
        ov->block_weather_packets = 0;
        ov->weather_mode = WORLD_WEATHER_VANILLA;
        return;
    }

    if (ambience_override_time_setting.value == 1) {
        ov->time_enabled = 1;
        ov->block_time_packets = ambience_block_time_setting.value ? 1 : 0;
        if (ambience_time_mode_setting.value == 1) {
            if (advance_cycle) {
                s_cycle_time += (double)ambience_cycle_speed_setting.value;
                while (s_cycle_time >= 24000.0) s_cycle_time -= 24000.0;
                if (s_cycle_time < 0.0) s_cycle_time = 0.0;
            }
            ov->custom_time = (long long)s_cycle_time;
        } else {
            ov->custom_time = (long long)ambience_time_setting.value;
        }
    } else {
        ov->time_enabled = 0;
        ov->block_time_packets = 0;
    }

    unsigned w = ambience_weather_setting.value;
    if (w > 4) w = 0;
    if (w != WORLD_WEATHER_VANILLA) {
        ov->weather_enabled = 1;
        ov->weather_mode = (int)w;
        ov->rain_strength = ambience_rain_strength_setting.value;
        ov->thunder_strength = ambience_thunder_strength_setting.value;
        ov->block_weather_packets = ambience_block_weather_setting.value ? 1 : 0;
    } else {
        ov->weather_enabled = 0;
        ov->weather_mode = WORLD_WEATHER_VANILLA;
        ov->block_weather_packets = 0;
    }
}

static void ambience_on_tick(EnvTickEvt *hook) {
    if (!hook || !hook->ctx) return;
    sync_ambience_override(true, true);
}

static void ambience_on_toggle(EnvToggleEvt *hook) {
    if (!hook || hook->ev != &ambience_module_descriptor) return;
    if (hook->on) {
        s_cycle_time = (double)ambience_time_setting.value;
        sync_ambience_override(true, false);
    } else {
        sync_ambience_override(false, false);
        if (hook->ctx && hook->ctx->jvm && hook->ctx->world) {
            world_hooks_dispatch_post_tick(hook->ctx);
        }
    }
}

static void ambience_on_shutdown(EnvToggleEvt *hook) {
    sync_ambience_override(false, false);
    if (hook && hook->ctx && hook->ctx->jvm && hook->ctx->world) {
        world_hooks_dispatch_post_tick(hook->ctx);
    }
}

extern "C" EnvModule ambience_module_descriptor = {
    "Ambience",                                  // name
    "Customize world time and weather.",         // desc
    5,                                           // category = 5 (Environment)
    0,                                           // enabled
    {0, 0, 0},
    0,                                           // flags (toggleable, bindable, overlay + hide, per-profile)
    0,                                           // bind
    0,                                           // hold
    {0},
    {0},
    0.0f,
    {0},
    0,
    {0},
    {
        /* 0: on_tick */       {(EnvHandler)ambience_on_tick, (void *)10000},
        /* 1..4 */             {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
        /* 5: on_toggle */     {(EnvHandler)ambience_on_toggle, nullptr},
        /* 6..25 */            {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
                               {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
                               {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
                               {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
                               {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
        /* 26: on_shutdown */  {(EnvHandler)ambience_on_shutdown, nullptr}
    },
    (void (*)(void *, void *))ambience_gui,
    (void (*)(void *))ambience_register,
    (void (*)(void *))ambience_status
};
