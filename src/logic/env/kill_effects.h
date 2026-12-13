// Kill Effects — Visual & audio effects on player kills (Lightning, Blood Burst, Soul Vortex, Frost Shatter).
// Category: Environment (5)
#pragma once
#include "starline/env_types.h"

extern "C" EnumSetting   kill_effects_mode_setting;
extern "C" ColorSetting  kill_effects_color_setting;
extern "C" EnumSetting   kill_effects_sound_setting;
extern "C" ToggleSetting kill_effects_only_mine_setting;
extern "C" SliderSetting kill_effects_range_setting;

extern "C" void kill_effects_gui(void *gui, void *window);
extern "C" void kill_effects_register(void *module);
extern "C" void kill_effects_status(char *out);
