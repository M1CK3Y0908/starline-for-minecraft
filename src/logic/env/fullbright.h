// Fullbright — Increases world brightness without night-vision potions.
// Category: Environment (5)
#pragma once
#include "starline/env_types.h"

extern "C" SliderSetting fullbright_brightness_setting;
extern "C" ToggleSetting fullbright_smooth_setting;

extern "C" void fullbright_gui(void *gui, void *window);
extern "C" void fullbright_register(void *module);
extern "C" void fullbright_status(char *out);
