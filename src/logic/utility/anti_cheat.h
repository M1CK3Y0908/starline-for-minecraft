// AntiCheat — Detects cheaters on the server.
// category: utility   descriptor: anti_cheat_module_descriptor
// Ported from OpenB4 AntiCheatModule.java
#pragma once
#include "starline/api.h"

// ---- Setting Structures ----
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

// ---- Settings Declarations ----
extern "C" SliderSetting anti_cheat_flag_interval_setting;
extern "C" ToggleSetting anti_cheat_add_enemy_setting;
extern "C" ToggleSetting anti_cheat_auto_report_setting;
extern "C" ToggleSetting anti_cheat_disable_outside_minigames_setting;
extern "C" ToggleSetting anti_cheat_hide_chat_alerts_setting;
extern "C" ToggleSetting anti_cheat_show_in_notifs_setting;
extern "C" ToggleSetting anti_cheat_show_in_chat_setting;
extern "C" SliderSetting anti_cheat_notif_duration_setting;
extern "C" ToggleSetting anti_cheat_ignore_teammates_setting;
extern "C" ToggleSetting anti_cheat_whitelist_friends_setting;
extern "C" ToggleSetting anti_cheat_send_party_chat_setting;
extern "C" ToggleSetting anti_cheat_should_ping_setting;

extern "C" ToggleSetting anti_cheat_aim_assist_setting;
extern "C" ToggleSetting anti_cheat_auto_clicker_setting;
extern "C" ToggleSetting anti_cheat_auto_block_setting;
extern "C" ToggleSetting anti_cheat_blink_setting;
extern "C" ToggleSetting anti_cheat_fast_mine_setting;
extern "C" ToggleSetting anti_cheat_legit_scaffold_setting;
extern "C" ToggleSetting anti_cheat_no_fall_setting;
extern "C" ToggleSetting anti_cheat_no_slow_setting;
extern "C" ToggleSetting anti_cheat_nuker_setting;
extern "C" ToggleSetting anti_cheat_bed_nuker_setting;
extern "C" ToggleSetting anti_cheat_protocol_setting;
extern "C" ToggleSetting anti_cheat_scaffold_setting;

// GUI & Registration functions
extern "C" void anti_cheat_gui(void *gui, void *window);
extern "C" void anti_cheat_register(void *module);
