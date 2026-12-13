// Custom Fog — Custom-colored atmospheric haze + flowing 3D wind-blown volumetric mist.
// Combines:
//   1. Procedural domain-warped seamless 4-octave FBM fluid mist textures (zero CRT / zero shaders,
//      100% compatible with Vanilla, Forge, and OptiFine Fast Render).
//   2. Concentric depth-tested atmospheric haze shells with drifting wind modulation so distant
//      terrain & horizon smoothly blend into the chosen fog color.
//   3. 5 world-anchored undulating 3D fluid mist sheets with dual counter-drifting FBM passes
//      producing realistic swirling eddies and wind-blown mist billows.
//   4. 56 persistent world-space 3D wind-elongated mist wisps continuously blowing from upwind
//      to downwind with curl sway & buoyancy, occluded cleanly by real 3D world depth.
// Category: Environment (5)
#include "starline/engine.h"
#include "starline/gl_slots.h"
#include "starline/world_hooks.h"
#include "custom_fog.h"

extern "C" EnvModule custom_fog_module_descriptor;

FN(double, time_now, ());
FN(float, libc_sinf, (float v));
FN(double, libc_sqrt, (double v));
FN(double, libc_floor, (double v));
FN(int, libc_snprintf, (char *buf, unsigned long long n, const char *fmt, ...));

// ---- Settings (default color: Starline #B4B4D0FF) ----
extern "C" ColorSetting  custom_fog_color_setting = {
    "Fog color", ENV_DEF_R, ENV_DEF_G, ENV_DEF_B, ENV_DEF_R, ENV_DEF_G, ENV_DEF_B
};
extern "C" ToggleSetting custom_fog_haze_setting          = { {}, "Atmospheric haze", 1, 1, {} };
extern "C" ToggleSetting custom_fog_flowing_setting       = { {}, "Flowing wind fog", 1, 1, {} };
extern "C" SliderSetting custom_fog_density_setting = {
    {}, "Density", "%.2f", 0.05f, 1.0f, 0.05f, 1.0f, 0.45f, 0.45f, {}
};
extern "C" SliderSetting custom_fog_wind_speed_setting = {
    {}, "Wind speed", "%.1f", 0.1f, 1.0f, 0.1f, 5.0f, 1.6f, 1.6f, {}
};
extern "C" SliderSetting custom_fog_wind_angle_setting = {
    {}, "Wind angle", "%.0f deg", 5.0f, 1.0f, 0.0f, 360.0f, 35.0f, 35.0f, {}
};
extern "C" SliderSetting custom_fog_turbulence_setting = {
    {}, "Turbulence", "%.2f", 0.05f, 1.0f, 0.0f, 2.0f, 1.0f, 1.0f, {}
};
extern "C" SliderSetting custom_fog_range_setting = {
    {}, "Range", "%.0f blocks", 2.0f, 1.0f, 16.0f, 64.0f, 36.0f, 36.0f, {}
};
extern "C" SliderSetting custom_fog_height_offset_setting = {
    {}, "Height offset", "%.1f", 0.5f, 1.0f, -8.0f, 12.0f, 0.0f, 0.0f, {}
};

// ---- GUI & Registration ----
extern "C" void custom_fog_gui(void *gui, void *window) {
    W_label(gui, window, "Appearance");
    W_color(window, gui, &custom_fog_color_setting);
    W_bool(window, gui, &custom_fog_haze_setting);
    W_bool(window, gui, &custom_fog_flowing_setting);
    W_slider(window, gui, &custom_fog_density_setting);
    W_slider(window, gui, &custom_fog_range_setting);

    if (custom_fog_flowing_setting.value == 1) {
        W_label(gui, window, "Wind Fluid");
        W_slider(window, gui, &custom_fog_wind_speed_setting);
        W_slider(window, gui, &custom_fog_wind_angle_setting);
        W_slider(window, gui, &custom_fog_turbulence_setting);
        W_slider(window, gui, &custom_fog_height_offset_setting);
    }
}

extern "C" void custom_fog_register(void *module) {
    R_key(module, "fog_color", &custom_fog_color_setting);
    R_bool(module, "atmospheric_haze", &custom_fog_haze_setting);
    R_bool(module, "flowing_wind_fog", &custom_fog_flowing_setting);
    R_num(module, "density", &custom_fog_density_setting);
    R_num(module, "wind_speed", &custom_fog_wind_speed_setting);
    R_num(module, "wind_angle", &custom_fog_wind_angle_setting);
    R_num(module, "turbulence", &custom_fog_turbulence_setting);
    R_num(module, "range", &custom_fog_range_setting);
    R_num(module, "height_offset", &custom_fog_height_offset_setting);
}

extern "C" void custom_fog_status(char *out) {
    if (!out) return;
    libc_snprintf(out, 0x20, custom_fog_flowing_setting.value ? "Fluid" : "Static");
}

// ---- Math & OpenGL Helpers (zero-CRT) ----
static inline float cf_cosf(float x) { return libc_sinf(x + 1.57079632679f); }
static inline float cf_clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline float cf_smoothstep(float e0, float e1, float x) {
    float t = cf_clampf((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

typedef void (*fn_glActiveTexture)(unsigned);
typedef void (*fn_glGenTextures)(int, unsigned *);
typedef void (*fn_glDeleteTextures)(int, const unsigned *);
typedef void (*fn_glBindTexture)(unsigned, unsigned);
typedef void (*fn_glTexImage2D)(unsigned, int, int, int, int, int, unsigned, unsigned, const void *);
typedef void (*fn_glTexParameteri)(unsigned, unsigned, int);
typedef void (*fn_glEnable)(unsigned);
typedef void (*fn_glDisable)(unsigned);
typedef unsigned char (*fn_glIsEnabled)(unsigned);
typedef void (*fn_glGetIntegerv)(unsigned, int *);
typedef void (*fn_glGetFloatv)(unsigned, float *);
typedef void (*fn_glDepthMask)(unsigned char);
typedef void (*fn_glBlendFunc)(unsigned, unsigned);
typedef void (*fn_glBegin)(unsigned);
typedef void (*fn_glEnd)();
typedef void (*fn_glTexCoord2f)(float, float);
typedef void (*fn_glVertex3f)(float, float, float);
typedef void (*fn_glColor4f)(float, float, float, float);
typedef void (*fn_glPushMatrix)();
typedef void (*fn_glPopMatrix)();
typedef void (*fn_glFogfv)(unsigned, const float *);

// OpenGL constants
enum {
    CF_GL_TEXTURE_2D          = 0x0DE1,
    CF_GL_TEXTURE0            = 0x84C0,
    CF_GL_TEXTURE1            = 0x84C1,
    CF_GL_ACTIVE_TEXTURE      = 0x84E0,
    CF_GL_TEXTURE_BINDING_2D  = 0x8069,
    CF_GL_MODELVIEW_MATRIX    = 0x0BA6,
    CF_GL_RGBA                = 0x1908,
    CF_GL_UNSIGNED_BYTE       = 0x1401,
    CF_GL_TEXTURE_MIN_FILTER  = 0x2801,
    CF_GL_TEXTURE_MAG_FILTER  = 0x2800,
    CF_GL_TEXTURE_WRAP_S      = 0x2802,
    CF_GL_TEXTURE_WRAP_T      = 0x2803,
    CF_GL_LINEAR              = 0x2601,
    CF_GL_REPEAT              = 0x2901,
    CF_GL_CLAMP_TO_EDGE       = 0x812F,
    CF_GL_DEPTH_TEST          = 0x0B71,
    CF_GL_DEPTH_WRITEMASK     = 0x0B72,
    CF_GL_CULL_FACE           = 0x0B44,
    CF_GL_ALPHA_TEST          = 0x0BC0,
    CF_GL_LIGHTING            = 0x0B50,
    CF_GL_FOG                 = 0x0B60,
    CF_GL_FOG_COLOR           = 0x0B66,
    CF_GL_BLEND               = 0x0BE2,
    CF_GL_SRC_ALPHA           = 0x0302,
    CF_GL_ONE_MINUS_SRC_ALPHA = 0x0303,
    CF_GL_QUADS               = 0x0007
};

// ---- Procedural Seamless Domain-Warped FBM Mist Texture Generator ----
static unsigned int s_sheet_tex = 0;
static unsigned int s_wisp_tex  = 0;
static bool         s_tex_ready = false;

static float hash_tile(int x, int y, int period, unsigned int seed) {
    int xm = ((x % period) + period) % period;
    int ym = ((y % period) + period) % period;
    unsigned int h = (unsigned int)xm * 374761393u + (unsigned int)ym * 668265263u + seed * 1442695041u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= (h >> 16);
    return (float)(h & 0xFFFFu) / 65535.0f;
}

static float tile_value_noise(float u, float v, int period, unsigned int seed) {
    float fu = u * (float)period;
    float fv = v * (float)period;
    int x0 = (int)libc_floor((double)fu);
    int y0 = (int)libc_floor((double)fv);
    float tx = fu - (float)x0;
    float ty = fv - (float)y0;
    // Quintic fade for ultra-smooth C2 fluid curves
    float sx = tx * tx * tx * (tx * (tx * 6.0f - 15.0f) + 10.0f);
    float sy = ty * ty * ty * (ty * (ty * 6.0f - 15.0f) + 10.0f);
    float n00 = hash_tile(x0,     y0,     period, seed);
    float n10 = hash_tile(x0 + 1, y0,     period, seed);
    float n01 = hash_tile(x0,     y0 + 1, period, seed);
    float n11 = hash_tile(x0 + 1, y0 + 1, period, seed);
    float nx0 = n00 + (n10 - n00) * sx;
    float nx1 = n01 + (n11 - n01) * sx;
    return nx0 + (nx1 - nx0) * sy;
}

static float tile_fbm(float u, float v, unsigned int seed) {
    float sum = 0.0f;
    float amp = 0.50f;
    int period = 4;
    for (int oct = 0; oct < 4; oct++) {
        sum += amp * tile_value_noise(u, v, period, seed + (unsigned int)oct * 17u);
        period *= 2;
        amp *= 0.50f;
    }
    return sum;
}

static void ensure_fog_textures() {
    if (s_tex_ready) return;
    if (!pGlGenTextures || !pGlBindTexture || !pGlTexImage2D || !pGlTexParameteri) return;
    s_tex_ready = true;

    const int SZ = 128;
    static unsigned char pixels[SZ * SZ * 4];

    // 1. Seamless domain-warped fluid sheet texture (curling wind filaments)
    for (int y = 0; y < SZ; y++) {
        float v = (float)y / (float)SZ;
        for (int x = 0; x < SZ; x++) {
            float u = (float)x / (float)SZ;
            // Domain warp creates realistic fluid curl & mist tendrils
            float wx = tile_fbm(u + 0.13f, v + 0.71f, 101u) - 0.5f;
            float wy = tile_fbm(u + 0.59f, v + 0.27f, 211u) - 0.5f;
            float f  = tile_fbm(u + wx * 0.28f, v + wy * 0.28f, 307u);
            // Soft cloud contrast curve (leaves clear wind gaps between silky mist streams)
            float a = cf_smoothstep(0.24f, 0.80f, f);
            a = a * a * (1.25f - 0.25f * a);
            unsigned char ia = (unsigned char)cf_clampf(a * 255.0f, 0.0f, 255.0f);
            int idx = (y * SZ + x) * 4;
            pixels[idx + 0] = 255;
            pixels[idx + 1] = 255;
            pixels[idx + 2] = 255;
            pixels[idx + 3] = ia;
        }
    }

    ((fn_glGenTextures)pGlGenTextures)(1, &s_sheet_tex);
    ((fn_glBindTexture)pGlBindTexture)(CF_GL_TEXTURE_2D, s_sheet_tex);
    ((fn_glTexParameteri)pGlTexParameteri)(CF_GL_TEXTURE_2D, CF_GL_TEXTURE_MIN_FILTER, CF_GL_LINEAR);
    ((fn_glTexParameteri)pGlTexParameteri)(CF_GL_TEXTURE_2D, CF_GL_TEXTURE_MAG_FILTER, CF_GL_LINEAR);
    ((fn_glTexParameteri)pGlTexParameteri)(CF_GL_TEXTURE_2D, CF_GL_TEXTURE_WRAP_S, CF_GL_REPEAT);
    ((fn_glTexParameteri)pGlTexParameteri)(CF_GL_TEXTURE_2D, CF_GL_TEXTURE_WRAP_T, CF_GL_REPEAT);
    ((fn_glTexImage2D)pGlTexImage2D)(CF_GL_TEXTURE_2D, 0, CF_GL_RGBA, SZ, SZ, 0, CF_GL_RGBA, CF_GL_UNSIGNED_BYTE, pixels);

    // 2. Soft feathered radial wind-wisp puff texture
    for (int y = 0; y < SZ; y++) {
        float v = (float)y / (float)SZ;
        float dy = (v - 0.5f) * 2.0f;
        for (int x = 0; x < SZ; x++) {
            float u = (float)x / (float)SZ;
            float dx = (u - 0.5f) * 2.0f;
            float r2 = dx * dx + dy * dy;
            float rad = 1.0f - cf_clampf(r2, 0.0f, 1.0f);
            rad = rad * rad; // silky Gaussian-like edge falloff
            float wx = tile_fbm(u + 0.37f, v + 0.19f, 409u) - 0.5f;
            float wy = tile_fbm(u + 0.83f, v + 0.61f, 521u) - 0.5f;
            float f  = tile_fbm(u + wx * 0.24f, v + wy * 0.24f, 613u);
            float a = rad * (0.45f + 0.55f * cf_smoothstep(0.20f, 0.82f, f));
            unsigned char ia = (unsigned char)cf_clampf(a * 255.0f, 0.0f, 255.0f);
            int idx = (y * SZ + x) * 4;
            pixels[idx + 0] = 255;
            pixels[idx + 1] = 255;
            pixels[idx + 2] = 255;
            pixels[idx + 3] = ia;
        }
    }

    ((fn_glGenTextures)pGlGenTextures)(1, &s_wisp_tex);
    ((fn_glBindTexture)pGlBindTexture)(CF_GL_TEXTURE_2D, s_wisp_tex);
    ((fn_glTexParameteri)pGlTexParameteri)(CF_GL_TEXTURE_2D, CF_GL_TEXTURE_MIN_FILTER, CF_GL_LINEAR);
    ((fn_glTexParameteri)pGlTexParameteri)(CF_GL_TEXTURE_2D, CF_GL_TEXTURE_MAG_FILTER, CF_GL_LINEAR);
    ((fn_glTexParameteri)pGlTexParameteri)(CF_GL_TEXTURE_2D, CF_GL_TEXTURE_WRAP_S, CF_GL_CLAMP_TO_EDGE);
    ((fn_glTexParameteri)pGlTexParameteri)(CF_GL_TEXTURE_2D, CF_GL_TEXTURE_WRAP_T, CF_GL_CLAMP_TO_EDGE);
    ((fn_glTexImage2D)pGlTexImage2D)(CF_GL_TEXTURE_2D, 0, CF_GL_RGBA, SZ, SZ, 0, CF_GL_RGBA, CF_GL_UNSIGNED_BYTE, pixels);
}

static void destroy_fog_textures() {
    if (pGlDeleteTextures) {
        if (s_sheet_tex) { ((fn_glDeleteTextures)pGlDeleteTextures)(1, &s_sheet_tex); s_sheet_tex = 0; }
        if (s_wisp_tex)  { ((fn_glDeleteTextures)pGlDeleteTextures)(1, &s_wisp_tex);  s_wisp_tex = 0; }
    }
    s_tex_ready = false;
}

// ---- Persistent World-Space Drifting 3D Wind Wisps ----
#define MAX_FOG_WISPS 56

struct FogWisp {
    double wx, wy, wz;
    float  size;
    float  stretch;
    float  phase;
    float  age;
    float  max_age;
    float  speed_mul;
    float  alpha_mul;
    bool   active;
};

static FogWisp      s_wisps[MAX_FOG_WISPS] = {};
static bool         s_wisps_inited = false;
static double       s_last_render_t = 0.0;
static float        s_wind_phase = 0.0f;
static unsigned int s_rng = 0x51A7F06Bu;

static float cf_rand01() {
    s_rng = s_rng * 1664525u + 1013904223u;
    return (float)((s_rng >> 8) & 0xFFFFu) / 65535.0f;
}

static void spawn_wisp(FogWisp *w, double cam_x, double cam_y, double cam_z,
                       float dir_x, float dir_z, float range, float h_off, bool initial_scatter) {
    float perp_x = -dir_z;
    float perp_z =  dir_x;
    float along  = initial_scatter ? ((cf_rand01() * 2.0f - 1.0f) * range * 0.92f)
                                   : (-range * (0.65f + cf_rand01() * 0.30f)); // spawn upwind!
    float across = (cf_rand01() * 2.0f - 1.0f) * range * 0.88f;

    w->wx        = cam_x + (double)(dir_x * along + perp_x * across);
    w->wz        = cam_z + (double)(dir_z * along + perp_z * across);
    w->wy        = cam_y + (double)h_off + (double)((cf_rand01() - 0.38f) * 11.0f);
    w->size      = 3.4f + cf_rand01() * 4.8f;
    w->stretch   = 1.55f + cf_rand01() * 0.95f;
    w->phase     = cf_rand01() * 6.2831853f;
    w->max_age   = 6.5f + cf_rand01() * 7.5f;
    w->age       = initial_scatter ? (cf_rand01() * w->max_age) : 0.0f;
    w->speed_mul = 0.72f + cf_rand01() * 0.62f;
    w->alpha_mul = 0.55f + cf_rand01() * 0.45f;
    w->active    = true;
}

// ---- Sync WorldEnvOverride ----
static void sync_fog_override(bool enabled) {
    WorldEnvOverride *ov = world_env_get_override();
    if (!ov) return;
    if (enabled && custom_fog_haze_setting.value == 1) {
        ov->fog_enabled = 1;
        ov->fog_r = custom_fog_color_setting.r;
        ov->fog_g = custom_fog_color_setting.g;
        ov->fog_b = custom_fog_color_setting.b;
    } else {
        ov->fog_enabled = 0;
    }
}

static void custom_fog_on_tick(EnvTickEvt *hook) {
    if (!hook || !hook->ctx) return;
    sync_fog_override(true);
}

static void custom_fog_on_toggle(EnvToggleEvt *hook) {
    if (!hook || hook->ev != &custom_fog_module_descriptor) return;
    if (hook->on) {
        s_wisps_inited = false;
        s_last_render_t = time_now();
        sync_fog_override(true);
    } else {
        sync_fog_override(false);
    }
}

static void custom_fog_on_shutdown(EnvToggleEvt *hook) {
    (void)hook;
    sync_fog_override(false);
    destroy_fog_textures();
    s_wisps_inited = false;
}

// ---- Flowing 3D Wind Fog & Atmospheric Haze Renderer (Event 6) ----
static void custom_fog_on_render_3d(EnvRender3DEvt *ev) {
    if (!ev || !ev->ctx) return;
    if (!pGlEnable || !pGlDisable || !pGlBegin || !pGlEnd || !pGlVertex3f || !pGlColor4f ||
        !pGlTexCoord2f || !pGlBindTexture || !pGlDepthMask || !pGlBlendFunc)
        return;

    sync_fog_override(true);

    double now = time_now();
    float dt = (s_last_render_t > 0.0) ? (float)(now - s_last_render_t) : 0.016f;
    s_last_render_t = now;
    if (dt < 0.0f || dt > 0.15f) dt = 0.016f;

    const float cr       = cf_clampf(custom_fog_color_setting.r, 0.0f, 1.0f);
    const float cg       = cf_clampf(custom_fog_color_setting.g, 0.0f, 1.0f);
    const float cb       = cf_clampf(custom_fog_color_setting.b, 0.0f, 1.0f);
    const float density  = cf_clampf(custom_fog_density_setting.value, 0.05f, 1.0f);
    const float speed    = cf_clampf(custom_fog_wind_speed_setting.value, 0.1f, 5.0f);
    const float rad_ang  = custom_fog_wind_angle_setting.value * 0.0174532925f;
    const float turb     = cf_clampf(custom_fog_turbulence_setting.value, 0.0f, 2.0f);
    const float range    = cf_clampf(custom_fog_range_setting.value, 16.0f, 64.0f);
    const float h_off    = custom_fog_height_offset_setting.value;

    const float dir_x = cf_cosf(rad_ang);
    const float dir_z = libc_sinf(rad_ang);
    const float dir2_x = cf_cosf(rad_ang + 0.488692f); // +28 deg cross-eddy stream
    const float dir2_z = libc_sinf(rad_ang + 0.488692f);

    s_wind_phase += dt * speed;
    if (s_wind_phase > 100000.0f) s_wind_phase -= 100000.0f;
    float t_now = (float)(now - libc_floor(now / 10000.0) * 10000.0);

    // Save OpenGL state carefully so we never break ESPs, OptiFine, or Minecraft lightmap
    int prev_active_tex = CF_GL_TEXTURE0;
    int prev_tex0 = 0;
    int prev_depth_mask = 1;
    unsigned char prev_depth_test = 0;
    unsigned char prev_cull       = 0;
    unsigned char prev_tex0_en    = 0;
    unsigned char prev_tex1_en    = 0;
    unsigned char prev_alpha_test = 0;
    unsigned char prev_fog        = 0;
    unsigned char prev_lighting   = 0;

    if (pGlGetIntegerv) {
        ((fn_glGetIntegerv)pGlGetIntegerv)(CF_GL_ACTIVE_TEXTURE, &prev_active_tex);
        ((fn_glGetIntegerv)pGlGetIntegerv)(CF_GL_DEPTH_WRITEMASK, &prev_depth_mask);
    }
    if (pGlIsEnabled) {
        prev_depth_test = ((fn_glIsEnabled)pGlIsEnabled)(CF_GL_DEPTH_TEST);
        prev_cull       = ((fn_glIsEnabled)pGlIsEnabled)(CF_GL_CULL_FACE);
        prev_alpha_test = ((fn_glIsEnabled)pGlIsEnabled)(CF_GL_ALPHA_TEST);
        prev_fog        = ((fn_glIsEnabled)pGlIsEnabled)(CF_GL_FOG);
        prev_lighting   = ((fn_glIsEnabled)pGlIsEnabled)(CF_GL_LIGHTING);
    }

    // Disable Minecraft lightmap texture unit 1 during our custom fog pass
    if (pGlActiveTexture) {
        ((fn_glActiveTexture)pGlActiveTexture)(CF_GL_TEXTURE1);
        if (pGlIsEnabled) prev_tex1_en = ((fn_glIsEnabled)pGlIsEnabled)(CF_GL_TEXTURE_2D);
        ((fn_glDisable)pGlDisable)(CF_GL_TEXTURE_2D);
        ((fn_glActiveTexture)pGlActiveTexture)(CF_GL_TEXTURE0);
    }
    if (pGlIsEnabled) prev_tex0_en = ((fn_glIsEnabled)pGlIsEnabled)(CF_GL_TEXTURE_2D);
    if (pGlGetIntegerv) ((fn_glGetIntegerv)pGlGetIntegerv)(CF_GL_TEXTURE_BINDING_2D, &prev_tex0);

    ensure_fog_textures();

    if (pGlPushMatrix) ((fn_glPushMatrix)pGlPushMatrix)();

    // Set depth-tested translucent fog state (occluded by real world blocks/walls, no depth write!)
    ((fn_glEnable)pGlEnable)(CF_GL_DEPTH_TEST);
    ((fn_glDepthMask)pGlDepthMask)(0);
    ((fn_glDisable)pGlDisable)(CF_GL_CULL_FACE);
    ((fn_glDisable)pGlDisable)(CF_GL_ALPHA_TEST);
    ((fn_glDisable)pGlDisable)(CF_GL_LIGHTING);
    ((fn_glDisable)pGlDisable)(CF_GL_FOG);
    ((fn_glEnable)pGlEnable)(CF_GL_BLEND);
    ((fn_glBlendFunc)pGlBlendFunc)(CF_GL_SRC_ALPHA, CF_GL_ONE_MINUS_SRC_ALPHA);
    ((fn_glEnable)pGlEnable)(CF_GL_TEXTURE_2D);

    // Also update GL fog color if world haze tint is enabled
    if (custom_fog_haze_setting.value == 1 && pGlFogfv) {
        float fc[4] = { cr, cg, cb, 1.0f };
        ((fn_glFogfv)pGlFogfv)(CF_GL_FOG_COLOR, fc);
    }

    // -------------------------------------------------------------------------
    // PASS 1: Concentric Depth-Tested Atmospheric Haze Shells (horizon & distance fog)
    // -------------------------------------------------------------------------
    if (custom_fog_haze_setting.value == 1 && s_sheet_tex != 0) {
        ((fn_glBindTexture)pGlBindTexture)(CF_GL_TEXTURE_2D, s_sheet_tex);
        const int SEGS = 28;
        const float shell_r[3] = { range * 0.48f, range * 0.74f, range * 1.00f };
        const float shell_a[3] = { density * 0.11f, density * 0.16f, density * 0.24f };
        const float y_bot = -14.0f + h_off;
        const float y_mid =   3.5f + h_off;
        const float y_top =  24.0f + h_off;
        const float uv_scroll = s_wind_phase * 0.018f;

        for (int s = 0; s < 3; s++) {
            float R = shell_r[s];
            float A = shell_a[s];
            float v_off = (float)s * 0.31f;
            ((fn_glBegin)pGlBegin)(CF_GL_QUADS);
            for (int i = 0; i < SEGS; i++) {
                float a0 = ((float)i / (float)SEGS) * 6.2831853f;
                float a1 = ((float)(i + 1) / (float)SEGS) * 6.2831853f;
                float x0 = cf_cosf(a0) * R, z0 = libc_sinf(a0) * R;
                float x1 = cf_cosf(a1) * R, z1 = libc_sinf(a1) * R;
                float u0 = ((float)i / (float)SEGS) * 3.0f - uv_scroll * (1.0f + (float)s * 0.2f);
                float u1 = ((float)(i + 1) / (float)SEGS) * 3.0f - uv_scroll * (1.0f + (float)s * 0.2f);

                // Lower band (y_bot .. y_mid): denser mist near ground/horizon
                ((fn_glColor4f)pGlColor4f)(cr, cg, cb, A * 0.75f);
                ((fn_glTexCoord2f)pGlTexCoord2f)(u0, v_off);        ((fn_glVertex3f)pGlVertex3f)(x0, y_bot, z0);
                ((fn_glTexCoord2f)pGlTexCoord2f)(u1, v_off);        ((fn_glVertex3f)pGlVertex3f)(x1, y_bot, z1);
                ((fn_glColor4f)pGlColor4f)(cr, cg, cb, A);
                ((fn_glTexCoord2f)pGlTexCoord2f)(u1, v_off + 0.65f); ((fn_glVertex3f)pGlVertex3f)(x1, y_mid, z1);
                ((fn_glTexCoord2f)pGlTexCoord2f)(u0, v_off + 0.65f); ((fn_glVertex3f)pGlVertex3f)(x0, y_mid, z0);

                // Upper band (y_mid .. y_top): fades smoothly to 0 into the sky
                ((fn_glColor4f)pGlColor4f)(cr, cg, cb, A);
                ((fn_glTexCoord2f)pGlTexCoord2f)(u0, v_off + 0.65f); ((fn_glVertex3f)pGlVertex3f)(x0, y_mid, z0);
                ((fn_glTexCoord2f)pGlTexCoord2f)(u1, v_off + 0.65f); ((fn_glVertex3f)pGlVertex3f)(x1, y_mid, z1);
                ((fn_glColor4f)pGlColor4f)(cr, cg, cb, 0.0f);
                ((fn_glTexCoord2f)pGlTexCoord2f)(u1, v_off + 1.35f); ((fn_glVertex3f)pGlVertex3f)(x1, y_top, z1);
                ((fn_glTexCoord2f)pGlTexCoord2f)(u0, v_off + 1.35f); ((fn_glVertex3f)pGlVertex3f)(x0, y_top, z0);
            }
            ((fn_glEnd)pGlEnd)();
        }
    }

    // -------------------------------------------------------------------------
    // PASS 2: 5 World-Anchored Undulating Dual-Scrolling 3D Fluid Mist Sheets
    // -------------------------------------------------------------------------
    if (custom_fog_flowing_setting.value == 1 && s_sheet_tex != 0) {
        ((fn_glBindTexture)pGlBindTexture)(CF_GL_TEXTURE_2D, s_sheet_tex);

        const int GRID = 14; // 14x14 cells around camera
        const float cell = (range * 2.0f) / (float)GRID;
        // Snap grid origin in world space to multiples of cell so terrain mist never swims with camera!
        const double gx0 = libc_floor(ev->cam.x / (double)cell) * (double)cell - (double)range;
        const double gz0 = libc_floor(ev->cam.z / (double)cell) * (double)cell - (double)range;

        const float adv1_x = dir_x  * s_wind_phase * 0.055f;
        const float adv1_z = dir_z  * s_wind_phase * 0.055f;
        const float adv2_x = dir2_x * s_wind_phase * 0.038f;
        const float adv2_z = dir2_z * s_wind_phase * 0.038f;

        const int LAYERS = 5;
        static const float layer_y[LAYERS]  = { -3.5f, -0.8f, 1.9f, 4.8f, 8.0f };
        static const float layer_w[LAYERS]  = {  1.05f, 1.00f, 0.85f, 0.62f, 0.42f };

        // Precompute vertex table for current layer (GRID+1 x GRID+1 = 225 verts, static to avoid large stack frame)
        static float vx[15][15], vy[15][15], vz[15][15], va[15][15];
        static float u1[15][15], v1[15][15], u2[15][15], v2[15][15];

        for (int L = 0; L < LAYERS; L++) {
            float base_rel_y = layer_y[L] + h_off;
            float l_alpha = density * 0.24f * layer_w[L];
            float l_phase = (float)L * 1.37f;

            for (int iz = 0; iz <= GRID; iz++) {
                double wz = gz0 + (double)iz * (double)cell;
                float rz = (float)(wz - ev->cam.z);
                for (int ix = 0; ix <= GRID; ix++) {
                    double wx = gx0 + (double)ix * (double)cell;
                    float rx = (float)(wx - ev->cam.x);
                    float d2 = rx * rx + rz * rz;
                    float dist = (float)libc_sqrt((double)d2);

                    // Traveling fluid wave displacement in 3D Y
                    float w_proj = (float)wx * dir_x + (float)wz * dir_z;
                    float w_perp = -(float)wx * dir_z + (float)wz * dir_x;
                    float wave = libc_sinf(w_proj * 0.13f - s_wind_phase * 0.65f + l_phase) * 0.85f * turb
                               + cf_cosf(w_perp * 0.11f + t_now * 0.45f + l_phase) * 0.55f * turb;
                    float ry = base_rel_y + wave;

                    // Soft radial fade (near camera & outer edge) + grazing-angle suppression
                    float fade_near = cf_smoothstep(2.2f, 7.5f, dist);
                    float fade_far  = 1.0f - cf_smoothstep(range * 0.52f, range * 0.96f, dist);
                    float d3 = (float)libc_sqrt((double)(d2 + ry * ry)) + 0.001f;
                    float abs_ry = ry < 0.0f ? -ry : ry;
                    float graze = cf_smoothstep(0.03f, 0.22f, abs_ry / d3);

                    vx[iz][ix] = rx;
                    vy[iz][ix] = ry;
                    vz[iz][ix] = rz;
                    va[iz][ix] = l_alpha * fade_near * fade_far * (0.28f + 0.72f * graze);

                    // World-space flowing UVs (Pass A: primary stream, Pass B: cross-turbulence eddy)
                    float curl_u = libc_sinf((float)wz * 0.07f + t_now * 0.42f + l_phase) * 0.065f * turb;
                    float curl_v = cf_cosf((float)wx * 0.07f - t_now * 0.36f + l_phase) * 0.065f * turb;
                    u1[iz][ix] = (float)wx * 0.030f - adv1_x + curl_u + (float)L * 0.23f;
                    v1[iz][ix] = (float)wz * 0.030f - adv1_z + curl_v + (float)L * 0.41f;
                    u2[iz][ix] = (float)wx * 0.044f - adv2_x - curl_v * 0.8f + (float)L * 0.57f;
                    v2[iz][ix] = (float)wz * 0.044f - adv2_z + curl_u * 0.8f + (float)L * 0.19f;
                }
            }

            // Pass 2A: Primary wind flow sheet
            ((fn_glBegin)pGlBegin)(CF_GL_QUADS);
            for (int iz = 0; iz < GRID; iz++) {
                for (int ix = 0; ix < GRID; ix++) {
                    float a00 = va[iz][ix], a10 = va[iz][ix+1], a11 = va[iz+1][ix+1], a01 = va[iz+1][ix];
                    if (a00 + a10 + a11 + a01 < 0.004f) continue;
                    ((fn_glColor4f)pGlColor4f)(cr, cg, cb, a00);
                    ((fn_glTexCoord2f)pGlTexCoord2f)(u1[iz][ix],     v1[iz][ix]);     ((fn_glVertex3f)pGlVertex3f)(vx[iz][ix],     vy[iz][ix],     vz[iz][ix]);
                    ((fn_glColor4f)pGlColor4f)(cr, cg, cb, a10);
                    ((fn_glTexCoord2f)pGlTexCoord2f)(u1[iz][ix+1],   v1[iz][ix+1]);   ((fn_glVertex3f)pGlVertex3f)(vx[iz][ix+1],   vy[iz][ix+1],   vz[iz][ix+1]);
                    ((fn_glColor4f)pGlColor4f)(cr, cg, cb, a11);
                    ((fn_glTexCoord2f)pGlTexCoord2f)(u1[iz+1][ix+1], v1[iz+1][ix+1]); ((fn_glVertex3f)pGlVertex3f)(vx[iz+1][ix+1], vy[iz+1][ix+1], vz[iz+1][ix+1]);
                    ((fn_glColor4f)pGlColor4f)(cr, cg, cb, a01);
                    ((fn_glTexCoord2f)pGlTexCoord2f)(u1[iz+1][ix],   v1[iz+1][ix]);   ((fn_glVertex3f)pGlVertex3f)(vx[iz+1][ix],   vy[iz+1][ix],   vz[iz+1][ix]);
                }
            }
            ((fn_glEnd)pGlEnd)();

            // Pass 2B: Oblique counter-eddy turbulence sheet (creates genuine fluid swirling!)
            ((fn_glBegin)pGlBegin)(CF_GL_QUADS);
            for (int iz = 0; iz < GRID; iz++) {
                for (int ix = 0; ix < GRID; ix++) {
                    float a00 = va[iz][ix] * 0.62f, a10 = va[iz][ix+1] * 0.62f,
                          a11 = va[iz+1][ix+1] * 0.62f, a01 = va[iz+1][ix] * 0.62f;
                    if (a00 + a10 + a11 + a01 < 0.004f) continue;
                    ((fn_glColor4f)pGlColor4f)(cr, cg, cb, a00);
                    ((fn_glTexCoord2f)pGlTexCoord2f)(u2[iz][ix],     v2[iz][ix]);     ((fn_glVertex3f)pGlVertex3f)(vx[iz][ix],     vy[iz][ix] + 0.35f,     vz[iz][ix]);
                    ((fn_glColor4f)pGlColor4f)(cr, cg, cb, a10);
                    ((fn_glTexCoord2f)pGlTexCoord2f)(u2[iz][ix+1],   v2[iz][ix+1]);   ((fn_glVertex3f)pGlVertex3f)(vx[iz][ix+1],   vy[iz][ix+1] + 0.35f,   vz[iz][ix+1]);
                    ((fn_glColor4f)pGlColor4f)(cr, cg, cb, a11);
                    ((fn_glTexCoord2f)pGlTexCoord2f)(u2[iz+1][ix+1], v2[iz+1][ix+1]); ((fn_glVertex3f)pGlVertex3f)(vx[iz+1][ix+1], vy[iz+1][ix+1] + 0.35f, vz[iz+1][ix+1]);
                    ((fn_glColor4f)pGlColor4f)(cr, cg, cb, a01);
                    ((fn_glTexCoord2f)pGlTexCoord2f)(u2[iz+1][ix],   v2[iz+1][ix]);   ((fn_glVertex3f)pGlVertex3f)(vx[iz+1][ix],   vy[iz+1][ix] + 0.35f,   vz[iz+1][ix]);
                }
            }
            ((fn_glEnd)pGlEnd)();
        }
    }

    // -------------------------------------------------------------------------
    // PASS 3: 56 Persistent World-Space Drifting 3D Wind Wisps (volumetric puffs)
    // -------------------------------------------------------------------------
    if (custom_fog_flowing_setting.value == 1 && s_wisp_tex != 0 && pGlGetFloatv) {
        if (!s_wisps_inited) {
            s_wisps_inited = true;
            for (int i = 0; i < MAX_FOG_WISPS; i++) {
                spawn_wisp(&s_wisps[i], ev->cam.x, ev->cam.y, ev->cam.z, dir_x, dir_z, range, h_off, true);
            }
        }

        // Extract camera Right & Up basis vectors directly from active GL_MODELVIEW_MATRIX!
        float mv[16] = {};
        ((fn_glGetFloatv)pGlGetFloatv)(CF_GL_MODELVIEW_MATRIX, mv);
        float cam_rx = mv[0], cam_ry = mv[4], cam_rz = mv[8];
        float cam_ux = mv[1], cam_uy = mv[5], cam_uz = mv[9];

        ((fn_glBindTexture)pGlBindTexture)(CF_GL_TEXTURE_2D, s_wisp_tex);
        ((fn_glBegin)pGlBegin)(CF_GL_QUADS);

        const float perp_x = -dir_z;
        const float perp_z =  dir_x;
        const double max_d2 = (double)((range + 6.0f) * (range + 6.0f));

        for (int i = 0; i < MAX_FOG_WISPS; i++) {
            FogWisp *w = &s_wisps[i];
            w->age += dt;

            // Advect along wind vector + fluid curl lateral sway + gentle buoyancy
            float swirl = libc_sinf(t_now * 0.75f + w->phase + (float)w->wx * 0.08f) * 0.95f * turb;
            float lift  = cf_cosf(t_now * 0.55f + w->phase * 1.3f + (float)w->wz * 0.08f) * 0.35f * turb;
            float v_wind = speed * 2.4f * w->speed_mul;
            w->wx += (double)((dir_x * v_wind + perp_x * swirl) * dt);
            w->wz += (double)((dir_z * v_wind + perp_z * swirl) * dt);
            w->wy += (double)(lift * dt);

            double rx = w->wx - ev->cam.x;
            double ry = w->wy - ev->cam.y;
            double rz = w->wz - ev->cam.z;
            double d2 = rx * rx + rz * rz;
            if (!w->active || w->age >= w->max_age || d2 > max_d2 || ry < -18.0 || ry > 22.0) {
                spawn_wisp(w, ev->cam.x, ev->cam.y, ev->cam.z, dir_x, dir_z, range, h_off, false);
                rx = w->wx - ev->cam.x;
                ry = w->wy - ev->cam.y;
                rz = w->wz - ev->cam.z;
                d2 = rx * rx + rz * rz;
            }

            float dist = (float)libc_sqrt(d2 + ry * ry);
            float life_t = cf_clampf(w->age / w->max_age, 0.0f, 1.0f);
            float life_fade = libc_sinf(life_t * 3.14159265f);
            float near_fade = cf_smoothstep(2.8f, 7.5f, dist);
            float far_fade  = 1.0f - cf_smoothstep(range * 0.65f, range, dist);
            float alpha = density * 0.28f * w->alpha_mul * life_fade * near_fade * far_fade;
            if (alpha < 0.004f) continue;

            float hw = w->size * w->stretch * 0.5f;
            float hh = w->size * 0.5f;
            float cx = (float)rx, cy = (float)ry, cz = (float)rz;

            float dx_r = cam_rx * hw, dy_r = cam_ry * hw, dz_r = cam_rz * hw;
            float dx_u = cam_ux * hh, dy_u = cam_uy * hh, dz_u = cam_uz * hh;

            ((fn_glColor4f)pGlColor4f)(cr, cg, cb, alpha);
            ((fn_glTexCoord2f)pGlTexCoord2f)(0.0f, 0.0f);
            ((fn_glVertex3f)pGlVertex3f)(cx - dx_r - dx_u, cy - dy_r - dy_u, cz - dz_r - dz_u);
            ((fn_glTexCoord2f)pGlTexCoord2f)(1.0f, 0.0f);
            ((fn_glVertex3f)pGlVertex3f)(cx + dx_r - dx_u, cy + dy_r - dy_u, cz + dz_r - dz_u);
            ((fn_glTexCoord2f)pGlTexCoord2f)(1.0f, 1.0f);
            ((fn_glVertex3f)pGlVertex3f)(cx + dx_r + dx_u, cy + dy_r + dy_u, cz + dz_r + dz_u);
            ((fn_glTexCoord2f)pGlTexCoord2f)(0.0f, 1.0f);
            ((fn_glVertex3f)pGlVertex3f)(cx - dx_r + dx_u, cy - dy_r + dy_u, cz - dz_r + dz_u);
        }
        ((fn_glEnd)pGlEnd)();
    }

    if (pGlPopMatrix) ((fn_glPopMatrix)pGlPopMatrix)();

    // Restore ALL saved OpenGL states cleanly
    ((fn_glDepthMask)pGlDepthMask)(prev_depth_mask ? 1 : 0);
    if (!prev_depth_test) ((fn_glDisable)pGlDisable)(CF_GL_DEPTH_TEST);
    if (prev_cull)        ((fn_glEnable)pGlEnable)(CF_GL_CULL_FACE);
    if (prev_alpha_test)  ((fn_glEnable)pGlEnable)(CF_GL_ALPHA_TEST);
    if (prev_fog)         ((fn_glEnable)pGlEnable)(CF_GL_FOG);
    if (prev_lighting)    ((fn_glEnable)pGlEnable)(CF_GL_LIGHTING);

    if (pGlActiveTexture) ((fn_glActiveTexture)pGlActiveTexture)(CF_GL_TEXTURE0);
    ((fn_glBindTexture)pGlBindTexture)(CF_GL_TEXTURE_2D, (unsigned int)prev_tex0);
    if (!prev_tex0_en) ((fn_glDisable)pGlDisable)(CF_GL_TEXTURE_2D);

    if (pGlActiveTexture) {
        ((fn_glActiveTexture)pGlActiveTexture)(CF_GL_TEXTURE1);
        if (prev_tex1_en) ((fn_glEnable)pGlEnable)(CF_GL_TEXTURE_2D);
        ((fn_glActiveTexture)pGlActiveTexture)((unsigned int)prev_active_tex);
    }

    ((fn_glColor4f)pGlColor4f)(1.0f, 1.0f, 1.0f, 1.0f);
}

extern "C" EnvModule custom_fog_module_descriptor = {
    "Custom Fog",
    "Custom-colored atmospheric haze & flowing 3D wind fog.",
    5, // category = 5 (Environment)
    0,
    {0, 0, 0},
    0,
    0,
    0,
    {0},
    {0},
    0.0f,
    {0},
    0,
    {0},
    {
        /* 0: on_tick */       {(EnvHandler)custom_fog_on_tick, (void *)10000},
        /* 1..4 */             {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
        /* 5: on_toggle */     {(EnvHandler)custom_fog_on_toggle, nullptr},
        /* 6: on_render_3d */  {(EnvHandler)custom_fog_on_render_3d, (void *)20000}, // draw before ESPs!
        /* 7..25 */            {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
                               {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
                               {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
                               {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
                               {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
        /* 26: on_shutdown */  {(EnvHandler)custom_fog_on_shutdown, nullptr}
    },
    (void (*)(void *, void *))custom_fog_gui,
    (void (*)(void *))custom_fog_register,
    (void (*)(void *))custom_fog_status
};
