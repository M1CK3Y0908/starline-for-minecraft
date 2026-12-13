// Stasis — Freezes the local player's motion for a configurable pulse.
// category: utility   descriptor: 0x2eba10   settings block: 0x2ebc08
// functions: gui timer_gui, register timer_register, status timer_status
// implementation: src/logic/utility/timer.cpp
#pragma once
#include "starline/api.h"

S(str_main_in_timer); // "Main"
S(str_pulse_in_stasis); // "Pulse"
S(str_stasis_pulse); // "pulse"
S(fmt_stasis_ticks); // "%.0f ticks"

D(timer_speed_setting);                     // reused setting storage for "pulse"
extern "C" float timer_speed_value; // pulse duration in ticks

extern "C" void timer_gui(void *gui, void *window) {
    W_label(gui, window, str_main_in_timer);
    W_slider(window, gui, timer_speed_setting);
}

extern "C" void timer_register(void *module) {
    R_num(module, str_stasis_pulse, timer_speed_setting);
}

extern "C" void timer_status(void *self) {
    log_fmt(self, 0x20, fmt_stasis_ticks, (double)timer_speed_value);

}
