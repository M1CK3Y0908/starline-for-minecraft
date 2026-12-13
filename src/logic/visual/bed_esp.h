// Bed ESP — Highlights beds, beams, and covering defense blocks through walls.
// Ported from OpenB4 BedESPModule.java into Starline's native Visual category (2).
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

#ifndef COLOR_SETTING_DEFINED
#define COLOR_SETTING_DEFINED
struct ColorSetting {
    const char *label;
    float r, g, b;
    float saved_r, saved_g, saved_b;
};
#endif

extern "C" SliderSetting bed_esp_range_setting;
extern "C" SliderSetting bed_esp_rate_setting;
extern "C" ToggleSetting bed_esp_draw_beam_setting;
extern "C" ToggleSetting bed_esp_only_first_bed_setting;
extern "C" ToggleSetting bed_esp_optimize_bedwars_setting;
extern "C" ToggleSetting bed_esp_render_full_block_setting;
extern "C" ToggleSetting bed_esp_whitelist_own_bed_setting;
extern "C" SliderSetting bed_esp_covering_blocks_setting;
extern "C" ToggleSetting bed_esp_show_tools_only_setting;
extern "C" ToggleSetting bed_esp_show_whitelisted_covering_setting;
extern "C" ColorSetting  bed_esp_bed_color_setting;
extern "C" ColorSetting  bed_esp_own_bed_color_setting;
extern "C" ColorSetting  bed_esp_beam_color_setting;

extern "C" void bed_esp_gui(void *gui, void *window);
extern "C" void bed_esp_register(void *module);
extern "C" void BedESP_OnMatchStart(void);
extern "C" bool BedESP_IsOwnBed(int x, int y, int z);
