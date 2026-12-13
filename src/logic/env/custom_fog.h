// Custom Fog — Atmospheric custom-colored fog + real-time flowing 3D wind-swept fluid mist.
// Category: Environment (5)
#pragma once
#include "starline/env_types.h"

extern "C" ColorSetting  custom_fog_color_setting;
extern "C" ToggleSetting custom_fog_haze_setting;
extern "C" ToggleSetting custom_fog_flowing_setting;
extern "C" SliderSetting custom_fog_density_setting;
extern "C" SliderSetting custom_fog_wind_speed_setting;
extern "C" SliderSetting custom_fog_wind_angle_setting;
extern "C" SliderSetting custom_fog_turbulence_setting;
extern "C" SliderSetting custom_fog_range_setting;
extern "C" SliderSetting custom_fog_height_offset_setting;

extern "C" void custom_fog_gui(void *gui, void *window);
extern "C" void custom_fog_register(void *module);
extern "C" void custom_fog_status(char *out);
