// GUI — Graphical interface for the cheat.
// category: visual   descriptor: 0x2eb740   settings block: 0x2eb938
// functions: gui gui_gui, register gui_register
// implementation: src/logic/visual/gui.cpp
#pragma once
#include "starline/api.h"

S(str_main_in_gui); // "Main"
S(str_layout); // "Layout"
S(str_scale_in_gui); // "scale"
S(str_accent_color_in_gui); // "accent_color"
S(str_allow_input); // "allow_input"
S(str_compact_in_gui); // "compact"
S(str_wide_in_gui); // "wide"

D(gui_accent_color_setting); // setting key "accent_color"
D(gui_accent_mode_setting); // setting enum "accent_mode"
D(gui_accent_color2_setting); // setting key "accent_color_2"
D(gui_accent_color3_enable_setting); // setting bool "accent_use_color_3"
D(gui_accent_color3_setting); // setting key "accent_color_3"
D(gui_accent_speed_setting); // setting num "accent_speed"
D(gui_scale_setting); // setting enum "scale"
D(gui_allow_input_setting); // setting bool "allow_input"
D(gui_compact_setting); // setting bool "compact"
D(gui_wide_setting); // setting bool "wide"
D(stream_proof_enabled_setting); // setting bool "stream_proof"
D(stream_proof_mute_audio_setting); // setting bool "stream_proof_mute_audio"
D(stream_proof_borderless_setting); // setting bool "stream_proof_borderless"

extern "C" void gui_gui(void *gui, void *window) {
    W_label(gui, window, str_main_in_gui);
    W_enumw(window, gui, gui_scale_setting);
    W_enumw(window, gui, gui_accent_mode_setting);
    W_color(window, gui, gui_accent_color_setting);
    if (*(const unsigned *)(gui_accent_mode_setting + 0x30) != 0) {
        W_color(window, gui, gui_accent_color2_setting);
        W_bool(window, gui, gui_accent_color3_enable_setting);
        if (*(const unsigned char *)(gui_accent_color3_enable_setting + 0x18) == 1) {
            W_color(window, gui, gui_accent_color3_setting);
        }
        W_slider(window, gui, gui_accent_speed_setting);
    }
    W_bool(window, gui, gui_allow_input_setting);
    W_label(gui, window, str_layout);
    W_bool(window, gui, gui_compact_setting);
    W_bool(window, gui, gui_wide_setting);
    W_bool(window, gui, stream_proof_enabled_setting);
    W_bool(window, gui, stream_proof_mute_audio_setting);
    W_bool(window, gui, stream_proof_borderless_setting);
}

extern "C" void gui_register(void *module) {
    R_enum(module, str_scale_in_gui, gui_scale_setting);
    R_enum(module, "accent_mode", gui_accent_mode_setting);
    R_key(module, str_accent_color_in_gui, gui_accent_color_setting);
    R_key(module, "accent_color_2", gui_accent_color2_setting);
    R_bool(module, "accent_use_color_3", gui_accent_color3_enable_setting);
    R_key(module, "accent_color_3", gui_accent_color3_setting);
    R_num(module, "accent_speed", gui_accent_speed_setting);
    R_bool(module, str_allow_input, gui_allow_input_setting);
    R_bool(module, str_compact_in_gui, gui_compact_setting);
    R_bool(module, str_wide_in_gui, gui_wide_setting);
    R_bool(module, "stream_proof", stream_proof_enabled_setting);
    R_bool(module, "stream_proof_mute_audio", stream_proof_mute_audio_setting);
    R_bool(module, "stream_proof_borderless", stream_proof_borderless_setting);
}
