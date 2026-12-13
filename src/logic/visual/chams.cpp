// Chams - see players through walls, with GLSL 3D procedural shaders, clean alpha opacity,
// ignore-self filtering, multi-ring glowing silhouette outline, and full Stream Proof (OBS-hidden) support.
//
// Pipeline:
//   1. Filtering:
//      - Skips inventory paper-doll preview, bots/friendlies, and (when enabled) the local player.
//   2. Normal Mode (Stream Proof OFF):
//      - Pass 1A (Through-walls): GL_GREATER + depthMask(FALSE) with independent Wall opacity.
//      - Pass 1B (Visible): When translucent (< 99% opacity or Hologram), runs a same-shader
//        color-masked depth pre-pass (glColorMask(0,0,0,0) + GL_LEQUAL + depthMask(1)) followed by
//        a single-layer GL_LEQUAL + depthMask(0) + GL_BLEND pass so internal limbs NEVER double-blend
//        and GL_EQUAL ULP precision issues NEVER occur! Restores program, depth, and blend state
//        early right before vanilla nametags via chams_before_can_render_name().
//   3. Stream Proof Mode (Stream Proof ON — 100% OBS-hidden):
//      - Renders the vanilla untouched player onto Minecraft's native framebuffer (OBS sees nothing).
//      - Stamps colored Chams body into offscreen sp_body_fbo (RGBA8+Depth) and glow silhouette
//        into mask_fbo, then composites both onto StreamProof's WDA_EXCLUDEFROMCAPTURE overlay FBO
//        inside StreamProof_BeginWorldPass().
#include "starline/engine.h"
#include "starline/gl_slots.h"
#include "starline/jids.h"

// ---- Setting ABI Structs ----
struct ChamsToggleSetting {
    char padding_00[0x10];
    const char *label;
    unsigned char value;
    unsigned char saved;
    char padding_1a[6];
};

struct ChamsSliderSetting {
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

struct ChamsEnumSetting {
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
static_assert(__builtin_offsetof(ChamsEnumSetting, label) == 0x18, "ChamsEnumSetting::label");
static_assert(__builtin_offsetof(ChamsEnumSetting, count) == 0x20, "ChamsEnumSetting::count");
static_assert(__builtin_offsetof(ChamsEnumSetting, items) == 0x28, "ChamsEnumSetting::items");
static_assert(__builtin_offsetof(ChamsEnumSetting, value) == 0x30, "ChamsEnumSetting::value");

struct ChamsColorSetting {
    const char *label;
    float r, g, b;
    float sr, sg, sb;
};

static const char *const kChamsStyles[8] = {
    "Material", "Flat", "Tinted", "Fluid", "Pulse", "Rainbow", "Hologram", "Galaxy"
};

// ---- Merged into Player ESP (default color #B4B4D0FF) ----
extern "C" unsigned char chams_module_enabled;
extern "C" unsigned char chams_hide_friendlies_value; // legacy symbol preserved
extern "C" unsigned char player_esp_module_descriptor[];
extern "C" unsigned char player_esp_hide_friendlies;

extern "C" ChamsToggleSetting esp_chams_enabled_setting   = { {}, "Chams", 0, 0, {} };
extern "C" ChamsToggleSetting chams_ignore_self_setting   = { {}, "Ignore self", 0, 0, {} };
extern "C" ChamsToggleSetting chams_through_walls_setting = { {}, "Through walls", 1, 1, {} };
extern "C" ChamsToggleSetting chams_colored_setting       = { {}, "Colored", 1, 1, {} };
extern "C" ChamsEnumSetting   chams_style_setting         = { {}, "Style", 8, 0, kChamsStyles, 0, 0, 0, {} };
extern "C" ChamsColorSetting  chams_color_setting         = {
    "Color", 180.0f / 255.0f, 180.0f / 255.0f, 208.0f / 255.0f,
    180.0f / 255.0f, 180.0f / 255.0f, 208.0f / 255.0f
};
extern "C" ChamsColorSetting  chams_color2_setting        = {
    "Color 2", 110.0f / 255.0f, 206.0f / 255.0f, 255.0f / 255.0f,
    110.0f / 255.0f, 206.0f / 255.0f, 255.0f / 255.0f
};
extern "C" ChamsSliderSetting chams_speed_setting         = {
    {}, "Effect speed", "%.1fx", 0.1f, 1.0f, 0.2f, 3.0f, 1.0f, 1.0f, {}
};
extern "C" ChamsSliderSetting chams_opacity_setting       = {
    {}, "Opacity", "%.0f%%", 5.0f, 1.0f, 5.0f, 100.0f, 75.0f, 75.0f, {}
};
extern "C" ChamsSliderSetting chams_wall_opacity_setting  = {
    {}, "Wall opacity", "%.0f%%", 5.0f, 1.0f, 5.0f, 100.0f, 55.0f, 55.0f, {}
};

extern "C" ChamsToggleSetting chams_glow_outline_setting  = { {}, "Glow outline", 0, 0, {} };
extern "C" ChamsColorSetting  chams_outline_color_setting = {
    "Outline color", 180.0f / 255.0f, 180.0f / 255.0f, 208.0f / 255.0f,
    180.0f / 255.0f, 180.0f / 255.0f, 208.0f / 255.0f
};
extern "C" ChamsSliderSetting chams_outline_width_setting = {
    {}, "Outline width", "%.1fpx", 0.5f, 1.0f, 1.0f, 5.0f, 2.0f, 2.0f, {}
};
extern "C" ChamsSliderSetting chams_glow_radius_setting   = {
    {}, "Glow radius", "%.0fpx", 1.0f, 1.0f, 2.0f, 12.0f, 7.0f, 7.0f, {}
};
extern "C" ChamsSliderSetting chams_glow_strength_setting = {
    {}, "Glow strength", "%.1fx", 0.1f, 1.0f, 0.2f, 2.0f, 1.2f, 1.2f, {}
};

// ---- Game / Engine Imports ----
FN(double, time_now, ());
FN(double, libc_floor, (double x));
FN(void *, get_minecraft, (void *jvm));
FN(void *, get_local_player, (void *jvm, void *minecraft));
FN(unsigned char, entity_flags_has, (void *jvm, void *entity, int mode));
FN(void, java_jni_call_nonvirtual_renderer_living_entity_do_render,
   (void *jvm, void *object, void *other_object, double x, double d0, double d1, float f0, float f1));
extern "C" bool StreamProof_IsActive(void);
extern "C" void starline_logf(const char *fmt, ...);

// ---- GL Function Typedefs (from gl_slots.h) ----
typedef GLuint    (APIENTRY *fn_glCreateShader)(GLenum);
typedef void      (APIENTRY *fn_glShaderSource)(GLuint, GLsizei, const GLchar *const *, const GLint *);
typedef void      (APIENTRY *fn_glCompileShader)(GLuint);
typedef void      (APIENTRY *fn_glGetShaderiv)(GLuint, GLenum, GLint *);
typedef void      (APIENTRY *fn_glGetShaderInfoLog)(GLuint, GLsizei, GLsizei *, GLchar *);
typedef void      (APIENTRY *fn_glDeleteShader)(GLuint);
typedef GLuint    (APIENTRY *fn_glCreateProgram)(void);
typedef void      (APIENTRY *fn_glAttachShader)(GLuint, GLuint);
typedef void      (APIENTRY *fn_glLinkProgram)(GLuint);
typedef void      (APIENTRY *fn_glGetProgramiv)(GLuint, GLenum, GLint *);
typedef void      (APIENTRY *fn_glGetProgramInfoLog)(GLuint, GLsizei, GLsizei *, GLchar *);
typedef void      (APIENTRY *fn_glDeleteProgram)(GLuint);
typedef void      (APIENTRY *fn_glUseProgram)(GLuint);
typedef GLboolean (APIENTRY *fn_glIsProgram)(GLuint);
typedef GLint     (APIENTRY *fn_glGetUniformLocation)(GLuint, const GLchar *);
typedef void      (APIENTRY *fn_glUniform1i)(GLint, GLint);
typedef void      (APIENTRY *fn_glUniform1f)(GLint, GLfloat);
typedef void      (APIENTRY *fn_glUniform2f)(GLint, GLfloat, GLfloat);
typedef void      (APIENTRY *fn_glUniform3f)(GLint, GLfloat, GLfloat, GLfloat);
typedef void      (APIENTRY *fn_glUniform4f)(GLint, GLfloat, GLfloat, GLfloat, GLfloat);

typedef void      (APIENTRY *fn_glGenFramebuffers)(GLsizei, GLuint *);
typedef void      (APIENTRY *fn_glDeleteFramebuffers)(GLsizei, const GLuint *);
typedef void      (APIENTRY *fn_glBindFramebuffer)(GLenum, GLuint);
typedef void      (APIENTRY *fn_glFramebufferTexture2D)(GLenum, GLenum, GLenum, GLuint, GLint);
typedef void      (APIENTRY *fn_glGenRenderbuffers)(GLsizei, GLuint *);
typedef void      (APIENTRY *fn_glDeleteRenderbuffers)(GLsizei, const GLuint *);
typedef void      (APIENTRY *fn_glBindRenderbuffer)(GLenum, GLuint);
typedef void      (APIENTRY *fn_glRenderbufferStorage)(GLenum, GLenum, GLsizei, GLsizei);
typedef void      (APIENTRY *fn_glFramebufferRenderbuffer)(GLenum, GLenum, GLenum, GLuint);
typedef GLenum    (APIENTRY *fn_glCheckFramebufferStatus)(GLenum);

typedef void      (APIENTRY *fn_glGenTextures)(GLsizei, GLuint *);
typedef void      (APIENTRY *fn_glDeleteTextures)(GLsizei, const GLuint *);
typedef void      (APIENTRY *fn_glBindTexture)(GLenum, GLuint);
typedef void      (APIENTRY *fn_glActiveTexture)(GLenum);
typedef void      (APIENTRY *fn_glTexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *);
typedef void      (APIENTRY *fn_glTexParameteri)(GLenum, GLenum, GLint);

typedef void      (APIENTRY *fn_glEnable)(GLenum);
typedef void      (APIENTRY *fn_glDisable)(GLenum);
typedef GLboolean (APIENTRY *fn_glIsEnabled)(GLenum);
typedef void      (APIENTRY *fn_glPushAttrib)(GLbitfield);
typedef void      (APIENTRY *fn_glPopAttrib)(void);
typedef void      (APIENTRY *fn_glPolygonMode)(GLenum, GLenum);
typedef void      (APIENTRY *fn_glDepthFunc)(GLenum);
typedef void      (APIENTRY *fn_glBlendFunc)(GLenum, GLenum);
typedef void      (APIENTRY *fn_glBlendFuncSeparate)(GLenum, GLenum, GLenum, GLenum);
typedef void      (APIENTRY *fn_glDepthMask)(GLboolean);
typedef void      (APIENTRY *fn_glColorMask)(GLboolean, GLboolean, GLboolean, GLboolean);
typedef void      (APIENTRY *fn_glViewport)(GLint, GLint, GLsizei, GLsizei);
typedef void      (APIENTRY *fn_glClearColor)(GLfloat, GLfloat, GLfloat, GLfloat);
typedef void      (APIENTRY *fn_glClear)(GLbitfield);
typedef void      (APIENTRY *fn_glGetIntegerv)(GLenum, GLint *);
typedef void      (APIENTRY *fn_glGetFloatv)(GLenum, GLfloat *);
typedef void      (APIENTRY *fn_glGetBooleanv)(GLenum, GLboolean *);
typedef GLenum    (APIENTRY *fn_glGetError)(void);
typedef void      (APIENTRY *fn_glBegin)(GLenum);
typedef void      (APIENTRY *fn_glEnd)(void);
typedef void      (APIENTRY *fn_glTexCoord2f)(GLfloat, GLfloat);
typedef void      (APIENTRY *fn_glVertex2f)(GLfloat, GLfloat);

// ---- GLSL 120 Shaders ----
static const char *kBodyVertSrc =
    "#version 120\n"
    "varying vec2 vUv;\n"
    "varying vec3 vNorm;\n"
    "varying vec3 vViewPos;\n"
    "varying vec3 vObjPos;\n"
    "void main() {\n"
    "    vUv = (gl_TextureMatrix[0] * gl_MultiTexCoord0).st;\n"
    "    vec4 vp = gl_ModelViewMatrix * gl_Vertex;\n"
    "    vViewPos = vp.xyz;\n"
    "    vObjPos = gl_Vertex.xyz;\n"
    "    vNorm = gl_NormalMatrix * gl_Normal;\n"
    "    gl_Position = ftransform();\n"
    "}\n";

static const char *kBodyFragSrc =
    "#version 120\n"
    "uniform sampler2D uTex;\n"
    "uniform vec4 uColor;\n"
    "uniform vec4 uColor2;\n"
    "uniform float uTime;\n"
    "uniform int uStyle;\n"
    "varying vec2 vUv;\n"
    "varying vec3 vNorm;\n"
    "varying vec3 vViewPos;\n"
    "varying vec3 vObjPos;\n"
    "\n"
    "float ch_hash(vec2 p) {\n"
    "    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453123);\n"
    "}\n"
    "float ch_noise(vec2 p) {\n"
    "    vec2 i = floor(p);\n"
    "    vec2 f = fract(p);\n"
    "    f = f * f * (3.0 - 2.0 * f);\n"
    "    float a = ch_hash(i);\n"
    "    float b = ch_hash(i + vec2(1.0, 0.0));\n"
    "    float c = ch_hash(i + vec2(0.0, 1.0));\n"
    "    float d = ch_hash(i + vec2(1.0, 1.0));\n"
    "    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);\n"
    "}\n"
    "float ch_fbm(vec2 p) {\n"
    "    float v = 0.0;\n"
    "    v += 0.55 * ch_noise(p); p = p * 2.03 + vec2(17.1, 31.7);\n"
    "    v += 0.30 * ch_noise(p); p = p * 2.02 + vec2(11.3, 23.9);\n"
    "    v += 0.15 * ch_noise(p);\n"
    "    return v;\n"
    "}\n"
    "vec3 ch_hsv(float h, float s, float v) {\n"
    "    vec3 k = clamp(abs(fract(vec3(h) + vec3(0.0, 0.6666667, 0.3333333)) * 6.0 - 3.0) - 1.0, 0.0, 1.0);\n"
    "    return v * mix(vec3(1.0), k, s);\n"
    "}\n"
    "\n"
    "void main() {\n"
    "    vec4 tex = texture2D(uTex, vUv);\n"
    "    float texValid = max(\n"
    "        max(texture2D(uTex, vec2(0.1875, 0.1875)).a, texture2D(uTex, vec2(0.375, 0.40625)).a),\n"
    "        max(texture2D(uTex, vec2(0.125,  0.625)).a,  texture2D(uTex, vec2(0.5,   0.5)).a)\n"
    "    );\n"
    "    if (texValid > 0.1 && tex.a < 0.1) discard;\n"
    "\n"
    "    vec3 n = length(vNorm) > 0.001 ? normalize(vNorm) : vec3(0.0, 1.0, 0.0);\n"
    "    vec3 v = length(vViewPos) > 0.001 ? normalize(-vViewPos) : vec3(0.0, 0.0, 1.0);\n"
    "    float ndl = 0.56 + 0.44 * abs(dot(n, normalize(vec3(0.28, 0.86, 0.42))));\n"
    "    float rim = pow(max(1.0 - abs(dot(n, v)), 0.0001), 2.0);\n"
    "    float t = uTime * max(uColor2.a, 0.1);\n"
    "    vec3 c1 = uColor.rgb;\n"
    "    vec3 c2 = uColor2.rgb;\n"
    "    vec3 rgb = c1;\n"
    "    float outAlpha = uColor.a;\n"
    "\n"
    "    if (uStyle == 0) {\n"
    "        rgb = c1 * ndl + mix(c1, vec3(1.0), 0.45) * (rim * 0.58);\n"
    "    } else if (uStyle == 1) {\n"
    "        rgb = c1;\n"
    "    } else if (uStyle == 2) {\n"
    "        rgb = (texValid > 0.1) ? mix(tex.rgb, c1, 0.58) : c1;\n"
    "    } else if (uStyle == 3) {\n"
    "        vec2 fp = vec2(vObjPos.x + vObjPos.z * 0.72, vObjPos.y) * 1.85;\n"
    "        vec2 q = vec2(\n"
    "            ch_fbm(fp + vec2(0.0, -t * 0.65)),\n"
    "            ch_fbm(fp + vec2(4.2, 1.8 + t * 0.50))\n"
    "        );\n"
    "        float flow = ch_fbm(fp + 2.35 * q + vec2(t * 0.35, -t * 0.78));\n"
    "        float band = smoothstep(0.22, 0.82, flow);\n"
    "        float caustic = smoothstep(0.62, 0.90, flow);\n"
    "        vec3 base = mix(c1 * 0.72, c2 * 1.12, band);\n"
    "        vec3 sheen = mix(c2, vec3(1.0), 0.65) * (caustic * 0.55 + rim * 0.52);\n"
    "        rgb = base * (0.76 + 0.24 * ndl) + sheen;\n"
    "    } else if (uStyle == 4) {\n"
    "        float w = 0.5 + 0.5 * sin(vObjPos.y * 3.8 - t * 3.4 + sin(vObjPos.x * 2.2) * 0.5);\n"
    "        float crest = pow(max(w, 0.0001), 3.0);\n"
    "        vec3 base = mix(c1, c2, w);\n"
    "        rgb = base * (0.72 + 0.28 * ndl) + mix(c2, vec3(1.0), 0.5) * (crest * 0.42 + rim * 0.48);\n"
    "    } else if (uStyle == 5) {\n"
    "        float hue = fract(vObjPos.y * 0.32 + (vObjPos.x + vObjPos.z) * 0.14 - t * 0.24);\n"
    "        vec3 col = ch_hsv(hue, 0.68, 0.96);\n"
    "        rgb = col * (0.72 + 0.28 * ndl) + mix(col, vec3(1.0), 0.5) * (rim * 0.52);\n"
    "    } else if (uStyle == 6) {\n"
    "        float scan = 0.5 + 0.5 * sin(vObjPos.y * 34.0 - t * 8.5);\n"
    "        float sweep = smoothstep(0.84, 1.0, 0.5 + 0.5 * sin(vObjPos.y * 2.6 - t * 2.6));\n"
    "        float edge = pow(max(1.0 - abs(dot(n, v)), 0.0001), 1.45);\n"
    "        float flick = 0.92 + 0.08 * sin(t * 27.0 + vObjPos.y * 5.0);\n"
    "        vec3 col = mix(c1, c2, clamp(edge * 0.75 + sweep * 0.65, 0.0, 1.0));\n"
    "        rgb = (col * (0.75 + 0.35 * scan) + vec3(0.32) * sweep + mix(c2, vec3(1.0), 0.5) * (edge * 0.55)) * flick;\n"
    "        outAlpha = uColor.a * clamp(0.18 + edge * 0.82 + sweep * 0.42 + scan * 0.14, 0.08, 1.0);\n"
    "    } else if (uStyle == 7) {\n"
    "        vec2 sp = (vViewPos.xy / max(-vViewPos.z, 0.55)) * 2.8 + vObjPos.xy * 0.22;\n"
    "        vec2 q = vec2(ch_fbm(sp * 1.15 + vec2(t * 0.10, -t * 0.08)), ch_fbm(sp * 1.15 + vec2(5.1, 2.3)));\n"
    "        float neb = ch_fbm(sp * 1.45 + 1.8 * q - vec2(0.0, t * 0.14));\n"
    "        vec3 spaceBg = vec3(0.03, 0.02, 0.08);\n"
    "        vec3 nebCol = mix(spaceBg, mix(c1, c2, smoothstep(0.30, 0.78, neb)), smoothstep(0.18, 0.86, neb));\n"
    "        vec2 sg = sp * 6.5;\n"
    "        vec2 cell = floor(sg);\n"
    "        vec2 cf = fract(sg) - 0.5;\n"
    "        float sh = ch_hash(cell);\n"
    "        float star = 0.0;\n"
    "        if (sh > 0.74) {\n"
    "            vec2 off = vec2(ch_hash(cell + vec2(13.7, 2.1)), ch_hash(cell + vec2(4.9, 19.3))) - 0.5;\n"
    "            float d = length(cf - off * 0.55);\n"
    "            float tw = 0.55 + 0.45 * sin(t * 4.2 + sh * 31.4);\n"
    "            star = (1.0 - smoothstep(0.01, 0.18, d)) * tw;\n"
    "        }\n"
    "        rgb = nebCol + mix(c2, vec3(1.0), 0.75) * (star * 1.35) + mix(c1, c2, 0.5) * (rim * 0.42);\n"
    "    }\n"
    "\n"
    "    gl_FragColor = vec4(clamp(rgb, 0.0, 1.0), clamp(outAlpha, 0.0, 1.0));\n"
    "}\n";

// Minimal ultra-safe fallback fragment shader if an exotic GPU driver rejects kBodyFragSrc
static const char *kBodyFallbackFragSrc =
    "#version 120\n"
    "uniform sampler2D uTex;\n"
    "uniform vec4 uColor;\n"
    "uniform int uStyle;\n"
    "varying vec2 vUv;\n"
    "varying vec3 vNorm;\n"
    "varying vec3 vViewPos;\n"
    "void main() {\n"
    "    vec4 tex = texture2D(uTex, vUv);\n"
    "    float texValid = max(\n"
    "        max(texture2D(uTex, vec2(0.1875, 0.1875)).a, texture2D(uTex, vec2(0.375, 0.40625)).a),\n"
    "        max(texture2D(uTex, vec2(0.125,  0.625)).a,  texture2D(uTex, vec2(0.5,   0.5)).a)\n"
    "    );\n"
    "    if (texValid > 0.1 && tex.a < 0.1) discard;\n"
    "    vec3 rgb = uColor.rgb;\n"
    "    if (uStyle == 0) {\n"
    "        vec3 n = length(vNorm) > 0.001 ? normalize(vNorm) : vec3(0.0, 1.0, 0.0);\n"
    "        vec3 v = length(vViewPos) > 0.001 ? normalize(-vViewPos) : vec3(0.0, 0.0, 1.0);\n"
    "        float ndl = 0.56 + 0.44 * abs(dot(n, normalize(vec3(0.28, 0.86, 0.42))));\n"
    "        float rim = pow(max(1.0 - abs(dot(n, v)), 0.0001), 2.1);\n"
    "        rgb = uColor.rgb * ndl + mix(uColor.rgb, vec3(1.0), 0.45) * (rim * 0.58);\n"
    "    } else if (uStyle == 2 && texValid > 0.1) {\n"
    "        rgb = mix(tex.rgb, uColor.rgb, 0.58);\n"
    "    }\n"
    "    gl_FragColor = vec4(clamp(rgb, 0.0, 1.0), uColor.a);\n"
    "}\n";

static const char *kMaskVertSrc =
    "#version 120\n"
    "varying vec2 vUv;\n"
    "void main() {\n"
    "    vUv = (gl_TextureMatrix[0] * gl_MultiTexCoord0).st;\n"
    "    gl_Position = ftransform();\n"
    "}\n";

static const char *kMaskFragSrc =
    "#version 120\n"
    "uniform sampler2D uTex;\n"
    "uniform vec3 uColor;\n"
    "varying vec2 vUv;\n"
    "void main() {\n"
    "    vec4 tex = texture2D(uTex, vUv);\n"
    "    float texValid = max(\n"
    "        max(texture2D(uTex, vec2(0.1875, 0.1875)).a, texture2D(uTex, vec2(0.375, 0.40625)).a),\n"
    "        max(texture2D(uTex, vec2(0.125,  0.625)).a,  texture2D(uTex, vec2(0.5,   0.5)).a)\n"
    "    );\n"
    "    if (texValid > 0.1 && tex.a < 0.1) discard;\n"
    "    gl_FragColor = vec4(uColor, 1.0);\n"
    "}\n";

static const char *kGlowVertSrc =
    "#version 120\n"
    "varying vec2 vUv;\n"
    "void main() {\n"
    "    vUv = gl_MultiTexCoord0.st;\n"
    "    gl_Position = gl_Vertex;\n"
    "}\n";

static const char *kGlowFragSrc =
    "#version 120\n"
    "uniform sampler2D uMask;\n"
    "uniform vec2 uTexel;\n"
    "uniform float uOutlineWidth;\n"
    "uniform float uGlowRadius;\n"
    "uniform float uGlowStrength;\n"
    "varying vec2 vUv;\n"
    "void main() {\n"
    "    vec4 center = texture2D(uMask, vUv);\n"
    "    if (center.a > 0.5) discard;\n"
    "    float maxR = max(uOutlineWidth, uGlowRadius);\n"
    "    float minDist = 999.0;\n"
    "    float glowAccum = 0.0;\n"
    "    float weightSum = 0.0;\n"
    "    vec3 colAccum = vec3(0.0);\n"
    "    for (int ring = 0; ring < 4; ring++) {\n"
    "        float rad;\n"
    "        float w;\n"
    "        if (ring == 0)      { rad = min(1.0, uOutlineWidth);              w = 1.0; }\n"
    "        else if (ring == 1) { rad = uOutlineWidth;                        w = 0.85; }\n"
    "        else if (ring == 2) { rad = mix(uOutlineWidth, maxR, 0.48);       w = 0.52; }\n"
    "        else                { rad = maxR;                                 w = 0.25; }\n"
    "        for (int i = 0; i < 12; i++) {\n"
    "            float ang = float(i) * 0.52359878 + float(ring) * 0.19634954;\n"
    "            vec2 off = vec2(cos(ang), sin(ang)) * rad * uTexel;\n"
    "            vec4 s = texture2D(uMask, vUv + off);\n"
    "            if (s.a > 0.15) {\n"
    "                if (rad < minDist) minDist = rad;\n"
    "                glowAccum += s.a * w;\n"
    "                colAccum += s.rgb * (s.a * w);\n"
    "            }\n"
    "            weightSum += w;\n"
    "        }\n"
    "    }\n"
    "    if (glowAccum <= 0.001) discard;\n"
    "    vec3 baseCol = colAccum / glowAccum;\n"
    "    float core = (minDist <= uOutlineWidth + 0.05) ? 1.0 : 0.0;\n"
    "    float halo = clamp((glowAccum / max(weightSum * 0.20, 0.001)) * uGlowStrength, 0.0, 1.0);\n"
    "    halo = pow(max(halo, 0.0001), 0.82);\n"
    "    vec3 finalRgb = mix(baseCol, min(baseCol * 1.38 + vec3(0.24), vec3(1.0)), core * 0.78);\n"
    "    float finalAlpha = clamp(max(core * 0.96, halo * 0.82), 0.0, 1.0);\n"
    "    gl_FragColor = vec4(finalRgb, finalAlpha);\n"
    "}\n";

static const char *kBlitFragSrc =
    "#version 120\n"
    "uniform sampler2D uTex;\n"
    "varying vec2 vUv;\n"
    "void main() {\n"
    "    vec4 c = texture2D(uTex, vUv);\n"
    "    if (c.a <= 0.005) discard;\n"
    "    gl_FragColor = c;\n"
    "}\n";

// ---- Chams GPU State ----
struct ChamsGlState {
    bool shaders_tried;
    bool shaders_ok;

    GLuint prog_body;
    GLint  u_body_tex, u_body_color, u_body_color2, u_body_time, u_body_style;

    GLuint prog_mask;
    GLint  u_mask_tex, u_mask_color;

    GLuint prog_glow;
    GLint  u_glow_mask, u_glow_texel, u_glow_ow, u_glow_rad, u_glow_str;

    GLuint prog_blit;
    GLint  u_blit_tex;

    // Glow silhouette offscreen FBO
    GLuint mask_fbo;
    GLuint mask_tex;
    GLuint mask_rbo;
    int    mask_w;
    int    mask_h;
    bool   mask_has_data;

    // Stream Proof offscreen colored-body FBO (OBS-hidden!)
    GLuint sp_body_fbo;
    GLuint sp_body_tex;
    GLuint sp_body_rbo;
    int    sp_body_w;
    int    sp_body_h;
    bool   sp_body_has_data;

    // Active body-pass restore state (restored early right before vanilla nametags!)
    bool      body_shader_active;
    bool      body_changed_blend;
    bool      body_changed_depth;
    GLint     body_prev_prog;
    GLboolean body_prev_blend;
    GLint     body_prev_src_rgb, body_prev_dst_rgb, body_prev_src_a, body_prev_dst_a;
    GLboolean body_prev_depth_test;
    GLint     body_prev_depth_func;
    GLboolean body_prev_depth_mask;

    unsigned char suppress_nametag;

    // PolyPatcher EntityCulling bypass
    bool     patcher_cull_checked;
    jclass   patcher_cull_cls;
    jfieldID patcher_cull_fid;
};

static ChamsGlState g_chams;

static bool chams_is_local_player(void *jvm_ptr, void *entity) {
    if (!jvm_ptr || !entity) return false;
    Jvm *jvm = (Jvm *)jvm_ptr;
    JNIEnv *env = jvm->env;
    if (!env || !jvm->ids) return false;
    if (jvm->ids->EntityPlayerSP) {
        jboolean is_sp = (*env)->IsInstanceOf(env, (jobject)entity, jvm->ids->EntityPlayerSP);
        if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); return false; }
        return is_sp != 0;
    }
    void *mc = get_minecraft(jvm_ptr);
    if (!mc) return false;
    void *lp = get_local_player(jvm_ptr, mc);
    (*env)->DeleteLocalRef(env, (jobject)mc);
    if (!lp) return false;
    bool same = (*env)->IsSameObject(env, (jobject)entity, (jobject)lp) != 0;
    (*env)->DeleteLocalRef(env, (jobject)lp);
    return same;
}

static void chams_init_patcher_culling(Jvm *jvm) {
    if (g_chams.patcher_cull_checked) return;
    g_chams.patcher_cull_checked = true;
    if (!jvm || !jvm->env || !jvm->ids) return;

    JNIEnv *env = jvm->env;
    jclass cls = nullptr;
    jobject loader = (jobject)jvm->ids->gameClassLoader;
    jmethodID loadMid = (jmethodID)jvm->ids->gameClassLoaderLoadClass;
    if (loader && loadMid) {
        jstring jn = (*env)->NewStringUTF(env, "club.sk1er.patcher.util.world.render.culling.EntityCulling");
        if (jn) {
            cls = (jclass)(*env)->CallObjectMethod(env, loader, loadMid, jn);
            (*env)->DeleteLocalRef(env, jn);
            if ((*env)->ExceptionCheck(env)) {
                (*env)->ExceptionClear(env);
                cls = nullptr;
            }
        }
    }
    if (!cls) {
        cls = (*env)->FindClass(env, "club/sk1er/patcher/util/world/render/culling/EntityCulling");
        if ((*env)->ExceptionCheck(env)) {
            (*env)->ExceptionClear(env);
            cls = nullptr;
        }
    }
    if (!cls) {
        starline_logf("chams: PolyPatcher EntityCulling not present");
        return;
    }

    jfieldID fid = (*env)->GetStaticFieldID(env, cls, "shouldPerformCulling", "Z");
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        fid = nullptr;
    }
    if (!fid) {
        (*env)->DeleteLocalRef(env, cls);
        return;
    }

    jclass gref = (jclass)(*env)->NewGlobalRef(env, cls);
    (*env)->DeleteLocalRef(env, cls);
    if (!gref) return;

    g_chams.patcher_cull_cls = gref;
    g_chams.patcher_cull_fid = fid;
    starline_logf("chams: PolyPatcher EntityCulling detected — bypassing during Chams player passes");
}

static jboolean chams_suspend_patcher_culling(void *jvm_ptr) {
    Jvm *jvm = (Jvm *)jvm_ptr;
    if (!g_chams.patcher_cull_checked) chams_init_patcher_culling(jvm);
    if (!g_chams.patcher_cull_cls || !g_chams.patcher_cull_fid || !jvm || !jvm->env) return 0;
    JNIEnv *env = jvm->env;
    jboolean prev = (*env)->GetStaticBooleanField(env, g_chams.patcher_cull_cls, g_chams.patcher_cull_fid);
    if (prev) {
        (*env)->SetStaticBooleanField(env, g_chams.patcher_cull_cls, g_chams.patcher_cull_fid, 0);
    }
    return prev;
}

static void chams_resume_patcher_culling(void *jvm_ptr, jboolean prev) {
    if (!prev || !g_chams.patcher_cull_cls || !g_chams.patcher_cull_fid || !jvm_ptr) return;
    Jvm *jvm = (Jvm *)jvm_ptr;
    if (!jvm->env) return;
    JNIEnv *env = jvm->env;
    (*env)->SetStaticBooleanField(env, g_chams.patcher_cull_cls, g_chams.patcher_cull_fid, prev);
}

extern "C" void chams_release_jni_refs(JNIEnv *env) {
    if (env && g_chams.patcher_cull_cls) {
        (*env)->DeleteGlobalRef(env, g_chams.patcher_cull_cls);
    }
    g_chams.patcher_cull_cls = nullptr;
    g_chams.patcher_cull_fid = nullptr;
    g_chams.patcher_cull_checked = false;
}

static void chams_destroy_fbo_pair(GLuint *fbo, GLuint *rbo, GLuint *tex, int *w, int *h, bool *has) {
    if (*fbo && pGlDeleteFramebuffers)  ((fn_glDeleteFramebuffers)pGlDeleteFramebuffers)(1, fbo);
    if (*rbo && pGlDeleteRenderbuffers) ((fn_glDeleteRenderbuffers)pGlDeleteRenderbuffers)(1, rbo);
    if (*tex && pGlDeleteTextures)      ((fn_glDeleteTextures)pGlDeleteTextures)(1, tex);
    *fbo = 0; *rbo = 0; *tex = 0;
    *w = 0; *h = 0; *has = false;
}

extern "C" void chams_gl_shutdown(void) {
    if (g_chams.prog_body && pGlDeleteProgram) ((fn_glDeleteProgram)pGlDeleteProgram)(g_chams.prog_body);
    if (g_chams.prog_mask && pGlDeleteProgram) ((fn_glDeleteProgram)pGlDeleteProgram)(g_chams.prog_mask);
    if (g_chams.prog_glow && pGlDeleteProgram) ((fn_glDeleteProgram)pGlDeleteProgram)(g_chams.prog_glow);
    if (g_chams.prog_blit && pGlDeleteProgram) ((fn_glDeleteProgram)pGlDeleteProgram)(g_chams.prog_blit);
    chams_destroy_fbo_pair(&g_chams.mask_fbo, &g_chams.mask_rbo, &g_chams.mask_tex,
                           &g_chams.mask_w, &g_chams.mask_h, &g_chams.mask_has_data);
    chams_destroy_fbo_pair(&g_chams.sp_body_fbo, &g_chams.sp_body_rbo, &g_chams.sp_body_tex,
                           &g_chams.sp_body_w, &g_chams.sp_body_h, &g_chams.sp_body_has_data);

    g_chams.prog_body = g_chams.prog_mask = g_chams.prog_glow = g_chams.prog_blit = 0;
    g_chams.shaders_tried = false;
    g_chams.shaders_ok = false;
    g_chams.body_shader_active = false;
    g_chams.body_changed_blend = false;
    g_chams.body_changed_depth = false;
    g_chams.suppress_nametag = 0;
}

static inline void chams_safe_use_program(GLint prog) {
    if (!pGlUseProgram) return;
    if (prog == 0) {
        ((fn_glUseProgram)pGlUseProgram)(0);
        return;
    }
    if (pGlIsProgram && !((fn_glIsProgram)pGlIsProgram)((GLuint)prog)) {
        ((fn_glUseProgram)pGlUseProgram)(0);
        return;
    }
    ((fn_glUseProgram)pGlUseProgram)((GLuint)prog);
}

static inline void chams_safe_active_texture(GLint unit) {
    if (!pGlActiveTexture) return;
    if (unit >= 0x84C0 && unit <= 0x84DF) {
        ((fn_glActiveTexture)pGlActiveTexture)((GLenum)unit);
    } else {
        ((fn_glActiveTexture)pGlActiveTexture)(0x84C0 /* GL_TEXTURE0 */);
    }
}

static inline GLenum chams_gl_err(void) {
    return pGlGetError ? ((fn_glGetError)pGlGetError)() : 0;
}

static GLuint chams_compile_shader(GLenum type, const char *src, const char *tag) {
    GLuint sh = ((fn_glCreateShader)pGlCreateShader)(type);
    if (!sh) return 0;
    ((fn_glShaderSource)pGlShaderSource)(sh, 1, &src, 0);
    ((fn_glCompileShader)pGlCompileShader)(sh);
    GLint ok = 0;
    ((fn_glGetShaderiv)pGlGetShaderiv)(sh, 0x8B81 /* GL_COMPILE_STATUS */, &ok);
    if (!ok) {
        char logbuf[384] = {};
        if (pGlGetShaderInfoLog) {
            GLsizei len = 0;
            ((fn_glGetShaderInfoLog)pGlGetShaderInfoLog)(sh, 380, &len, logbuf);
        }
        starline_logf("chams: shader compile FAILED (%s): %s", tag ? tag : "?", logbuf);
        ((fn_glDeleteShader)pGlDeleteShader)(sh);
        return 0;
    }
    return sh;
}

static GLuint chams_link_program(const char *vs_src, const char *fs_src, const char *tag) {
    GLuint vs = chams_compile_shader(0x8B31 /* GL_VERTEX_SHADER */, vs_src, tag);
    if (!vs) return 0;
    GLuint fs = chams_compile_shader(0x8B30 /* GL_FRAGMENT_SHADER */, fs_src, tag);
    if (!fs) {
        ((fn_glDeleteShader)pGlDeleteShader)(vs);
        return 0;
    }
    GLuint prog = ((fn_glCreateProgram)pGlCreateProgram)();
    ((fn_glAttachShader)pGlAttachShader)(prog, vs);
    ((fn_glAttachShader)pGlAttachShader)(prog, fs);
    ((fn_glLinkProgram)pGlLinkProgram)(prog);
    ((fn_glDeleteShader)pGlDeleteShader)(vs);
    ((fn_glDeleteShader)pGlDeleteShader)(fs);

    GLint ok = 0;
    ((fn_glGetProgramiv)pGlGetProgramiv)(prog, 0x8B82 /* GL_LINK_STATUS */, &ok);
    if (!ok) {
        char logbuf[384] = {};
        if (pGlGetProgramInfoLog) {
            GLsizei len = 0;
            ((fn_glGetProgramInfoLog)pGlGetProgramInfoLog)(prog, 380, &len, logbuf);
        }
        starline_logf("chams: program link FAILED (%s): %s", tag ? tag : "?", logbuf);
        ((fn_glDeleteProgram)pGlDeleteProgram)(prog);
        return 0;
    }
    return prog;
}

static bool chams_ensure_shaders(void) {
    if (g_chams.shaders_tried) return g_chams.shaders_ok;
    g_chams.shaders_tried = true;

    if (!pGlCreateShader || !pGlShaderSource || !pGlCompileShader || !pGlGetShaderiv ||
        !pGlDeleteShader || !pGlCreateProgram || !pGlAttachShader || !pGlLinkProgram ||
        !pGlGetProgramiv || !pGlDeleteProgram || !pGlUseProgram || !pGlGetUniformLocation ||
        !pGlUniform1i || !pGlUniform1f || !pGlUniform2f || !pGlUniform3f || !pGlUniform4f) {
        starline_logf("chams: GL shader slots missing");
        return false;
    }

    GLenum err_pre = chams_gl_err();
    g_chams.prog_body = chams_link_program(kBodyVertSrc, kBodyFragSrc, "body");
    if (!g_chams.prog_body) {
        starline_logf("chams: falling back to minimal body shader");
        g_chams.prog_body = chams_link_program(kBodyVertSrc, kBodyFallbackFragSrc, "body_fallback");
    }
    g_chams.prog_mask = chams_link_program(kMaskVertSrc, kMaskFragSrc, "mask");
    g_chams.prog_glow = chams_link_program(kGlowVertSrc, kGlowFragSrc, "glow");
    g_chams.prog_blit = chams_link_program(kGlowVertSrc, kBlitFragSrc, "blit");

    if (g_chams.prog_body) {
        g_chams.u_body_tex    = ((fn_glGetUniformLocation)pGlGetUniformLocation)(g_chams.prog_body, "uTex");
        g_chams.u_body_color  = ((fn_glGetUniformLocation)pGlGetUniformLocation)(g_chams.prog_body, "uColor");
        g_chams.u_body_color2 = ((fn_glGetUniformLocation)pGlGetUniformLocation)(g_chams.prog_body, "uColor2");
        g_chams.u_body_time   = ((fn_glGetUniformLocation)pGlGetUniformLocation)(g_chams.prog_body, "uTime");
        g_chams.u_body_style  = ((fn_glGetUniformLocation)pGlGetUniformLocation)(g_chams.prog_body, "uStyle");
    }
    if (g_chams.prog_mask) {
        g_chams.u_mask_tex   = ((fn_glGetUniformLocation)pGlGetUniformLocation)(g_chams.prog_mask, "uTex");
        g_chams.u_mask_color = ((fn_glGetUniformLocation)pGlGetUniformLocation)(g_chams.prog_mask, "uColor");
    }
    if (g_chams.prog_glow) {
        g_chams.u_glow_mask  = ((fn_glGetUniformLocation)pGlGetUniformLocation)(g_chams.prog_glow, "uMask");
        g_chams.u_glow_texel = ((fn_glGetUniformLocation)pGlGetUniformLocation)(g_chams.prog_glow, "uTexel");
        g_chams.u_glow_ow    = ((fn_glGetUniformLocation)pGlGetUniformLocation)(g_chams.prog_glow, "uOutlineWidth");
        g_chams.u_glow_rad   = ((fn_glGetUniformLocation)pGlGetUniformLocation)(g_chams.prog_glow, "uGlowRadius");
        g_chams.u_glow_str   = ((fn_glGetUniformLocation)pGlGetUniformLocation)(g_chams.prog_glow, "uGlowStrength");
    }
    if (g_chams.prog_blit) {
        g_chams.u_blit_tex   = ((fn_glGetUniformLocation)pGlGetUniformLocation)(g_chams.prog_blit, "uTex");
    }

    GLenum err_post = chams_gl_err();
    g_chams.shaders_ok = (g_chams.prog_body != 0 && g_chams.prog_mask != 0 && g_chams.prog_glow != 0);
    starline_logf("chams: shaders init ok=%d body=%u(%d,%d,%d,%d,%d) mask=%u glow=%u blit=%u err=%u/%u",
                (int)g_chams.shaders_ok,
                g_chams.prog_body, g_chams.u_body_tex, g_chams.u_body_color,
                g_chams.u_body_color2, g_chams.u_body_time, g_chams.u_body_style,
                g_chams.prog_mask, g_chams.prog_glow, g_chams.prog_blit,
                (unsigned)err_pre, (unsigned)err_post);
    return g_chams.shaders_ok;
}

static bool chams_ensure_fbo_pair(GLuint *fbo, GLuint *rbo, GLuint *tex, int *cw, int *ch, bool *has,
                                  int w, int h, const char *tag) {
    if (w <= 0 || h <= 0) return false;
    if (*fbo && *tex && *cw == w && *ch == h) return true;
    if (!pGlGenFramebuffers || !pGlBindFramebuffer || !pGlFramebufferTexture2D ||
        !pGlGenRenderbuffers || !pGlBindRenderbuffer || !pGlRenderbufferStorage ||
        !pGlFramebufferRenderbuffer || !pGlCheckFramebufferStatus || !pGlGenTextures ||
        !pGlBindTexture || !pGlTexImage2D || !pGlTexParameteri || !pGlGetIntegerv) {
        return false;
    }

    GLint prev_fbo = 0, prev_rbo = 0, prev_active = 0x84C0, prev_tex0 = 0;
    ((fn_glGetIntegerv)pGlGetIntegerv)(0x8CA6 /* GL_FRAMEBUFFER_BINDING */, &prev_fbo);
    ((fn_glGetIntegerv)pGlGetIntegerv)(0x8CA7 /* GL_RENDERBUFFER_BINDING */, &prev_rbo);
    ((fn_glGetIntegerv)pGlGetIntegerv)(0x84E0 /* GL_ACTIVE_TEXTURE */, &prev_active);
    chams_safe_active_texture(0x84C0 /* GL_TEXTURE0 */);
    ((fn_glGetIntegerv)pGlGetIntegerv)(0x8069 /* GL_TEXTURE_BINDING_2D */, &prev_tex0);

    chams_destroy_fbo_pair(fbo, rbo, tex, cw, ch, has);

    ((fn_glGenTextures)pGlGenTextures)(1, tex);
    ((fn_glBindTexture)pGlBindTexture)(0x0DE1, *tex);
    ((fn_glTexImage2D)pGlTexImage2D)(0x0DE1, 0, 0x8058 /* GL_RGBA8 */, w, h, 0, 0x1908 /* GL_RGBA */, 0x1401 /* GL_UNSIGNED_BYTE */, 0);
    ((fn_glTexParameteri)pGlTexParameteri)(0x0DE1, 0x2801 /* GL_TEXTURE_MIN_FILTER */, 0x2601 /* GL_LINEAR */);
    ((fn_glTexParameteri)pGlTexParameteri)(0x0DE1, 0x2800 /* GL_TEXTURE_MAG_FILTER */, 0x2601 /* GL_LINEAR */);
    ((fn_glTexParameteri)pGlTexParameteri)(0x0DE1, 0x2802 /* GL_TEXTURE_WRAP_S */, 0x812F /* GL_CLAMP_TO_EDGE */);
    ((fn_glTexParameteri)pGlTexParameteri)(0x0DE1, 0x2803 /* GL_TEXTURE_WRAP_T */, 0x812F /* GL_CLAMP_TO_EDGE */);

    ((fn_glGenFramebuffers)pGlGenFramebuffers)(1, fbo);
    ((fn_glBindFramebuffer)pGlBindFramebuffer)(0x8D40, *fbo);
    ((fn_glFramebufferTexture2D)pGlFramebufferTexture2D)(0x8D40, 0x8CE0, 0x0DE1, *tex, 0);

    ((fn_glGenRenderbuffers)pGlGenRenderbuffers)(1, rbo);
    ((fn_glBindRenderbuffer)pGlBindRenderbuffer)(0x8D41, *rbo);
    ((fn_glRenderbufferStorage)pGlRenderbufferStorage)(0x8D41, 0x88F0 /* GL_DEPTH24_STENCIL8 */, w, h);
    ((fn_glFramebufferRenderbuffer)pGlFramebufferRenderbuffer)(0x8D40, 0x821A /* GL_DEPTH_STENCIL_ATTACHMENT */, 0x8D41, *rbo);

    GLenum st = ((fn_glCheckFramebufferStatus)pGlCheckFramebufferStatus)(0x8D40);
    if (st != 0x8CD5 /* GL_FRAMEBUFFER_COMPLETE */) {
        ((fn_glRenderbufferStorage)pGlRenderbufferStorage)(0x8D41, 0x81A6 /* GL_DEPTH_COMPONENT24 */, w, h);
        ((fn_glFramebufferRenderbuffer)pGlFramebufferRenderbuffer)(0x8D40, 0x8D00 /* GL_DEPTH_ATTACHMENT */, 0x8D41, *rbo);
        st = ((fn_glCheckFramebufferStatus)pGlCheckFramebufferStatus)(0x8D40);
    }

    ((fn_glBindFramebuffer)pGlBindFramebuffer)(0x8D40, (GLuint)prev_fbo);
    ((fn_glBindRenderbuffer)pGlBindRenderbuffer)(0x8D41, (GLuint)prev_rbo);
    ((fn_glBindTexture)pGlBindTexture)(0x0DE1, (GLuint)prev_tex0);
    chams_safe_active_texture(prev_active);

    if (st != 0x8CD5 /* GL_FRAMEBUFFER_COMPLETE */) {
        starline_logf("chams: %s FBO incomplete status=0x%x (%dx%d)", tag, (unsigned)st, w, h);
        chams_destroy_fbo_pair(fbo, rbo, tex, cw, ch, has);
        return false;
    }

    *cw = w;
    *ch = h;
    starline_logf("chams: %s FBO ready fbo=%u tex=%u (%dx%d)", tag, *fbo, *tex, w, h);
    return true;
}

static void chams_restore_body_state(void) {
    if (!g_chams.body_shader_active) return;
    g_chams.body_shader_active = false;

    chams_safe_use_program(g_chams.body_prev_prog);
    if (g_chams.body_changed_depth) {
        g_chams.body_changed_depth = false;
        if (pGlDepthFunc) ((fn_glDepthFunc)pGlDepthFunc)((GLenum)g_chams.body_prev_depth_func);
        ((fn_glDepthMask)pGlDepthMask)(g_chams.body_prev_depth_mask);
        if (g_chams.body_prev_depth_test) ((fn_glEnable)pGlEnable)(0x0B71);
        else ((fn_glDisable)pGlDisable)(0x0B71);
    }
    if (g_chams.body_changed_blend) {
        g_chams.body_changed_blend = false;
        if (g_chams.body_prev_blend) ((fn_glEnable)pGlEnable)(0x0BE2);
        else ((fn_glDisable)pGlDisable)(0x0BE2);
        if (pGlBlendFuncSeparate) {
            ((fn_glBlendFuncSeparate)pGlBlendFuncSeparate)(
                (GLenum)g_chams.body_prev_src_rgb, (GLenum)g_chams.body_prev_dst_rgb,
                (GLenum)g_chams.body_prev_src_a,   (GLenum)g_chams.body_prev_dst_a);
        }
    }
}

extern "C" bool chams_before_can_render_name(void) {
    if (g_chams.suppress_nametag) return true;
    if (g_chams.body_shader_active) {
        chams_restore_body_state();
    }
    return false;
}

static void chams_bind_body_uniforms(float dim, float alpha, float t_sec, float speed, GLint style) {
    ((fn_glUseProgram)pGlUseProgram)(g_chams.prog_body);
    if (g_chams.u_body_tex >= 0) ((fn_glUniform1i)pGlUniform1i)(g_chams.u_body_tex, 0);
    if (g_chams.u_body_color >= 0) {
        ((fn_glUniform4f)pGlUniform4f)(g_chams.u_body_color,
                                       chams_color_setting.r * dim,
                                       chams_color_setting.g * dim,
                                       chams_color_setting.b * dim,
                                       alpha);
    }
    if (g_chams.u_body_color2 >= 0) {
        ((fn_glUniform4f)pGlUniform4f)(g_chams.u_body_color2,
                                       chams_color2_setting.r * dim,
                                       chams_color2_setting.g * dim,
                                       chams_color2_setting.b * dim,
                                       speed);
    }
    if (g_chams.u_body_time >= 0) {
        ((fn_glUniform1f)pGlUniform1f)(g_chams.u_body_time, t_sec);
    }
    if (g_chams.u_body_style >= 0) {
        ((fn_glUniform1i)pGlUniform1i)(g_chams.u_body_style, style);
    }
}

// Stamp colored Chams body into offscreen sp_body_fbo (used ONLY when Stream Proof is active — 100% OBS-hidden!)
static void chams_stamp_sp_body(void *jvm, void *renderer, void *entity,
                                double x, double y, double z, float yaw, float partial,
                                float alpha, float t_sec, float speed, GLint style) {
    if (!chams_ensure_shaders()) return;
    if (!pGlGetIntegerv || !pGlBindFramebuffer || !pGlViewport || !pGlClearColor || !pGlClear) return;

    GLint vp[4] = {};
    ((fn_glGetIntegerv)pGlGetIntegerv)(0x0BA2 /* GL_VIEWPORT */, vp);
    if (vp[2] <= 0 || vp[3] <= 0) return;
    if (!chams_ensure_fbo_pair(&g_chams.sp_body_fbo, &g_chams.sp_body_rbo, &g_chams.sp_body_tex,
                               &g_chams.sp_body_w, &g_chams.sp_body_h, &g_chams.sp_body_has_data,
                               vp[2], vp[3], "sp_body")) {
        return;
    }

    GLint prev_fbo = 0, prev_prog = 0, prev_depth_func = 0x0203;
    GLfloat prev_clear[4] = {};
    GLboolean prev_scissor = 0, prev_depth_test = 1, prev_depth_mask = 1, prev_blend = 0;
    GLboolean prev_color_mask[4] = {1, 1, 1, 1};

    ((fn_glGetIntegerv)pGlGetIntegerv)(0x8CA6 /* GL_FRAMEBUFFER_BINDING */, &prev_fbo);
    ((fn_glGetIntegerv)pGlGetIntegerv)(0x8B8D /* GL_CURRENT_PROGRAM */, &prev_prog);
    ((fn_glGetIntegerv)pGlGetIntegerv)(0x0B74 /* GL_DEPTH_FUNC */, &prev_depth_func);
    ((fn_glGetFloatv)pGlGetFloatv)(0x0C22 /* GL_COLOR_CLEAR_VALUE */, prev_clear);
    prev_scissor    = ((fn_glIsEnabled)pGlIsEnabled)(0x0C11 /* GL_SCISSOR_TEST */);
    prev_depth_test = ((fn_glIsEnabled)pGlIsEnabled)(0x0B71 /* GL_DEPTH_TEST */);
    prev_blend      = ((fn_glIsEnabled)pGlIsEnabled)(0x0BE2 /* GL_BLEND */);
    ((fn_glGetBooleanv)pGlGetBooleanv)(0x0B72 /* GL_DEPTH_WRITEMASK */, &prev_depth_mask);
    ((fn_glGetBooleanv)pGlGetBooleanv)(0x0C23 /* GL_COLOR_WRITEMASK */, prev_color_mask);

    ((fn_glBindFramebuffer)pGlBindFramebuffer)(0x8D40, g_chams.sp_body_fbo);
    ((fn_glViewport)pGlViewport)(0, 0, g_chams.sp_body_w, g_chams.sp_body_h);
    if (prev_scissor) ((fn_glDisable)pGlDisable)(0x0C11 /* GL_SCISSOR_TEST */);
    ((fn_glColorMask)pGlColorMask)(1, 1, 1, 1);
    ((fn_glDepthMask)pGlDepthMask)(1);
    ((fn_glEnable)pGlEnable)(0x0B71 /* GL_DEPTH_TEST */);
    if (pGlDepthFunc) ((fn_glDepthFunc)pGlDepthFunc)(0x0203 /* GL_LEQUAL */);
    // Disable blending when writing straight (rgb, alpha) into the clean offscreen FBO so
    // only the frontmost pixel survives depth testing with zero double-blending!
    if (prev_blend) ((fn_glDisable)pGlDisable)(0x0BE2 /* GL_BLEND */);

    if (!g_chams.sp_body_has_data) {
        ((fn_glClearColor)pGlClearColor)(0.0f, 0.0f, 0.0f, 0.0f);
        ((fn_glClear)pGlClear)(0x4100 /* GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT */);
        g_chams.sp_body_has_data = true;
    }

    chams_bind_body_uniforms(1.0f, alpha, t_sec, speed, style);

    g_chams.suppress_nametag = 1;
    java_jni_call_nonvirtual_renderer_living_entity_do_render(jvm, renderer, entity, x, y, z, yaw, partial);
    g_chams.suppress_nametag = 0;

    chams_safe_use_program(prev_prog);
    ((fn_glBindFramebuffer)pGlBindFramebuffer)(0x8D40, (GLuint)prev_fbo);
    ((fn_glViewport)pGlViewport)(vp[0], vp[1], vp[2], vp[3]);
    ((fn_glClearColor)pGlClearColor)(prev_clear[0], prev_clear[1], prev_clear[2], prev_clear[3]);
    ((fn_glColorMask)pGlColorMask)(prev_color_mask[0], prev_color_mask[1], prev_color_mask[2], prev_color_mask[3]);
    ((fn_glDepthMask)pGlDepthMask)(prev_depth_mask);
    if (pGlDepthFunc) ((fn_glDepthFunc)pGlDepthFunc)((GLenum)prev_depth_func);
    if (!prev_depth_test) ((fn_glDisable)pGlDisable)(0x0B71 /* GL_DEPTH_TEST */);
    if (prev_blend) ((fn_glEnable)pGlEnable)(0x0BE2 /* GL_BLEND */);
    if (prev_scissor) ((fn_glEnable)pGlEnable)(0x0C11 /* GL_SCISSOR_TEST */);
}

static void chams_stamp_glow_mask(void *jvm, void *renderer, void *entity,
                                  double x, double y, double z, float yaw, float partial) {
    if (!chams_ensure_shaders()) return;
    if (!pGlGetIntegerv || !pGlBindFramebuffer || !pGlViewport || !pGlClearColor || !pGlClear) return;

    GLint vp[4] = {};
    ((fn_glGetIntegerv)pGlGetIntegerv)(0x0BA2 /* GL_VIEWPORT */, vp);
    if (vp[2] <= 0 || vp[3] <= 0) return;
    if (!chams_ensure_fbo_pair(&g_chams.mask_fbo, &g_chams.mask_rbo, &g_chams.mask_tex,
                               &g_chams.mask_w, &g_chams.mask_h, &g_chams.mask_has_data,
                               vp[2], vp[3], "mask")) {
        return;
    }

    GLint prev_fbo = 0, prev_prog = 0, prev_depth_func = 0x0203;
    GLfloat prev_clear[4] = {};
    GLboolean prev_scissor = 0, prev_depth_test = 1, prev_depth_mask = 1, prev_blend = 0;
    GLboolean prev_color_mask[4] = {1, 1, 1, 1};

    ((fn_glGetIntegerv)pGlGetIntegerv)(0x8CA6 /* GL_FRAMEBUFFER_BINDING */, &prev_fbo);
    ((fn_glGetIntegerv)pGlGetIntegerv)(0x8B8D /* GL_CURRENT_PROGRAM */, &prev_prog);
    ((fn_glGetIntegerv)pGlGetIntegerv)(0x0B74 /* GL_DEPTH_FUNC */, &prev_depth_func);
    ((fn_glGetFloatv)pGlGetFloatv)(0x0C22 /* GL_COLOR_CLEAR_VALUE */, prev_clear);
    prev_scissor    = ((fn_glIsEnabled)pGlIsEnabled)(0x0C11 /* GL_SCISSOR_TEST */);
    prev_depth_test = ((fn_glIsEnabled)pGlIsEnabled)(0x0B71 /* GL_DEPTH_TEST */);
    prev_blend      = ((fn_glIsEnabled)pGlIsEnabled)(0x0BE2 /* GL_BLEND */);
    ((fn_glGetBooleanv)pGlGetBooleanv)(0x0B72 /* GL_DEPTH_WRITEMASK */, &prev_depth_mask);
    ((fn_glGetBooleanv)pGlGetBooleanv)(0x0C23 /* GL_COLOR_WRITEMASK */, prev_color_mask);

    ((fn_glBindFramebuffer)pGlBindFramebuffer)(0x8D40, g_chams.mask_fbo);
    ((fn_glViewport)pGlViewport)(0, 0, g_chams.mask_w, g_chams.mask_h);
    if (prev_scissor) ((fn_glDisable)pGlDisable)(0x0C11 /* GL_SCISSOR_TEST */);
    ((fn_glColorMask)pGlColorMask)(1, 1, 1, 1);
    ((fn_glDepthMask)pGlDepthMask)(1);
    ((fn_glEnable)pGlEnable)(0x0B71 /* GL_DEPTH_TEST */);
    if (pGlDepthFunc) ((fn_glDepthFunc)pGlDepthFunc)(0x0203 /* GL_LEQUAL */);
    if (prev_blend) ((fn_glDisable)pGlDisable)(0x0BE2 /* GL_BLEND */);

    if (!g_chams.mask_has_data) {
        ((fn_glClearColor)pGlClearColor)(0.0f, 0.0f, 0.0f, 0.0f);
        ((fn_glClear)pGlClear)(0x4100 /* GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT */);
        g_chams.mask_has_data = true;
    }

    ((fn_glUseProgram)pGlUseProgram)(g_chams.prog_mask);
    if (g_chams.u_mask_tex >= 0) ((fn_glUniform1i)pGlUniform1i)(g_chams.u_mask_tex, 0);
    if (g_chams.u_mask_color >= 0) {
        ((fn_glUniform3f)pGlUniform3f)(g_chams.u_mask_color,
                                       chams_outline_color_setting.r,
                                       chams_outline_color_setting.g,
                                       chams_outline_color_setting.b);
    }

    g_chams.suppress_nametag = 1;
    java_jni_call_nonvirtual_renderer_living_entity_do_render(jvm, renderer, entity, x, y, z, yaw, partial);
    g_chams.suppress_nametag = 0;

    chams_safe_use_program(prev_prog);
    ((fn_glBindFramebuffer)pGlBindFramebuffer)(0x8D40, (GLuint)prev_fbo);
    ((fn_glViewport)pGlViewport)(vp[0], vp[1], vp[2], vp[3]);
    ((fn_glClearColor)pGlClearColor)(prev_clear[0], prev_clear[1], prev_clear[2], prev_clear[3]);
    ((fn_glColorMask)pGlColorMask)(prev_color_mask[0], prev_color_mask[1], prev_color_mask[2], prev_color_mask[3]);
    ((fn_glDepthMask)pGlDepthMask)(prev_depth_mask);
    if (pGlDepthFunc) ((fn_glDepthFunc)pGlDepthFunc)((GLenum)prev_depth_func);
    if (!prev_depth_test) ((fn_glDisable)pGlDisable)(0x0B71 /* GL_DEPTH_TEST */);
    if (prev_blend) ((fn_glEnable)pGlEnable)(0x0BE2 /* GL_BLEND */);
    if (prev_scissor) ((fn_glEnable)pGlEnable)(0x0C11 /* GL_SCISSOR_TEST */);
}

static void chams_draw_fullscreen_quad(void) {
    ((fn_glBegin)pGlBegin)(0x0007 /* GL_QUADS */);
    ((fn_glTexCoord2f)pGlTexCoord2f)(0.0f, 0.0f); ((fn_glVertex2f)pGlVertex2f)(-1.0f, -1.0f);
    ((fn_glTexCoord2f)pGlTexCoord2f)(1.0f, 0.0f); ((fn_glVertex2f)pGlVertex2f)( 1.0f, -1.0f);
    ((fn_glTexCoord2f)pGlTexCoord2f)(1.0f, 1.0f); ((fn_glVertex2f)pGlVertex2f)( 1.0f,  1.0f);
    ((fn_glTexCoord2f)pGlTexCoord2f)(0.0f, 1.0f); ((fn_glVertex2f)pGlVertex2f)(-1.0f,  1.0f);
    ((fn_glEnd)pGlEnd)();
}

static void chams_composite_passes(bool draw_sp_body, bool draw_glow) {
    if (!draw_sp_body && !draw_glow) return;
    if (!g_chams.shaders_ok) return;

    GLint prev_prog = 0, prev_active = 0x84C0, prev_tex0 = 0;
    ((fn_glGetIntegerv)pGlGetIntegerv)(0x8B8D /* GL_CURRENT_PROGRAM */, &prev_prog);
    ((fn_glGetIntegerv)pGlGetIntegerv)(0x84E0 /* GL_ACTIVE_TEXTURE */, &prev_active);
    chams_safe_active_texture(0x84C0 /* GL_TEXTURE0 */);
    ((fn_glGetIntegerv)pGlGetIntegerv)(0x8069 /* GL_TEXTURE_BINDING_2D */, &prev_tex0);

    if (pGlPushAttrib) ((fn_glPushAttrib)pGlPushAttrib)(0x000FFFFFu /* GL_ALL_ATTRIB_BITS */);

    ((fn_glDisable)pGlDisable)(0x0B71 /* GL_DEPTH_TEST */);
    ((fn_glDisable)pGlDisable)(0x0B44 /* GL_CULL_FACE */);
    ((fn_glDisable)pGlDisable)(0x0BC0 /* GL_ALPHA_TEST */);
    ((fn_glDisable)pGlDisable)(0x0C11 /* GL_SCISSOR_TEST */);
    ((fn_glDisable)pGlDisable)(0x0B90 /* GL_STENCIL_TEST */);
    ((fn_glDisable)pGlDisable)(0x0B60 /* GL_FOG */);
    ((fn_glDisable)pGlDisable)(0x0B50 /* GL_LIGHTING */);
    if (pGlPolygonMode) ((fn_glPolygonMode)pGlPolygonMode)(0x0408 /* GL_FRONT_AND_BACK */, 0x1B02 /* GL_FILL */);
    ((fn_glColorMask)pGlColorMask)(1, 1, 1, 1);
    ((fn_glDepthMask)pGlDepthMask)(0);
    ((fn_glEnable)pGlEnable)(0x0BE2 /* GL_BLEND */);
    if (pGlBlendFuncSeparate) {
        ((fn_glBlendFuncSeparate)pGlBlendFuncSeparate)(0x0302, 0x0303, 1, 0x0303);
    } else if (pGlBlendFunc) {
        ((fn_glBlendFunc)pGlBlendFunc)(0x0302, 0x0303);
    }

    if (draw_sp_body && g_chams.prog_blit && g_chams.sp_body_tex) {
        ((fn_glBindTexture)pGlBindTexture)(0x0DE1, g_chams.sp_body_tex);
        ((fn_glUseProgram)pGlUseProgram)(g_chams.prog_blit);
        if (g_chams.u_blit_tex >= 0) ((fn_glUniform1i)pGlUniform1i)(g_chams.u_blit_tex, 0);
        chams_draw_fullscreen_quad();
    }

    if (draw_glow && g_chams.prog_glow && g_chams.mask_tex && g_chams.mask_w > 0 && g_chams.mask_h > 0) {
        ((fn_glBindTexture)pGlBindTexture)(0x0DE1, g_chams.mask_tex);
        ((fn_glUseProgram)pGlUseProgram)(g_chams.prog_glow);
        if (g_chams.u_glow_mask >= 0)  ((fn_glUniform1i)pGlUniform1i)(g_chams.u_glow_mask, 0);
        if (g_chams.u_glow_texel >= 0) ((fn_glUniform2f)pGlUniform2f)(g_chams.u_glow_texel, 1.0f / (float)g_chams.mask_w, 1.0f / (float)g_chams.mask_h);
        if (g_chams.u_glow_ow >= 0)    ((fn_glUniform1f)pGlUniform1f)(g_chams.u_glow_ow, chams_outline_width_setting.value);
        if (g_chams.u_glow_rad >= 0)   ((fn_glUniform1f)pGlUniform1f)(g_chams.u_glow_rad, chams_glow_radius_setting.value);
        if (g_chams.u_glow_str >= 0)   ((fn_glUniform1f)pGlUniform1f)(g_chams.u_glow_str, chams_glow_strength_setting.value);
        chams_draw_fullscreen_quad();
    }

    chams_safe_use_program(prev_prog);
    if (pGlPopAttrib) ((fn_glPopAttrib)pGlPopAttrib)();
    chams_safe_active_texture(0x84C0 /* GL_TEXTURE0 */);
    ((fn_glBindTexture)pGlBindTexture)(0x0DE1, (GLuint)prev_tex0);
    chams_safe_active_texture(prev_active);
}

static inline bool chams_esp_master_on(void) {
    return player_esp_module_descriptor[0x14] == 1;
}

static inline bool chams_any_layer_on(void) {
    return chams_esp_master_on() &&
           (esp_chams_enabled_setting.value == 1 || chams_glow_outline_setting.value == 1);
}

// Called from java_natives_world.cpp inside StreamProof_BeginWorldPass (draws ONLY onto OBS-hidden overlay FBO!)
extern "C" bool chams_has_stream_proof_data(void) {
    return chams_any_layer_on() && (g_chams.sp_body_has_data || g_chams.mask_has_data);
}

extern "C" void chams_composite_stream_proof(void) {
    bool master    = chams_esp_master_on();
    bool draw_body = g_chams.sp_body_has_data && master && esp_chams_enabled_setting.value == 1;
    bool draw_glow = g_chams.mask_has_data && master && chams_glow_outline_setting.value == 1;
    g_chams.sp_body_has_data = false;
    g_chams.mask_has_data = false;
    chams_composite_passes(draw_body, draw_glow);
}

extern "C" void chams_on_world_clear(unsigned mask) {
    if (mask & 0x4000u) {
        g_chams.mask_has_data = false;
        g_chams.sp_body_has_data = false;
        return;
    }
    // Under Stream Proof, NEVER composite onto MC's native framebuffer (composite happens in chams_composite_stream_proof!)
    if (StreamProof_IsActive()) return;
    bool draw_glow = g_chams.mask_has_data && chams_esp_master_on() && chams_glow_outline_setting.value == 1;
    g_chams.mask_has_data = false;
    g_chams.sp_body_has_data = false;
    chams_composite_passes(false, draw_glow);
}

extern "C" void chams_render_living_entity(void *jvm, void *renderer, void *entity,
                                           double x, double y, double z, float yaw, float partial) {
    static int logged;
    if (!logged) {
        logged = 1;
        starline_logf("chams: first render wrapper esp=%d chams=%d glow=%d sp=%d",
                    (int)player_esp_module_descriptor[0x14], (int)esp_chams_enabled_setting.value,
                    (int)chams_glow_outline_setting.value, (int)StreamProof_IsActive());
    }

    // Skip GuiInventory 2D paper-doll preview (drawn at 0,0,0 with partial==1.0f outside world pass)
    bool is_inv_preview = (x == 0.0 && y == 0.0 && z == 0.0 && partial == 1.0f);

    // Master Player ESP off, neither Chams nor Glow enabled, inventory paper-doll, ignore-self, or filtered entity
    if (!chams_any_layer_on() || is_inv_preview ||
        (chams_ignore_self_setting.value == 1 && chams_is_local_player(jvm, entity)) ||
        entity_flags_has(jvm, entity, player_esp_hide_friendlies * 5 + 2)) {
        java_jni_call_nonvirtual_renderer_living_entity_do_render(jvm, renderer, entity, x, y, z, yaw, partial);
        return;
    }

    bool sp_active     = StreamProof_IsActive();
    bool body_on       = (esp_chams_enabled_setting.value == 1);
    bool through_walls = body_on && (chams_through_walls_setting.value == 1);
    bool colored       = body_on && (chams_colored_setting.value == 1) && chams_ensure_shaders();

    GLint style = (GLint)chams_style_setting.value;
    if (style < 0 || style >= 8) style = 0;

    float vis_alpha = chams_opacity_setting.value * 0.01f;
    if (vis_alpha < 0.05f) vis_alpha = 0.05f;
    if (vis_alpha > 1.0f)  vis_alpha = 1.0f;

    float wall_alpha = chams_wall_opacity_setting.value * 0.01f;
    if (wall_alpha < 0.05f) wall_alpha = 0.05f;
    if (wall_alpha > 1.0f)  wall_alpha = 1.0f;

    float speed = chams_speed_setting.value;
    if (speed < 0.2f) speed = 0.2f;
    if (speed > 3.0f) speed = 3.0f;

    double now = time_now();
    float t_sec = (float)(now - libc_floor(now / 3600.0) * 3600.0);

    jboolean prev_patcher_cull = chams_suspend_patcher_culling(jvm);

    // ---- Stream Proof Path: keep MC's native framebuffer 100% vanilla (OBS-safe) and stamp offscreen ----
    if (sp_active) {
        java_jni_call_nonvirtual_renderer_living_entity_do_render(jvm, renderer, entity, x, y, z, yaw, partial);
        if (colored) {
            chams_stamp_sp_body(jvm, renderer, entity, x, y, z, yaw, partial, vis_alpha, t_sec, speed, style);
        }
        if (chams_glow_outline_setting.value == 1) {
            chams_stamp_glow_mask(jvm, renderer, entity, x, y, z, yaw, partial);
        }
        chams_resume_patcher_culling(jvm, prev_patcher_cull);
        return;
    }

    // ---- Standard Path (Stream Proof OFF): direct two-pass depth-tested rendering ----
    if (colored) {
        GLint prev_prog = 0;
        ((fn_glGetIntegerv)pGlGetIntegerv)(0x8B8D /* GL_CURRENT_PROGRAM */, &prev_prog);

        bool is_holo    = (style == 6);
        bool vis_blend  = (vis_alpha < 0.99f) || is_holo;
        bool wall_blend = (wall_alpha < 0.99f) || is_holo;

        GLboolean prev_blend = ((fn_glIsEnabled)pGlIsEnabled)(0x0BE2 /* GL_BLEND */);
        GLint prev_src_rgb = 0x0302, prev_dst_rgb = 0x0303, prev_src_a = 1, prev_dst_a = 0x0303;
        ((fn_glGetIntegerv)pGlGetIntegerv)(0x80C9, &prev_src_rgb);
        ((fn_glGetIntegerv)pGlGetIntegerv)(0x80C8, &prev_dst_rgb);
        ((fn_glGetIntegerv)pGlGetIntegerv)(0x80CB, &prev_src_a);
        ((fn_glGetIntegerv)pGlGetIntegerv)(0x80CA, &prev_dst_a);

        GLboolean prev_depth_test = ((fn_glIsEnabled)pGlIsEnabled)(0x0B71 /* GL_DEPTH_TEST */);
        GLint prev_depth_func = 0x0203 /* GL_LEQUAL */;
        GLboolean prev_depth_mask = 1;
        ((fn_glGetIntegerv)pGlGetIntegerv)(0x0B74 /* GL_DEPTH_FUNC */, &prev_depth_func);
        ((fn_glGetBooleanv)pGlGetBooleanv)(0x0B72 /* GL_DEPTH_WRITEMASK */, &prev_depth_mask);

        // Pass 1A: Behind-wall occluded pass (strictly behind world geometry)
        if (through_walls) {
            ((fn_glEnable)pGlEnable)(0x0B71 /* GL_DEPTH_TEST */);
            if (pGlDepthFunc) ((fn_glDepthFunc)pGlDepthFunc)(0x0204 /* GL_GREATER */);
            ((fn_glDepthMask)pGlDepthMask)(0);

            if (wall_blend) {
                ((fn_glEnable)pGlEnable)(0x0BE2 /* GL_BLEND */);
                if (pGlBlendFuncSeparate) {
                    ((fn_glBlendFuncSeparate)pGlBlendFuncSeparate)(0x0302, 0x0303, 1, 0x0303);
                } else if (pGlBlendFunc) {
                    ((fn_glBlendFunc)pGlBlendFunc)(0x0302, 0x0303);
                }
            }

            chams_bind_body_uniforms(0.84f, wall_alpha, t_sec, speed, style);

            g_chams.suppress_nametag = 1;
            java_jni_call_nonvirtual_renderer_living_entity_do_render(jvm, renderer, entity, x, y, z, yaw, partial);
            g_chams.suppress_nametag = 0;

            if (pGlDepthFunc) ((fn_glDepthFunc)pGlDepthFunc)((GLenum)prev_depth_func);
            ((fn_glDepthMask)pGlDepthMask)(prev_depth_mask);
            if (!prev_depth_test) ((fn_glDisable)pGlDisable)(0x0B71 /* GL_DEPTH_TEST */);
        }

        // Pass 1B: Directly visible pass
        if (vis_blend) {
            // Step 1B-1: Same-shader depth pre-pass (writes frontmost player depth only)
            GLboolean prev_cmask[4] = {1, 1, 1, 1};
            ((fn_glGetBooleanv)pGlGetBooleanv)(0x0C23 /* GL_COLOR_WRITEMASK */, prev_cmask);
            ((fn_glColorMask)pGlColorMask)(0, 0, 0, 0);
            ((fn_glEnable)pGlEnable)(0x0B71 /* GL_DEPTH_TEST */);
            if (pGlDepthFunc) ((fn_glDepthFunc)pGlDepthFunc)(0x0203 /* GL_LEQUAL */);
            ((fn_glDepthMask)pGlDepthMask)(1);

            chams_bind_body_uniforms(1.0f, 1.0f, t_sec, speed, style);
            g_chams.suppress_nametag = 1;
            java_jni_call_nonvirtual_renderer_living_entity_do_render(jvm, renderer, entity, x, y, z, yaw, partial);
            g_chams.suppress_nametag = 0;

            ((fn_glColorMask)pGlColorMask)(prev_cmask[0], prev_cmask[1], prev_cmask[2], prev_cmask[3]);

            // Step 1B-2: GL_LEQUAL + depthMask(0) + GL_BLEND — passes frontmost surface 100% reliably
            // without GL_EQUAL ULP precision failures, while rejecting every hidden inner/back limb!
            if (pGlDepthFunc) ((fn_glDepthFunc)pGlDepthFunc)(0x0203 /* GL_LEQUAL */);
            ((fn_glDepthMask)pGlDepthMask)(0);
            ((fn_glEnable)pGlEnable)(0x0BE2 /* GL_BLEND */);
            if (pGlBlendFuncSeparate) {
                ((fn_glBlendFuncSeparate)pGlBlendFuncSeparate)(0x0302, 0x0303, 1, 0x0303);
            } else if (pGlBlendFunc) {
                ((fn_glBlendFunc)pGlBlendFunc)(0x0302, 0x0303);
            }
        } else if (wall_blend) {
            if (prev_blend) ((fn_glEnable)pGlEnable)(0x0BE2);
            else ((fn_glDisable)pGlDisable)(0x0BE2);
            if (pGlBlendFuncSeparate) {
                ((fn_glBlendFuncSeparate)pGlBlendFuncSeparate)(
                    (GLenum)prev_src_rgb, (GLenum)prev_dst_rgb, (GLenum)prev_src_a, (GLenum)prev_dst_a);
            }
        }

        g_chams.body_prev_prog       = prev_prog;
        g_chams.body_shader_active   = true;
        g_chams.body_changed_blend   = vis_blend || wall_blend;
        g_chams.body_prev_blend      = prev_blend;
        g_chams.body_prev_src_rgb    = prev_src_rgb;
        g_chams.body_prev_dst_rgb    = prev_dst_rgb;
        g_chams.body_prev_src_a      = prev_src_a;
        g_chams.body_prev_dst_a      = prev_dst_a;
        g_chams.body_changed_depth   = vis_blend;
        g_chams.body_prev_depth_test = prev_depth_test;
        g_chams.body_prev_depth_func = prev_depth_func;
        g_chams.body_prev_depth_mask = prev_depth_mask;

        chams_bind_body_uniforms(1.0f, vis_alpha, t_sec, speed, style);

        java_jni_call_nonvirtual_renderer_living_entity_do_render(jvm, renderer, entity, x, y, z, yaw, partial);
        chams_restore_body_state();

        static int body_logged;
        if (!body_logged) {
            body_logged = 1;
            starline_logf("chams: first colored body style=%d op=%.2f wall_op=%.2f walls=%d err=%u",
                        (int)style, vis_alpha, wall_alpha, (int)through_walls, (unsigned)chams_gl_err());
        }
    } else if (through_walls) {
        GLboolean prev_depth_test = ((fn_glIsEnabled)pGlIsEnabled)(0x0B71 /* GL_DEPTH_TEST */);
        GLint prev_depth_func = 0x0203 /* GL_LEQUAL */;
        GLboolean prev_depth_mask = 1;
        ((fn_glGetIntegerv)pGlGetIntegerv)(0x0B74 /* GL_DEPTH_FUNC */, &prev_depth_func);
        ((fn_glGetBooleanv)pGlGetBooleanv)(0x0B72 /* GL_DEPTH_WRITEMASK */, &prev_depth_mask);

        ((fn_glEnable)pGlEnable)(0x0B71 /* GL_DEPTH_TEST */);
        if (pGlDepthFunc) ((fn_glDepthFunc)pGlDepthFunc)(0x0204 /* GL_GREATER */);
        ((fn_glDepthMask)pGlDepthMask)(0);
        g_chams.suppress_nametag = 1;
        java_jni_call_nonvirtual_renderer_living_entity_do_render(jvm, renderer, entity, x, y, z, yaw, partial);
        g_chams.suppress_nametag = 0;

        if (pGlDepthFunc) ((fn_glDepthFunc)pGlDepthFunc)((GLenum)prev_depth_func);
        ((fn_glDepthMask)pGlDepthMask)(prev_depth_mask);
        if (!prev_depth_test) ((fn_glDisable)pGlDisable)(0x0B71 /* GL_DEPTH_TEST */);

        java_jni_call_nonvirtual_renderer_living_entity_do_render(jvm, renderer, entity, x, y, z, yaw, partial);
    } else {
        java_jni_call_nonvirtual_renderer_living_entity_do_render(jvm, renderer, entity, x, y, z, yaw, partial);
    }

    if (chams_glow_outline_setting.value == 1) {
        chams_stamp_glow_mask(jvm, renderer, entity, x, y, z, yaw, partial);
    }

    chams_resume_patcher_culling(jvm, prev_patcher_cull);
}

// ---- Live ClickGUI Preview Hooks (100% identical GLSL 120 body & glow shaders) ----
extern "C" bool chams_preview_ensure_shaders(void) {
    return chams_ensure_shaders();
}

extern "C" void chams_preview_bind_body(float dim, float alpha, float t_sec, float speed, int style) {
    if (!g_chams.prog_body) return;
    chams_bind_body_uniforms(dim, alpha, t_sec, speed, (GLint)style);
}

extern "C" void chams_preview_bind_mask(float r, float g, float b) {
    if (!g_chams.prog_mask) return;
    ((fn_glUseProgram)pGlUseProgram)(g_chams.prog_mask);
    if (g_chams.u_mask_tex >= 0)   ((fn_glUniform1i)pGlUniform1i)(g_chams.u_mask_tex, 0);
    if (g_chams.u_mask_color >= 0) ((fn_glUniform3f)pGlUniform3f)(g_chams.u_mask_color, r, g, b);
}

extern "C" void chams_preview_draw_glow_quad(unsigned int mask_tex, int w, int h,
                                             float ow, float rad, float strength) {
    if (!g_chams.prog_glow || !mask_tex || w <= 0 || h <= 0) return;
    chams_safe_active_texture(0x84C0 /* GL_TEXTURE0 */);
    ((fn_glBindTexture)pGlBindTexture)(0x0DE1, (GLuint)mask_tex);
    ((fn_glUseProgram)pGlUseProgram)(g_chams.prog_glow);
    if (g_chams.u_glow_mask >= 0)  ((fn_glUniform1i)pGlUniform1i)(g_chams.u_glow_mask, 0);
    if (g_chams.u_glow_texel >= 0) ((fn_glUniform2f)pGlUniform2f)(g_chams.u_glow_texel, 1.0f / (float)w, 1.0f / (float)h);
    if (g_chams.u_glow_ow >= 0)    ((fn_glUniform1f)pGlUniform1f)(g_chams.u_glow_ow, ow);
    if (g_chams.u_glow_rad >= 0)   ((fn_glUniform1f)pGlUniform1f)(g_chams.u_glow_rad, rad);
    if (g_chams.u_glow_str >= 0)   ((fn_glUniform1f)pGlUniform1f)(g_chams.u_glow_str, strength);
    chams_draw_fullscreen_quad();
}
