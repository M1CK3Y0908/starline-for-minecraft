// Player ESP — Unified visual player suite (2D Box, 3D Box, Health Bar, Nametags, Armor, Held Item, Chams & Glow).
// category: visual   descriptor: 0x2e9e80   settings block: 0x2ea078
// functions: gui player_esp_gui, register player_esp_register, status player_esp_status
#pragma once
#include "starline/api.h"

S(str_range_in_player_esp); // "range"
S(str_hide_friendlies_in_player_esp); // "hide_friendlies"
S(str_color_friendlies); // "color_friendlies"
S(str_override_target_color_in_player_esp); // "override_target_color"
S(str_color_target); // "color_target"
S(str_hurt_effect_in_player_esp); // "hurt_effect"
S(str_show_health_bar_in_player_esp); // "show_health_bar"
S(str_s_in_player_esp); // "%s"

// Legacy global filter settings
D(player_esp_range_setting);
D(player_esp_hide_friendlies_setting);
D(player_esp_hurt_effect_setting);
D(player_esp_override_target_color_setting);
D(player_esp_color_target_setting);
D(player_esp_color_friendlies_setting);
D(player_esp_show_health_bar_setting);
extern "C" unsigned char player_esp_health_bar;

// 2D Box
D(esp_2d_enabled_setting);
D(esp_2d_style_setting);
D(esp_2d_width_setting);
D(esp_2d_outline_setting);
D(esp_2d_team_color_setting);
D(esp_2d_color_setting);
D(esp_2d_alpha_setting);
D(esp_2d_fill_enabled_setting);
D(esp_2d_fill_color_setting);
D(esp_2d_fill_alpha_setting);

// 3D Box
D(esp_3d_enabled_setting);
D(esp_3d_width_setting);
D(esp_3d_team_color_setting);
D(esp_3d_color_setting);
D(esp_3d_alpha_setting);
D(esp_3d_fill_enabled_setting);
D(esp_3d_fill_color_setting);
D(esp_3d_fill_alpha_setting);

// Health Bar
D(esp_hp_side_setting);
D(esp_hp_off_x_setting);
D(esp_hp_off_y_setting);
D(esp_hp_width_setting);
D(esp_hp_color_mode_setting);
D(esp_hp_color_setting);
D(esp_hp_absorb_setting);
D(esp_hp_outline_setting);

// Nametag
D(esp_nt_enabled_setting);
D(esp_nt_side_setting);
D(esp_nt_off_x_setting);
D(esp_nt_off_y_setting);
D(esp_nt_scale_setting);
D(esp_nt_dist_scale_setting);
D(esp_nt_show_name_setting);
D(esp_nt_display_name_setting);
D(esp_nt_show_hp_setting);
D(esp_nt_hp_fmt_setting);
D(esp_nt_show_absorb_setting);
D(esp_nt_show_dist_setting);
D(esp_nt_show_tags_setting);
D(esp_nt_own_setting);
D(esp_nt_shadow_setting);
D(esp_nt_team_color_setting);
D(esp_nt_color_setting);
D(esp_nt_bg_setting);
D(esp_nt_bg_color_setting);
D(esp_nt_bg_alpha_setting);
D(esp_nt_border_setting);
D(esp_nt_border_color_setting);
D(esp_nt_border_alpha_setting);

// Armor
D(esp_armor_enabled_setting);
D(esp_armor_side_setting);
D(esp_armor_off_x_setting);
D(esp_armor_off_y_setting);
D(esp_armor_scale_setting);
D(esp_armor_bg_setting);
D(esp_armor_durability_setting);
D(esp_armor_enchants_setting);

// Held Item
D(esp_held_enabled_setting);
D(esp_held_side_setting);
D(esp_held_off_x_setting);
D(esp_held_off_y_setting);
D(esp_held_scale_setting);
D(esp_held_bg_setting);
D(esp_held_overlay_setting);
D(esp_held_enchants_setting);

// Global filter supplement
D(esp_friendly_color_override_setting);

// Merged Chams & Glow settings (defined in chams.cpp)
D(esp_chams_enabled_setting);
D(chams_ignore_self_setting);
D(chams_through_walls_setting);
D(chams_colored_setting);
D(chams_style_setting);
D(chams_color_setting);
D(chams_color2_setting);
D(chams_speed_setting);
D(chams_opacity_setting);
D(chams_wall_opacity_setting);
D(chams_glow_outline_setting);
D(chams_outline_color_setting);
D(chams_outline_width_setting);
D(chams_glow_radius_setting);
D(chams_glow_strength_setting);

extern "C" void player_esp_gui(void *gui, void *window) {
    (void)gui; (void)window;
}

extern "C" void player_esp_register(void *module) {
    // Global filters
    R_num(module, str_range_in_player_esp, player_esp_range_setting);
    R_bool(module, str_hide_friendlies_in_player_esp, player_esp_hide_friendlies_setting);
    R_bool(module, str_hurt_effect_in_player_esp, player_esp_hurt_effect_setting);
    R_bool(module, "override_friendly_color", esp_friendly_color_override_setting);
    R_key(module, str_color_friendlies, player_esp_color_friendlies_setting);
    R_bool(module, str_override_target_color_in_player_esp, player_esp_override_target_color_setting);
    R_key(module, str_color_target, player_esp_color_target_setting);

    // 2D Box
    R_bool(module, "box_2d", esp_2d_enabled_setting);
    R_enum(module, "box_2d_style", esp_2d_style_setting);
    R_num(module, "box_2d_width", esp_2d_width_setting);
    R_bool(module, "box_2d_outline", esp_2d_outline_setting);
    R_bool(module, "box_2d_team_color", esp_2d_team_color_setting);
    R_key(module, "box_2d_color", esp_2d_color_setting);
    R_num(module, "box_2d_alpha", esp_2d_alpha_setting);
    R_bool(module, "box_2d_fill", esp_2d_fill_enabled_setting);
    R_key(module, "box_2d_fill_color", esp_2d_fill_color_setting);
    R_num(module, "box_2d_fill_alpha", esp_2d_fill_alpha_setting);

    // 3D Box
    R_bool(module, "box_3d", esp_3d_enabled_setting);
    R_num(module, "box_3d_width", esp_3d_width_setting);
    R_bool(module, "box_3d_team_color", esp_3d_team_color_setting);
    R_key(module, "box_3d_color", esp_3d_color_setting);
    R_num(module, "box_3d_alpha", esp_3d_alpha_setting);
    R_bool(module, "box_3d_fill", esp_3d_fill_enabled_setting);
    R_key(module, "box_3d_fill_color", esp_3d_fill_color_setting);
    R_num(module, "box_3d_fill_alpha", esp_3d_fill_alpha_setting);

    // Health Bar
    R_bool(module, str_show_health_bar_in_player_esp, player_esp_show_health_bar_setting);
    R_enum(module, "hp_side", esp_hp_side_setting);
    R_num(module, "hp_off_x", esp_hp_off_x_setting);
    R_num(module, "hp_off_y", esp_hp_off_y_setting);
    R_num(module, "hp_width", esp_hp_width_setting);
    R_enum(module, "hp_color_mode", esp_hp_color_mode_setting);
    R_key(module, "hp_color", esp_hp_color_setting);
    R_bool(module, "hp_absorb", esp_hp_absorb_setting);
    R_bool(module, "hp_outline", esp_hp_outline_setting);

    // Nametag
    R_bool(module, "nt_enabled", esp_nt_enabled_setting);
    R_enum(module, "nt_side", esp_nt_side_setting);
    R_num(module, "nt_off_x", esp_nt_off_x_setting);
    R_num(module, "nt_off_y", esp_nt_off_y_setting);
    R_num(module, "nt_scale", esp_nt_scale_setting);
    R_bool(module, "nt_dist_scale", esp_nt_dist_scale_setting);
    R_bool(module, "nt_show_name", esp_nt_show_name_setting);
    R_bool(module, "nt_display_name", esp_nt_display_name_setting);
    R_bool(module, "nt_show_hp", esp_nt_show_hp_setting);
    R_enum(module, "nt_hp_fmt", esp_nt_hp_fmt_setting);
    R_bool(module, "nt_show_absorb", esp_nt_show_absorb_setting);
    R_bool(module, "nt_show_dist", esp_nt_show_dist_setting);
    R_bool(module, "nt_show_tags", esp_nt_show_tags_setting);
    R_bool(module, "nt_own", esp_nt_own_setting);
    R_bool(module, "nt_shadow", esp_nt_shadow_setting);
    R_bool(module, "nt_team_color", esp_nt_team_color_setting);
    R_key(module, "nt_color", esp_nt_color_setting);
    R_bool(module, "nt_bg", esp_nt_bg_setting);
    R_key(module, "nt_bg_color", esp_nt_bg_color_setting);
    R_num(module, "nt_bg_alpha", esp_nt_bg_alpha_setting);
    R_bool(module, "nt_border", esp_nt_border_setting);
    R_key(module, "nt_border_color", esp_nt_border_color_setting);
    R_num(module, "nt_border_alpha", esp_nt_border_alpha_setting);

    // Armor
    R_bool(module, "armor_enabled", esp_armor_enabled_setting);
    R_enum(module, "armor_side", esp_armor_side_setting);
    R_num(module, "armor_off_x", esp_armor_off_x_setting);
    R_num(module, "armor_off_y", esp_armor_off_y_setting);
    R_num(module, "armor_scale", esp_armor_scale_setting);
    R_bool(module, "armor_bg", esp_armor_bg_setting);
    R_bool(module, "armor_durability", esp_armor_durability_setting);
    R_bool(module, "armor_enchants", esp_armor_enchants_setting);

    // Held Item
    R_bool(module, "held_enabled", esp_held_enabled_setting);
    R_enum(module, "held_side", esp_held_side_setting);
    R_num(module, "held_off_x", esp_held_off_x_setting);
    R_num(module, "held_off_y", esp_held_off_y_setting);
    R_num(module, "held_scale", esp_held_scale_setting);
    R_bool(module, "held_bg", esp_held_bg_setting);
    R_bool(module, "held_overlay", esp_held_overlay_setting);
    R_bool(module, "held_enchants", esp_held_enchants_setting);

    // Merged Chams & Glow
    R_bool(module, "chams_enabled", esp_chams_enabled_setting);
    R_bool(module, "chams_ignore_self", chams_ignore_self_setting);
    R_bool(module, "chams_through_walls", chams_through_walls_setting);
    R_bool(module, "chams_colored", chams_colored_setting);
    R_enum(module, "chams_style", chams_style_setting);
    R_key(module, "chams_color", chams_color_setting);
    R_key(module, "chams_color2", chams_color2_setting);
    R_num(module, "chams_effect_speed", chams_speed_setting);
    R_num(module, "chams_opacity", chams_opacity_setting);
    R_num(module, "chams_wall_opacity", chams_wall_opacity_setting);
    R_bool(module, "chams_glow_outline", chams_glow_outline_setting);
    R_key(module, "chams_outline_color", chams_outline_color_setting);
    R_num(module, "chams_outline_width", chams_outline_width_setting);
    R_num(module, "chams_glow_radius", chams_glow_radius_setting);
    R_num(module, "chams_glow_strength", chams_glow_strength_setting);
}

extern "C" void player_esp_status(void *self) {
    bool b2 = (esp_2d_enabled_setting[0x18] == 1);
    bool b3 = (esp_3d_enabled_setting[0x18] == 1);
    bool ch = (esp_chams_enabled_setting[0x18] == 1 || chams_glow_outline_setting[0x18] == 1);
    bool nt = (esp_nt_enabled_setting[0x18] == 1);
    const char *lbl = (b2 && b3 && ch) ? "Full"
                    : (b2 && ch)       ? "2D+Chams"
                    : (b3 && ch)       ? "3D+Chams"
                    : (b2 && b3)       ? "2D+3D"
                    : b2               ? "2D"
                    : b3               ? "3D"
                    : ch               ? "Chams"
                    : nt               ? "Tags"
                    : "Custom";
    log_fmt(self, 0x20, str_s_in_player_esp, lbl);
}
