// BedWars — BedWars threat item detection, team defense, and alerts.
// Ported from OpenB4 BedWarsModule.java.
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

extern "C" SliderSetting bed_wars_alert_interval_setting;
extern "C" SliderSetting bed_wars_closest_enemy_setting;
extern "C" ToggleSetting bed_wars_ignore_teammates_setting;
extern "C" ToggleSetting bed_wars_send_party_chat_setting;
extern "C" ToggleSetting bed_wars_should_ping_setting;
extern "C" ToggleSetting bed_wars_show_in_notifs_setting;
extern "C" ToggleSetting bed_wars_show_in_chat_setting;
extern "C" SliderSetting bed_wars_notif_duration_setting;

extern "C" ToggleSetting bed_wars_bow_setting;
extern "C" ToggleSetting bed_wars_diamond_armor_setting;
extern "C" ToggleSetting bed_wars_dream_defender_setting;
extern "C" ToggleSetting bed_wars_ender_pearl_setting;
extern "C" ToggleSetting bed_wars_enchants_setting;
extern "C" ToggleSetting bed_wars_fireball_setting;
extern "C" ToggleSetting bed_wars_knockback_stick_setting;
extern "C" ToggleSetting bed_wars_magic_milk_setting;
extern "C" ToggleSetting bed_wars_obsidian_setting;
extern "C" ToggleSetting bed_wars_potions_setting;
extern "C" ToggleSetting bed_wars_invisible_players_setting;
extern "C" ToggleSetting bed_wars_water_bucket_setting;

extern "C" void bed_wars_gui(void *gui, void *window);
extern "C" void bed_wars_register(void *module);
