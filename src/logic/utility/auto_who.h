// AutoWho — Automatically sends /who or analyzes player list on lobby/game join.
// Ported from OpenB4 AutoWhoModule.java.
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
#endif

extern "C" ToggleSetting auto_who_artificial_setting;
extern "C" ToggleSetting auto_who_hide_message_setting;
extern "C" ToggleSetting auto_who_run_bedwars_in_game_setting;

extern "C" void auto_who_gui(void *gui, void *window);
extern "C" void auto_who_register(void *module);
extern "C" void AutoWho_Request(void);
