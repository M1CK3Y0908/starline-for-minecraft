// Chams — Merged into Player ESP (hidden from category list; settings registered by player_esp_register).
#pragma once
#include "starline/api.h"

extern "C" void chams_gui(void *gui, void *window) {
    (void)gui; (void)window;
}

extern "C" void chams_register(void *module) {
    (void)module;
}
