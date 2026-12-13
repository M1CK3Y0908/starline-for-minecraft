// Bed ESP — Highlights beds, beams, and covering defense blocks through walls.
// Ported from OpenB4 BedESPModule.java and optimized for Starline using direct
// 16x16x16 chunk-section scanning, 3D filled/outline/beam rendering, 2D projected
// covering block/tool icons (with exact block color metadata), own-bed whitelisting,
// exposed-bed border highlight, and 250ms smooth break fade-out animation.
// Category: Visual (2)
#include "starline/engine.h"
#include "starline/gl_slots.h"
#include "starline/jids.h"
#include "bed_esp.h"

typedef void (*Handler)(void *event);
struct HSlot { Handler f; void *x; };
struct Module {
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
    HSlot h[27];
    void (*gui_cb)(void *gui, void *window);
    void (*register_settings)(void *ev);
    void (*aux)(void *);
};

extern "C" Module bed_esp_module_descriptor;

// ---- Settings Definitions ----
extern "C" SliderSetting bed_esp_range_setting = {
    {}, "Range", "%.0f blocks", 5.0f, 1.0f, 10.0f, 200.0f, 100.0f, 100.0f, {}
};
extern "C" SliderSetting bed_esp_rate_setting = {
    {}, "Rate", "%.1fs", 0.2f, 1.0f, 0.2f, 5.0f, 1.0f, 1.0f, {}
};
extern "C" ToggleSetting bed_esp_draw_beam_setting               = { {}, "Draw beam", 1, 1, {} };
extern "C" ToggleSetting bed_esp_only_first_bed_setting          = { {}, "Only render first bed", 0, 0, {} };
extern "C" ToggleSetting bed_esp_optimize_bedwars_setting        = { {}, "Optimize for Bed Wars", 1, 1, {} };
extern "C" ToggleSetting bed_esp_render_full_block_setting       = { {}, "Render full block", 0, 0, {} };
extern "C" ToggleSetting bed_esp_whitelist_own_bed_setting       = { {}, "Whitelist own bed", 1, 1, {} };
extern "C" SliderSetting bed_esp_covering_blocks_setting = {
    {}, "Covering blocks", "%.1fx", 0.1f, 1.0f, 0.0f, 2.0f, 1.0f, 1.0f, {}
};
extern "C" ToggleSetting bed_esp_show_tools_only_setting         = { {}, "Show tools only", 0, 0, {} };
extern "C" ToggleSetting bed_esp_show_whitelisted_covering_setting = { {}, "Show whitelisted covering", 0, 0, {} };

extern "C" ColorSetting bed_esp_bed_color_setting = {
    "Bed color", 180.0f / 255.0f, 180.0f / 255.0f, 208.0f / 255.0f,
    180.0f / 255.0f, 180.0f / 255.0f, 208.0f / 255.0f
};
extern "C" ColorSetting bed_esp_own_bed_color_setting = {
    "Own bed color", 180.0f / 255.0f, 180.0f / 255.0f, 208.0f / 255.0f,
    180.0f / 255.0f, 180.0f / 255.0f, 208.0f / 255.0f
};
extern "C" ColorSetting bed_esp_beam_color_setting = {
    "Beam color", 180.0f / 255.0f, 180.0f / 255.0f, 208.0f / 255.0f,
    180.0f / 255.0f, 180.0f / 255.0f, 208.0f / 255.0f
};

// ---- GUI & Settings Registration ----
extern "C" void bed_esp_gui(void *gui, void *window) {
    W_label(gui, window, "Main");
    W_slider(window, gui, &bed_esp_range_setting);
    W_slider(window, gui, &bed_esp_rate_setting);
    W_bool(window, gui, &bed_esp_draw_beam_setting);
    W_bool(window, gui, &bed_esp_only_first_bed_setting);
    W_bool(window, gui, &bed_esp_optimize_bedwars_setting);
    W_bool(window, gui, &bed_esp_render_full_block_setting);
    W_bool(window, gui, &bed_esp_whitelist_own_bed_setting);

    W_label(gui, window, "Covering");
    W_slider(window, gui, &bed_esp_covering_blocks_setting);
    if (bed_esp_covering_blocks_setting.value > 0.01f) {
        W_bool(window, gui, &bed_esp_show_tools_only_setting);
        W_bool(window, gui, &bed_esp_show_whitelisted_covering_setting);
    }

    W_label(gui, window, "Colors");
    W_color(window, gui, &bed_esp_bed_color_setting);
    W_color(window, gui, &bed_esp_own_bed_color_setting);
    if (bed_esp_draw_beam_setting.value == 1) {
        W_color(window, gui, &bed_esp_beam_color_setting);
    }
}

extern "C" void bed_esp_register(void *module) {
    R_num(module, "range", &bed_esp_range_setting);
    R_num(module, "rate", &bed_esp_rate_setting);
    R_bool(module, "draw_beam", &bed_esp_draw_beam_setting);
    R_bool(module, "only_render_first_bed", &bed_esp_only_first_bed_setting);
    R_bool(module, "optimize_for_bedwars", &bed_esp_optimize_bedwars_setting);
    R_bool(module, "render_full_block", &bed_esp_render_full_block_setting);
    R_bool(module, "whitelist_own_bed", &bed_esp_whitelist_own_bed_setting);
    R_num(module, "covering_blocks", &bed_esp_covering_blocks_setting);
    R_bool(module, "show_tools_only", &bed_esp_show_tools_only_setting);
    R_bool(module, "show_whitelisted_covering", &bed_esp_show_whitelisted_covering_setting);
    R_key(module, "bed_color", &bed_esp_bed_color_setting);
    R_key(module, "own_bed_color", &bed_esp_own_bed_color_setting);
    R_key(module, "beam_color", &bed_esp_beam_color_setting);
}

// ---- Types & Engine Imports ----
struct Vec3 { double x, y, z; };
struct Pair { float x, y; };

struct Render3DEvt {
    long long type;
    Vec3 cam;
    Ctx *ctx;
    float partial;
    unsigned char shader;
};

struct Render2DEvt {
    long long type;
    Vec3 cam;
    Ctx *ctx;
    float w, h;
    double *proj, *mv;
    float partial;
    unsigned char shader;
};

struct ToggleEvt {
    char padding_00[8];
    Ctx *ctx;
    void *ev;
    unsigned char on;
};

struct WorldChangeEvt {
    long long type;
    Jvm *jvm;
    void *world;
    int kind;     // 0 = chunk unload, 1 = chunk load, 2 = block change
    int v[4];     // kind=2: {x, y, z, blockId}; kind=0/1: {cx, cz}
};

// OpenGL function pointers
extern "C" void (**ptr_to_pGlLineWidth)(float);
extern "C" void (**ptr_to_pGlColor3f)(float, float, float);
extern "C" void (**ptr_to_pGlColor4f)(float, float, float, float);
extern "C" void (**ptr_to_pGlPushMatrix)();
extern "C" void (**ptr_to_pGlPopMatrix)();
extern "C" void (**ptr_to_pGlTranslatef)(float, float, float);
extern "C" void (**ptr_to_pGlScalef)(float, float, float);
extern "C" void (**ptr_to_pGlEnable)(unsigned);
extern "C" void (**ptr_to_pGlDisable)(unsigned);
extern "C" void (**ptr_to_pGlBlendFunc)(unsigned, unsigned);
extern "C" void (**ptr_to_pGlBegin)(unsigned);
extern "C" void (**ptr_to_pGlVertex2f)(float, float);
extern "C" void (**ptr_to_pGlEnd)();

// Unit-box 3D helpers (same as Chest ESP)
FN(void, gl_array_xyz_float, (void *h));
FN(void, gl_array_color1, ());
FN(void, gl_array_color2, ());
FN(void, disable_vertex_array_state, ());

// 2D projection & ItemStack rendering helpers (same as Name Tags)
FN(unsigned char, project_point_ex, (void *view, Vec3 rel, Pair *screen, float *depth));
FN(void *, java_get_minecraft_render_item, (void *jvm, void *minecraft));
FN(void *, java_new_render_item, (void *jvm));
FN(void *, java_get_minecraft_render_manager, (void *jvm, void *minecraft));
FN(void *, java_get_render_manager_text_renderer, (void *jvm, void *render_manager));
FN(void *, java_get_minecraft_render_engine, (void *jvm, void *minecraft));
FN(void *, java_get_minecraft, (void *jvm, void *minecraft)); // entityRenderer
FN(float, java_get_render_item_z_level, (void *jvm, void *ri));
FN(void, java_set_render_item_z_level, (void *jvm, void *ri, float z));
FN(float, java_call_entity_renderer_get_fovmodifier, (void *jvm, void *er, float partial));
FN(void, gl_push_state, (void *jvm));
FN(void, gl_enable_depth, (void *jvm));
FN(void, gl_pop_state, (void *jvm));
FN(void, gl_bind_texture, (void *jvm));
FN(void, gl_clear_color, (void *jvm));
FN(void, java_call_static_gl_state_manager_disable_alpha, (void *jvm));
FN(void, gl_blend_mode, (void *jvm, unsigned src, unsigned dst));
FN(void, gl_set_color, (void *jvm, float r, float g, float b, float al));
FN(void, java_call_static_render_helper_enable_standard_item_lighting, (void *jvm));
FN(void, java_call_static_render_helper_disable_standard_item_lighting, (void *jvm));
FN(void, java_render_item_init, (void *jvm, void *ri, void *font, void *re, void *stack, int x, int y));

// World / Chunk / Block / Item JNI helpers
FN(double, time_now, ());
FN(float, libc_sinf, (float v));
FN(double, libc_sqrt, (double x));
FN(double, libc_floor, (double x));
FN(Vec3, java_get_entity_pos_x, (void *jvm, void *entity));
FN(Vec3, vec3_sub, (Vec3 a, Vec3 b));
FN(int, java_call_object_hash_code, (void *jvm, void *object));
FN(void *, java_get_world_chunk_provider_client, (void *jvm, void *world));
FN(void *, java_get_chunk_provider_client, (void *jvm, void *cpc));
FN(int, java_call_list_size, (void *jvm, void *list));
FN(void *, java_call_list_get, (void *jvm, void *list, int i));
FN(int, java_get_chunk_x_position, (void *jvm, void *chunk));
FN(int, java_get_chunk_z_position, (void *jvm, void *chunk));
FN(void *, java_world_get_chunk_from_chunk_coords, (void *jvm, void *world, int cx, int cz));
FN(void *, java_get_chunk_storage_arrays, (void *jvm, void *chunk));
FN(void *, java_get_id_b20, (void *jvm, void *sec));
FN(void *, java_call_static_item_get_item_by_id, (void *jvm, int id));
FN(void *, java_new_item_stack_init, (void *jvm, void *item));
FN(void, java_set_item_stack_stack_size, (void *jvm, void *stack, int count));

// ---- Constants ----
enum {
    BLOCK_AIR               = 0,
    BLOCK_PLANKS            = 5,
    BLOCK_LOG               = 17,
    BLOCK_BED               = 26,
    BLOCK_WOOL              = 35,
    BLOCK_OBSIDIAN          = 49,
    BLOCK_END_STONE         = 121,
    BLOCK_STAINED_CLAY      = 159,
    BLOCK_LOG2              = 162,
    BLOCK_HARDENED_CLAY     = 172,

    ITEM_IRON_PICKAXE       = 257,
    ITEM_IRON_AXE           = 258,
    ITEM_DIAMOND_PICKAXE    = 278,
    ITEM_BED                = 355,
    ITEM_SHEARS             = 359
};

#define MAX_BEDS           32
#define MAX_BROKEN_BEDS    16
#define MAX_COVER_ITEMS    4
#define MAX_STACK_CACHE    128
#define FADE_DURATION_SEC  0.25

struct CoverItem {
    int itemId;
    int meta;
};

struct BedEntry {
    int fx, fy, fz;       // FOOT block coordinates
    int hx, hy, hz;       // HEAD block coordinates
    bool exposed;         // true if any face of foot/head touches air
    int coverCount;
    CoverItem cover[MAX_COVER_ITEMS];
};

struct BrokenBedEntry {
    BedEntry bed;
    double brokenAt;      // time_now() when broken
};

struct StackCacheEntry {
    int itemId;
    int meta;
    jobject stackRef;     // JNI GlobalRef to net.minecraft.item.ItemStack
};

// ---- Module State ----
static BedEntry        s_beds[MAX_BEDS];
static int             s_bed_count = 0;
static BrokenBedEntry  s_broken[MAX_BROKEN_BEDS];
static int             s_broken_count = 0;

static bool            s_has_own_bed = false;
static int             s_own_fx = 0, s_own_fy = 0, s_own_fz = 0;
static int             s_own_hx = 0, s_own_hy = 0, s_own_hz = 0;
static double          s_own_bed_search_until = 0.0;

static int             s_last_world_hash = 0;
static double          s_last_scan_time = 0.0;
static volatile unsigned char s_rescan_requested = 0;
static volatile unsigned char s_match_start_requested = 0;

static jobject         s_render_item_ref = nullptr;
static StackCacheEntry s_stack_cache[MAX_STACK_CACHE];
static int             s_stack_cache_count = 0;
static jmethodID       s_mid_item_has_subtypes = nullptr;
static bool            s_item_has_subtypes_checked = false;

// ---- Math Helpers (zero-CRT safe) ----
static float fast_expf(float x) {
    // Only used for x in [-5.0, 0.0]; Padé / Taylor (1 + x/16)^16 is accurate to < 0.002 here.
    if (x < -10.0f) return 0.0f;
    if (x > 0.0f) x = 0.0f;
    float y = 1.0f + x * 0.0625f;
    if (y < 0.0f) y = 0.0f;
    y *= y; // ^2
    y *= y; // ^4
    y *= y; // ^8
    y *= y; // ^16
    return y;
}

static bool clear_jni_exc(JNIEnv *env) {
    if (!env || !*env) return false;
    if (!(*env)->ExceptionCheck(env)) return false;
    (*env)->ExceptionClear(env);
    return true;
}

// ---- External Integration API ----
extern "C" void BedESP_OnMatchStart(void) {
    __atomic_store_n(&s_match_start_requested, 1, __ATOMIC_SEQ_CST);
}

extern "C" bool BedESP_IsOwnBed(int x, int y, int z) {
    if (!bed_esp_whitelist_own_bed_setting.value || !s_has_own_bed)
        return false;
    return (x == s_own_fx && y == s_own_fy && z == s_own_fz) ||
           (x == s_own_hx && y == s_own_hy && z == s_own_hz);
}

static bool is_own_bed_entry(const BedEntry *b) {
    if (!bed_esp_whitelist_own_bed_setting.value || !s_has_own_bed || !b)
        return false;
    return (b->fx == s_own_fx && b->fy == s_own_fy && b->fz == s_own_fz) ||
           (b->hx == s_own_fx && b->hy == s_own_fy && b->hz == s_own_fz);
}

static void clear_beds_only() {
    s_bed_count = 0;
    s_broken_count = 0;
    s_has_own_bed = false;
    s_last_scan_time = 0.0;
}

static void free_jni_caches(JNIEnv *env) {
    if (!env || !*env) return;
    if (s_render_item_ref) {
        (*env)->DeleteGlobalRef(env, s_render_item_ref);
        s_render_item_ref = nullptr;
    }
    for (int i = 0; i < s_stack_cache_count; i++) {
        if (s_stack_cache[i].stackRef) {
            (*env)->DeleteGlobalRef(env, s_stack_cache[i].stackRef);
            s_stack_cache[i].stackRef = nullptr;
        }
    }
    s_stack_cache_count = 0;
    s_mid_item_has_subtypes = nullptr;
    s_item_has_subtypes_checked = false;
}

// ---- Fast Chunk Block Lookup (reads 16x16x16 ExtendedBlockStorage directly, zero BlockPos allocs) ----
static bool read_block_id_meta(Jvm *jvm, void *world, int wx, int wy, int wz, int *outId, int *outMeta) {
    *outId = 0;
    *outMeta = 0;
    if (wy < 0 || wy >= 256 || !jvm || !world) return false;
    JNIEnv *env = jvm->env;

    int cx = wx >> 4;
    int cz = wz >> 4;
    jobject chunk = (jobject)java_world_get_chunk_from_chunk_coords(jvm, world, cx, cz);
    if (clear_jni_exc(env) || !chunk) return false;

    jobjectArray secs = (jobjectArray)java_get_chunk_storage_arrays(jvm, chunk);
    if (clear_jni_exc(env) || !secs) {
        (*env)->DeleteLocalRef(env, chunk);
        return false;
    }

    int sy = wy >> 4;
    jobject sec = (*env)->GetObjectArrayElement(env, secs, sy);
    if (clear_jni_exc(env) || !sec) {
        (*env)->DeleteLocalRef(env, secs);
        (*env)->DeleteLocalRef(env, chunk);
        return true; // null section == all air (id 0, meta 0)
    }

    jarray arr = (jarray)java_get_id_b20(jvm, sec);
    if (clear_jni_exc(env) || !arr) {
        (*env)->DeleteLocalRef(env, sec);
        (*env)->DeleteLocalRef(env, secs);
        (*env)->DeleteLocalRef(env, chunk);
        return false;
    }

    int lx = wx & 15;
    int ly = wy & 15;
    int lz = wz & 15;
    int idx = (ly << 8) | (lz << 4) | lx;

    void *ptr = (*env)->GetPrimitiveArrayCritical(env, arr, 0);
    if (!clear_jni_exc(env) && ptr) {
        if (jvm->ids->variant != 0) {
            unsigned short entry = ((const unsigned short *)ptr)[idx];
            *outId = (int)(entry >> 4);
            *outMeta = (int)(entry & 0xF);
        } else {
            *outId = (int)((const unsigned char *)ptr)[idx];
            *outMeta = 0;
        }
        (*env)->ReleasePrimitiveArrayCritical(env, arr, ptr, 0);
    }

    (*env)->DeleteLocalRef(env, arr);
    (*env)->DeleteLocalRef(env, sec);
    (*env)->DeleteLocalRef(env, secs);
    (*env)->DeleteLocalRef(env, chunk);
    return true;
}

static bool is_block_exposed(Jvm *jvm, void *world, int x, int y, int z, int skipX, int skipY, int skipZ) {
    static const int offs[5][3] = {
        { 0,  1,  0},
        { 1,  0,  0},
        {-1,  0,  0},
        { 0,  0,  1},
        { 0,  0, -1}
    };
    for (int i = 0; i < 5; i++) {
        int nx = x + offs[i][0];
        int ny = y + offs[i][1];
        int nz = z + offs[i][2];
        if (nx == skipX && ny == skipY && nz == skipZ) continue;
        int id = 0, meta = 0;
        if (read_block_id_meta(jvm, world, nx, ny, nz, &id, &meta) && id == BLOCK_AIR) {
            return true;
        }
    }
    return false;
}

static bool bed_in_range(const BedEntry *b, Vec3 myPos, double rangeSq) {
    double px = myPos.x - 0.5;
    double py = myPos.y - 0.5;
    double pz = myPos.z - 0.5;
    double dx = px - (double)b->fx;
    double dy = py - (double)b->fy;
    double dz = pz - (double)b->fz;
    double d = dx * dx + dy * dy + dz * dz;
    if (d <= rangeSq) return true;
    if (d > rangeSq + 25.0) return false;
    dx = px - (double)b->hx;
    dy = py - (double)b->hy;
    dz = pz - (double)b->hz;
    return (dx * dx + dy * dy + dz * dz) <= rangeSq;
}

static void add_broken_bed(const BedEntry *b, double now) {
    if (s_broken_count >= MAX_BROKEN_BEDS) {
        // Drop oldest broken entry
        for (int i = 0; i + 1 < s_broken_count; i++) s_broken[i] = s_broken[i + 1];
        s_broken_count--;
    }
    s_broken[s_broken_count].bed = *b;
    s_broken[s_broken_count].brokenAt = now;
    s_broken_count++;
}

static int map_block_to_tool_id(int blockId) {
    if (blockId == BLOCK_WOOL) return ITEM_SHEARS;
    if (blockId == BLOCK_PLANKS || blockId == BLOCK_LOG || blockId == BLOCK_LOG2) return ITEM_IRON_AXE;
    if (blockId == BLOCK_END_STONE || blockId == BLOCK_HARDENED_CLAY || blockId == BLOCK_STAINED_CLAY) return ITEM_IRON_PICKAXE;
    if (blockId == BLOCK_OBSIDIAN) return ITEM_DIAMOND_PICKAXE;
    return 0;
}

// Translate ANY Minecraft 1.8.9 world (blockId, blockStateMeta) into a valid renderable
// (itemId, itemDamage) pair so directional/stateful/technical blocks NEVER show black-purple missingno.
static void map_block_to_render_item(int blockId, int blockMeta, int *outItemId, int *outItemMeta) {
    int id = blockId;
    int m  = blockMeta & 15;
    int im = 0;

    switch (blockId) {
        // ---- Technical / non-ItemBlock blocks -> proper item equivalent ----
        case 8:   case 9:   id = 326; im = 0; break; // Water -> Water Bucket
        case 10:  case 11:  id = 327; im = 0; break; // Lava -> Lava Bucket
        case 26:            id = 355; im = 0; break; // Bed
        case 34:  case 36:  id = 33;  im = 0; break; // Piston Head / Moving -> Piston
        case 43:            id = 44;  im = m & 7; if (im == 2) { id = 126; im = 0; } break; // Double Stone Slab -> Stone Slab (old wood -> oak slab)
        case 51:            id = 259; im = 0; break; // Fire -> Flint & Steel
        case 55:            id = 331; im = 0; break; // Redstone Wire -> Redstone Dust
        case 59:            id = 296; im = 0; break; // Wheat Crops -> Wheat
        case 60:            id = 3;   im = 0; break; // Farmland -> Dirt
        case 62:            id = 61;  im = 0; break; // Lit Furnace -> Furnace
        case 63:  case 68:  id = 323; im = 0; break; // Standing / Wall Sign -> Sign
        case 64:            id = 324; im = 0; break; // Oak Door
        case 71:            id = 330; im = 0; break; // Iron Door
        case 74:            id = 73;  im = 0; break; // Lit Redstone Ore -> Redstone Ore
        case 75:            id = 76;  im = 0; break; // Unlit Redstone Torch -> Redstone Torch
        case 83:            id = 338; im = 0; break; // Sugar Cane
        case 90:            id = 49;  im = 0; break; // Nether Portal -> Obsidian
        case 92:            id = 354; im = 0; break; // Cake
        case 93:  case 94:  id = 356; im = 0; break; // Repeater
        case 104:           id = 361; im = 0; break; // Pumpkin Stem -> Seeds
        case 105:           id = 362; im = 0; break; // Melon Stem -> Seeds
        case 115:           id = 372; im = 0; break; // Nether Wart
        case 117:           id = 379; im = 0; break; // Brewing Stand
        case 118:           id = 380; im = 0; break; // Cauldron
        case 119:           id = 120; im = 0; break; // End Portal -> End Portal Frame
        case 124:           id = 123; im = 0; break; // Lit Redstone Lamp -> Redstone Lamp
        case 125:           id = 126; im = m & 7; if (im > 5) im = 0; break; // Double Wooden Slab -> Wooden Slab
        case 127:           id = 351; im = 3; break; // Cocoa -> Cocoa Beans
        case 132:           id = 287; im = 0; break; // Tripwire -> String
        case 140:           id = 390; im = 0; break; // Flower Pot
        case 141:           id = 391; im = 0; break; // Carrots
        case 142:           id = 392; im = 0; break; // Potatoes
        case 144:           id = 397; im = 0; break; // Skull
        case 149: case 150: id = 404; im = 0; break; // Comparator
        case 176: case 177: id = 425; im = 15; break; // Standing / Wall Banner -> Banner
        case 178:           id = 151; im = 0; break; // Inverted Daylight Sensor -> Daylight Sensor
        case 181:           id = 182; im = 0; break; // Double Red Sandstone Slab -> Red Sandstone Slab
        case 193:           id = 427; im = 0; break; // Spruce Door
        case 194:           id = 428; im = 0; break; // Birch Door
        case 195:           id = 429; im = 0; break; // Jungle Door
        case 196:           id = 430; im = 0; break; // Acacia Door
        case 197:           id = 431; im = 0; break; // Dark Oak Door

        // ---- Blocks with valid item subtypes (strip orientation/placement/decay bits!) ----
        case 1:             im = (m <= 6) ? m : 0; break; // Stone variants
        case 3:             im = (m <= 2) ? m : 0; break; // Dirt / Coarse / Podzol
        case 5:             im = (m <= 5) ? m : 0; break; // Wood Planks
        case 6:             im = m & 7; if (im > 5) im = 0; break; // Saplings
        case 12:            im = (m <= 1) ? m : 0; break; // Sand / Red Sand
        case 17:            im = m & 3; break; // Oak/Spruce/Birch/Jungle Log (strip axis bits 2..3!)
        case 18:            im = m & 3; break; // Leaves (strip decay bits 2..3!)
        case 19:            im = m & 1; break; // Sponge / Wet Sponge
        case 24:            im = (m <= 2) ? m : 0; break; // Sandstone variants
        case 31:            im = (m <= 2) ? m : 1; break; // Tallgrass
        case 35:            im = m; break; // Wool (0..15)
        case 38:            im = (m <= 8) ? m : 0; break; // Flowers
        case 44:            im = m & 7; if (im == 2) { id = 126; im = 0; } break; // Stone Slab (strip top-half bit 3; old wood -> oak slab)
        case 95:            im = m; break; // Stained Glass (0..15)
        case 97:            im = (m <= 5) ? m : 0; break; // Monster Egg
        case 98:            im = (m <= 3) ? m : 0; break; // Stone Bricks
        case 126:           im = m & 7; if (im > 5) im = 0; break; // Wooden Slab (strip top-half bit 3!)
        case 139:           im = (m <= 1) ? m : 0; break; // Cobble / Mossy Wall
        case 145:           im = (m >> 2) & 3; if (im > 2) im = 0; break; // Anvil (damage in bits 2..3, facing in 0..1!)
        case 155:           im = (m <= 2) ? m : 2; break; // Quartz (meta 3/4 rotated pillar -> 2!)
        case 159:           im = m; break; // Stained Hardened Clay (0..15)
        case 160:           im = m; break; // Stained Glass Pane (0..15)
        case 161:           im = m & 1; break; // Leaves2 (strip decay bits!)
        case 162:           im = m & 1; break; // Log2 (strip axis bits!)
        case 168:           im = (m <= 2) ? m : 0; break; // Prismarine
        case 171:           im = m; break; // Carpet (0..15)
        case 175:           im = m & 7; if (im > 5) im = 0; break; // Double Plant (strip upper bit!)
        case 179:           im = (m <= 2) ? m : 0; break; // Red Sandstone

        // ---- All other blocks (Stairs, Ladders, Fences, Chests, Glass, End Stone, Obsidian, Hay, etc.): item damage is ALWAYS 0! ----
        default:            im = 0; break;
    }

    *outItemId = id;
    *outItemMeta = im;
}

// Mirror OpenB4 BedESPModule.updateCovering():
// Checks whether the bed is exposed, then walks up 4 blocks above the bed,
// deduplicates blocks, and stores them outer-layer-first.
static void update_bed_covering(Jvm *jvm, void *world, BedEntry *b) {
    int bx = b->fx, by = b->fy + 1, bz = b->fz;
    int id = 0, meta = 0;
    read_block_id_meta(jvm, world, bx, by, bz, &id, &meta);

    bool open = false;
    if (id != BLOCK_AIR) {
        open = is_block_exposed(jvm, world, b->fx, b->fy, b->fz, b->hx, b->hy, b->hz) ||
               is_block_exposed(jvm, world, b->hx, b->hy, b->hz, b->fx, b->fy, b->fz);
    } else {
        bx = b->hx; by = b->hy + 1; bz = b->hz;
        read_block_id_meta(jvm, world, bx, by, bz, &id, &meta);
        open = true;
    }
    b->exposed = open;
    b->coverCount = 0;

    if (id == BLOCK_AIR) return;

    int seenKeys[MAX_COVER_ITEMS];
    int seenCount = 0;
    CoverItem tmp[MAX_COVER_ITEMS];
    int tmpCount = 0;

    for (int layer = 0; layer < MAX_COVER_ITEMS; layer++) {
        if (layer > 0) {
            by++;
            read_block_id_meta(jvm, world, bx, by, bz, &id, &meta);
            if (id == BLOCK_AIR) break;
        }

        int itemId = 0;
        int itemMeta = 0;
        if (bed_esp_show_tools_only_setting.value == 1) {
            itemId = map_block_to_tool_id(id);
            itemMeta = 0;
        } else {
            map_block_to_render_item(id, meta, &itemId, &itemMeta);
        }

        if (itemId <= 0) continue;

        int dedupKey = (itemId << 8) | (itemMeta & 0xFF);
        bool dup = false;
        for (int s = 0; s < seenCount; s++) {
            if (seenKeys[s] == dedupKey) { dup = true; break; }
        }
        if (dup) continue;

        seenKeys[seenCount++] = dedupKey;
        tmp[tmpCount].itemId = itemId;
        tmp[tmpCount].meta = itemMeta;
        tmpCount++;
    }

    // Reverse into b->cover so outermost layer is index 0 (matches OpenB4 items.add(0, stack))
    for (int i = 0; i < tmpCount; i++) {
        b->cover[i] = tmp[tmpCount - 1 - i];
    }
    b->coverCount = tmpCount;
}

static bool item_supports_subtypes(Jvm *jvm, jobject item) {
    if (!jvm || !jvm->env || !item) return false;
    JNIEnv *env = jvm->env;
    if (!s_item_has_subtypes_checked) {
        s_item_has_subtypes_checked = true;
        jclass itemCls = jvm->ids->Item ? (jclass)jvm->ids->Item : (*env)->GetObjectClass(env, item);
        if (itemCls) {
            const char *names[2] = { "getHasSubtypes", "func_77614_k" };
            for (int i = 0; i < 2; i++) {
                jmethodID mid = (*env)->GetMethodID(env, itemCls, names[i], "()Z");
                if (mid) {
                    s_mid_item_has_subtypes = mid;
                    break;
                }
                (*env)->ExceptionClear(env);
            }
            if (!jvm->ids->Item) (*env)->DeleteLocalRef(env, itemCls);
        }
    }
    if (!s_mid_item_has_subtypes) return true; // fallback to our static table
    jboolean has = (*env)->CallBooleanMethod(env, item, s_mid_item_has_subtypes);
    if (clear_jni_exc(env)) return false;
    return has != 0;
}

static jobject get_or_create_item_stack(Jvm *jvm, int itemId, int meta) {
    if (!jvm || itemId <= 0) return nullptr;
    for (int i = 0; i < s_stack_cache_count; i++) {
        if (s_stack_cache[i].itemId == itemId && s_stack_cache[i].meta == meta)
            return s_stack_cache[i].stackRef;
    }
    if (s_stack_cache_count >= MAX_STACK_CACHE) return nullptr;

    JNIEnv *env = jvm->env;
    jobject item = (jobject)java_call_static_item_get_item_by_id(jvm, itemId);
    if (clear_jni_exc(env) || !item) return nullptr;

    int safeMeta = (meta != 0 && item_supports_subtypes(jvm, item)) ? meta : 0;

    jobject stack = (jobject)java_new_item_stack_init(jvm, item);
    (*env)->DeleteLocalRef(env, item);
    if (clear_jni_exc(env) || !stack) return nullptr;

    java_set_item_stack_stack_size(jvm, stack, 1);
    if (safeMeta != 0 && jvm->ids->ItemStack_metadata) {
        (*env)->SetIntField(env, stack, jvm->ids->ItemStack_metadata, safeMeta);
        clear_jni_exc(env);
    }

    jobject gref = (*env)->NewGlobalRef(env, stack);
    (*env)->DeleteLocalRef(env, stack);
    if (!gref) return nullptr;

    StackCacheEntry *ent = &s_stack_cache[s_stack_cache_count++];
    ent->itemId = itemId;
    ent->meta = meta;
    ent->stackRef = gref;
    return gref;
}

// ---- Ultra-Fast Loaded Chunk Scanner ----
static bool bed_already_tracked(int fx, int fy, int fz) {
    for (int i = 0; i < s_bed_count; i++) {
        if (s_beds[i].fx == fx && s_beds[i].fy == fy && s_beds[i].fz == fz)
            return true;
    }
    return false;
}

static void scan_loaded_chunks(Ctx *ctx) {
    Jvm *jvm = (Jvm *)ctx->jvm;
    JNIEnv *env = jvm->env;
    void *world = ctx->world;
    if (!world) return;

    Vec3 myPos = java_get_entity_pos_x(ctx->jvm, ctx->player);
    int px = (int)libc_floor(myPos.x);
    int py = (int)libc_floor(myPos.y);
    int pz = (int)libc_floor(myPos.z);

    bool optBw = (bed_esp_optimize_bedwars_setting.value == 1 && s_has_own_bed);
    int scanRangeH = optBw ? (int)bed_esp_range_setting.max : (int)bed_esp_range_setting.value;
    int scanCenterY = optBw ? s_own_fy : py;
    int scanRangeV = optBw ? 4 : scanRangeH;
    double rangeSq = (double)(scanRangeH * scanRangeH + 2);

    int minY = scanCenterY - scanRangeV;
    int maxY = scanCenterY + scanRangeV;
    if (minY < 0) minY = 0;
    if (maxY > 255) maxY = 255;
    int minSy = minY >> 4;
    int maxSy = maxY >> 4;

    void *cpc = java_get_world_chunk_provider_client(ctx->jvm, world);
    if (clear_jni_exc(env) || !cpc) return;
    void *list = java_get_chunk_provider_client(ctx->jvm, cpc);
    (*env)->DeleteLocalRef(env, (jobject)cpc);
    if (clear_jni_exc(env) || !list) return;

    int nChunks = java_call_list_size(ctx->jvm, list);
    if (clear_jni_exc(env) || nChunks <= 0) {
        (*env)->DeleteLocalRef(env, (jobject)list);
        return;
    }

    // EnumFacing.getHorizontal(meta & 3): 0=SOUTH(+z), 1=WEST(-x), 2=NORTH(-z), 3=EAST(+x)
    static const int faceDx[4] = {  0, -1,  0,  1 };
    static const int faceDz[4] = {  1,  0, -1,  0 };
    bool is18 = (jvm->ids->variant != 0);

    for (int ci = 0; ci < nChunks; ci++) {
        if (s_bed_count >= MAX_BEDS) break;
        if (bed_esp_only_first_bed_setting.value == 1 && s_bed_count >= 1) break;

        jobject chunk = (jobject)java_call_list_get(ctx->jvm, list, ci);
        if (clear_jni_exc(env) || !chunk) continue;

        int cx = java_get_chunk_x_position(ctx->jvm, chunk);
        int cz = java_get_chunk_z_position(ctx->jvm, chunk);
        if (clear_jni_exc(env)) {
            (*env)->DeleteLocalRef(env, chunk);
            continue;
        }

        // Fast chunk AABB reject before touching section arrays
        int chunkMidX = (cx << 4) + 8;
        int chunkMidZ = (cz << 4) + 8;
        int dcx = chunkMidX - px; if (dcx < 0) dcx = -dcx;
        int dcz = chunkMidZ - pz; if (dcz < 0) dcz = -dcz;
        if (dcx > scanRangeH + 16 || dcz > scanRangeH + 16) {
            (*env)->DeleteLocalRef(env, chunk);
            continue;
        }

        jobjectArray secs = (jobjectArray)java_get_chunk_storage_arrays(ctx->jvm, chunk);
        if (clear_jni_exc(env) || !secs) {
            (*env)->DeleteLocalRef(env, chunk);
            continue;
        }

        int baseX = cx << 4;
        int baseZ = cz << 4;

        for (int sy = minSy; sy <= maxSy; sy++) {
            if (s_bed_count >= MAX_BEDS) break;
            if (bed_esp_only_first_bed_setting.value == 1 && s_bed_count >= 1) break;

            jobject sec = (*env)->GetObjectArrayElement(env, secs, sy);
            if (clear_jni_exc(env) || !sec) continue;

            jarray arr = (jarray)java_get_id_b20(ctx->jvm, sec);
            if (clear_jni_exc(env) || !arr) {
                (*env)->DeleteLocalRef(env, sec);
                continue;
            }

            // Collect raw hits while holding critical array, then release before calling JNI
            struct RawHit { int fx, fy, fz, hx, hy, hz; };
            RawHit hits[8];
            int hitCount = 0;

            void *ptr = (*env)->GetPrimitiveArrayCritical(env, arr, 0);
            if (!clear_jni_exc(env) && ptr) {
                int yBase = sy << 4;
                int lyStart = (minY > yBase) ? (minY - yBase) : 0;
                int lyEnd   = (maxY < yBase + 15) ? (maxY - yBase) : 15;
                int idxStart = lyStart << 8;
                int idxEnd   = ((lyEnd + 1) << 8);

                if (is18) {
                    const unsigned short *buf = (const unsigned short *)ptr;
                    for (int idx = idxStart; idx < idxEnd; idx++) {
                        unsigned short entry = buf[idx];
                        // BlockBed (ID 26): (entry >> 4) == 26; FOOT part has bit 3 clear ((entry & 8) == 0)
                        if ((entry >> 4) == BLOCK_BED && (entry & 8) == 0) {
                            if (hitCount < 8) {
                                int lx = idx & 15;
                                int lz = (idx >> 4) & 15;
                                int ly = (idx >> 8) & 15;
                                int facing = entry & 3;
                                hits[hitCount].fx = baseX + lx;
                                hits[hitCount].fy = yBase + ly;
                                hits[hitCount].fz = baseZ + lz;
                                hits[hitCount].hx = hits[hitCount].fx + faceDx[facing];
                                hits[hitCount].hy = hits[hitCount].fy;
                                hits[hitCount].hz = hits[hitCount].fz + faceDz[facing];
                                hitCount++;
                            }
                        }
                    }
                } else {
                    const unsigned char *buf = (const unsigned char *)ptr;
                    for (int idx = idxStart; idx < idxEnd; idx++) {
                        if (buf[idx] == BLOCK_BED && hitCount < 8) {
                            int lx = idx & 15;
                            int lz = (idx >> 4) & 15;
                            int ly = (idx >> 8) & 15;
                            hits[hitCount].fx = baseX + lx;
                            hits[hitCount].fy = yBase + ly;
                            hits[hitCount].fz = baseZ + lz;
                            hits[hitCount].hx = hits[hitCount].fx;
                            hits[hitCount].hy = hits[hitCount].fy;
                            hits[hitCount].hz = hits[hitCount].fz;
                            hitCount++;
                        }
                    }
                }
                (*env)->ReleasePrimitiveArrayCritical(env, arr, ptr, 0);
            }

            (*env)->DeleteLocalRef(env, arr);
            (*env)->DeleteLocalRef(env, sec);

            for (int h = 0; h < hitCount; h++) {
                if (s_bed_count >= MAX_BEDS) break;
                if (bed_esp_only_first_bed_setting.value == 1 && s_bed_count >= 1) break;
                if (bed_already_tracked(hits[h].fx, hits[h].fy, hits[h].fz)) continue;

                BedEntry cand = {};
                cand.fx = hits[h].fx; cand.fy = hits[h].fy; cand.fz = hits[h].fz;
                cand.hx = hits[h].hx; cand.hy = hits[h].hy; cand.hz = hits[h].hz;
                if (!bed_in_range(&cand, myPos, rangeSq)) continue;

                // Auto-detect own bed shortly after world join / match start (radius 25x10x25 like OpenB4)
                if (bed_esp_whitelist_own_bed_setting.value == 1 && !s_has_own_bed && time_now() <= s_own_bed_search_until) {
                    int dx = cand.fx - px; if (dx < 0) dx = -dx;
                    int dy = cand.fy - py; if (dy < 0) dy = -dy;
                    int dz = cand.fz - pz; if (dz < 0) dz = -dz;
                    if (dx <= 25 && dy <= 10 && dz <= 25) {
                        s_has_own_bed = true;
                        s_own_fx = cand.fx; s_own_fy = cand.fy; s_own_fz = cand.fz;
                        s_own_hx = cand.hx; s_own_hy = cand.hy; s_own_hz = cand.hz;
                    }
                }

                if (bed_esp_covering_blocks_setting.value > 0.01f) {
                    update_bed_covering(jvm, world, &cand);
                }
                s_beds[s_bed_count++] = cand;
            }
        }

        (*env)->DeleteLocalRef(env, secs);
        (*env)->DeleteLocalRef(env, chunk);
    }

    (*env)->DeleteLocalRef(env, (jobject)list);
}

// ---- Module Callbacks ----

// Event 0: on_tick
static void bed_esp_on_tick(Hook *hook) {
    if (!hook || !hook->ctx) return;
    Ctx *ctx = hook->ctx;
    if (!ctx->jvm || !ctx->player || !ctx->world) return;
    Jvm *jvm = (Jvm *)ctx->jvm;
    JNIEnv *env = jvm->env;

    // Ensure RenderItem handle is ready for 2D covering block icons
    if (!s_render_item_ref && bed_esp_covering_blocks_setting.value > 0.01f) {
        void *ri = jvm->ids->variant != 0
            ? java_get_minecraft_render_item(ctx->jvm, ctx->minecraft)
            : java_new_render_item(ctx->jvm);
        if (ri) {
            s_render_item_ref = (*env)->NewGlobalRef(env, (jobject)ri);
            (*env)->DeleteLocalRef(env, (jobject)ri);
        }
    }

    double now = time_now();

    // Detect world switch or BedWars match start
    int worldHash = java_call_object_hash_code(ctx->jvm, ctx->world);
    bool matchStart = __atomic_exchange_n(&s_match_start_requested, 0, __ATOMIC_SEQ_CST) != 0;
    if (worldHash != s_last_world_hash || matchStart) {
        s_last_world_hash = worldHash;
        clear_beds_only();
        s_own_bed_search_until = now + 5.0; // search own bed within 5s of world join / match start
    }

    // Validate existing tracked beds every tick (break detection, range trim, covering refresh)
    Vec3 myPos = java_get_entity_pos_x(ctx->jvm, ctx->player);
    bool optBw = (bed_esp_optimize_bedwars_setting.value == 1 && s_has_own_bed);
    double r = optBw ? (double)bed_esp_range_setting.max : (double)bed_esp_range_setting.value;
    double rangeSq = r * r + 2.0;

    for (int i = 0; i < s_bed_count; ) {
        BedEntry *b = &s_beds[i];
        int id = 0, meta = 0;
        bool loaded = read_block_id_meta(jvm, ctx->world, b->fx, b->fy, b->fz, &id, &meta);
        if (loaded && id != BLOCK_BED) {
            // Bed was broken! Move to fading list for 250ms animation
            add_broken_bed(b, now);
            for (int j = i; j + 1 < s_bed_count; j++) s_beds[j] = s_beds[j + 1];
            s_bed_count--;
            continue;
        }
        if (!bed_in_range(b, myPos, rangeSq)) {
            for (int j = i; j + 1 < s_bed_count; j++) s_beds[j] = s_beds[j + 1];
            s_bed_count--;
            continue;
        }
        if (bed_esp_covering_blocks_setting.value > 0.01f) {
            update_bed_covering(jvm, ctx->world, b);
            // Warm up cached ItemStacks on the tick thread so 2D render is fast
            for (int c = 0; c < b->coverCount; c++) {
                get_or_create_item_stack(jvm, b->cover[c].itemId, b->cover[c].meta);
            }
        }
        i++;
    }

    // Expire completed 250ms fade animations
    for (int i = 0; i < s_broken_count; ) {
        if ((now - s_broken[i].brokenAt) >= FADE_DURATION_SEC) {
            for (int j = i; j + 1 < s_broken_count; j++) s_broken[j] = s_broken[j + 1];
            s_broken_count--;
        } else {
            i++;
        }
    }

    // Trim to first bed if setting toggled on mid-game
    if (bed_esp_only_first_bed_setting.value == 1 && s_bed_count > 1) {
        s_bed_count = 1;
    }

    // Periodic chunk scan according to Rate slider (or immediately on rescan trigger)
    double interval = (double)bed_esp_rate_setting.value;
    if (interval < 0.2) interval = 0.2;
    bool rescan = __atomic_exchange_n(&s_rescan_requested, 0, __ATOMIC_SEQ_CST) != 0;
    if (rescan || (now - s_last_scan_time) >= interval) {
        s_last_scan_time = now;
        scan_loaded_chunks(ctx);
    }
}

// Helper: draw one bed's 3D box (filled + outline) and optional 75-block beam
static void draw_bed_3d(const BedEntry *b, Vec3 cam, float fade) {
    bool own = is_own_bed_entry(b);
    double minX = (double)(b->fx < b->hx ? b->fx : b->hx);
    double maxX = (double)(b->fx > b->hx ? b->fx : b->hx) + 1.0;
    double minZ = (double)(b->fz < b->hz ? b->fz : b->hz);
    double maxZ = (double)(b->fz > b->hz ? b->fz : b->hz) + 1.0;
    double minY = (double)b->fy;
    double h    = (bed_esp_render_full_block_setting.value == 1) ? 1.0 : 0.5625;

    double cx = (minX + maxX) * 0.5 - cam.x;
    double cy = (minY + h * 0.5) - cam.y;
    double cz = (minZ + maxZ) * 0.5 - cam.z;
    float sx = (float)((maxX - minX) * 0.5);
    float sy = (float)(h * 0.5);
    float sz = (float)((maxZ - minZ) * 0.5);

    // 1. Vertical 75-block translucent beam on enemy beds (OpenB4 Render3D.beam)
    if (bed_esp_draw_beam_setting.value == 1 && !own) {
        float beamAlpha = (fade >= 0.0f ? fade : 1.0f) * 0.30f;
        double beamH = 75.0;
        (*ptr_to_pGlPushMatrix)();
        (*ptr_to_pGlTranslatef)((float)cx, (float)(minY + beamH * 0.5 - cam.y), (float)cz);
        (*ptr_to_pGlScalef)(0.10f, (float)(beamH * 0.5), 0.10f);
        (*ptr_to_pGlColor4f)(bed_esp_beam_color_setting.r,
                             bed_esp_beam_color_setting.g,
                             bed_esp_beam_color_setting.b,
                             beamAlpha);
        gl_array_color1();
        (*ptr_to_pGlPopMatrix)();
    }

    // 2. Bed filled translucent box + crisp outline
    const ColorSetting *col = own ? &bed_esp_own_bed_color_setting : &bed_esp_bed_color_setting;
    float alpha = (fade >= 0.0f) ? fade : 0.42f;
    float outlineAlpha = alpha * 2.0f;
    if (outlineAlpha > 1.0f) outlineAlpha = 1.0f;

    (*ptr_to_pGlPushMatrix)();
    (*ptr_to_pGlTranslatef)((float)cx, (float)cy, (float)cz);
    (*ptr_to_pGlScalef)(sx, sy, sz);
    (*ptr_to_pGlColor4f)(col->r, col->g, col->b, alpha);
    gl_array_color1();
    (*ptr_to_pGlColor4f)(col->r, col->g, col->b, outlineAlpha);
    gl_array_color2();
    (*ptr_to_pGlPopMatrix)();
}

// Event 6: on_render_3d
static void bed_esp_on_render_3d(Render3DEvt *ev) {
    if (!ev || (s_bed_count == 0 && s_broken_count == 0)) return;
    gl_array_xyz_float(ev);
    (*ptr_to_pGlLineWidth)(2.0f);

    int limit = (bed_esp_only_first_bed_setting.value == 1 && s_bed_count > 1) ? 1 : s_bed_count;
    for (int i = 0; i < limit; i++) {
        draw_bed_3d(&s_beds[i], ev->cam, -1.0f);
    }

    double now = time_now();
    for (int i = 0; i < s_broken_count; i++) {
        double t = (now - s_broken[i].brokenAt) / FADE_DURATION_SEC;
        if (t < 0.0) t = 0.0;
        if (t < 1.0) {
            float fade = (float)(0.95 - t * 0.95);
            draw_bed_3d(&s_broken[i].bed, ev->cam, fade);
        }
    }

    disable_vertex_array_state();
}

// Compile-time 6-segment quarter-circle arc table (0..90 deg) for crisp rounded cards (zero CRT math)
static const float kBedArcCos[7] = {
    1.000000f, 0.965926f, 0.866025f, 0.707107f, 0.500000f, 0.258819f, 0.000000f
};
static const float kBedArcSin[7] = {
    0.000000f, 0.258819f, 0.500000f, 0.707107f, 0.866025f, 0.965926f, 1.000000f
};

static void bed_emit_rounded_verts(float x0, float y0, float x1, float y1, float r, bool close_fan) {
    float maxR = (x1 - x0) * 0.5f;
    float maxRy = (y1 - y0) * 0.5f;
    if (maxRy < maxR) maxR = maxRy;
    if (r > maxR) r = maxR;
    // Emit in CCW order in 2D Y-down ortho (glOrtho(0,w,h,0)) so every GL_TRIANGLE_FAN
    // is strictly front-facing even when GL_CULL_FACE is enabled!
    // Screen Y-down CCW == Top-Left -> Bottom-Left -> Bottom-Right -> Top-Right.
    if (r < 0.1f) {
        (*ptr_to_pGlVertex2f)(x0, y0);
        (*ptr_to_pGlVertex2f)(x0, y1);
        (*ptr_to_pGlVertex2f)(x1, y1);
        (*ptr_to_pGlVertex2f)(x1, y0);
        if (close_fan) (*ptr_to_pGlVertex2f)(x0, y0);
        return;
    }
    // Top-left corner: (x0 + r, y0) -> (x0, y0 + r)
    for (int i = 0; i <= 6; i++)
        (*ptr_to_pGlVertex2f)((x0 + r) - kBedArcSin[i] * r, (y0 + r) - kBedArcCos[i] * r);
    // Bottom-left corner: (x0, y1 - r) -> (x0 + r, y1)
    for (int i = 0; i <= 6; i++)
        (*ptr_to_pGlVertex2f)((x0 + r) - kBedArcCos[i] * r, (y1 - r) + kBedArcSin[i] * r);
    // Bottom-right corner: (x1 - r, y1) -> (x1, y1 - r)
    for (int i = 0; i <= 6; i++)
        (*ptr_to_pGlVertex2f)((x1 - r) + kBedArcSin[i] * r, (y1 - r) + kBedArcCos[i] * r);
    // Top-right corner: (x1, y0 + r) -> (x1 - r, y0)
    for (int i = 0; i <= 6; i++)
        (*ptr_to_pGlVertex2f)((x1 - r) + kBedArcCos[i] * r, (y0 + r) - kBedArcSin[i] * r);
    if (close_fan)
        (*ptr_to_pGlVertex2f)(x0 + r, y0);
}

static void bed_fill_rounded(void *jvm, unsigned char shader,
                             float x0, float y0, float x1, float y1, float r,
                             float cr, float cg, float cb, float ca) {
    if (shader == 1) gl_set_color(jvm, cr, cg, cb, ca);
    else (*ptr_to_pGlColor4f)(cr, cg, cb, ca);
    (*ptr_to_pGlBegin)(6); // GL_TRIANGLE_FAN
    (*ptr_to_pGlVertex2f)((x0 + x1) * 0.5f, (y0 + y1) * 0.5f);
    bed_emit_rounded_verts(x0, y0, x1, y1, r, true);
    (*ptr_to_pGlEnd)();
}

// Helper: draw 2D projected covering block / tool icon card above a bed (clean black rounded container)
static void draw_bed_covering_2d(Render2DEvt *h, const BedEntry *b, float fade, bool isBroken,
                                 void *font, void *renderEngine, float fovFactor) {
    if (b->coverCount <= 0) return;
    bool own = is_own_bed_entry(b);
    if (own && bed_esp_show_whitelisted_covering_setting.value != 1) return;

    Ctx *ctx = h->ctx;
    Jvm *jvm = (Jvm *)ctx->jvm;

    double wx = (double)(b->fx + b->hx) * 0.5 + 0.5;
    double wy = (double)b->fy + 1.15;
    double wz = (double)(b->fz + b->hz) * 0.5 + 0.5;
    Vec3 worldPos = { wx, wy, wz };

    Pair screen;
    float depth = 0.0f;
    if (!project_point_ex(&h->cam, vec3_sub(worldPos, h->cam), &screen, &depth))
        return;

    // Scale mirrors OpenB4 BedESPModule.renderCovering(): distance adaptive + 250ms fade bounce
    double dx = h->cam.x - wx;
    double dy = h->cam.y - wy;
    double dz = h->cam.z - wz;
    double dSq = dx * dx + dy * dy + dz * dz;
    float sc = bed_esp_covering_blocks_setting.value;
    if (dSq > 0.25 && dSq < 81.0) {
        float closeBoost = sc * (float)(9.0 / libc_sqrt(dSq));
        if (closeBoost > sc) sc = closeBoost;
    }
    float cardAlpha = 1.0f;
    if (fade >= 0.0f) {
        float k = 1.3f;
        float t = fade / 0.95f;
        cardAlpha = (t < 0.0f) ? 0.0f : (t > 1.0f ? 1.0f : t);
        if (t <= 0.55f) {
            sc = k * fast_expf(-5.0f * (1.0f - t));
        } else {
            sc *= k * (1.0f + 0.3f * libc_sinf((t - 0.55f) * 3.14159265f / 0.3f));
        }
    }
    if (sc < 0.05f || cardAlpha < 0.02f) return;

    // Adapt to Starline's raw framebuffer pixel space (16px MC icon * fovFactor ~ 32px at 1.0x)
    float scale = sc * fovFactor;
    if (scale > 8.0f) scale = 8.0f;

    (*ptr_to_pGlPushMatrix)();
    (*ptr_to_pGlTranslatef)(screen.x, screen.y, depth * 100.0f);
    (*ptr_to_pGlScalef)(scale, scale, scale);

    // Clean minimal black rounded rectangle container framing the 16x16 block icon(s)
    const float iconStep = 18.0f;
    float contentW = (b->coverCount > 1) ? ((float)(b->coverCount - 1) * iconStep + 16.0f) : 16.0f;
    float pad = 3.5f;
    float x0 = -contentW * 0.5f - pad;
    float x1 =  contentW * 0.5f + pad;
    float y0 = -8.0f - pad;
    float y1 =  8.0f + pad;
    float rad = 3.5f;
    float slotStart = -contentW * 0.5f;
    (void)isBroken;

    // Save & disable GL_CULL_FACE / GL_ALPHA_TEST / GL_LIGHTING / GL_FOG during 2D card fill
    // so the rounded GL_TRIANGLE_FAN container is never backface-culled or alpha-clipped.
    typedef GLboolean (APIENTRY *bed_fn_glIsEnabled)(GLenum);
    GLboolean prevCull  = pGlIsEnabled ? ((bed_fn_glIsEnabled)pGlIsEnabled)(0x0B44) : 1;
    GLboolean prevAlpha = pGlIsEnabled ? ((bed_fn_glIsEnabled)pGlIsEnabled)(0x0BC0) : 0;
    GLboolean prevFog   = pGlIsEnabled ? ((bed_fn_glIsEnabled)pGlIsEnabled)(0x0B60) : 0;

    if (h->shader == 1) {
        gl_push_state(ctx->jvm);
        gl_clear_color(ctx->jvm);
    } else {
        (*ptr_to_pGlDisable)(0x0B71); // GL_DEPTH_TEST
        (*ptr_to_pGlDisable)(0x0DE1); // GL_TEXTURE_2D
    }
    (*ptr_to_pGlDisable)(0x0B44); // GL_CULL_FACE
    (*ptr_to_pGlDisable)(0x0BC0); // GL_ALPHA_TEST
    (*ptr_to_pGlDisable)(0x0B50); // GL_LIGHTING
    (*ptr_to_pGlDisable)(0x0B60); // GL_FOG
    (*ptr_to_pGlEnable)(0x0BE2);  // GL_BLEND
    (*ptr_to_pGlBlendFunc)(0x0302, 0x0303);

    // Pure clean black rounded rectangle container (no colored borders, rings, or top bars)
    bed_fill_rounded(ctx->jvm, h->shader, x0, y0, x1, y1, rad,
                     8.0f / 255.0f, 8.0f / 255.0f, 10.0f / 255.0f, 0.80f * cardAlpha);

    // Restore cull/alpha/fog state before invoking Minecraft's RenderItem
    if (prevCull)  (*ptr_to_pGlEnable)(0x0B44);
    if (prevAlpha) (*ptr_to_pGlEnable)(0x0BC0);
    if (prevFog)   (*ptr_to_pGlEnable)(0x0B60);

    // 6. Render 16x16 Minecraft item icons (exact same GL/RenderItem protocol as Name Tags)
    if (h->shader == 1) {
        gl_bind_texture(ctx->jvm);
        gl_enable_depth(ctx->jvm);
        gl_set_color(ctx->jvm, 1.0f, 1.0f, 1.0f, 1.0f);
    } else {
        (*ptr_to_pGlEnable)(0x0DE1);
        (*ptr_to_pGlEnable)(0x0B71);
        (*ptr_to_pGlColor3f)(1.0f, 1.0f, 1.0f);
    }

    java_call_static_render_helper_enable_standard_item_lighting(ctx->jvm);
    (*ptr_to_pGlScalef)(1.0f, 1.0f, 0.001f);

    for (int c = 0; c < b->coverCount; c++) {
        jobject stack = get_or_create_item_stack(jvm, b->cover[c].itemId, b->cover[c].meta);
        if (stack) {
            int ix = (int)(slotStart + (float)c * iconStep);
            java_render_item_init(ctx->jvm, s_render_item_ref, font, renderEngine, stack, ix, -8);
        }
    }

    java_call_static_render_helper_disable_standard_item_lighting(ctx->jvm);
    if (h->shader == 1) {
        gl_pop_state(ctx->jvm);
        java_call_static_gl_state_manager_disable_alpha(ctx->jvm);
        gl_blend_mode(ctx->jvm, 0x302, 0x303);
    } else {
        (*ptr_to_pGlEnable)(0xbe2);
        (*ptr_to_pGlDisable)(0xbc0);
        (*ptr_to_pGlBlendFunc)(0x302, 0x303);
    }
    (*ptr_to_pGlColor3f)(1.0f, 1.0f, 1.0f);
    (*ptr_to_pGlPopMatrix)();
}

// Event 7: on_render_2d
static void bed_esp_on_render_2d(Render2DEvt *h) {
    if (!h || !h->ctx || !h->ctx->world || !s_render_item_ref) return;
    if (bed_esp_covering_blocks_setting.value <= 0.01f) return;
    if (s_bed_count == 0 && s_broken_count == 0) return;

    Ctx *ctx = h->ctx;
    void *rm = java_get_minecraft_render_manager(ctx->jvm, ctx->minecraft);
    void *font = rm ? java_get_render_manager_text_renderer(ctx->jvm, rm) : nullptr;
    void *re = java_get_minecraft_render_engine(ctx->jvm, ctx->minecraft);
    void *er = java_get_minecraft(ctx->jvm, ctx->minecraft);
    if (!font || !re || !er) return;

    float savedZ = java_get_render_item_z_level(ctx->jvm, s_render_item_ref);
    java_set_render_item_z_level(ctx->jvm, s_render_item_ref, -200.0f);

    float fov = java_call_entity_renderer_get_fovmodifier(ctx->jvm, er, h->partial);
    float fovFactor = (fov > 1.0f) ? (140.0f / fov) : 2.0f;
    if (fovFactor > 5.0f) fovFactor = 5.0f;

    int limit = (bed_esp_only_first_bed_setting.value == 1 && s_bed_count > 1) ? 1 : s_bed_count;
    for (int i = 0; i < limit; i++) {
        draw_bed_covering_2d(h, &s_beds[i], -1.0f, false, font, re, fovFactor);
    }

    double now = time_now();
    for (int i = 0; i < s_broken_count; i++) {
        double t = (now - s_broken[i].brokenAt) / FADE_DURATION_SEC;
        if (t < 0.0) t = 0.0;
        if (t < 1.0) {
            float fade = (float)(0.95 - t * 0.95);
            draw_bed_covering_2d(h, &s_broken[i].bed, fade, true, font, re, fovFactor);
        }
    }

    if (h->shader == 1) {
        gl_clear_color(ctx->jvm);
        gl_push_state(ctx->jvm);
    } else {
        (*ptr_to_pGlDisable)(0x0DE1);
        (*ptr_to_pGlDisable)(0x0B71);
    }

    java_set_render_item_z_level(ctx->jvm, s_render_item_ref, savedZ);
}

// Event 20 (0x14): on_world_change (chunk load/unload or block placement/break -> fast rescan)
static void bed_esp_on_world_change(WorldChangeEvt *ev) {
    if (!ev) return;
    if (ev->kind == 1 || (ev->kind == 2 && ev->v[3] == BLOCK_BED)) {
        __atomic_store_n(&s_rescan_requested, 1, __ATOMIC_SEQ_CST);
    }
}

// Event 5: on_toggle
static void bed_esp_on_toggle(ToggleEvt *hook) {
    if (!hook || hook->ev != &bed_esp_module_descriptor) return;
    clear_beds_only();
    if (hook->on) {
        s_own_bed_search_until = time_now() + 5.0;
        __atomic_store_n(&s_rescan_requested, 1, __ATOMIC_SEQ_CST);
    } else if (hook->ctx && hook->ctx->jvm) {
        free_jni_caches(((Jvm *)hook->ctx->jvm)->env);
    }
}

// Event 26 (0x1a): on_shutdown
static void bed_esp_on_shutdown(ToggleEvt *hook) {
    clear_beds_only();
    if (hook && hook->ctx && hook->ctx->jvm) {
        free_jni_caches(((Jvm *)hook->ctx->jvm)->env);
    }
}

extern "C" Module bed_esp_module_descriptor = {
    "Bed ESP",                                     // name (+0x00)
    "Highlights beds, beams, and bed defenses.",   // desc (+0x08)
    2,                                             // category = 2 (Visual) (+0x10)
    0,                                             // enabled = 0 (+0x14)
    {0, 0, 0},                                     // pad15 (+0x15)
    0x10,                                          // flags = 0x10 (has settings) (+0x18)
    0,                                             // bind (+0x1c)
    0,                                             // hold (+0x20)
    {0},                                           // pad21 (+0x21)
    {0},                                           // anim (+0x28)
    0.0f,                                          // height (+0x38)
    {0},                                           // pad3c (+0x3c)
    0,                                             // expanded (+0x40)
    {0},                                           // pad41 (+0x41)
    {                                              // h[27] (+0x48 .. +0x1f7)
        /* 0:  on_tick */         {(Handler)bed_esp_on_tick, (void *)10000},
        /* 1 */                   {nullptr, nullptr},
        /* 2 */                   {nullptr, nullptr},
        /* 3 */                   {nullptr, nullptr},
        /* 4 */                   {nullptr, nullptr},
        /* 5:  on_toggle */       {(Handler)bed_esp_on_toggle, nullptr},
        /* 6:  on_render_3d */    {(Handler)bed_esp_on_render_3d, (void *)10000},
        /* 7:  on_render_2d */    {(Handler)bed_esp_on_render_2d, (void *)10000},
        /* 8..19 */               {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
                                  {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
                                  {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
        /* 20: on_world_change */ {(Handler)bed_esp_on_world_change, nullptr},
        /* 21..25 */              {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr}, {nullptr, nullptr},
                                  {nullptr, nullptr},
        /* 26: on_shutdown */     {(Handler)bed_esp_on_shutdown, nullptr}
    },
    (void (*)(void *, void *))bed_esp_gui,         // gui_cb (+0x1f8)
    (void (*)(void *))bed_esp_register,            // register_settings (+0x200)
    nullptr                                        // aux (+0x208)
};
