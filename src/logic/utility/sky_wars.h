// SkyWars — SkyWars kill strength tracking and closest enemy tactical radar.
// Ported from OpenB4 SkyWarsModule.java.
// Category: Utility (4)
#pragma once
#include "starline/api.h"

#ifndef TOGGLE_SETTING_DEFINED
#define TOGGLE_SETTING_DEFINED
struct ToggleSetting {
    char padding_00[0x10];
    const char *label;
    unsigned char value;
    unsigned char saved;
    char padding_1a[6];
};

struct SliderSetting {
    char padding_00[0x10];
    const char *label;
    const char *format;
    float step;
    float scale;
    float min;
    float max;
    float value;
    float saved;
    char padding_38[8];
};
#endif

extern "C" SliderSetting sky_wars_closest_enemy_setting;
extern "C" ToggleSetting sky_wars_strength_indicator_setting;
extern "C" ToggleSetting sky_wars_time_warp_pearl_setting;
extern "C" ToggleSetting sky_wars_show_in_notifs_setting;
extern "C" ToggleSetting sky_wars_show_in_chat_setting;
extern "C" SliderSetting sky_wars_notif_duration_setting;

extern "C" void sky_wars_gui(void *gui, void *window);
extern "C" void sky_wars_register(void *module);
extern "C" bool SkyWars_HasStrength(const char *player_name);
