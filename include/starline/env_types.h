// Shared ABI-verified setting and module descriptor structs for Environment modules.
// Lives under include/starline/ (outside src/logic/*.h) so it is not compiled as a standalone module TU.
#pragma once
#include "starline/engine.h"
#include "starline/api.h"
#include "starline/jids.h"
#include <stddef.h>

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

#ifndef ENUM_SETTING_DEFINED
#define ENUM_SETTING_DEFINED
struct EnumSetting {
    char padding_00[0x18];
    const char *label;
    unsigned count;
    int padding_24;
    const char *const *names;
    unsigned value;
    unsigned saved;
    unsigned char optional;
    char padding_39[7];
};
static_assert(offsetof(EnumSetting, label)    == 0x18, "EnumSetting::label");
static_assert(offsetof(EnumSetting, count)    == 0x20, "EnumSetting::count");
static_assert(offsetof(EnumSetting, names)    == 0x28, "EnumSetting::names");
static_assert(offsetof(EnumSetting, value)    == 0x30, "EnumSetting::value");
static_assert(offsetof(EnumSetting, saved)    == 0x34, "EnumSetting::saved");
static_assert(offsetof(EnumSetting, optional) == 0x38, "EnumSetting::optional");
#endif

#ifndef ENV_MODULE_STRUCT_DEFINED
#define ENV_MODULE_STRUCT_DEFINED
typedef void (*EnvHandler)(void *event);
struct EnvHSlot { EnvHandler f; void *x; };
struct EnvModule {
    const char *name;
    const char *desc;
    unsigned cat;
    unsigned char enabled;
    char padding_15[3];
    unsigned flags;
    int bind;
    unsigned char hold;
    char padding_21[7];
    char anim[0x10];
    float height;
    char padding_3c[4];
    unsigned char expanded;
    char padding_41[7];
    EnvHSlot h[27];
    void (*gui_cb)(void *gui, void *window);
    void (*register_settings)(void *ev);
    void (*aux)(void *);
};
static_assert(offsetof(EnvModule, cat)               == 0x10,  "EnvModule::cat");
static_assert(offsetof(EnvModule, enabled)           == 0x14,  "EnvModule::enabled");
static_assert(offsetof(EnvModule, flags)             == 0x18,  "EnvModule::flags");
static_assert(offsetof(EnvModule, h)                 == 0x48,  "EnvModule::h");
static_assert(offsetof(EnvModule, gui_cb)            == 0x1f8, "EnvModule::gui_cb");
static_assert(offsetof(EnvModule, register_settings) == 0x200, "EnvModule::register_settings");
static_assert(offsetof(EnvModule, aux)               == 0x208, "EnvModule::aux");

struct EnvVec3 { double x, y, z; };
struct EnvTickEvt { char padding_00[8]; Ctx *ctx; };
struct EnvToggleEvt { char padding_00[8]; Ctx *ctx; void *ev; unsigned char on; };
struct EnvRender3DEvt {
    long long type;
    EnvVec3 cam;
    Ctx *ctx;
    float partial;
    unsigned char shader;
};
struct EnvPacketEvt {
    long long type;
    Jvm *jvm;
    void *packet;
    int verdict;
};
#endif

// Default Starline Insomnia lavender (#B4B4D0FF)
#define ENV_DEF_R (180.0f / 255.0f)
#define ENV_DEF_G (180.0f / 255.0f)
#define ENV_DEF_B (208.0f / 255.0f)
