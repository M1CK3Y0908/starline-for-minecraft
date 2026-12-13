// Bridge Assist — Legit edge-sneak, GodBridge (8-dir manual jump), and TellyBridge (sprint-jump).
// category: block   descriptor: 0x2e9ac0   settings block: 0x2e9cb8
// functions: gui bridge_assist_gui, register bridge_assist_register, status bridge_assist_status
// implementation: src/logic/block/bridge_assist.cpp
#pragma once
#include "starline/api.h"

S(str_main); // "Main"
S(str_conditions_in_bridge_assist); // "Conditions"
S(str_edge_offset_in_bridge_assist); // "edge_offset"
S(str_unsneak_delay_in_bridge_assist); // "unsneak_delay"
S(str_select_blocks_in_bridge_assist); // "select_blocks"
S(str_randomize_in_bridge_assist); // "randomize"
S(str_sneak_on_jump_in_bridge_assist); // "sneak_on_jump"
S(str_avoid_double_sneak); // "avoid_double_sneak"
S(str_require_sneak); // "require_sneak"
S(str_require_holding_blocks); // "require_holding_blocks"
S(str_require_looking_down); // "require_looking_down"
S(str_require_not_forward); // "require_not_forward"

D(bridge_assist_require_sneak_setting);
D(bridge_assist_require_looking_down_setting);
D(bridge_assist_require_not_forward_setting);
D(bridge_assist_select_blocks_setting);
D(bridge_assist_require_holding_blocks_setting);
D(bridge_assist_sneak_on_jump_setting);
D(bridge_assist_edge_offset_setting);
D(bridge_assist_randomize_setting);
D(bridge_assist_avoid_double_sneak_setting);
D(bridge_assist_unsneak_delay_setting);

// Unified bridging modes, triggers & utility settings (defined in bridge_assist.cpp)
D(bridge_assist_mode_setting);
D(bridge_assist_silent_setting);
D(bridge_assist_trigger_setting);
D(bridge_assist_activation_blocks_setting);
D(bridge_assist_telly_y_inc_setting);
D(bridge_assist_rot_speed_setting);
D(bridge_assist_keep_y_setting);
D(bridge_assist_switch_back_setting);
D(bridge_assist_min_pitch_setting);
D(bridge_assist_cliff_only_setting);
D(bridge_assist_block_hud_setting);
D(bridge_assist_safe_edge_setting);
D(bridge_assist_sprint_mode_setting);
D(bridge_assist_tower_setting);
D(bridge_assist_auto_disable_setting);
D(bridge_assist_damage_pause_setting);

extern "C" void bridge_assist_gui(void *gui, void *window) {
    unsigned mode        = *(const unsigned *)(bridge_assist_mode_setting + 0x30);
    unsigned char silent = *(const unsigned char *)(bridge_assist_silent_setting + 0x18);
    unsigned trigger     = *(const unsigned *)(bridge_assist_trigger_setting + 0x30);
    unsigned select_blk  = *(const unsigned *)(bridge_assist_select_blocks_setting + 0x30);
    unsigned char look_d = *(const unsigned char *)(bridge_assist_require_looking_down_setting + 0x18);

    W_label(gui, window, str_main);
    W_enumw(window, gui, bridge_assist_mode_setting);
    W_bool(window, gui, bridge_assist_silent_setting);

    if (mode == 0) {
        // Legit Mode (classic edge-sneak + optional Silent auto-aim/place)
        if (silent) {
            W_slider(window, gui, bridge_assist_rot_speed_setting);
            W_bool(window, gui, bridge_assist_keep_y_setting);
        }
        W_enumw(window, gui, bridge_assist_tower_setting);
        W_enumw(window, gui, bridge_assist_sprint_mode_setting);
        W_slider(window, gui, bridge_assist_edge_offset_setting);
        W_slider(window, gui, bridge_assist_unsneak_delay_setting);
        W_bool(window, gui, bridge_assist_randomize_setting);
        if (!silent) {
            W_bool(window, gui, bridge_assist_sneak_on_jump_setting);
            W_bool(window, gui, bridge_assist_avoid_double_sneak_setting);
        }
    } else if (mode == 1) {
        // GodBridge Mode (8-dir dynamic face-aiming + manual jump mid-air placement + Silent)
        W_slider(window, gui, bridge_assist_rot_speed_setting);
        W_bool(window, gui, bridge_assist_keep_y_setting);
        W_enumw(window, gui, bridge_assist_tower_setting);
        W_enumw(window, gui, bridge_assist_sprint_mode_setting);
        W_bool(window, gui, bridge_assist_randomize_setting);
    } else {
        // TellyBridge Mode
        W_slider(window, gui, bridge_assist_telly_y_inc_setting);
        W_slider(window, gui, bridge_assist_rot_speed_setting);
        W_bool(window, gui, bridge_assist_randomize_setting);
    }

    W_label(gui, window, "Blocks");
    W_enumw(window, gui, bridge_assist_select_blocks_setting);
    if (select_blk != 0) W_bool(window, gui, bridge_assist_switch_back_setting);
    W_bool(window, gui, bridge_assist_block_hud_setting);
    W_bool(window, gui, bridge_assist_auto_disable_setting);

    W_label(gui, window, "Safety");
    W_bool(window, gui, bridge_assist_safe_edge_setting);
    W_bool(window, gui, bridge_assist_damage_pause_setting);
    if (mode != 0) {
        W_slider(window, gui, bridge_assist_edge_offset_setting);
        W_slider(window, gui, bridge_assist_unsneak_delay_setting);
    }

    W_label(gui, window, str_conditions_in_bridge_assist);
    W_enumw(window, gui, bridge_assist_trigger_setting);
    if (mode != 0 && !silent && trigger != 3) W_slider(window, gui, bridge_assist_activation_blocks_setting);
    W_bool(window, gui, bridge_assist_require_holding_blocks_setting);
    if (trigger == 0) W_bool(window, gui, bridge_assist_cliff_only_setting);
    W_bool(window, gui, bridge_assist_require_looking_down_setting);
    if (look_d) W_slider(window, gui, bridge_assist_min_pitch_setting);
    if (mode == 0 && !silent) W_bool(window, gui, bridge_assist_require_not_forward_setting);
}

extern "C" void bridge_assist_register(void *module) {
    R_enum(module, "mode", bridge_assist_mode_setting);
    R_bool(module, "silent", bridge_assist_silent_setting);
    R_enum(module, "trigger", bridge_assist_trigger_setting);
    R_num(module, "activation_blocks", bridge_assist_activation_blocks_setting);
    R_num(module, "y_increase", bridge_assist_telly_y_inc_setting);
    R_num(module, "rotation_speed", bridge_assist_rot_speed_setting);
    R_bool(module, "keep_y", bridge_assist_keep_y_setting);
    R_bool(module, "switch_back", bridge_assist_switch_back_setting);
    R_num(module, "min_pitch", bridge_assist_min_pitch_setting);
    R_bool(module, "cliff_only", bridge_assist_cliff_only_setting);
    R_bool(module, "block_hud", bridge_assist_block_hud_setting);
    R_bool(module, "safe_edge", bridge_assist_safe_edge_setting);
    R_enum(module, "sprint_mode", bridge_assist_sprint_mode_setting);
    R_enum(module, "tower_assist", bridge_assist_tower_setting);
    R_bool(module, "auto_disable", bridge_assist_auto_disable_setting);
    R_bool(module, "damage_pause", bridge_assist_damage_pause_setting);

    R_num(module, str_edge_offset_in_bridge_assist, bridge_assist_edge_offset_setting);
    R_num(module, str_unsneak_delay_in_bridge_assist, bridge_assist_unsneak_delay_setting);
    R_enum(module, str_select_blocks_in_bridge_assist, bridge_assist_select_blocks_setting);
    R_bool(module, str_randomize_in_bridge_assist, bridge_assist_randomize_setting);
    R_bool(module, str_sneak_on_jump_in_bridge_assist, bridge_assist_sneak_on_jump_setting);
    R_bool(module, str_avoid_double_sneak, bridge_assist_avoid_double_sneak_setting);
    R_bool(module, str_require_sneak, bridge_assist_require_sneak_setting);
    R_bool(module, str_require_holding_blocks, bridge_assist_require_holding_blocks_setting);
    R_bool(module, str_require_looking_down, bridge_assist_require_looking_down_setting);
    R_bool(module, str_require_not_forward, bridge_assist_require_not_forward_setting);
}

extern "C" void bridge_assist_status(void *self) {
    unsigned mode = *(const unsigned *)(bridge_assist_mode_setting + 0x30);
    unsigned char silent = *(const unsigned char *)(bridge_assist_silent_setting + 0x18);
    const char *lbl = (mode == 1) ? (silent ? "GodBridge S" : "GodBridge")
                    : (mode == 2) ? (silent ? "Telly S" : "Telly")
                    : (silent ? "Legit S" : "Legit");
    log_fmt(self, 0x20, "%s", lbl);
}
