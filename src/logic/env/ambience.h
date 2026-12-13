// Ambience — Customizes client world time and weather using WorldEnvOverride.
// Category: Environment (5)
#pragma once
#include "starline/env_types.h"

extern "C" ToggleSetting ambience_override_time_setting;
extern "C" EnumSetting   ambience_time_mode_setting;
extern "C" SliderSetting ambience_time_setting;
extern "C" SliderSetting ambience_cycle_speed_setting;
extern "C" ToggleSetting ambience_block_time_setting;
extern "C" EnumSetting   ambience_weather_setting;
extern "C" SliderSetting ambience_rain_strength_setting;
extern "C" SliderSetting ambience_thunder_strength_setting;
extern "C" ToggleSetting ambience_block_weather_setting;

extern "C" void ambience_gui(void *gui, void *window);
extern "C" void ambience_register(void *module);
extern "C" void ambience_status(char *out);
