// Unified Player ESP — All-in-one finely-split visual suite combining:
//   1. 2D Box (Full / Corners, independent width, outline, color, alpha, fill)
//   2. 3D Box (independent wireframe width, color, alpha, 3D face fill)
//   3. Health Bar (draggable 4 sides + free offset, thickness, auto/custom color, absorption)
//   4. Nametags (finely split: name/display-name/HP/absorption/distance/tags/shadow/bg/border/scale + free drag)
//   5. Armor Bar (MC slots 4..1 real RenderItem icons + durability + enchants + auto H/V orientation + free drag)
//   6. Held Item (MC slot 0 real RenderItem icon + durability/stack + enchants + free drag)
//   7. Chams Body & Glow Outline (merged lifecycle in chams.cpp, controlled inside Player ESP)
#include "starline/engine.h"
#include "starline/gl_slots.h"
#include "starline/jids.h"

struct Vec3 { double x, y, z; };
struct Color3 { float r, g, b; };
struct Player {                     // Fixed 0x50-byte ABI (matches player_esp_targets[100] in data.s)
    Vec3 prev, pos;
    Color3 color;                   // Stores Minecraft team color (RGB)
    float dist2;
    int hurt;                       // hurt ticks left
    float health;                   // (health + absorption) / (max + absorption)
    float absorb;                   // absorption / health
    unsigned char target;           // bit 0 = combat target, bit 1 = friendly, bit 2 = local player (F5)
};

struct EnchantRec { unsigned short id, lvl; };
struct Builder { alignas(8) char raw[0x20]; };

struct PlayerExtra {
    void *ent_ref;                  // Global JNI ref to EntityPlayer
    void *name_ref;                 // Global JNI ref to formatted nametag String
    int   name_w;                   // MC FontRenderer width of name_ref
    unsigned char has_slot[5];      // 0 = held, 1 = boots, 2 = legs, 3 = chest, 4 = helmet
    unsigned char ench_cnt[5];      // 0..4 enchant labels per slot
    void *ench_refs[5][4];          // Global JNI refs to short enchant labels ("Pr 4", "Sh 5", ...)
};

struct TickEvt { char padding_00[8]; Ctx *ctx; };
struct Render3d { char padding_00[8]; Vec3 cam; Ctx *ctx; float partial; };
struct Render2d {
    char padding_00[8];
    Vec3 cam;
    Ctx *ctx;
    float width, height;
    const float *mv;
    const float *proj;
    float partial;
    unsigned char shader;
};

// ---- Setting ABI Structs (exact Starline R_bool / R_num / R_enum / R_key layout) ----
struct EspToggleSetting {
    char padding_00[0x10];
    const char *label;
    unsigned char value;
    unsigned char saved;
    char padding_1a[6];
};

struct EspSliderSetting {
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

struct EspEnumSetting {
    char padding_00[0x18];
    const char *label;
    unsigned count;
    int padding_24;
    const char *const *items;
    unsigned value;
    unsigned saved;
    unsigned char opt;
    char padding_39[7];
};

struct EspColorSetting {
    const char *label;
    float r, g, b;
    float sr, sg, sb;
};

static_assert(__builtin_offsetof(EspToggleSetting, value) == 0x18, "EspToggleSetting::value");
static_assert(__builtin_offsetof(EspSliderSetting, value) == 0x30, "EspSliderSetting::value");
static_assert(__builtin_offsetof(EspEnumSetting,   label) == 0x18, "EspEnumSetting::label");
static_assert(__builtin_offsetof(EspEnumSetting,   value) == 0x30, "EspEnumSetting::value");
static_assert(__builtin_offsetof(EspColorSetting,  r)     == 0x08, "EspColorSetting::r");

static const char *const kEsp2dStyles[2]     = { "Full", "Corners" };
static const char *const kEspSides[4]        = { "Left", "Right", "Bottom", "Top" };
static const char *const kEspHpColorModes[2] = { "Auto", "Custom" };
static const char *const kEspNtHpFmts[2]     = { "HP", "Hearts" };

// =========================================================================
// Split Layer Settings (All Persisted Under player_esp_register)
// =========================================================================

// Layer 1: 2D Box
extern "C" EspToggleSetting esp_2d_enabled_setting      = { {}, "2D Box", 1, 1, {} };
extern "C" EspEnumSetting   esp_2d_style_setting        = { {}, "2D Style", 2, 0, kEsp2dStyles, 0, 0, 0, {} };
extern "C" EspSliderSetting esp_2d_width_setting        = { {}, "2D Width", "%.1fpx", 0.5f, 1.0f, 1.0f, 6.0f, 1.5f, 1.5f, {} };
extern "C" EspToggleSetting esp_2d_outline_setting      = { {}, "2D Outline", 1, 1, {} };
extern "C" EspToggleSetting esp_2d_team_color_setting   = { {}, "2D Team color", 0, 0, {} };
extern "C" EspColorSetting  esp_2d_color_setting        = {
    "2D Color", 180.0f / 255.0f, 180.0f / 255.0f, 208.0f / 255.0f,
    180.0f / 255.0f, 180.0f / 255.0f, 208.0f / 255.0f
};
extern "C" EspSliderSetting esp_2d_alpha_setting        = { {}, "2D Alpha", "%.0f%%", 5.0f, 1.0f, 10.0f, 100.0f, 100.0f, 100.0f, {} };
extern "C" EspToggleSetting esp_2d_fill_enabled_setting = { {}, "2D Fill", 1, 1, {} };
extern "C" EspColorSetting  esp_2d_fill_color_setting   = {
    "2D Fill Color", 180.0f / 255.0f, 180.0f / 255.0f, 208.0f / 255.0f,
    180.0f / 255.0f, 180.0f / 255.0f, 208.0f / 255.0f
};
extern "C" EspSliderSetting esp_2d_fill_alpha_setting   = { {}, "2D Fill Alpha", "%.0f%%", 2.0f, 1.0f, 5.0f, 85.0f, 18.0f, 18.0f, {} };

// Layer 2: 3D Box
extern "C" EspToggleSetting esp_3d_enabled_setting      = { {}, "3D Box", 0, 0, {} };
extern "C" EspSliderSetting esp_3d_width_setting        = { {}, "3D Width", "%.1fpx", 0.5f, 1.0f, 1.0f, 5.0f, 1.5f, 1.5f, {} };
extern "C" EspToggleSetting esp_3d_team_color_setting   = { {}, "3D Team color", 0, 0, {} };
extern "C" EspColorSetting  esp_3d_color_setting        = {
    "3D Color", 120.0f / 255.0f, 180.0f / 255.0f, 255.0f / 255.0f,
    120.0f / 255.0f, 180.0f / 255.0f, 255.0f / 255.0f
};
extern "C" EspSliderSetting esp_3d_alpha_setting        = { {}, "3D Alpha", "%.0f%%", 5.0f, 1.0f, 10.0f, 100.0f, 95.0f, 95.0f, {} };
extern "C" EspToggleSetting esp_3d_fill_enabled_setting = { {}, "3D Fill", 1, 1, {} };
extern "C" EspColorSetting  esp_3d_fill_color_setting   = {
    "3D Fill Color", 120.0f / 255.0f, 180.0f / 255.0f, 255.0f / 255.0f,
    120.0f / 255.0f, 180.0f / 255.0f, 255.0f / 255.0f
};
extern "C" EspSliderSetting esp_3d_fill_alpha_setting   = { {}, "3D Fill Alpha", "%.0f%%", 2.0f, 1.0f, 5.0f, 85.0f, 18.0f, 18.0f, {} };

// Layer 3: Health Bar (draggable 4 sides + free offset)
extern "C" EspEnumSetting   esp_hp_side_setting         = { {}, "HP Side", 4, 0, kEspSides, 0, 0, 0, {} };
extern "C" EspSliderSetting esp_hp_off_x_setting        = { {}, "HP Offset X", "%.0fpx", 1.0f, 1.0f, -90.0f, 90.0f, 0.0f, 0.0f, {} };
extern "C" EspSliderSetting esp_hp_off_y_setting        = { {}, "HP Offset Y", "%.0fpx", 1.0f, 1.0f, -90.0f, 90.0f, 0.0f, 0.0f, {} };
extern "C" EspSliderSetting esp_hp_width_setting        = { {}, "HP Width", "%.1fpx", 0.5f, 1.0f, 1.5f, 8.0f, 3.0f, 3.0f, {} };
extern "C" EspEnumSetting   esp_hp_color_mode_setting   = { {}, "HP Color Mode", 2, 0, kEspHpColorModes, 0, 0, 0, {} };
extern "C" EspColorSetting  esp_hp_color_setting        = {
    "HP Color", 92.0f / 255.0f, 230.0f / 255.0f, 122.0f / 255.0f,
    92.0f / 255.0f, 230.0f / 255.0f, 122.0f / 255.0f
};
extern "C" EspToggleSetting esp_hp_absorb_setting       = { {}, "HP Absorption", 1, 1, {} };
extern "C" EspToggleSetting esp_hp_outline_setting      = { {}, "HP Outline", 1, 1, {} };

// Layer 4: Nametag (finely split + freely draggable!)
extern "C" EspToggleSetting esp_nt_enabled_setting      = { {}, "Nametag", 1, 1, {} };
extern "C" EspEnumSetting   esp_nt_side_setting         = { {}, "NT Side", 4, 0, kEspSides, 3, 3, 0, {} }; // 3 = Top
extern "C" EspSliderSetting esp_nt_off_x_setting        = { {}, "NT Offset X", "%.0fpx", 1.0f, 1.0f, -90.0f, 90.0f, 0.0f, 0.0f, {} };
extern "C" EspSliderSetting esp_nt_off_y_setting        = { {}, "NT Offset Y", "%.0fpx", 1.0f, 1.0f, -90.0f, 90.0f, 0.0f, 0.0f, {} };
extern "C" EspSliderSetting esp_nt_scale_setting        = { {}, "NT Scale", "%.2fx", 0.05f, 1.0f, 0.55f, 1.80f, 1.00f, 1.00f, {} };
extern "C" EspToggleSetting esp_nt_dist_scale_setting   = { {}, "NT Distance scale", 1, 1, {} };
extern "C" EspToggleSetting esp_nt_show_name_setting    = { {}, "NT Show name", 1, 1, {} };
extern "C" EspToggleSetting esp_nt_display_name_setting = { {}, "NT Display name", 1, 1, {} };
extern "C" EspToggleSetting esp_nt_show_hp_setting      = { {}, "NT Show health", 1, 1, {} };
extern "C" EspEnumSetting   esp_nt_hp_fmt_setting       = { {}, "NT HP format", 2, 0, kEspNtHpFmts, 0, 0, 0, {} };
extern "C" EspToggleSetting esp_nt_show_absorb_setting  = { {}, "NT Show absorb", 1, 1, {} };
extern "C" EspToggleSetting esp_nt_show_dist_setting    = { {}, "NT Show distance", 1, 1, {} };
extern "C" EspToggleSetting esp_nt_show_tags_setting    = { {}, "NT Show tags", 1, 1, {} };
extern "C" EspToggleSetting esp_nt_own_setting          = { {}, "NT Show own (F5)", 0, 0, {} };
extern "C" EspToggleSetting esp_nt_shadow_setting       = { {}, "NT Text shadow", 1, 1, {} };
extern "C" EspToggleSetting esp_nt_team_color_setting   = { {}, "NT Team color", 0, 0, {} };
extern "C" EspColorSetting  esp_nt_color_setting        = {
    "NT Color", 238.0f / 255.0f, 238.0f / 255.0f, 246.0f / 255.0f,
    238.0f / 255.0f, 238.0f / 255.0f, 246.0f / 255.0f
};
extern "C" EspToggleSetting esp_nt_bg_setting           = { {}, "NT Background", 1, 1, {} };
extern "C" EspColorSetting  esp_nt_bg_color_setting     = {
    "NT BG Color", 10.0f / 255.0f, 10.0f / 255.0f, 14.0f / 255.0f,
    10.0f / 255.0f, 10.0f / 255.0f, 14.0f / 255.0f
};
extern "C" EspSliderSetting esp_nt_bg_alpha_setting     = { {}, "NT BG Alpha", "%.0f%%", 5.0f, 1.0f, 0.0f, 95.0f, 58.0f, 58.0f, {} };
extern "C" EspToggleSetting esp_nt_border_setting       = { {}, "NT Border", 1, 1, {} };
extern "C" EspColorSetting  esp_nt_border_color_setting = {
    "NT Border Color", 180.0f / 255.0f, 180.0f / 255.0f, 208.0f / 255.0f,
    180.0f / 255.0f, 180.0f / 255.0f, 208.0f / 255.0f
};
extern "C" EspSliderSetting esp_nt_border_alpha_setting = { {}, "NT Border Alpha", "%.0f%%", 5.0f, 1.0f, 10.0f, 100.0f, 45.0f, 45.0f, {} };

// Layer 5: Armor Bar (MC slots 4..1 + durability + enchants + auto H/V + free drag!)
extern "C" EspToggleSetting esp_armor_enabled_setting   = { {}, "Armor", 1, 1, {} };
extern "C" EspEnumSetting   esp_armor_side_setting      = { {}, "Armor Side", 4, 0, kEspSides, 1, 1, 0, {} }; // 1 = Right
extern "C" EspSliderSetting esp_armor_off_x_setting     = { {}, "Armor Offset X", "%.0fpx", 1.0f, 1.0f, -90.0f, 90.0f, 0.0f, 0.0f, {} };
extern "C" EspSliderSetting esp_armor_off_y_setting     = { {}, "Armor Offset Y", "%.0fpx", 1.0f, 1.0f, -90.0f, 90.0f, 0.0f, 0.0f, {} };
extern "C" EspSliderSetting esp_armor_scale_setting     = { {}, "Armor Scale", "%.2fx", 0.05f, 1.0f, 0.50f, 1.60f, 0.85f, 0.85f, {} };
extern "C" EspToggleSetting esp_armor_bg_setting        = { {}, "Armor Slot BG", 1, 1, {} };
extern "C" EspToggleSetting esp_armor_durability_setting= { {}, "Armor Durability", 1, 1, {} };
extern "C" EspToggleSetting esp_armor_enchants_setting  = { {}, "Armor Enchants", 1, 1, {} };

// Layer 6: Held Item (MC slot 0 + durability/stack + enchants + free drag!)
extern "C" EspToggleSetting esp_held_enabled_setting    = { {}, "Held Item", 1, 1, {} };
extern "C" EspEnumSetting   esp_held_side_setting       = { {}, "Held Side", 4, 0, kEspSides, 2, 2, 0, {} }; // 2 = Bottom
extern "C" EspSliderSetting esp_held_off_x_setting      = { {}, "Held Offset X", "%.0fpx", 1.0f, 1.0f, -90.0f, 90.0f, 0.0f, 0.0f, {} };
extern "C" EspSliderSetting esp_held_off_y_setting      = { {}, "Held Offset Y", "%.0fpx", 1.0f, 1.0f, -90.0f, 90.0f, 0.0f, 0.0f, {} };
extern "C" EspSliderSetting esp_held_scale_setting      = { {}, "Held Scale", "%.2fx", 0.05f, 1.0f, 0.50f, 1.60f, 0.90f, 0.90f, {} };
extern "C" EspToggleSetting esp_held_bg_setting         = { {}, "Held Slot BG", 1, 1, {} };
extern "C" EspToggleSetting esp_held_overlay_setting    = { {}, "Held Durability", 1, 1, {} };
extern "C" EspToggleSetting esp_held_enchants_setting   = { {}, "Held Enchants", 1, 1, {} };

// Global filter supplement
extern "C" EspToggleSetting esp_friendly_color_override_setting = { {}, "Friendly color", 0, 0, {} };

// ---- Existing Data Symbols (ABI preserved) ----
extern "C" unsigned char player_esp_module_descriptor[];
extern "C" unsigned long long player_esp_target_count;
extern "C" Player player_esp_targets[100];
extern "C" unsigned char player_esp_hurt_effect;
extern "C" unsigned char player_esp_health_bar;
extern "C" float player_esp_range;
extern "C" Color3 player_esp_target_colour;
extern "C" Color3 player_esp_friend_other_colour;
extern "C" unsigned char player_esp_hide_friendlies;
extern "C" unsigned char player_esp_override_target_color;
extern "C" const Vec3 player_esp_box_corners_around_feet[8];
extern "C" const char *const ptr_to_str_pr[63]; // enchantment abbreviations
extern "C" bool StarlineIrc_FindUser(const char *ign, char *out_user, int *out_is_admin);

S(str_id_in_name_tags);
S(str_lvl_in_name_tags);
S(fmt_str_int);

static const float BOX_HALF_WIDTH  = 0.4f;
static const float BOX_HEIGHT      = 2.0f;
static const float HURT_FADE_TICKS = 10.0f;
static const float HURT_FADE_SCALE = 0.1f;

static PlayerExtra s_extras[100] = {};
static unsigned long long s_extra_count = 0;
static void *s_esp_render_item = nullptr;
static char s_nt_buf[0x180] = {};
static EnchantRec s_ench_tmp[25] = {};
static char s_ench_buf[8] = {};

// ---- Engine / JNI Imports ----
FN(Vec3, java_get_entity_pos_x, (void *jvm, void *entity));
FN(Vec3, java_get_entity_prev_pos_x, (void *jvm, void *entity));
FN(void *, java_get_world_player_entities, (void *jvm, void *world));
FN(int, java_call_list_size, (void *jvm, void *list));
FN(void *, java_call_list_get, (void *jvm, void *list, int i));
FN(void *, get_game_settings, (void *jvm, void *object));
FN(int, java_get_game_settings_third_person_view, (void *jvm, void *game_settings));
FN(int, entity_flags_get, (void *jvm, void *entity));
FN(unsigned char, java_get_entity_is_dead, (void *jvm, void *entity));
FN(double, vec3_distance_sq, (Vec3 a, Vec3 b));
FN(void *, get_refill_state, ());
FN(int, entity_name_colour, (void *jvm, void *entity));
FN(Color3, minecraft_color_code_to_rgb, (int team));
FN(int, java_get_entity_living_base_hurt_time, (void *jvm, void *entity_living_base));
FN(float, java_call_entity_living_base_get_health, (void *jvm, void *entity_living_base));
FN(float, java_call_entity_player_get_absorption_amount, (void *jvm, void *entity_player));
FN(float, java_call_entity_living_base_get_max_health, (void *jvm, void *entity_living_base));
FN(float, limit_rotation_delta, (float lo, float hi, float v));
FN(float, lerp_unclamped_float, (float a, float b, float t));
FN(void, libc_qsort, (void *base, unsigned long long n, unsigned long long size, int (*cmp)(const void *, const void *)));
FN(int, compare_key_table, (const void *left, const void *right));
FN(Vec3, vec3_lerp, (Vec3 a, Vec3 b, double t));
FN(Vec3, vec3_sub, (Vec3 a, Vec3 b));
FN(void *, java_get_minecraft_render_manager, (void *jvm, void *minecraft));
FN(void *, java_get_render_manager_text_renderer, (void *jvm, void *rm));
FN(void *, java_get_minecraft_render_engine, (void *jvm, void *minecraft));
FN(void *, java_get_minecraft_render_item, (void *jvm, void *minecraft));
FN(void *, java_new_render_item, (void *jvm));
FN(float, java_get_render_item_z_level, (void *jvm, void *ri));
FN(void, java_set_render_item_z_level, (void *jvm, void *ri, float z));
FN(void *, java_call_entity_get_formatted_command_sender_name, (void *jvm, void *entity));
FN(void *, java_call_ichat_component_get_formatted_text, (void *jvm, void *object));
FN(void *, java_call_entity_get_command_sender_name, (void *jvm, void *entity));
FN(int, java_call_font_renderer_get_string_width, (void *jvm, void *font, void *str));
FN(void, java_font_draw_string, (void *jvm, void *font, void *str, float x, float y, unsigned color, unsigned char shadow));
FN(void *, java_call_entity_player_get_equipment_in_slot, (void *jvm, void *entity_player, int slot));
FN(void *, java_call_item_stack_get_enchantment_tag_list, (void *jvm, void *stack));
FN(int, java_call_nbttag_list_tag_count, (void *jvm, void *list));
FN(void *, java_call_nbttag_list_get_compound_tag_at, (void *jvm, void *list, int i));
FN(short, java_jni_call_short_method_nbttag_compound_get_short, (void *jvm, void *tag, void *key));
FN(void, java_call_static_render_helper_enable_standard_item_lighting, (void *jvm));
FN(void, java_call_static_render_helper_disable_standard_item_lighting, (void *jvm));
FN(void, java_render_item_init, (void *jvm, void *ri, void *font, void *re, void *stack, int x, int y));
FN(void, java_render_item_render_item_overlay_into_gui, (void *jvm, void *ri, void *font, void *re, void *stack, int x, int y, const char *text));
FN(void, buffer_init, (Builder *b, char *buf, int cap));
FN(unsigned char, buffer_append, (Builder *b, const char *s));
FN(unsigned char, buffer_printf, (Builder *b, const char *fmt, ...));
FN(unsigned char, buffer_push_char, (Builder *b, char ch));
FN(unsigned char, buffer_terminate, (Builder *b));
FN(void, gl_push_state, (void *jvm));
FN(void, gl_pop_state, (void *jvm));
FN(void, gl_bind_texture, (void *jvm));
FN(void, gl_clear_color, (void *jvm));
FN(void, gl_enable_depth, (void *jvm));
FN(void, gl_blend_mode, (void *jvm, unsigned src, unsigned dst));
FN(void, gl_set_color, (void *jvm, float r, float g, float b, float a));
FN(void, java_call_static_gl_state_manager_disable_alpha, (void *jvm));

// ---- GL Function Typedefs ----
typedef void      (APIENTRY *esp_glEnable_t)(GLenum);
typedef void      (APIENTRY *esp_glDisable_t)(GLenum);
typedef GLboolean (APIENTRY *esp_glIsEnabled_t)(GLenum);
typedef void      (APIENTRY *esp_glGetIntegerv_t)(GLenum, GLint *);
typedef void      (APIENTRY *esp_glGetFloatv_t)(GLenum, GLfloat *);
typedef void      (APIENTRY *esp_glGetBooleanv_t)(GLenum, GLboolean *);
typedef void      (APIENTRY *esp_glUseProgram_t)(GLuint);
typedef void      (APIENTRY *esp_glBlendFuncSeparate_t)(GLenum, GLenum, GLenum, GLenum);
typedef void      (APIENTRY *esp_glBlendFunc_t)(GLenum, GLenum);
typedef void      (APIENTRY *esp_glDepthMask_t)(GLboolean);
typedef void      (APIENTRY *esp_glLineWidth_t)(GLfloat);
typedef void      (APIENTRY *esp_glColor4f_t)(GLfloat, GLfloat, GLfloat, GLfloat);
typedef void      (APIENTRY *esp_glPushMatrix_t)(void);
typedef void      (APIENTRY *esp_glPopMatrix_t)(void);
typedef void      (APIENTRY *esp_glTranslatef_t)(GLfloat, GLfloat, GLfloat);
typedef void      (APIENTRY *esp_glScalef_t)(GLfloat, GLfloat, GLfloat);
typedef void      (APIENTRY *esp_glBegin_t)(GLenum);
typedef void      (APIENTRY *esp_glEnd_t)(void);
typedef void      (APIENTRY *esp_glVertex2f_t)(GLfloat, GLfloat);
typedef void      (APIENTRY *esp_glVertex3f_t)(GLfloat, GLfloat, GLfloat);

static inline float esp_clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline float esp_sqrtf(float x) {
    if (x <= 0.0f) return 0.0f;
    float r;
    __asm__("sqrtss %1, %0" : "=x"(r) : "x"(x));
    return r;
}

static char esp_tier(float v, float low, float mid) {
    if (v < low) return 'c';
    return v < mid ? 'e' : 'a';
}

// Vanilla nametag suppression hook called by friend_set_callbacks_and_name_render.cpp
extern "C" bool player_esp_should_hide_vanilla_nametag(void) {
    return player_esp_module_descriptor[0x14] == 1 && esp_nt_enabled_setting.value == 1;
}

// Clean up all cached JNI GlobalRefs (called every tick before rebuild AND on DLL shutdown)
static void esp_free_extras(JNIEnv *env) {
    if (!env) { s_extra_count = 0; return; }
    for (unsigned long long i = 0; i < s_extra_count; i++) {
        PlayerExtra &ex = s_extras[i];
        if (ex.ent_ref)  { (*env)->DeleteGlobalRef(env, (jobject)ex.ent_ref);  ex.ent_ref = nullptr; }
        if (ex.name_ref) { (*env)->DeleteGlobalRef(env, (jobject)ex.name_ref); ex.name_ref = nullptr; }
        for (int k = 0; k < 5; k++) {
            for (int j = 0; j < ex.ench_cnt[k]; j++) {
                if (ex.ench_refs[k][j]) {
                    (*env)->DeleteGlobalRef(env, (jobject)ex.ench_refs[k][j]);
                    ex.ench_refs[k][j] = nullptr;
                }
            }
            ex.ench_cnt[k] = 0;
            ex.has_slot[k] = 0;
        }
    }
    s_extra_count = 0;
}

extern "C" void player_esp_cleanup_refs(JNIEnv *env) {
    esp_free_extras(env);
    player_esp_target_count = 0;
    if (env && s_esp_render_item) {
        (*env)->DeleteGlobalRef(env, (jobject)s_esp_render_item);
        s_esp_render_item = nullptr;
    }
}

// Fade colour towards red while the player is hurt (hurt time counts 10 -> 0).
static void hurt_tint(const Player *p, float partial, float &r, float &g, float &b) {
    if (p->hurt <= 0 || !player_esp_hurt_effect)
        return;
    float x = (float)p->hurt - partial;
    float k = esp_clampf((HURT_FADE_TICKS < x ? HURT_FADE_TICKS : x) * HURT_FADE_SCALE, 0.0f, 1.0f);
    r = lerp_unclamped_float(r, 1.0f, k);
    g = lerp_unclamped_float(g, 0.0f, k);
    b = lerp_unclamped_float(b, 0.0f, k);
}

static void esp_resolve_layer_color(const Player *p, float partial,
                                    const EspColorSetting &custom, bool follow_team,
                                    float &r, float &g, float &b) {
    bool is_target   = (p->target & 1u) != 0;
    bool is_friendly = (p->target & 2u) != 0;
    if (player_esp_override_target_color == 1 && is_target) {
        r = player_esp_target_colour.r;
        g = player_esp_target_colour.g;
        b = player_esp_target_colour.b;
    } else if (follow_team) {
        r = p->color.r;
        g = p->color.g;
        b = p->color.b;
    } else if (is_friendly && !player_esp_hide_friendlies && esp_friendly_color_override_setting.value == 1) {
        r = player_esp_friend_other_colour.r;
        g = player_esp_friend_other_colour.g;
        b = player_esp_friend_other_colour.b;
    } else {
        r = custom.r;
        g = custom.g;
        b = custom.b;
    }
    hurt_tint(p, partial, r, g, b);
}

// =========================================================================
// Unified Tick: Collects Players, Nametag Strings, Equipment Slots & Enchants
// =========================================================================
extern "C" void player_esp_tick(TickEvt *h) {
    Ctx *ctx = h->ctx;
    JNIEnv *env = ((Jvm *)ctx->jvm)->env;
    esp_free_extras(env);
    player_esp_target_count = 0;
    if (!ctx->world)
        return;

    bool need_nt     = (esp_nt_enabled_setting.value == 1);
    bool need_armor  = (esp_armor_enabled_setting.value == 1);
    bool need_held   = (esp_held_enabled_setting.value == 1);
    bool need_equip  = need_armor || need_held;
    bool need_ench   = (need_armor && esp_armor_enchants_setting.value == 1) ||
                       (need_held && esp_held_enchants_setting.value == 1);

    // Lazy-init cached RenderItem global ref when Armor or Held Item is active
    if (need_equip && !s_esp_render_item) {
        void *ri = (**(int **)ctx->jvm)
                       ? java_get_minecraft_render_item(ctx->jvm, ctx->minecraft)
                       : java_new_render_item(ctx->jvm);
        if (ri) {
            s_esp_render_item = (*env)->NewGlobalRef(env, (jobject)ri);
            (*env)->DeleteLocalRef(env, (jobject)ri);
        }
    }

    void *rm   = java_get_minecraft_render_manager(ctx->jvm, ctx->minecraft);
    void *font = rm ? java_get_render_manager_text_renderer(ctx->jvm, rm) : nullptr;
    void *key_id  = need_ench ? (*env)->NewStringUTF(env, str_id_in_name_tags) : nullptr;
    void *key_lvl = need_ench ? (*env)->NewStringUTF(env, str_lvl_in_name_tags) : nullptr;

    Vec3 position = java_get_entity_pos_x(ctx->jvm, ctx->player);
    void *list = java_get_world_player_entities(ctx->jvm, ctx->world);
    int skip = player_esp_hide_friendlies * 5 + 2;
    void *combat_target = get_refill_state();
    void *gs = (esp_nt_own_setting.value == 1) ? get_game_settings(ctx->jvm, ctx->minecraft) : nullptr;
    bool allow_self_f5 = gs ? (java_get_game_settings_third_person_view(ctx->jvm, gs) != 0) : false;
    if (gs) (*env)->DeleteLocalRef(env, (jobject)gs);

    int list_n = list ? java_call_list_size(ctx->jvm, list) : 0;
    for (int i = 0; i < list_n; i++) {
        void *element = java_call_list_get(ctx->jvm, list, i);
        if (!element) continue;
        bool is_self = ((*env)->IsSameObject(env, (jobject)ctx->player, (jobject)element) != 0);
        if (is_self && !allow_self_f5) {
            (*env)->DeleteLocalRef(env, (jobject)element);
            continue;
        }
        int flags = entity_flags_get(ctx->jvm, element);
        if (!is_self && (flags & skip)) {
            (*env)->DeleteLocalRef(env, (jobject)element);
            continue;
        }
        if (java_get_entity_is_dead(ctx->jvm, element)) {
            (*env)->DeleteLocalRef(env, (jobject)element);
            continue;
        }
        Vec3 pos = java_get_entity_pos_x(ctx->jvm, element);
        double d2 = vec3_distance_sq(pos, position);
        if (!is_self && d2 > (double)(player_esp_range * player_esp_range)) {
            (*env)->DeleteLocalRef(env, (jobject)element);
            continue;
        }

        unsigned char role_bits = 0;
        if (!is_self && combat_target && (*env)->IsSameObject(env, (jobject)element, (jobject)combat_target))
            role_bits |= 1u;
        if (!is_self && (flags & 5))
            role_bits |= 2u;
        if (is_self)
            role_bits |= 4u;

        unsigned long long idx = player_esp_target_count;
        Player *p = &player_esp_targets[idx];
        PlayerExtra *ex = &s_extras[idx];
        __builtin_memset(ex, 0, sizeof(PlayerExtra));

        p->pos    = pos;
        p->prev   = java_get_entity_prev_pos_x(ctx->jvm, element);
        p->color  = minecraft_color_code_to_rgb(entity_name_colour(ctx->jvm, element));
        p->dist2  = (float)d2;
        p->hurt   = java_get_entity_living_base_hurt_time(ctx->jvm, element);
        p->target = role_bits;

        float raw_hp = java_call_entity_living_base_get_health(ctx->jvm, element);
        float abs_hp = java_call_entity_player_get_absorption_amount(ctx->jvm, element);
        if (abs_hp < 0.0f) abs_hp = 0.0f;
        float max_hp = java_call_entity_living_base_get_max_health(ctx->jvm, element);
        float total  = max_hp + abs_hp;
        p->health = total != 0.0f ? limit_rotation_delta(0.0f, 1.0f, (raw_hp + abs_hp) / total) : 0.0f;
        p->absorb = raw_hp != 0.0f ? limit_rotation_delta(0.0f, 1.0f, abs_hp / raw_hp) : 0.0f;

        if (need_equip) {
            ex->ent_ref = (*env)->NewGlobalRef(env, (jobject)element);
            for (int k = 0; k < 5; k++) {
                bool want_slot = (k == 0) ? need_held : need_armor;
                if (!want_slot) continue;
                void *stack = java_call_entity_player_get_equipment_in_slot(ctx->jvm, element, k);
                if (!stack) continue;
                ex->has_slot[k] = 1;

                bool slot_ench = (k == 0) ? (esp_held_enchants_setting.value == 1)
                                          : (esp_armor_enchants_setting.value == 1);
                if (slot_ench && key_id && key_lvl) {
                    void *tags = java_call_item_stack_get_enchantment_tag_list(ctx->jvm, stack);
                    if (tags) {
                        int tc = java_call_nbttag_list_tag_count(ctx->jvm, tags);
                        int cnt = tc < 25 ? tc : 25;
                        int filled = 0;
                        for (int j = 0; j < cnt; j++) {
                            void *tag = java_call_nbttag_list_get_compound_tag_at(ctx->jvm, tags, j);
                            if (!tag) continue;
                            unsigned short eid = (unsigned short)java_jni_call_short_method_nbttag_compound_get_short(ctx->jvm, tag, key_id);
                            short lvl = java_jni_call_short_method_nbttag_compound_get_short(ctx->jvm, tag, key_lvl);
                            (*env)->DeleteLocalRef(env, (jobject)tag);
                            if (eid > 0x3e || ((0x1ff0fff0ffc0fe00ull >> eid) & 1ull))
                                continue;
                            if (lvl < 0) lvl = 0;
                            if (lvl > 99) lvl = 99;
                            s_ench_tmp[filled].id  = eid;
                            s_ench_tmp[filled].lvl = (unsigned short)lvl;
                            filled++;
                        }
                        (*env)->DeleteLocalRef(env, (jobject)tags);
                        if (filled > 1) {
                            libc_qsort(s_ench_tmp, (unsigned long long)filled, sizeof(EnchantRec), compare_key_table);
                        }
                        int shown = filled < 4 ? filled : 4;
                        for (int j = 0; j < shown; j++) {
                            unsigned eid = s_ench_tmp[j].id;
                            const char *abbr = eid <= 0x3e ? ptr_to_str_pr[eid] : nullptr;
                            if (!abbr) continue;
                            log_fmt(s_ench_buf, sizeof(s_ench_buf), fmt_str_int, abbr, (int)(short)s_ench_tmp[j].lvl);
                            jstring js = (*env)->NewStringUTF(env, s_ench_buf);
                            if (js) {
                                ex->ench_refs[k][ex->ench_cnt[k]++] = (*env)->NewGlobalRef(env, js);
                                (*env)->DeleteLocalRef(env, js);
                            }
                        }
                    }
                }
                (*env)->DeleteLocalRef(env, (jobject)stack);
            }
        }

        // Build finely-split Nametag string ([HP] [Cheat] [Name] [IRC] [Dist])
        if (need_nt && font) {
            Builder sb;
            buffer_init(&sb, s_nt_buf, (int)sizeof(s_nt_buf));
            bool has_any = false;

            // 1. Health text (HP or Hearts + optional Absorption)
            if (esp_nt_show_hp_setting.value == 1) {
                float hp_v  = esp_clampf(raw_hp, 0.0f, 999.0f);
                float abs_v = esp_clampf(abs_hp, 0.0f, 99.0f);
                char hc = esp_tier(hp_v, 10.0f, 15.0f);
                int hearts = (esp_nt_hp_fmt_setting.value == 1) ? 1 : 0;
                if (hearts) { hp_v *= 0.5f; abs_v *= 0.5f; }
                buffer_printf(&sb, "\xc2\xa7%c%.*f", hc, hearts, (double)hp_v);
                if (esp_nt_show_absorb_setting.value == 1 && abs_v > 0.05f) {
                    buffer_printf(&sb, "\xc2\xa7""6+%.*f", hearts, (double)abs_v);
                }
                if (hearts) buffer_append(&sb, "\xc2\xa7""c\xe2\x9d\xa4");
                buffer_append(&sb, "\xc2\xa7""r");
                has_any = true;
            }

            // 2. Cheat tag
            if (esp_nt_show_tags_setting.value == 1 && (flags & 0x10)) {
                if (has_any) buffer_push_char(&sb, ' ');
                buffer_append(&sb, "\xc2\xa7""c(Cheat)\xc2\xa7""r");
                has_any = true;
            }

            // 3. Player Name (Display Name or clean IGN)
            void *cmd_name = java_call_entity_get_command_sender_name(ctx->jvm, element);
            if (esp_nt_show_name_setting.value == 1) {
                if (has_any) buffer_push_char(&sb, ' ');
                if (esp_nt_display_name_setting.value == 1) {
                    void *comp = java_call_entity_get_formatted_command_sender_name(ctx->jvm, element);
                    void *fmt_n = comp ? java_call_ichat_component_get_formatted_text(ctx->jvm, comp) : nullptr;
                    if (comp) (*env)->DeleteLocalRef(env, (jobject)comp);
                    if (fmt_n) {
                        const char *s = (*env)->GetStringUTFChars(env, (jstring)fmt_n, nullptr);
                        if (s) {
                            buffer_append(&sb, s);
                            (*env)->ReleaseStringUTFChars(env, (jstring)fmt_n, s);
                        }
                        (*env)->DeleteLocalRef(env, (jobject)fmt_n);
                        has_any = true;
                    } else if (cmd_name) {
                        const char *s = (*env)->GetStringUTFChars(env, (jstring)cmd_name, nullptr);
                        if (s) {
                            buffer_append(&sb, s);
                            (*env)->ReleaseStringUTFChars(env, (jstring)cmd_name, s);
                        }
                        has_any = true;
                    }
                } else if (cmd_name) {
                    const char *s = (*env)->GetStringUTFChars(env, (jstring)cmd_name, nullptr);
                    if (s) {
                        for (int k = 0; s[k] && k < 48; ) {
                            if ((unsigned char)s[k] == 0xc2 && (unsigned char)s[k + 1] == 0xa7) {
                                k += s[k + 2] ? 3 : 2;
                                continue;
                            }
                            buffer_push_char(&sb, s[k++]);
                        }
                        (*env)->ReleaseStringUTFChars(env, (jstring)cmd_name, s);
                    }
                    has_any = true;
                }
            }

            // 4. IRC User Tag
            if (esp_nt_show_tags_setting.value == 1 && cmd_name) {
                const char *ign_s = (*env)->GetStringUTFChars(env, (jstring)cmd_name, nullptr);
                if (ign_s) {
                    char sl_user[64];
                    int sl_admin = 0;
                    if (StarlineIrc_FindUser(ign_s, sl_user, &sl_admin)) {
                        char ic = sl_admin ? 'c' : 'b';
                        buffer_printf(&sb, " \xc2\xa7""7(\xc2\xa7%c""Starline\xc2\xa7""7)(\xc2\xa7%c%s\xc2\xa7""7)\xc2\xa7""r",
                                      ic, ic, sl_user);
                        has_any = true;
                    }
                    (*env)->ReleaseStringUTFChars(env, (jstring)cmd_name, ign_s);
                }
            }
            if (cmd_name) (*env)->DeleteLocalRef(env, (jobject)cmd_name);

            // 5. Distance suffix
            if (esp_nt_show_dist_setting.value == 1 && !is_self) {
                float d = esp_sqrtf((float)d2);
                if (has_any) buffer_push_char(&sb, ' ');
                buffer_printf(&sb, "\xc2\xa7""r\xc2\xa7%c%.0fm", esp_tier(d, 10.0f, 20.0f), (double)d);
                has_any = true;
            }

            if (has_any && buffer_terminate(&sb)) {
                jstring js = (*env)->NewStringUTF(env, s_nt_buf);
                if (js) {
                    ex->name_ref = (*env)->NewGlobalRef(env, js);
                    ex->name_w   = java_call_font_renderer_get_string_width(ctx->jvm, font, ex->name_ref);
                    (*env)->DeleteLocalRef(env, js);
                }
            }
        }

        (*env)->DeleteLocalRef(env, (jobject)element);
        player_esp_target_count++;
        s_extra_count = player_esp_target_count;
        if (player_esp_target_count == 100)
            break;
    }

    if (key_id)  (*env)->DeleteLocalRef(env, (jobject)key_id);
    if (key_lvl) (*env)->DeleteLocalRef(env, (jobject)key_lvl);
    if (list)    (*env)->DeleteLocalRef(env, (jobject)list);
    if (font)    (*env)->DeleteLocalRef(env, (jobject)font);
    if (rm)      (*env)->DeleteLocalRef(env, (jobject)rm);

    // Sort BOTH player_esp_targets[] and s_extras[] together far-to-near (painter's order!)
    for (unsigned long long i = 1; i < player_esp_target_count; i++) {
        Player      kp = player_esp_targets[i];
        PlayerExtra ke = s_extras[i];
        long long j = (long long)i - 1;
        while (j >= 0 && player_esp_targets[j].dist2 < kp.dist2) {
            player_esp_targets[j + 1] = player_esp_targets[j];
            s_extras[j + 1]           = s_extras[j];
            j--;
        }
        player_esp_targets[j + 1] = kp;
        s_extras[j + 1]           = ke;
    }
}

// =========================================================================
// Independent 3D Box Render Pass (World Space — freely combines with all 2D layers)
// =========================================================================
extern "C" void player_esp_render_mode_1(Render3d *h) {
    if (!h || !player_esp_target_count || esp_3d_enabled_setting.value != 1)
        return;
    if (!pGlBegin || !pGlEnd || !pGlVertex3f || !pGlColor4f || !pGlEnable || !pGlDisable)
        return;

    GLint prev_prog = 0;
    if (pGlGetIntegerv) ((esp_glGetIntegerv_t)pGlGetIntegerv)(0x8B8D, &prev_prog);
    if (prev_prog != 0 && pGlUseProgram) ((esp_glUseProgram_t)pGlUseProgram)(0);

    GLboolean prev_tex   = pGlIsEnabled ? ((esp_glIsEnabled_t)pGlIsEnabled)(0x0DE1) : 0;
    GLboolean prev_depth = pGlIsEnabled ? ((esp_glIsEnabled_t)pGlIsEnabled)(0x0B71) : 1;
    GLboolean prev_cull  = pGlIsEnabled ? ((esp_glIsEnabled_t)pGlIsEnabled)(0x0B44) : 0;
    GLboolean prev_alpha = pGlIsEnabled ? ((esp_glIsEnabled_t)pGlIsEnabled)(0x0BC0) : 0;
    GLboolean prev_light = pGlIsEnabled ? ((esp_glIsEnabled_t)pGlIsEnabled)(0x0B50) : 0;
    GLboolean prev_fog   = pGlIsEnabled ? ((esp_glIsEnabled_t)pGlIsEnabled)(0x0B60) : 0;
    GLboolean prev_blend = pGlIsEnabled ? ((esp_glIsEnabled_t)pGlIsEnabled)(0x0BE2) : 0;
    GLboolean prev_dmask = 1;
    if (pGlGetBooleanv) ((esp_glGetBooleanv_t)pGlGetBooleanv)(0x0B72, &prev_dmask);
    GLfloat prev_lw = 1.0f;
    if (pGlGetFloatv) ((esp_glGetFloatv_t)pGlGetFloatv)(0x0B21, &prev_lw);

    ((esp_glDisable_t)pGlDisable)(0x0DE1);
    ((esp_glDisable_t)pGlDisable)(0x0B71);
    ((esp_glDisable_t)pGlDisable)(0x0B44);
    ((esp_glDisable_t)pGlDisable)(0x0BC0);
    ((esp_glDisable_t)pGlDisable)(0x0B50);
    ((esp_glDisable_t)pGlDisable)(0x0B60);
    ((esp_glEnable_t)pGlEnable)(0x0BE2);
    if (pGlBlendFuncSeparate) ((esp_glBlendFuncSeparate_t)pGlBlendFuncSeparate)(0x0302, 0x0303, 1, 0x0303);
    else if (pGlBlendFunc)    ((esp_glBlendFunc_t)pGlBlendFunc)(0x0302, 0x0303);
    if (pGlDepthMask) ((esp_glDepthMask_t)pGlDepthMask)(0);

    const float partial    = h->partial;
    const float lw         = esp_clampf(esp_3d_width_setting.value, 1.0f, 5.0f);
    const float line_alpha = esp_clampf(esp_3d_alpha_setting.value * 0.01f, 0.05f, 1.0f);
    const float fill_alpha = esp_clampf(esp_3d_fill_alpha_setting.value * 0.01f, 0.02f, 0.90f);
    const bool  fill_on    = (esp_3d_fill_enabled_setting.value == 1);
    const bool  team_col   = (esp_3d_team_color_setting.value == 1);

    if (pGlLineWidth) ((esp_glLineWidth_t)pGlLineWidth)(lw);

    for (unsigned long long i = 0; i < player_esp_target_count; i++) {
        const Player *p = &player_esp_targets[i];
        if (p->target & 4u) continue; // skip self F5 entry for 3D box
        Vec3 r = vec3_sub(vec3_lerp(p->prev, p->pos, partial), h->cam);
        float x0 = (float)r.x - BOX_HALF_WIDTH, x1 = (float)r.x + BOX_HALF_WIDTH;
        float y0 = (float)r.y,                  y1 = (float)r.y + BOX_HEIGHT;
        float z0 = (float)r.z - BOX_HALF_WIDTH, z1 = (float)r.z + BOX_HALF_WIDTH;

        if (fill_on) {
            float fr, fg, fb;
            esp_resolve_layer_color(p, partial, esp_3d_fill_color_setting, team_col, fr, fg, fb);
            ((esp_glColor4f_t)pGlColor4f)(fr, fg, fb, fill_alpha);
            ((esp_glBegin_t)pGlBegin)(0x0007);
            ((esp_glVertex3f_t)pGlVertex3f)(x0, y0, z1); ((esp_glVertex3f_t)pGlVertex3f)(x1, y0, z1);
            ((esp_glVertex3f_t)pGlVertex3f)(x1, y1, z1); ((esp_glVertex3f_t)pGlVertex3f)(x0, y1, z1);
            ((esp_glVertex3f_t)pGlVertex3f)(x1, y0, z0); ((esp_glVertex3f_t)pGlVertex3f)(x0, y0, z0);
            ((esp_glVertex3f_t)pGlVertex3f)(x0, y1, z0); ((esp_glVertex3f_t)pGlVertex3f)(x1, y1, z0);
            ((esp_glVertex3f_t)pGlVertex3f)(x0, y0, z0); ((esp_glVertex3f_t)pGlVertex3f)(x0, y0, z1);
            ((esp_glVertex3f_t)pGlVertex3f)(x0, y1, z1); ((esp_glVertex3f_t)pGlVertex3f)(x0, y1, z0);
            ((esp_glVertex3f_t)pGlVertex3f)(x1, y0, z1); ((esp_glVertex3f_t)pGlVertex3f)(x1, y0, z0);
            ((esp_glVertex3f_t)pGlVertex3f)(x1, y1, z0); ((esp_glVertex3f_t)pGlVertex3f)(x1, y1, z1);
            ((esp_glVertex3f_t)pGlVertex3f)(x0, y1, z1); ((esp_glVertex3f_t)pGlVertex3f)(x1, y1, z1);
            ((esp_glVertex3f_t)pGlVertex3f)(x1, y1, z0); ((esp_glVertex3f_t)pGlVertex3f)(x0, y1, z0);
            ((esp_glVertex3f_t)pGlVertex3f)(x0, y0, z0); ((esp_glVertex3f_t)pGlVertex3f)(x1, y0, z0);
            ((esp_glVertex3f_t)pGlVertex3f)(x1, y0, z1); ((esp_glVertex3f_t)pGlVertex3f)(x0, y0, z1);
            ((esp_glEnd_t)pGlEnd)();
        }

        float lr, lg, lb;
        esp_resolve_layer_color(p, partial, esp_3d_color_setting, team_col, lr, lg, lb);
        ((esp_glColor4f_t)pGlColor4f)(lr, lg, lb, line_alpha);
        ((esp_glBegin_t)pGlBegin)(0x0001);
        ((esp_glVertex3f_t)pGlVertex3f)(x0, y0, z0); ((esp_glVertex3f_t)pGlVertex3f)(x1, y0, z0);
        ((esp_glVertex3f_t)pGlVertex3f)(x1, y0, z0); ((esp_glVertex3f_t)pGlVertex3f)(x1, y0, z1);
        ((esp_glVertex3f_t)pGlVertex3f)(x1, y0, z1); ((esp_glVertex3f_t)pGlVertex3f)(x0, y0, z1);
        ((esp_glVertex3f_t)pGlVertex3f)(x0, y0, z1); ((esp_glVertex3f_t)pGlVertex3f)(x0, y0, z0);
        ((esp_glVertex3f_t)pGlVertex3f)(x0, y1, z0); ((esp_glVertex3f_t)pGlVertex3f)(x1, y1, z0);
        ((esp_glVertex3f_t)pGlVertex3f)(x1, y1, z0); ((esp_glVertex3f_t)pGlVertex3f)(x1, y1, z1);
        ((esp_glVertex3f_t)pGlVertex3f)(x1, y1, z1); ((esp_glVertex3f_t)pGlVertex3f)(x0, y1, z1);
        ((esp_glVertex3f_t)pGlVertex3f)(x0, y1, z1); ((esp_glVertex3f_t)pGlVertex3f)(x0, y1, z0);
        ((esp_glVertex3f_t)pGlVertex3f)(x0, y0, z0); ((esp_glVertex3f_t)pGlVertex3f)(x0, y1, z0);
        ((esp_glVertex3f_t)pGlVertex3f)(x1, y0, z0); ((esp_glVertex3f_t)pGlVertex3f)(x1, y1, z0);
        ((esp_glVertex3f_t)pGlVertex3f)(x1, y0, z1); ((esp_glVertex3f_t)pGlVertex3f)(x1, y1, z1);
        ((esp_glVertex3f_t)pGlVertex3f)(x0, y0, z1); ((esp_glVertex3f_t)pGlVertex3f)(x0, y1, z1);
        ((esp_glEnd_t)pGlEnd)();
    }

    if (pGlLineWidth) ((esp_glLineWidth_t)pGlLineWidth)(prev_lw > 0.1f ? prev_lw : 1.0f);
    if (pGlDepthMask) ((esp_glDepthMask_t)pGlDepthMask)(prev_dmask);
    if (prev_tex)   ((esp_glEnable_t)pGlEnable)(0x0DE1);
    if (prev_depth) ((esp_glEnable_t)pGlEnable)(0x0B71);
    if (prev_cull)  ((esp_glEnable_t)pGlEnable)(0x0B44);
    if (prev_alpha) ((esp_glEnable_t)pGlEnable)(0x0BC0);
    if (prev_light) ((esp_glEnable_t)pGlEnable)(0x0B50);
    if (prev_fog)   ((esp_glEnable_t)pGlEnable)(0x0B60);
    if (!prev_blend)((esp_glDisable_t)pGlDisable)(0x0BE2);
    if (prev_prog != 0 && pGlUseProgram) ((esp_glUseProgram_t)pGlUseProgram)((GLuint)prev_prog);
}

// =========================================================================
// Unified 2D Pass: 2D Box + Health Bar + Nametags + Armor Icons + Held Item
// =========================================================================
static inline void esp_draw_quad2d(float x0, float y0, float x1, float y1,
                                   float r, float g, float b, float a) {
    if (x1 <= x0 || y1 <= y0) return;
    ((esp_glColor4f_t)pGlColor4f)(r, g, b, a);
    ((esp_glBegin_t)pGlBegin)(0x0007);
    ((esp_glVertex2f_t)pGlVertex2f)(x0, y0);
    ((esp_glVertex2f_t)pGlVertex2f)(x0, y1);
    ((esp_glVertex2f_t)pGlVertex2f)(x1, y1);
    ((esp_glVertex2f_t)pGlVertex2f)(x1, y0);
    ((esp_glEnd_t)pGlEnd)();
}

static inline void esp_draw_box_full2d(float x0, float y0, float x1, float y1,
                                       float lw, float r, float g, float b, float a) {
    esp_draw_quad2d(x0,      y0,      x1,      y0 + lw, r, g, b, a);
    esp_draw_quad2d(x0,      y1 - lw, x1,      y1,      r, g, b, a);
    esp_draw_quad2d(x0,      y0 + lw, x0 + lw, y1 - lw, r, g, b, a);
    esp_draw_quad2d(x1 - lw, y0 + lw, x1,      y1 - lw, r, g, b, a);
}

static inline void esp_draw_box_corners2d(float x0, float y0, float x1, float y1,
                                          float lw, float r, float g, float b, float a, float pad) {
    float bw = x1 - x0, bh = y1 - y0;
    float lx = esp_clampf(bw * 0.26f, lw + 3.0f, bw * 0.45f);
    float ly = esp_clampf(bh * 0.22f, lw + 3.0f, bh * 0.45f);
    float t  = lw + pad * 2.0f;
    esp_draw_quad2d(x0 - pad, y0 - pad, x0 + lx + pad, y0 - pad + t, r, g, b, a);
    esp_draw_quad2d(x0 - pad, y0 - pad, x0 - pad + t, y0 + ly + pad, r, g, b, a);
    esp_draw_quad2d(x1 - lx - pad, y0 - pad, x1 + pad, y0 - pad + t, r, g, b, a);
    esp_draw_quad2d(x1 + pad - t, y0 - pad, x1 + pad, y0 + ly + pad, r, g, b, a);
    esp_draw_quad2d(x0 - pad, y1 + pad - t, x0 + lx + pad, y1 + pad, r, g, b, a);
    esp_draw_quad2d(x0 - pad, y1 - ly - pad, x0 - pad + t, y1 + pad, r, g, b, a);
    esp_draw_quad2d(x1 - lx - pad, y1 + pad - t, x1 + pad, y1 + pad, r, g, b, a);
    esp_draw_quad2d(x1 + pad - t, y1 - ly - pad, x1 + pad, y1 + pad, r, g, b, a);
}

static inline void esp_anchor_box(unsigned side, float x0, float y0, float x1, float y1,
                                  float ew, float eh, float gap, float ox, float oy, float off_sc,
                                  float *ax, float *ay) {
    float cx = (x0 + x1) * 0.5f;
    float cy = (y0 + y1) * 0.5f;
    if (side == 0)      { *ax = x0 - gap - ew;   *ay = cy - eh * 0.5f; }
    else if (side == 1) { *ax = x1 + gap;        *ay = cy - eh * 0.5f; }
    else if (side == 2) { *ax = cx - ew * 0.5f;  *ay = y1 + gap;       }
    else                { *ax = cx - ew * 0.5f;  *ay = y0 - gap - eh;  }
    *ax += ox * off_sc;
    *ay += oy * off_sc;
}

struct EyePt { float x, y, z, w; };
struct ProjPlayer {
    bool  valid;
    float x0, y0, x1, y1;
    float off_sc;
    float dist;
    float nt_x, nt_y, nt_w, nt_h, nt_sc;
    float ar_x, ar_y, ar_w, ar_h, ar_slot, ar_cnt;
    float hl_x, hl_y, hl_slot;
};
static ProjPlayer s_proj[100];

static inline bool esp_project_eye_point(const float *proj, float vw, float vh,
                                         const EyePt &e, float *ox, float *oy) {
    float cx = proj[0] * e.x + proj[4] * e.y + proj[8]  * e.z + proj[12] * e.w;
    float cy = proj[1] * e.x + proj[5] * e.y + proj[9]  * e.z + proj[13] * e.w;
    float cz = proj[2] * e.x + proj[6] * e.y + proj[10] * e.z + proj[14] * e.w;
    float cw = proj[3] * e.x + proj[7] * e.y + proj[11] * e.z + proj[15] * e.w;
    if (cw <= 1e-4f) return false;
    float inv_w = 0.5f / cw;
    float nz = cz * inv_w + 0.5f;
    if (nz <= 0.0f || nz >= 1.0f) return false;
    *ox = (cx * inv_w + 0.5f) * vw;
    *oy = vh - (cy * inv_w + 0.5f) * vh;
    return true;
}

extern "C" void player_esp_render_mode_0(Render2d *h) {
    const bool draw_2d    = (esp_2d_enabled_setting.value == 1);
    const bool draw_hp    = (player_esp_health_bar == 1);
    const bool draw_nt    = (esp_nt_enabled_setting.value == 1);
    const bool draw_armor = (esp_armor_enabled_setting.value == 1);
    const bool draw_held  = (esp_held_enabled_setting.value == 1);
    if (!h || !player_esp_target_count || (!draw_2d && !draw_hp && !draw_nt && !draw_armor && !draw_held))
        return;
    if (!h->mv || !h->proj || h->width < 2.0f || h->height < 2.0f)
        return;
    if (h->proj[15] > 0.5f || h->proj[15] < -0.5f)
        return;
    if (!pGlBegin || !pGlEnd || !pGlVertex2f || !pGlColor4f || !pGlEnable || !pGlDisable)
        return;

    // Save & sanitize GL state
    GLint prev_prog = 0;
    if (pGlGetIntegerv) ((esp_glGetIntegerv_t)pGlGetIntegerv)(0x8B8D, &prev_prog);
    if (prev_prog != 0 && pGlUseProgram) ((esp_glUseProgram_t)pGlUseProgram)(0);

    GLboolean prev_tex   = pGlIsEnabled ? ((esp_glIsEnabled_t)pGlIsEnabled)(0x0DE1) : 0;
    GLboolean prev_depth = pGlIsEnabled ? ((esp_glIsEnabled_t)pGlIsEnabled)(0x0B71) : 0;
    GLboolean prev_cull  = pGlIsEnabled ? ((esp_glIsEnabled_t)pGlIsEnabled)(0x0B44) : 0;
    GLboolean prev_alpha = pGlIsEnabled ? ((esp_glIsEnabled_t)pGlIsEnabled)(0x0BC0) : 0;
    GLboolean prev_light = pGlIsEnabled ? ((esp_glIsEnabled_t)pGlIsEnabled)(0x0B50) : 0;
    GLboolean prev_fog   = pGlIsEnabled ? ((esp_glIsEnabled_t)pGlIsEnabled)(0x0B60) : 0;
    GLboolean prev_blend = pGlIsEnabled ? ((esp_glIsEnabled_t)pGlIsEnabled)(0x0BE2) : 1;

    ((esp_glDisable_t)pGlDisable)(0x0DE1);
    ((esp_glDisable_t)pGlDisable)(0x0B71);
    ((esp_glDisable_t)pGlDisable)(0x0B44);
    ((esp_glDisable_t)pGlDisable)(0x0BC0);
    ((esp_glDisable_t)pGlDisable)(0x0B50);
    ((esp_glDisable_t)pGlDisable)(0x0B60);
    ((esp_glEnable_t)pGlEnable)(0x0BE2);
    if (pGlBlendFuncSeparate) ((esp_glBlendFuncSeparate_t)pGlBlendFuncSeparate)(0x0302, 0x0303, 1, 0x0303);
    else if (pGlBlendFunc)    ((esp_glBlendFunc_t)pGlBlendFunc)(0x0302, 0x0303);

    static const unsigned char kBoxEdges[12][2] = {
        {0, 1}, {1, 3}, {3, 2}, {2, 0},
        {4, 5}, {5, 7}, {7, 6}, {6, 4},
        {0, 4}, {1, 5}, {2, 6}, {3, 7}
    };

    const float *m      = h->mv;
    const float *proj   = h->proj;
    const float vw      = h->width;
    const float vh      = h->height;
    const float partial = h->partial;
    const float kNearZ  = -0.08f;
    const float dpi_sc  = esp_clampf(vh / 640.0f, 1.0f, 2.5f);

    // Pre-read settings
    const float lw2      = esp_clampf(esp_2d_width_setting.value, 1.0f, 6.0f);
    const float a2       = esp_clampf(esp_2d_alpha_setting.value * 0.01f, 0.05f, 1.0f);
    const float fa2      = esp_clampf(esp_2d_fill_alpha_setting.value * 0.01f, 0.02f, 0.90f);
    const bool  fill2    = (esp_2d_fill_enabled_setting.value == 1);
    const bool  out2     = (esp_2d_outline_setting.value == 1);
    const bool  team2    = (esp_2d_team_color_setting.value == 1);
    const bool  corners2 = (esp_2d_style_setting.value == 1);

    const unsigned hp_side = esp_hp_side_setting.value & 3u;
    const float hp_w       = esp_clampf(esp_hp_width_setting.value, 1.5f, 8.0f);
    const bool  hp_custom  = (esp_hp_color_mode_setting.value == 1);
    const bool  hp_absorb  = (esp_hp_absorb_setting.value == 1);
    const bool  hp_outline = (esp_hp_outline_setting.value == 1);

    const unsigned nt_side   = esp_nt_side_setting.value & 3u;
    const float nt_scale_cfg = esp_clampf(esp_nt_scale_setting.value, 0.55f, 1.80f);
    const bool  nt_dist_sc   = (esp_nt_dist_scale_setting.value == 1);
    const bool  nt_bg_on     = (esp_nt_bg_setting.value == 1);
    const float nt_bg_a      = esp_clampf(esp_nt_bg_alpha_setting.value * 0.01f, 0.0f, 0.95f);
    const bool  nt_bdr_on    = (esp_nt_border_setting.value == 1);
    const float nt_bdr_a     = esp_clampf(esp_nt_border_alpha_setting.value * 0.01f, 0.05f, 1.0f);

    const unsigned ar_side   = esp_armor_side_setting.value & 3u;
    const float ar_scale_cfg = esp_clampf(esp_armor_scale_setting.value, 0.50f, 1.60f);
    const bool  ar_bg_on     = (esp_armor_bg_setting.value == 1);
    const bool  ar_dur_on    = (esp_armor_durability_setting.value == 1);
    const bool  ar_ench_on   = (esp_armor_enchants_setting.value == 1);

    const unsigned hl_side   = esp_held_side_setting.value & 3u;
    const float hl_scale_cfg = esp_clampf(esp_held_scale_setting.value, 0.50f, 1.60f);
    const bool  hl_bg_on     = (esp_held_bg_setting.value == 1);
    const bool  hl_ov_on     = (esp_held_overlay_setting.value == 1);
    const bool  hl_ench_on   = (esp_held_enchants_setting.value == 1);

    unsigned long long count = player_esp_target_count;
    if (count > 100) count = 100;

    // ---- PASS A: Project all players & draw ALL pure-GL Quads (2D Box, HP Bar, Nametag/Armor/Held BGs) ----
    for (unsigned long long i = 0; i < count; i++) {
        __builtin_memset(&s_proj[i], 0, sizeof(ProjPlayer));
        const Player *p = &player_esp_targets[i];
        const PlayerExtra *ex = (i < s_extra_count) ? &s_extras[i] : nullptr;
        Vec3 r = vec3_sub(vec3_lerp(p->prev, p->pos, partial), h->cam);

        EyePt eye[8];
        for (int k = 0; k < 8; k++) {
            float wx = (float)(r.x + player_esp_box_corners_around_feet[k].x);
            float wy = (float)(r.y + player_esp_box_corners_around_feet[k].y);
            float wz = (float)(r.z + player_esp_box_corners_around_feet[k].z);
            eye[k].x = m[0] * wx + m[4] * wy + m[8]  * wz + m[12];
            eye[k].y = m[1] * wx + m[5] * wy + m[9]  * wz + m[13];
            eye[k].z = m[2] * wx + m[6] * wy + m[10] * wz + m[14];
            eye[k].w = m[3] * wx + m[7] * wy + m[11] * wz + m[15];
        }

        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        int valid = 0;
        for (int k = 0; k < 8; k++) {
            if (eye[k].z < kNearZ) {
                float sx, sy;
                if (esp_project_eye_point(proj, vw, vh, eye[k], &sx, &sy)) {
                    if (sx < x0) x0 = sx;
                    if (sx > x1) x1 = sx;
                    if (sy < y0) y0 = sy;
                    if (sy > y1) y1 = sy;
                    valid++;
                }
            }
        }
        if (valid > 0 && valid < 8) {
            for (int e = 0; e < 12; e++) {
                const EyePt &a = eye[kBoxEdges[e][0]];
                const EyePt &b = eye[kBoxEdges[e][1]];
                if ((a.z < kNearZ) != (b.z < kNearZ)) {
                    float dz = b.z - a.z;
                    if (dz > 1e-5f || dz < -1e-5f) {
                        float t = (kNearZ - a.z) / dz;
                        EyePt c = {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, kNearZ, a.w + (b.w - a.w) * t};
                        float sx, sy;
                        if (esp_project_eye_point(proj, vw, vh, c, &sx, &sy)) {
                            if (sx < x0) x0 = sx;
                            if (sx > x1) x1 = sx;
                            if (sy < y0) y0 = sy;
                            if (sy > y1) y1 = sy;
                        }
                    }
                }
            }
        }
        if (valid == 0) continue;
        if (x1 < -48.0f || x0 > vw + 48.0f || y1 < -48.0f || y0 > vh + 48.0f) continue;
        if (x1 - x0 < 1.0f || y1 - y0 < 1.0f) continue;

        float bx0 = esp_clampf(x0, -64.0f, vw + 64.0f);
        float bx1 = esp_clampf(x1, -64.0f, vw + 64.0f);
        float by0 = esp_clampf(y0, -64.0f, vh + 64.0f);
        float by1 = esp_clampf(y1, -64.0f, vh + 64.0f);
        float bh  = by1 - by0;
        float dist = esp_sqrtf(p->dist2);
        float off_sc = esp_clampf(bh / 190.0f, 0.42f, 1.80f);

        ProjPlayer &pr = s_proj[i];
        pr.valid  = true;
        pr.x0 = bx0; pr.y0 = by0; pr.x1 = bx1; pr.y1 = by1;
        pr.off_sc = off_sc;
        pr.dist   = dist;

        bool is_self = (p->target & 4u) != 0;

        // 1. 2D Box
        if (draw_2d && !is_self) {
            if (fill2) {
                float fr, fg, fb;
                esp_resolve_layer_color(p, partial, esp_2d_fill_color_setting, team2, fr, fg, fb);
                esp_draw_quad2d(bx0, by0, bx1, by1, fr, fg, fb, fa2);
            }
            float cr, cg, cb;
            esp_resolve_layer_color(p, partial, esp_2d_color_setting, team2, cr, cg, cb);
            if (corners2) {
                if (out2) esp_draw_box_corners2d(bx0, by0, bx1, by1, lw2, 0.0f, 0.0f, 0.0f, 0.72f * a2, 1.0f);
                esp_draw_box_corners2d(bx0, by0, bx1, by1, lw2, cr, cg, cb, a2, 0.0f);
            } else {
                if (out2) esp_draw_box_full2d(bx0 - 1.0f, by0 - 1.0f, bx1 + 1.0f, by1 + 1.0f, lw2 + 2.0f, 0.0f, 0.0f, 0.0f, 0.70f * a2);
                esp_draw_box_full2d(bx0, by0, bx1, by1, lw2, cr, cg, cb, a2);
            }
        }

        // 2. Health Bar (4 sides + free drag offset)
        if (draw_hp && !is_self) {
            float hp = esp_clampf(p->health, 0.0f, 1.0f);
            float hr, hg, hb;
            if (hp_custom) {
                hr = esp_hp_color_setting.r; hg = esp_hp_color_setting.g; hb = esp_hp_color_setting.b;
            } else {
                hr = hp < 0.5f ? 1.0f : (1.0f - (hp - 0.5f) * 2.0f);
                hg = hp < 0.5f ? (hp * 2.0f) : 1.0f;
                hb = 0.12f;
            }
            const float gap = 4.0f;
            float ox = esp_hp_off_x_setting.value * off_sc;
            float oy = esp_hp_off_y_setting.value * off_sc;
            if (hp_side == 0 || hp_side == 1) {
                float hx0 = ((hp_side == 0) ? (bx0 - gap - hp_w) : (bx1 + gap)) + ox;
                float hx1 = hx0 + hp_w;
                float hy0 = by0 + oy, hy1 = by1 + oy;
                if (hp_outline) {
                    esp_draw_quad2d(hx0 - 1.0f, hy0 - 1.0f, hx1 + 1.0f, hy1 + 1.0f, 0.0f, 0.0f, 0.0f, 0.78f);
                    esp_draw_quad2d(hx0, hy0, hx1, hy1, 0.12f, 0.12f, 0.14f, 0.85f);
                }
                float y_top = hy1 - (hy1 - hy0) * hp;
                float y_hp  = y_top;
                if (hp_absorb && p->absorb > 0.001f && hp > 0.001f) {
                    float af = esp_clampf(p->absorb, 0.0f, 1.0f);
                    float y_abs = y_top + (hy1 - y_top) * af;
                    esp_draw_quad2d(hx0, y_top, hx1, y_abs, 1.0f, 0.82f, 0.12f, 1.0f);
                    y_hp = y_abs;
                }
                esp_draw_quad2d(hx0, y_hp, hx1, hy1, hr, hg, hb, 1.0f);
            } else {
                float hy0 = ((hp_side == 2) ? (by1 + gap) : (by0 - gap - hp_w)) + oy;
                float hy1 = hy0 + hp_w;
                float hx0 = bx0 + ox, hx1 = bx1 + ox;
                if (hp_outline) {
                    esp_draw_quad2d(hx0 - 1.0f, hy0 - 1.0f, hx1 + 1.0f, hy1 + 1.0f, 0.0f, 0.0f, 0.0f, 0.78f);
                    esp_draw_quad2d(hx0, hy0, hx1, hy1, 0.12f, 0.12f, 0.14f, 0.85f);
                }
                float x_end = hx0 + (hx1 - hx0) * hp;
                float x_hp  = x_end;
                if (hp_absorb && p->absorb > 0.001f && hp > 0.001f) {
                    float af = esp_clampf(p->absorb, 0.0f, 1.0f);
                    float abs_len = (x_end - hx0) * af;
                    esp_draw_quad2d(x_end - abs_len, hy0, x_end, hy1, 1.0f, 0.82f, 0.12f, 1.0f);
                    x_hp = x_end - abs_len;
                }
                esp_draw_quad2d(hx0, hy0, x_hp, hy1, hr, hg, hb, 1.0f);
            }
        }

        // 3. Nametag layout + background & border quads
        if (draw_nt && ex && ex->name_ref && ex->name_w > 0) {
            float d_sc = nt_dist_sc ? esp_clampf(1.0f - (dist - 8.0f) * 0.012f, 0.72f, 1.0f)
                                    : esp_clampf(bh / 160.0f, 0.55f, 1.35f);
            float nsc = dpi_sc * nt_scale_cfg * d_sc;
            float pad_x = 4.0f * nsc, pad_y = 2.0f * nsc;
            float nw = (float)ex->name_w * nsc + pad_x * 2.0f;
            float nh = 9.0f * nsc + pad_y * 2.0f;
            float nx, ny;
            esp_anchor_box(nt_side, bx0, by0, bx1, by1, nw, nh, 5.0f,
                           esp_nt_off_x_setting.value, esp_nt_off_y_setting.value, off_sc, &nx, &ny);
            pr.nt_x = nx; pr.nt_y = ny; pr.nt_w = nw; pr.nt_h = nh; pr.nt_sc = nsc;

            if (nt_bg_on && nt_bg_a > 0.01f) {
                esp_draw_quad2d(nx, ny, nx + nw, ny + nh,
                                esp_nt_bg_color_setting.r, esp_nt_bg_color_setting.g, esp_nt_bg_color_setting.b, nt_bg_a);
            }
            if (nt_bdr_on) {
                esp_draw_box_full2d(nx, ny, nx + nw, ny + nh, 1.0f,
                                    esp_nt_border_color_setting.r, esp_nt_border_color_setting.g, esp_nt_border_color_setting.b, nt_bdr_a);
            }
        }

        // 4. Armor Bar layout + slot background quads (auto vertical on Left/Right, horizontal on Top/Bottom!)
        if (draw_armor && ex) {
            int acnt = 0;
            for (int s = 4; s >= 1; s--) if (ex->has_slot[s]) acnt++;
            pr.ar_cnt = (float)acnt;
            if (acnt > 0) {
                float slot_sz = 18.0f * dpi_sc * ar_scale_cfg * esp_clampf(bh / 170.0f, 0.65f, 1.15f);
                float sp = 2.0f * dpi_sc;
                bool vert = (ar_side == 0 || ar_side == 1);
                float aw = vert ? slot_sz : ((float)acnt * slot_sz + (float)(acnt - 1) * sp);
                float ah = vert ? ((float)acnt * slot_sz + (float)(acnt - 1) * sp) : slot_sz;
                float ax, ay;
                esp_anchor_box(ar_side, bx0, by0, bx1, by1, aw, ah, 6.0f,
                               esp_armor_off_x_setting.value, esp_armor_off_y_setting.value, off_sc, &ax, &ay);
                pr.ar_x = ax; pr.ar_y = ay; pr.ar_w = aw; pr.ar_h = ah; pr.ar_slot = slot_sz;

                if (ar_bg_on) {
                    for (int idx_a = 0; idx_a < acnt; idx_a++) {
                        float sx0 = vert ? ax : (ax + (float)idx_a * (slot_sz + sp));
                        float sy0 = vert ? (ay + (float)idx_a * (slot_sz + sp)) : ay;
                        esp_draw_quad2d(sx0, sy0, sx0 + slot_sz, sy0 + slot_sz, 0.05f, 0.05f, 0.07f, 0.62f);
                        esp_draw_box_full2d(sx0, sy0, sx0 + slot_sz, sy0 + slot_sz, 1.0f, 0.25f, 0.25f, 0.32f, 0.70f);
                    }
                }
            }
        }

        // 5. Held Item layout + slot background quad
        if (draw_held && ex && ex->has_slot[0]) {
            float slot_sz = 18.0f * dpi_sc * hl_scale_cfg * esp_clampf(bh / 170.0f, 0.65f, 1.15f);
            float hx, hy;
            esp_anchor_box(hl_side, bx0, by0, bx1, by1, slot_sz, slot_sz, 6.0f,
                           esp_held_off_x_setting.value, esp_held_off_y_setting.value, off_sc, &hx, &hy);
            pr.hl_x = hx; pr.hl_y = hy; pr.hl_slot = slot_sz;
            if (hl_bg_on) {
                esp_draw_quad2d(hx, hy, hx + slot_sz, hy + slot_sz, 0.05f, 0.05f, 0.07f, 0.62f);
                esp_draw_box_full2d(hx, hy, hx + slot_sz, hy + slot_sz, 1.0f, 0.28f, 0.28f, 0.36f, 0.72f);
            }
        }
    }

    Ctx *ctx = h->ctx;
    JNIEnv *env_r = ctx ? ((Jvm *)ctx->jvm)->env : nullptr;
    void *rm   = (ctx && (draw_nt || draw_armor || draw_held)) ? java_get_minecraft_render_manager(ctx->jvm, ctx->minecraft) : nullptr;
    void *font = rm ? java_get_render_manager_text_renderer(ctx->jvm, rm) : nullptr;
    void *re   = (ctx && (draw_armor || draw_held)) ? java_get_minecraft_render_engine(ctx->jvm, ctx->minecraft) : nullptr;
    const bool nt_team_col = (esp_nt_team_color_setting.value == 1);

    // ---- PASS B: Nametag Text via Minecraft FontRenderer ----
    if (draw_nt && ctx && font && pGlPushMatrix && pGlPopMatrix && pGlTranslatef && pGlScalef) {
        if (h->shader == 1) {
            gl_bind_texture(ctx->jvm);
            gl_set_color(ctx->jvm, 1.0f, 1.0f, 1.0f, 1.0f);
        }
        ((esp_glEnable_t)pGlEnable)(0x0DE1);
        ((esp_glColor4f_t)pGlColor4f)(1.0f, 1.0f, 1.0f, 1.0f);
        unsigned char sh = esp_nt_shadow_setting.value == 1 ? 1 : 0;

        for (unsigned long long i = 0; i < count; i++) {
            const ProjPlayer &pr = s_proj[i];
            if (!pr.valid || pr.nt_w <= 0.0f || i >= s_extra_count || !s_extras[i].name_ref) continue;
            float tr, tg, tb;
            esp_resolve_layer_color(&player_esp_targets[i], partial, esp_nt_color_setting, nt_team_col, tr, tg, tb);
            unsigned base_col = 0xFF000000u |
                                ((unsigned)(esp_clampf(tr, 0.0f, 1.0f) * 255.0f) << 16) |
                                ((unsigned)(esp_clampf(tg, 0.0f, 1.0f) * 255.0f) << 8) |
                                ((unsigned)(esp_clampf(tb, 0.0f, 1.0f) * 255.0f));
            float nsc = pr.nt_sc;
            float tx = pr.nt_x + 4.0f * nsc;
            float ty = pr.nt_y + 2.0f * nsc;
            ((esp_glPushMatrix_t)pGlPushMatrix)();
            ((esp_glTranslatef_t)pGlTranslatef)(tx, ty, 0.0f);
            ((esp_glScalef_t)pGlScalef)(nsc, nsc, 1.0f);
            java_font_draw_string(ctx->jvm, font, s_extras[i].name_ref, 0.0f, 0.0f, base_col, sh);
            ((esp_glPopMatrix_t)pGlPopMatrix)();
        }
    }

    // ---- PASS C: Real Minecraft Armor & Held Item Icons via RenderItem + Enchantment Labels ----
    if ((draw_armor || draw_held) && ctx && env_r && font && re && s_esp_render_item &&
        pGlPushMatrix && pGlPopMatrix && pGlTranslatef && pGlScalef) {
        float saved_z = java_get_render_item_z_level(ctx->jvm, s_esp_render_item);
        java_set_render_item_z_level(ctx->jvm, s_esp_render_item, -200.0f);

        // Always enable Texture2D + Depth + White color even if Nametags (Pass B) is turned OFF!
        if (h->shader == 1) {
            gl_bind_texture(ctx->jvm);
            gl_enable_depth(ctx->jvm);
            gl_set_color(ctx->jvm, 1.0f, 1.0f, 1.0f, 1.0f);
        }
        ((esp_glEnable_t)pGlEnable)(0x0DE1);
        ((esp_glEnable_t)pGlEnable)(0x0B71);
        ((esp_glEnable_t)pGlEnable)(0x0BC0);
        ((esp_glColor4f_t)pGlColor4f)(1.0f, 1.0f, 1.0f, 1.0f);
        java_call_static_render_helper_enable_standard_item_lighting(ctx->jvm);

        const float sp = 2.0f * dpi_sc;
        const bool ar_vert = (ar_side == 0 || ar_side == 1);

        // C1: Draw all item icons + durability/stack overlays
        // Place items near front of ortho frustum (z = 2700 + i*2 inside [-3000,3000]) so they self-depth-test
        // cleanly without ever being clipped by close world blocks, with closer players layered on top!
        for (unsigned long long i = 0; i < count; i++) {
            const ProjPlayer &pr = s_proj[i];
            if (!pr.valid || i >= s_extra_count || !s_extras[i].ent_ref) continue;
            const PlayerExtra &ex = s_extras[i];
            float item_z = 2700.0f + (float)i * 2.0f;

            if (draw_armor && pr.ar_cnt > 0.0f) {
                float slot_sz = pr.ar_slot;
                float isc = (slot_sz - 2.0f) / 16.0f;
                int idx_a = 0;
                for (int s = 4; s >= 1; s--) {
                    if (!ex.has_slot[s]) continue;
                    void *stack = java_call_entity_player_get_equipment_in_slot(ctx->jvm, ex.ent_ref, s);
                    if (stack) {
                        float sx0 = ar_vert ? pr.ar_x : (pr.ar_x + (float)idx_a * (slot_sz + sp));
                        float sy0 = ar_vert ? (pr.ar_y + (float)idx_a * (slot_sz + sp)) : pr.ar_y;
                        ((esp_glPushMatrix_t)pGlPushMatrix)();
                        ((esp_glTranslatef_t)pGlTranslatef)(sx0 + 1.0f, sy0 + 1.0f, item_z);
                        ((esp_glScalef_t)pGlScalef)(isc, isc, 0.001f);
                        java_render_item_init(ctx->jvm, s_esp_render_item, font, re, stack, 0, 0);
                        if (ar_dur_on) {
                            java_render_item_render_item_overlay_into_gui(ctx->jvm, s_esp_render_item, font, re, stack, 0, 0, nullptr);
                        }
                        ((esp_glPopMatrix_t)pGlPopMatrix)();
                        (*env_r)->DeleteLocalRef(env_r, (jobject)stack);
                    }
                    idx_a++;
                }
            }

            if (draw_held && ex.has_slot[0] && pr.hl_slot > 0.0f) {
                void *stack = java_call_entity_player_get_equipment_in_slot(ctx->jvm, ex.ent_ref, 0);
                if (stack) {
                    float isc = (pr.hl_slot - 2.0f) / 16.0f;
                    ((esp_glPushMatrix_t)pGlPushMatrix)();
                    ((esp_glTranslatef_t)pGlTranslatef)(pr.hl_x + 1.0f, pr.hl_y + 1.0f, item_z);
                    ((esp_glScalef_t)pGlScalef)(isc, isc, 0.001f);
                    java_render_item_init(ctx->jvm, s_esp_render_item, font, re, stack, 0, 0);
                    if (hl_ov_on) {
                        java_render_item_render_item_overlay_into_gui(ctx->jvm, s_esp_render_item, font, re, stack, 0, 0, nullptr);
                    }
                    ((esp_glPopMatrix_t)pGlPopMatrix)();
                    (*env_r)->DeleteLocalRef(env_r, (jobject)stack);
                }
            }
        }

        java_call_static_render_helper_disable_standard_item_lighting(ctx->jvm);
        java_set_render_item_z_level(ctx->jvm, s_esp_render_item, saved_z);

        // Restore flat 2D text state (always synced with GlStateManager)
        if (h->shader == 1) {
            gl_push_state(ctx->jvm); // disableDepth
            gl_pop_state(ctx->jvm);  // enableBlend
            java_call_static_gl_state_manager_disable_alpha(ctx->jvm);
            gl_blend_mode(ctx->jvm, 0x0302, 0x0303);
            gl_bind_texture(ctx->jvm);
            gl_set_color(ctx->jvm, 1.0f, 1.0f, 1.0f, 1.0f);
        }
        ((esp_glDisable_t)pGlDisable)(0x0B71);
        ((esp_glDisable_t)pGlDisable)(0x0B50);
        ((esp_glDisable_t)pGlDisable)(0x0BC0);
        ((esp_glEnable_t)pGlEnable)(0x0BE2);
        ((esp_glEnable_t)pGlEnable)(0x0DE1);
        if (pGlBlendFunc) ((esp_glBlendFunc_t)pGlBlendFunc)(0x0302, 0x0303);
        ((esp_glColor4f_t)pGlColor4f)(1.0f, 1.0f, 1.0f, 1.0f);

        // C2: Draw crisp Enchantment labels on top of armor / held items
        if (ar_ench_on || hl_ench_on) {
            for (unsigned long long i = 0; i < count; i++) {
                const ProjPlayer &pr = s_proj[i];
                if (!pr.valid || i >= s_extra_count) continue;
                const PlayerExtra &ex = s_extras[i];

                if (draw_armor && ar_ench_on && pr.ar_cnt > 0.0f) {
                    float slot_sz = pr.ar_slot;
                    float esc = (slot_sz / 16.0f) * 0.46f;
                    int idx_a = 0;
                    for (int s = 4; s >= 1; s--) {
                        if (!ex.has_slot[s]) continue;
                        if (ex.ench_cnt[s] > 0) {
                            float sx0 = ar_vert ? pr.ar_x : (pr.ar_x + (float)idx_a * (slot_sz + sp));
                            float sy0 = ar_vert ? (pr.ar_y + (float)idx_a * (slot_sz + sp)) : pr.ar_y;
                            ((esp_glPushMatrix_t)pGlPushMatrix)();
                            ((esp_glTranslatef_t)pGlTranslatef)(sx0 + 1.0f, sy0 + 1.0f, 0.0f);
                            ((esp_glScalef_t)pGlScalef)(esc, esc, 1.0f);
                            for (int j = 0; j < ex.ench_cnt[s]; j++) {
                                if (ex.ench_refs[s][j])
                                    java_font_draw_string(ctx->jvm, font, ex.ench_refs[s][j], 0.0f, (float)(j * 9), 0xFFFFFFFFu, 1);
                            }
                            ((esp_glPopMatrix_t)pGlPopMatrix)();
                        }
                        idx_a++;
                    }
                }

                if (draw_held && hl_ench_on && ex.has_slot[0] && ex.ench_cnt[0] > 0 && pr.hl_slot > 0.0f) {
                    float esc = (pr.hl_slot / 16.0f) * 0.46f;
                    ((esp_glPushMatrix_t)pGlPushMatrix)();
                    ((esp_glTranslatef_t)pGlTranslatef)(pr.hl_x + 1.0f, pr.hl_y + 1.0f, 0.0f);
                    ((esp_glScalef_t)pGlScalef)(esc, esc, 1.0f);
                    for (int j = 0; j < ex.ench_cnt[0]; j++) {
                        if (ex.ench_refs[0][j])
                            java_font_draw_string(ctx->jvm, font, ex.ench_refs[0][j], 0.0f, (float)(j * 9), 0xFFFFFFFFu, 1);
                    }
                    ((esp_glPopMatrix_t)pGlPopMatrix)();
                }
            }
        }
    }

    if (env_r) {
        if (re)   (*env_r)->DeleteLocalRef(env_r, (jobject)re);
        if (font) (*env_r)->DeleteLocalRef(env_r, (jobject)font);
        if (rm)   (*env_r)->DeleteLocalRef(env_r, (jobject)rm);
    }

    // Sync GlStateManager back to Event-7 clean state (Texture2D=OFF, Depth=OFF, Blend=ON) for downstream Event-7 modules
    if (ctx && h->shader == 1 && (draw_nt || draw_armor || draw_held)) {
        gl_clear_color(ctx->jvm); // disableTexture2D
        gl_push_state(ctx->jvm);  // disableDepth
        gl_pop_state(ctx->jvm);   // enableBlend
        gl_blend_mode(ctx->jvm, 0x0302, 0x0303);
    }

    // Restore raw GL state cleanly
    if (prev_tex)   ((esp_glEnable_t)pGlEnable)(0x0DE1); else ((esp_glDisable_t)pGlDisable)(0x0DE1);
    if (prev_depth) ((esp_glEnable_t)pGlEnable)(0x0B71); else ((esp_glDisable_t)pGlDisable)(0x0B71);
    if (prev_cull)  ((esp_glEnable_t)pGlEnable)(0x0B44); else ((esp_glDisable_t)pGlDisable)(0x0B44);
    if (prev_alpha) ((esp_glEnable_t)pGlEnable)(0x0BC0); else ((esp_glDisable_t)pGlDisable)(0x0BC0);
    if (prev_light) ((esp_glEnable_t)pGlEnable)(0x0B50); else ((esp_glDisable_t)pGlDisable)(0x0B50);
    if (prev_fog)   ((esp_glEnable_t)pGlEnable)(0x0B60); else ((esp_glDisable_t)pGlDisable)(0x0B60);
    if (prev_blend) ((esp_glEnable_t)pGlEnable)(0x0BE2); else ((esp_glDisable_t)pGlDisable)(0x0BE2);
    ((esp_glColor4f_t)pGlColor4f)(1.0f, 1.0f, 1.0f, 1.0f);
    if (prev_prog != 0 && pGlUseProgram) ((esp_glUseProgram_t)pGlUseProgram)((GLuint)prev_prog);
}
