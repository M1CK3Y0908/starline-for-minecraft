// ClickGUI IRC Tab: Full Insomnia-styled IRC chat, avatars, role badges, quote reply,
// @mention autocomplete, official Google Noto Color Emoji picker & inline rendering,
// and IRC notification sound settings (multi-select condition dropdown + volume slider).
#include "starline/engine.h"
#include "starline/gui_state.h"
#include "starline/insomnia_ui.h"
#include "starline/win32.h"
#include "../starline_irc.h"
#include "google_emoji_atlas.h"

struct GWinIrc { void *ig; double t; void *pad10; float w, h, scale; };
struct InEvIrc { int type; union { int key; float wheel; }; union { int y; unsigned char ch[4]; }; unsigned char down; };

FN(void, nvg_Save, (void *nvg));
FN(void, nvg_Restore, (void *nvg));
FN(void, nvg_GlobalAlpha, (void *nvg, float a));
FN(void, nvg_Translate, (void *nvg, float x, float y));
FN(void, nvg_Scissor, (void *nvg, float x, float y, float w, float h));
FN(void, nvg_IntersectScissor, (void *nvg, float x, float y, float w, float h));
FN(void, nvg_BeginPath, (void *nvg));
FN(void, nvg_ClosePath, (void *nvg));
FN(void, nvg_MoveTo, (void *nvg, float x, float y));
FN(void, nvg_LineTo, (void *nvg, float x, float y));
FN(void, nvg_Rect, (void *nvg, float x, float y, float w, float h));
FN(void, nvg_RoundedRect, (void *nvg, float x, float y, float w, float h, float r));
FN(void, nvg_Circle, (void *nvg, float x, float y, float r));
FN(void, nvg_FillColor, (void *nvg, InsCol *c));
FN(void, nvg_StrokeColor, (void *nvg, InsCol *c));
FN(void, nvg_StrokeWidth, (void *nvg, float w));
FN(void, nvg_Fill, (void *nvg));
FN(void, nvg_Stroke, (void *nvg));
FN(void, nvg_FontSize, (void *nvg, float size));
FN(void, nvg_TextAlign, (void *nvg, int align));
FN(void, set_draw_color, (void *window, unsigned col));
FN(float, nvg_text, (void *nvg, float x, float y, const char *s, const char *end));
FN(float, nvg_text_bounds, (void *nvg, float x, float y, const char *s, const char *end, float *bounds));
FN(float, draw_text, (void *window, InsRect r, unsigned align, unsigned font_slot, const char *text));
FN(InsPaint, nvg_image_pattern, (void *nvg, float ox, float oy, float ex, float ey, float angle, int image, float alpha));
FN(void, nvg_FillPaint, (void *nvg, InsPaint p));
FN(int, nvg_create_image_mem, (void *nvg, int flags, unsigned char *data, int ndata));
FN(bool, popup_is_open, (GuiState *gui));
FN(unsigned long long, libc_strlen, (const char *s));
FN(int, libc_snprintf, (char *buf, unsigned long long n, const char *fmt, ...));
FN(void *, libc_memcpy, (void *dst, const void *src, unsigned long long n));
FN(void, libc_free, (void *ptr));

// =========================================================================
// Persistent IRC UI State
// =========================================================================
#define IRC_UI_MAX_MSGS 80
#define IRC_UI_MAX_USERS 64
#define IRC_UI_MAX_AVATARS 64

struct IrcAvatarSlot {
    char username[36];
    int nvg_img;
    bool loaded;
    double last_try;
};

struct IrcUiState {
    // Message & user snapshots
    IrcChatMessage msgs[IRC_UI_MAX_MSGS];
    int msg_count;
    unsigned int last_rev;
    IrcOnlineUser users[IRC_UI_MAX_USERS];
    int user_count;

    // Scroll states (target + smooth visual)
    float chat_scroll;
    float chat_scroll_vis;
    float chat_scroll_max;
    bool  chat_stick_bottom;
    float user_scroll;
    float user_scroll_vis;
    float user_scroll_max;

    // Input composer & quote reply
    char input_buf[384];
    bool input_focused;
    char reply_user[36];
    char reply_preview[96];

    // Floating popups
    bool emoji_open;
    bool emoji_opened_this_frame;
    float emoji_anim;
    InsRect emoji_anchor;

    bool mention_open;
    bool mention_opened_this_frame;
    float mention_anim;
    InsRect mention_anchor;
    int mention_at_pos; // byte index of active '@' in input_buf, or -1 if opened by button

    bool sound_dd_open;
    bool sound_dd_opened_this_frame;
    float sound_dd_anim;
    InsRect sound_dd_anchor;

    // Settings widget states
    IrcSettings settings;
    bool settings_init;
    bool vol_dragging;
    float vol_vis;
    bool dur_dragging;
    float dur_vis;
    float cb_anim[4]; // sound_enabled, mute_when_gui_open, show_timestamps, popup_alerts

    // Google Noto Emoji NanoVG atlas handle
    int emoji_atlas_img;
    bool emoji_atlas_tried;

    // Per-username remote avatar NanoVG cache
    IrcAvatarSlot avatars[IRC_UI_MAX_AVATARS];
    int avatar_count;
};

static IrcUiState g_irc = {};

// =========================================================================
// String & UTF-8 Helpers
// =========================================================================
static bool irc_ieq(const char *a, const char *b) {
    if (!a || !b) return false;
    while (*a && *b) {
        char ca = (*a >= 'A' && *a <= 'Z') ? (char)(*a + 32) : *a;
        char cb = (*b >= 'A' && *b <= 'Z') ? (char)(*b + 32) : *b;
        if (ca != cb) return false;
        a++; b++;
    }
    return *a == 0 && *b == 0;
}

static bool irc_icontains(const char *hay, const char *needle) {
    if (!needle || !needle[0]) return true;
    if (!hay || !hay[0]) return false;
    unsigned long long nl = libc_strlen(needle);
    unsigned long long hl = libc_strlen(hay);
    if (nl > hl) return false;
    for (unsigned long long i = 0; i + nl <= hl; i++) {
        bool ok = true;
        for (unsigned long long j = 0; j < nl; j++) {
            char a = (hay[i + j] >= 'A' && hay[i + j] <= 'Z') ? (char)(hay[i + j] + 32) : hay[i + j];
            char b = (needle[j] >= 'A' && needle[j] <= 'Z') ? (char)(needle[j] + 32) : needle[j];
            if (a != b) { ok = false; break; }
        }
        if (ok) return true;
    }
    return false;
}

static void irc_copy_str(char *dst, unsigned long long cap, const char *src) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = 0; return; }
    unsigned long long i = 0;
    for (; src[i] && i + 1 < cap; i++) dst[i] = src[i];
    dst[i] = 0;
}

static bool irc_is_ident(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '-';
}

static int utf8_decode_one(const char *p, unsigned int *out_cp) {
    const unsigned char *u = (const unsigned char *)p;
    if (!u[0]) { *out_cp = 0; return 0; }
    if ((u[0] & 0x80u) == 0) {
        *out_cp = u[0];
        return 1;
    }
    if ((u[0] & 0xE0u) == 0xC0u && (u[1] & 0xC0u) == 0x80u) {
        *out_cp = ((unsigned int)(u[0] & 0x1Fu) << 6) | (u[1] & 0x3Fu);
        return 2;
    }
    if ((u[0] & 0xF0u) == 0xE0u && (u[1] & 0xC0u) == 0x80u && (u[2] & 0xC0u) == 0x80u) {
        *out_cp = ((unsigned int)(u[0] & 0x0Fu) << 12) | ((unsigned int)(u[1] & 0x3Fu) << 6) | (u[2] & 0x3Fu);
        return 3;
    }
    if ((u[0] & 0xF8u) == 0xF0u && (u[1] & 0xC0u) == 0x80u && (u[2] & 0xC0u) == 0x80u && (u[3] & 0xC0u) == 0x80u) {
        *out_cp = ((unsigned int)(u[0] & 0x07u) << 18) | ((unsigned int)(u[1] & 0x3Fu) << 12) |
                  ((unsigned int)(u[2] & 0x3Fu) << 6) | (u[3] & 0x3Fu);
        return 4;
    }
    *out_cp = u[0];
    return 1;
}

static void irc_input_append(const char *str) {
    if (!str || !str[0]) return;
    unsigned long long cur = libc_strlen(g_irc.input_buf);
    unsigned long long add = libc_strlen(str);
    if (cur + add >= sizeof(g_irc.input_buf) - 1) return;
    libc_memcpy(g_irc.input_buf + cur, str, add);
    g_irc.input_buf[cur + add] = 0;
}

static void irc_input_backspace() {
    unsigned long long len = libc_strlen(g_irc.input_buf);
    if (len == 0) return;
    // Skip UTF-8 continuation bytes (10xxxxxx) + leading byte so Chinese & 4-byte emojis delete cleanly
    unsigned long long i = len - 1;
    while (i > 0 && (((unsigned char)g_irc.input_buf[i] & 0xC0u) == 0x80u)) {
        i--;
    }
    g_irc.input_buf[i] = 0;
}

// Check if input currently ends with "@prefix" (no spaces after @) for live autocomplete
static int irc_detect_active_at(const char *buf) {
    unsigned long long len = libc_strlen(buf);
    if (len == 0) return -1;
    for (int i = (int)len - 1; i >= 0; i--) {
        char c = buf[i];
        if (c == '@') {
            if (i == 0 || buf[i - 1] == ' ') return i;
            return -1;
        }
        if (c == ' ' || c == '\t' || c == '\n') return -1;
    }
    return -1;
}

static void irc_insert_mention_user(const char *username) {
    if (!username || !username[0]) return;
    int at = irc_detect_active_at(g_irc.input_buf);
    if (at >= 0) {
        g_irc.input_buf[at] = 0;
    } else {
        unsigned long long len = libc_strlen(g_irc.input_buf);
        if (len > 0 && g_irc.input_buf[len - 1] != ' ') irc_input_append(" ");
    }
    irc_input_append("@");
    irc_input_append(username);
    irc_input_append(" ");
    g_irc.input_focused = true;
    g_irc.mention_open = false;
    g_irc.mention_at_pos = -1;
}

static void irc_send_current_input() {
    // Trim leading/trailing spaces
    const char *p = g_irc.input_buf;
    while (*p == ' ' || *p == '\t') p++;
    if (!*p) return;
    if (StarlineIrc_SendMessage(p, g_irc.reply_user, g_irc.reply_preview)) {
        g_irc.input_buf[0] = 0;
        g_irc.reply_user[0] = 0;
        g_irc.reply_preview[0] = 0;
        g_irc.mention_open = false;
        g_irc.emoji_open = false;
        g_irc.chat_stick_bottom = true;
    }
}

// =========================================================================
// Win32 Clipboard Paste (UTF-16 -> UTF-8 via dynamic user32/kernel32)
// =========================================================================
typedef BOOL (WINAPI *pfn_OpenClipboard)(void *);
typedef void *(WINAPI *pfn_GetClipboardData)(unsigned int);
typedef BOOL (WINAPI *pfn_CloseClipboard)(void);
typedef void *(WINAPI *pfn_GlobalLock)(void *);
typedef BOOL (WINAPI *pfn_GlobalUnlock)(void *);

static void irc_paste_clipboard() {
    HMODULE u32 = LoadLibraryA("user32.dll");
    HMODULE k32 = LoadLibraryA("kernel32.dll");
    if (!u32 || !k32) return;
    pfn_OpenClipboard pOpen = (pfn_OpenClipboard)GetProcAddress(u32, "OpenClipboard");
    pfn_GetClipboardData pGet = (pfn_GetClipboardData)GetProcAddress(u32, "GetClipboardData");
    pfn_CloseClipboard pClose = (pfn_CloseClipboard)GetProcAddress(u32, "CloseClipboard");
    pfn_GlobalLock pLock = (pfn_GlobalLock)GetProcAddress(k32, "GlobalLock");
    pfn_GlobalUnlock pUnlock = (pfn_GlobalUnlock)GetProcAddress(k32, "GlobalUnlock");
    if (!pOpen || !pGet || !pClose || !pLock || !pUnlock) return;

    if (!pOpen(0)) return;
    void *hMem = pGet(13u /* CF_UNICODETEXT */);
    if (hMem) {
        const wchar_t *ws = (const wchar_t *)pLock(hMem);
        if (ws) {
            char utf8[384] = {};
            int n = WideCharToMultiByte(65001 /* CP_UTF8 */, 0, ws, -1, utf8, (int)sizeof(utf8) - 1, 0, 0);
            if (n > 1) {
                // Strip CR/LF to single spaces
                for (int i = 0; utf8[i]; i++) {
                    if (utf8[i] == '\r' || utf8[i] == '\n') utf8[i] = ' ';
                }
                irc_input_append(utf8);
            }
            pUnlock(hMem);
        }
    }
    pClose();
}

// =========================================================================
// Official Google Noto Color Emoji Atlas Helpers
// =========================================================================
static int irc_get_emoji_atlas(void *nvg) {
    if (g_irc.emoji_atlas_img > 0) return g_irc.emoji_atlas_img;
    if (g_irc.emoji_atlas_tried || !nvg) return 0;
    g_irc.emoji_atlas_tried = true;
    g_irc.emoji_atlas_img = nvg_create_image_mem(nvg, 0, (unsigned char *)kGoogleEmojiAtlasPng, (int)kGoogleEmojiAtlasPngSize);
    return g_irc.emoji_atlas_img;
}

static int irc_find_emoji(unsigned int cp) {
    for (int i = 0; i < GOOGLE_EMOJI_COUNT; i++) {
        if (kGoogleEmojis[i].cp == cp) return i;
    }
    return -1;
}

static void irc_draw_emoji(void *nvg, int idx, float x, float y, float sz, float alpha) {
    if (idx < 0 || idx >= GOOGLE_EMOJI_COUNT) return;
    int atlas = irc_get_emoji_atlas(nvg);
    if (atlas <= 0) return;
    const GoogleEmojiDef &e = kGoogleEmojis[idx];
    float scale = sz / (float)GOOGLE_EMOJI_CELL;
    float ox = x - (float)(e.col * GOOGLE_EMOJI_CELL) * scale;
    float oy = y - (float)(e.row * GOOGLE_EMOJI_CELL) * scale;
    InsPaint p = nvg_image_pattern(nvg, ox, oy, (float)GOOGLE_EMOJI_ATLAS_W * scale, (float)GOOGLE_EMOJI_ATLAS_H * scale, 0.0f, atlas, alpha);
    nvg_BeginPath(nvg);
    nvg_Rect(nvg, x, y, sz, sz);
    nvg_FillPaint(nvg, p);
    nvg_Fill(nvg);
}

// =========================================================================
// User Circular Avatar Renderer (Local Uploaded Avatar + Lazy Remote Cache)
// =========================================================================
static int irc_get_user_avatar_nvg(void *nvg, double now, const char *username, const char *ign, bool is_self) {
    if (!username || !username[0]) return 0;
    const char *my_name = Starline_GetSessionUsername();
    if (is_self || (my_name && my_name[0] && irc_ieq(username, my_name))) {
        return ins_get_avatar_image(nvg, now);
    }

    int idx = -1;
    for (int i = 0; i < g_irc.avatar_count; i++) {
        if (irc_ieq(g_irc.avatars[i].username, username)) { idx = i; break; }
    }
    if (idx == -1) {
        if (g_irc.avatar_count >= IRC_UI_MAX_AVATARS) return 0;
        idx = g_irc.avatar_count++;
        irc_copy_str(g_irc.avatars[idx].username, sizeof(g_irc.avatars[idx].username), username);
        g_irc.avatars[idx].nvg_img = 0;
        g_irc.avatars[idx].loaded = false;
        g_irc.avatars[idx].last_try = 0.0;
        StarlineIrc_RequestUserAvatar(username, ign);
    }

    IrcAvatarSlot &slot = g_irc.avatars[idx];
    if (slot.loaded) return slot.nvg_img;
    if (now - slot.last_try < 0.6) return 0;
    slot.last_try = now;

    unsigned char *png = 0;
    int png_len = 0;
    if (StarlineIrc_CopyUserAvatarPng(username, &png, &png_len) && png && png_len > 0) {
        int img = nvg_create_image_mem(nvg, 0, png, png_len);
        libc_free(png);
        if (img > 0) {
            slot.nvg_img = img;
            slot.loaded = true;
            return img;
        }
    }
    return 0;
}

static inline InsCol irc_admin_col() { return ins_col(242, 92, 98, 255); }
static inline InsCol irc_user_col()  { return ins_col(180, 180, 208, 255); } // #B4B4D0FF
static inline InsCol irc_name_col(bool is_admin) {
    return is_admin ? irc_admin_col() : irc_user_col();
}
static inline InsCol irc_name_col_hov(bool is_admin) {
    return is_admin ? ins_col(255, 118, 124, 255) : ins_col(206, 206, 234, 255);
}

static void irc_draw_avatar_circle(void *window, double now, float x, float y, float sz,
                                   const char *username, const char *ign, bool is_admin, bool is_self, InsCol accent) {
    (void)accent;
    void *nvg = ((GWinIrc *)window)->ig;
    float r = sz * 0.5f;
    float cx = x + r;
    float cy = y + r;

    int img = irc_get_user_avatar_nvg(nvg, now, username, ign, is_self);
    if (img > 0) {
        nvg_BeginPath(nvg);
        nvg_Circle(nvg, cx, cy, r);
        InsPaint ip = nvg_image_pattern(nvg, x, y, sz, sz, 0.0f, img, 1.0f);
        nvg_FillPaint(nvg, ip);
        nvg_Fill(nvg);
    } else {
        InsCol bg = is_admin ? ins_col(44, 20, 24, 255) : ins_col(26, 26, 34, 255);
        nvg_BeginPath(nvg);
        nvg_Circle(nvg, cx, cy, r);
        nvg_FillColor(nvg, &bg);
        nvg_Fill(nvg);

        char ch = (username && username[0]) ? username[0] : '?';
        if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
        char init_s[2] = {ch, 0};
        nvg_FontSize(nvg, sz * 0.54f);
        InsCol fg = irc_name_col(is_admin);
        nvg_FillColor(nvg, &fg);
        draw_text(window, InsRect{x, y - 0.5f, sz, sz}, 1, 1, init_s);
    }

    InsCol ring = is_admin ? ins_col(242, 92, 98, 220) : ins_col(180, 180, 208, 200);
    nvg_BeginPath(nvg);
    nvg_Circle(nvg, cx, cy, r);
    nvg_StrokeColor(nvg, &ring);
    nvg_StrokeWidth(nvg, 1.0f);
    nvg_Stroke(nvg);
}

// =========================================================================
// Rich Wrapped Text Engine (Inline Google Noto Emoji + @mention Highlight)
// Supports both left-aligned and pixel-exact right-aligned multi-line wrapping.
// =========================================================================
static float irc_layout_rich_pass(void *window, const char *text, float x0, float y0, float max_w,
                                  float font_sz, float line_h, InsCol base_col, InsCol accent,
                                  bool do_draw, const char *my_name, bool align_right,
                                  float *line_widths, int max_lines) {
    if (!text || !text[0]) return line_h;
    void *nvg = ((GWinIrc *)window)->ig;
    nvg_FontSize(nvg, font_sz);
    set_draw_color(window, 0);
    nvg_TextAlign(nvg, 1 | 16); // NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE

    const float emoji_sz = font_sz + 1.5f;
    float cx = 0.0f;
    float vis_w = 0.0f;
    float cy = 0.0f;
    int line_idx = 0;
    const char *p = text;

    auto line_start_x = [&]() -> float {
        if (!align_right || !line_widths || line_idx >= max_lines) return x0;
        float lw = line_widths[line_idx];
        return x0 + ins_maxf(0.0f, max_w - lw);
    };
    auto finish_line = [&]() {
        if (!do_draw && line_widths && line_idx < max_lines) {
            line_widths[line_idx] = vis_w;
        }
        cx = 0.0f;
        vis_w = 0.0f;
        cy += line_h;
        line_idx++;
    };

    while (*p) {
        // 1. Check newline
        if (*p == '\n') {
            finish_line();
            p++;
            continue;
        }

        // 2. Check @mention token
        if (*p == '@' && irc_is_ident(p[1])) {
            const char *end = p + 1;
            while (*end && irc_is_ident(*end)) end++;
            set_draw_color(window, 1);
            float tw = nvg_text_bounds(nvg, 0.0f, 0.0f, p, end, 0);
            if (cx > 0.0f && cx + tw > max_w) {
                finish_line();
            }
            if (do_draw) {
                float lx = line_start_x();
                bool is_me = false;
                if (my_name && my_name[0]) {
                    unsigned long long ml = libc_strlen(my_name);
                    if ((unsigned long long)(end - (p + 1)) == ml) {
                        is_me = true;
                        for (unsigned long long k = 0; k < ml; k++) {
                            char ca = (p[1 + k] >= 'A' && p[1 + k] <= 'Z') ? (char)(p[1 + k] + 32) : p[1 + k];
                            char cb = (my_name[k] >= 'A' && my_name[k] <= 'Z') ? (char)(my_name[k] + 32) : my_name[k];
                            if (ca != cb) { is_me = false; break; }
                        }
                    }
                }
                if (is_me) {
                    ins_fill_rect(nvg, lx + cx - 2.0f, y0 + cy + 1.0f, tw + 4.0f, line_h - 2.0f,
                                  InsCol{accent.r, accent.g, accent.b, 0.20f}, 2.5f);
                }
                nvg_FillColor(nvg, &accent);
                nvg_text(nvg, lx + cx, y0 + cy + line_h * 0.5f, p, end);
            }
            set_draw_color(window, 0);
            cx += tw;
            vis_w = cx;
            p = end;
            continue;
        }

        // 3. Decode UTF-8 codepoint & check official Google Noto Emoji
        unsigned int cp = 0;
        int nbytes = utf8_decode_one(p, &cp);
        if (nbytes <= 0) break;

        int eidx = irc_find_emoji(cp);
        if (eidx >= 0) {
            const char *next = p + nbytes;
            // Swallow optional U+FE0F variation selector (e.g. 鉂わ笍 鈿旓笍 馃洀锔?
            unsigned int next_cp = 0;
            int nb2 = utf8_decode_one(next, &next_cp);
            if (next_cp == 0xFE0Fu && nb2 > 0) next += nb2;

            float adv = emoji_sz + 1.5f;
            if (cx > 0.0f && cx + adv > max_w) {
                finish_line();
            }
            if (do_draw) {
                float lx = line_start_x();
                float ey = y0 + cy + (line_h - emoji_sz) * 0.5f;
                irc_draw_emoji(nvg, eidx, lx + cx + 0.5f, ey, emoji_sz, 1.0f);
            }
            cx += adv;
            vis_w = cx;
            p = next;
            continue;
        }

        // 4. Plain ASCII word chunk (wrap cleanly on spaces) or single CJK glyph
        const char *seg_end = p + nbytes;
        if (nbytes == 1 && *p != ' ') {
            while (*seg_end && ((unsigned char)*seg_end < 0x80u) &&
                   *seg_end != ' ' && *seg_end != '\n' && *seg_end != '@') {
                seg_end++;
            }
        }
        float tw = nvg_text_bounds(nvg, 0.0f, 0.0f, p, seg_end, 0);
        if (cx > 0.0f && cx + tw > max_w) {
            // If an individual ASCII token is longer than max_w, break char-by-char
            if (tw > max_w && nbytes == 1 && (seg_end - p) > 1) {
                seg_end = p + 1;
                tw = nvg_text_bounds(nvg, 0.0f, 0.0f, p, seg_end, 0);
            }
            if (cx + tw > max_w) {
                finish_line();
                if (*p == ' ') { p = seg_end; continue; }
            }
        }
        if (do_draw) {
            float lx = line_start_x();
            nvg_FillColor(nvg, &base_col);
            nvg_text(nvg, lx + cx, y0 + cy + line_h * 0.5f, p, seg_end);
        }
        cx += tw;
        if (!(nbytes == 1 && *p == ' ')) vis_w = cx;
        p = seg_end;
    }

    if (!do_draw && line_widths && line_idx < max_lines) {
        line_widths[line_idx] = vis_w;
    }
    return (float)(line_idx + 1) * line_h;
}

static float irc_layout_rich_text(void *window, const char *text, float x0, float y0, float max_w,
                                  float font_sz, float line_h, InsCol base_col, InsCol accent,
                                  bool do_draw, const char *my_name, bool align_right = false) {
    if (do_draw && align_right) {
        float line_widths[64] = {};
        irc_layout_rich_pass(window, text, x0, y0, max_w, font_sz, line_h, base_col, accent,
                             false, my_name, false, line_widths, 64);
        return irc_layout_rich_pass(window, text, x0, y0, max_w, font_sz, line_h, base_col, accent,
                                    true, my_name, true, line_widths, 64);
    }
    return irc_layout_rich_pass(window, text, x0, y0, max_w, font_sz, line_h, base_col, accent,
                                do_draw, my_name, false, 0, 0);
}

// Single-line rich draw (used for input field & quote preview) 鈥?returns rendered width
static float irc_draw_rich_inline(void *window, const char *text, float x, float y, float h,
                                  float font_sz, InsCol col, InsCol accent, bool do_draw) {
    if (!text || !text[0]) return 0.0f;
    void *nvg = ((GWinIrc *)window)->ig;
    nvg_FontSize(nvg, font_sz);
    set_draw_color(window, 0);
    nvg_TextAlign(nvg, 1 | 16);

    const float emoji_sz = font_sz + 1.5f;
    float cx = 0.0f;
    const char *p = text;
    while (*p) {
        if (*p == '@' && irc_is_ident(p[1])) {
            const char *end = p + 1;
            while (*end && irc_is_ident(*end)) end++;
            float tw = nvg_text_bounds(nvg, 0.0f, 0.0f, p, end, 0);
            if (do_draw) {
                nvg_FillColor(nvg, &accent);
                nvg_text(nvg, x + cx, y + h * 0.5f, p, end);
            }
            cx += tw;
            p = end;
            continue;
        }
        unsigned int cp = 0;
        int nb = utf8_decode_one(p, &cp);
        if (nb <= 0) break;
        int eidx = irc_find_emoji(cp);
        if (eidx >= 0) {
            const char *next = p + nb;
            unsigned int cp2 = 0;
            int nb2 = utf8_decode_one(next, &cp2);
            if (cp2 == 0xFE0Fu && nb2 > 0) next += nb2;
            if (do_draw) {
                irc_draw_emoji(nvg, eidx, x + cx + 0.5f, y + (h - emoji_sz) * 0.5f, emoji_sz, 1.0f);
            }
            cx += emoji_sz + 1.5f;
            p = next;
            continue;
        }
        const char *seg_end = p + nb;
        while (*seg_end) {
            if (*seg_end == '@' && irc_is_ident(seg_end[1])) break;
            unsigned int tcp = 0;
            int tnb = utf8_decode_one(seg_end, &tcp);
            if (tnb <= 0 || irc_find_emoji(tcp) >= 0) break;
            seg_end += tnb;
        }
        float tw = nvg_text_bounds(nvg, 0.0f, 0.0f, p, seg_end, 0);
        if (do_draw) {
            nvg_FillColor(nvg, &col);
            nvg_text(nvg, x + cx, y + h * 0.5f, p, seg_end);
        }
        cx += tw;
        p = seg_end;
    }
    return cx;
}

// Public rich text helpers shared with HUD Notifications (supports official Google Noto Emoji + @mentions)
extern "C" float ins_irc_measure_rich_line(void *window, const char *text, float font_sz) {
    InsCol dummy = ins_pal::text();
    return irc_draw_rich_inline(window, text, 0.0f, 0.0f, font_sz + 4.0f, font_sz, dummy, dummy, false);
}

extern "C" float ins_irc_layout_rich_text(void *window, const char *text, float x0, float y0, float max_w,
                                          float font_sz, float line_h, InsCol base_col, InsCol accent, bool do_draw) {
    const char *my_name = Starline_GetSessionUsername();
    return irc_layout_rich_text(window, text, x0, y0, max_w, font_sz, line_h, base_col, accent, do_draw, my_name);
}

// =========================================================================
// Notification Sound Multi-Select Labels
// =========================================================================
struct SoundCondDef {
    unsigned int bit;
    const char *label;
    const char *short_label;
};

static const SoundCondDef kSoundConds[5] = {
    { IRC_SND_ALL_MSG,    "all messages",   "all" },
    { IRC_SND_MENTION_ME, "@mentions",      "@me" },
    { IRC_SND_REPLY_ME,   "replies to me",  "reply" },
    { IRC_SND_ADMIN,      "admin messages", "admin" },
    { IRC_SND_EMOJI,      "with emoji",     "emoji" }
};

static void format_sound_mask_summary(unsigned int mask, char *out, unsigned long long cap) {
    int count = 0;
    for (int i = 0; i < 5; i++) {
        if (mask & kSoundConds[i].bit) count++;
    }
    if (count == 0) {
        irc_copy_str(out, cap, "none");
        return;
    }
    if (count == 5) {
        irc_copy_str(out, cap, "all triggers (5)");
        return;
    }
    out[0] = 0;
    int added = 0;
    for (int i = 0; i < 5; i++) {
        if (!(mask & kSoundConds[i].bit)) continue;
        unsigned long long cur = libc_strlen(out);
        if (added > 0 && cur + 2 < cap) {
            out[cur++] = ','; out[cur++] = ' '; out[cur] = 0;
        }
        if (added == 2 && count > 2) {
            libc_snprintf(out + cur, cap - cur, "+%d", count - 2);
            break;
        }
        const char *sl = kSoundConds[i].short_label;
        unsigned long long slen = libc_strlen(sl);
        if (cur + slen < cap - 1) {
            libc_memcpy(out + cur, sl, slen);
            out[cur + slen] = 0;
        }
        added++;
    }
}

// =========================================================================
// Public IRC UI Hooks (Popup state, Cleanup, Keyboard Input)
// =========================================================================
extern "C" bool ins_irc_any_popup_open() {
    return g_irc.emoji_open || g_irc.mention_open || g_irc.sound_dd_open;
}

extern "C" void ins_irc_close_popups() {
    g_irc.emoji_open = false;
    g_irc.mention_open = false;
    g_irc.sound_dd_open = false;
    g_irc.emoji_anim = 0.0f;
    g_irc.mention_anim = 0.0f;
    g_irc.sound_dd_anim = 0.0f;
}

extern "C" void ins_irc_on_gui_close() {
    ins_irc_close_popups();
    g_irc.input_focused = false;
    g_irc.vol_dragging = false;
    g_irc.dur_dragging = false;
}

extern "C" bool ins_irc_handle_input(GuiState *gui, void *in_ev) {
    if (!gui || !in_ev) return false;
    if (!ins_is_irc_tab(gui)) return false;

    InEvIrc *in = (InEvIrc *)in_ev;
    int k = in->key;

    // Escape closes IRC sub-popups first, then clears reply banner, then unfocuses input
    if (k == 0x57) {
        if (ins_irc_any_popup_open()) {
            ins_irc_close_popups();
            return true;
        }
        if (g_irc.reply_user[0]) {
            g_irc.reply_user[0] = 0;
            g_irc.reply_preview[0] = 0;
            return true;
        }
        if (g_irc.input_focused) {
            g_irc.input_focused = false;
            return true;
        }
        return false;
    }

    if (!g_irc.input_focused) return false;

    // Enter sends message
    if (k == 0x55) {
        irc_send_current_input();
        return true;
    }

    // Backspace deletes whole UTF-8 char / 4-byte emoji
    if (k == 0x53) {
        irc_input_backspace();
        int at = irc_detect_active_at(g_irc.input_buf);
        if (at >= 0) {
            g_irc.mention_at_pos = at;
            g_irc.mention_open = true;
        } else if (g_irc.mention_at_pos >= 0) {
            g_irc.mention_open = false;
            g_irc.mention_at_pos = -1;
        }
        return true;
    }

    // Ctrl+V paste (client key 'V' = 0x2F while ctrl held, or WM_CHAR 0x16)
    if ((gui->numeric_drag_enabled && k == 0x2F) || in->ch[0] == 0x16) {
        irc_paste_clipboard();
        return true;
    }

    // Printable UTF-8 bytes from WM_CHAR (supports Chinese IME, ASCII, emojis)
    if (in->ch[0] != 0) {
        unsigned char c0 = in->ch[0];
        if (c0 >= 0x20u) {
            char tmp[5] = {};
            int n = 0;
            for (int i = 0; i < 4 && in->ch[i]; i++) tmp[n++] = (char)in->ch[i];
            tmp[n] = 0;
            irc_input_append(tmp);

            int at = irc_detect_active_at(g_irc.input_buf);
            if (at >= 0) {
                g_irc.mention_at_pos = at;
                if (!g_irc.mention_open) {
                    g_irc.mention_open = true;
                    g_irc.mention_anim = 0.0f;
                }
            } else if (g_irc.mention_at_pos >= 0) {
                g_irc.mention_open = false;
                g_irc.mention_at_pos = -1;
            }
        }
        return true;
    }

    // Consume all other non-mouse keys while IRC text box is focused so game doesn't react
    return true;
}

// =========================================================================
// Helper: Compact Insomnia Checkbox Row inside IRC Settings
// =========================================================================
static bool irc_settings_checkbox(GuiState *gui, void *window, InsRect r, const char *label,
                                  unsigned char *val, float *anim, float dt, InsCol accent) {
    void *nvg = ((GWinIrc *)window)->ig;
    bool allow = !popup_is_open(gui) && !ins_combo_is_blocking();
    bool hov = allow && ins_pt_in(gui->mouse_scene.x, gui->mouse_scene.y, r);
    bool clicked = false;
    if (hov && gui->click_capture == 1 && gui->click_consumed == 0) {
        gui->click_consumed = 1;
        *val = *val ? 0 : 1;
        clicked = true;
    }
    float target = *val ? 1.0f : 0.0f;
    *anim = ins_ease_dt(*anim, target, dt, 18.0f);
    float by = r.y + ins_floorf((r.h - 14.0f) * 0.5f);
    ins_checkbox_box_anim(nvg, r.x, by, *anim, hov, accent);

    nvg_FontSize(nvg, 12.0f);
    InsCol tc = *val ? ins_pal::text_active() : (hov ? ins_col(226, 226, 232, 255) : ins_pal::text());
    nvg_FillColor(nvg, &tc);
    draw_text(window, InsRect{r.x + 20.0f, r.y, ins_maxf(10.0f, r.w - 20.0f), r.h}, 0, *val ? 1 : 0, label);
    return clicked;
}

static inline bool irc_fresh_click(const GuiState *gui) {
    return gui->click_capture == 1 && gui->click_consumed == 0;
}

// =========================================================================
// Main IRC Tab Page Renderer (kind == 6)
// =========================================================================
extern "C" void ins_draw_irc_page(GuiState *gui, void *window, float dt) {
    if (dt < 0.001f || dt > 0.2f) dt = 0.016f;
    GWinIrc *win = (GWinIrc *)window;
    void *nvg = win->ig;
    InsCol accent = ins_accent(gui);

    if (!g_irc.settings_init) {
        StarlineIrc_GetSettings(&g_irc.settings);
        g_irc.vol_vis = g_irc.settings.sound_volume;
        g_irc.dur_vis = ins_clampf((g_irc.settings.popup_duration - 2.0f) / 13.0f, 0.0f, 1.0f);
        g_irc.cb_anim[0] = g_irc.settings.sound_enabled ? 1.0f : 0.0f;
        g_irc.cb_anim[1] = g_irc.settings.mute_when_gui_open ? 1.0f : 0.0f;
        g_irc.cb_anim[2] = g_irc.settings.show_timestamps ? 1.0f : 0.0f;
        g_irc.cb_anim[3] = g_irc.settings.popup_alerts ? 1.0f : 0.0f;
        g_irc.chat_stick_bottom = true;
        g_irc.mention_at_pos = -1;
        g_irc.settings_init = true;
    }

    // Refresh messages & online users snapshot
    unsigned int rev = StarlineIrc_GetMsgRevision();
    bool had_new_msgs = (rev != g_irc.last_rev);
    if (had_new_msgs) {
        g_irc.last_rev = rev;
        g_irc.msg_count = StarlineIrc_CopyMessages(g_irc.msgs, IRC_UI_MAX_MSGS);
        if (g_irc.chat_scroll >= g_irc.chat_scroll_max - 26.0f) {
            g_irc.chat_stick_bottom = true;
        }
    }
    g_irc.user_count = StarlineIrc_CopyOnlineUsers(g_irc.users, IRC_UI_MAX_USERS);
    bool connected = StarlineIrc_IsConnected();
    const char *my_name = Starline_GetSessionUsername();

    // 2-column Insomnia layout: Left 65% = IRC Chat, Right 35% = Online Users + IRC Settings
    const float pad_x = 14.0f;
    const float col_gap = 10.0f;
    const float top_y = g_ins.win_y + INS_HEADER_H;
    const float bot_y = g_ins.win_y + g_ins.win_h - 14.0f;
    const float box_h = bot_y - top_y;
    const float inner_w = g_ins.win_w - pad_x * 2.0f - col_gap;
    const float right_w = ins_clampf(ins_floorf(inner_w * 0.345f), 166.0f, 214.0f);
    const float left_w = inner_w - right_w;
    const float lx = g_ins.win_x + pad_x;
    const float rx = lx + left_w + col_gap;

    float mx = gui->mouse_scene.x;
    float my = gui->mouse_scene.y;
    bool allow_hit = !popup_is_open(gui) && !ins_combo_is_blocking();

    // =========================================================================
    // LEFT GROUPBOX: irc chat
    // =========================================================================
    ins_groupbox_frame(window, "irc chat", lx, top_y, left_w, box_h);

    const float chat_pad = 8.0f;
    const float cx_in = lx + chat_pad;
    const float cw_in = left_w - chat_pad * 2.0f;
    const float composer_h = 24.0f;
    const bool has_reply = (g_irc.reply_user[0] != 0);
    const float reply_bar_h = has_reply ? 21.0f : 0.0f;
    const float feed_y = top_y + 30.0f;
    const float feed_h = ins_maxf(60.0f, box_h - 30.0f - composer_h - reply_bar_h - (has_reply ? 16.0f : 12.0f));
    InsRect feed_rect = {cx_in, feed_y, cw_in, feed_h};

    // Consume mouse wheel for whichever IRC list is hovered
    float wheel = ins_consume_wheel();
    const float settings_box_h = 236.0f;
    const float online_box_h = ins_maxf(68.0f, box_h - settings_box_h - 10.0f);
    InsRect online_list_rect = {rx + 4.0f, top_y + 28.0f, right_w - 8.0f, online_box_h - 32.0f};
    if (wheel != 0.0f) {
        if (ins_pt_in(mx, my, feed_rect)) {
            g_irc.chat_scroll = ins_clampf(g_irc.chat_scroll + wheel, 0.0f, g_irc.chat_scroll_max);
            g_irc.chat_stick_bottom = (g_irc.chat_scroll >= g_irc.chat_scroll_max - 8.0f);
        } else if (ins_pt_in(mx, my, online_list_rect)) {
            g_irc.user_scroll = ins_clampf(g_irc.user_scroll + wheel, 0.0f, g_irc.user_scroll_max);
        }
    }

    // Dark recessed well for message feed
    ins_fill_rect(nvg, feed_rect.x, feed_rect.y, feed_rect.w, feed_rect.h, ins_col(10, 10, 12, 255), 2.0f);
    ins_stroke_rect(nvg, feed_rect.x, feed_rect.y, feed_rect.w, feed_rect.h, ins_col(26, 26, 30, 255), 1.0f, 2.0f);

    // Measure every message row height first so total scroll height is exact
    float row_heights[IRC_UI_MAX_MSGS];
    float total_feed_h = 8.0f;
    const float row_w = cw_in - 20.0f;
    const float av_sz = 24.0f;
    const float av_gap = 8.0f;
    const float body_w = ins_maxf(60.0f, row_w - av_sz - av_gap - 24.0f);
    const float row_gap = 8.0f;

    for (int i = 0; i < g_irc.msg_count; i++) {
        const IrcChatMessage &m = g_irc.msgs[i];
        float h = 16.0f; // username line
        if (m.reply_user[0]) h += 16.0f; // optional quote line
        float bh = irc_layout_rich_text(window, m.body, 0.0f, 0.0f, body_w, 12.0f, 16.0f, ins_pal::text(), accent, false, my_name, false);
        h += bh + 2.0f;
        if (h < av_sz + 2.0f) h = av_sz + 2.0f;
        row_heights[i] = h;
        total_feed_h += h + row_gap;
    }

    g_irc.chat_scroll_max = ins_maxf(0.0f, total_feed_h - feed_h);
    if (g_irc.chat_stick_bottom) {
        g_irc.chat_scroll = g_irc.chat_scroll_max;
    }
    g_irc.chat_scroll = ins_clampf(g_irc.chat_scroll, 0.0f, g_irc.chat_scroll_max);
    g_irc.chat_scroll_vis = ins_ease_dt(g_irc.chat_scroll_vis, g_irc.chat_scroll, dt, 16.0f);
    float fscroll = g_irc.chat_scroll_vis;

    bool in_feed = allow_hit && ins_pt_in(mx, my, feed_rect);

    nvg_Save(nvg);
    nvg_IntersectScissor(nvg, feed_rect.x + 1.0f, feed_rect.y + 1.0f, feed_rect.w - 2.0f, feed_rect.h - 2.0f);

    if (g_irc.msg_count == 0) {
        nvg_FontSize(nvg, 12.0f);
        InsCol dc = ins_pal::text_dim();
        nvg_FillColor(nvg, &dc);
        draw_text(window, feed_rect, 1, 0,
                  connected ? "no messages yet, type below to chat..."
                            : "connecting to starline irc...");
    }

    float cur_y = feed_rect.y + 7.0f - fscroll;
    for (int i = 0; i < g_irc.msg_count; i++) {
        const IrcChatMessage &m = g_irc.msgs[i];
        float rh = row_heights[i];
        if (cur_y + rh >= feed_rect.y - 4.0f && cur_y <= feed_rect.y + feed_rect.h + 4.0f) {
            InsRect row = {feed_rect.x + 8.0f, ins_floorf(cur_y), row_w, rh};
            bool row_hov = in_feed && ins_pt_in(mx, my, row);
            bool is_self = (m.is_self != 0) || (my_name && my_name[0] && irc_ieq(m.username, my_name));
            bool is_adm  = (m.is_admin != 0);

            // Circular Avatar: right side for self, left side for others (click to @mention)
            float av_x = is_self ? (row.x + row.w - av_sz) : row.x;
            float av_y = row.y + 1.0f;
            irc_draw_avatar_circle(window, win->t, av_x, av_y, av_sz, m.username, m.ign, is_adm, is_self, accent);
            if (in_feed && irc_fresh_click(gui) && ins_pt_in(mx, my, InsRect{av_x, av_y, av_sz, av_sz})) {
                gui->click_consumed = 1;
                irc_insert_mention_user(m.username);
            }

            float col_left  = row.x + av_sz + av_gap;
            float col_right = row.x + row.w - av_sz - av_gap;
            float col_x     = is_self ? (col_right - body_w) : col_left;
            float hy        = row.y;

            // Username (no role badge pill; admin = red, everyone else = #B4B4D0FF)
            nvg_FontSize(nvg, 12.0f);
            set_draw_color(window, 1);
            float unw = nvg_text_bounds(nvg, 0.0f, 0.0f, m.username, 0, 0);
            float un_max = body_w - (row_hov ? 44.0f : 0.0f);
            if (un_max < 36.0f) un_max = 36.0f;
            float un_w = ins_minf(unw + 1.0f, un_max);
            InsCol unc = irc_name_col(is_adm);
            nvg_FillColor(nvg, &unc);

            InsRect un_r;
            if (is_self) {
                un_r = InsRect{col_right - un_w, hy, un_w, 15.0f};
                draw_text(window, un_r, 2, 1, m.username);
            } else {
                un_r = InsRect{col_left, hy, un_w, 15.0f};
                draw_text(window, un_r, 0, 1, m.username);
            }
            if (in_feed && irc_fresh_click(gui) && ins_pt_in(mx, my, un_r)) {
                gui->click_consumed = 1;
                irc_insert_mention_user(m.username);
            }

            // Optional dim timestamp beside username
            if (g_irc.settings.show_timestamps && m.timestamp[0]) {
                nvg_FontSize(nvg, 10.0f);
                set_draw_color(window, 0);
                float tsw = nvg_text_bounds(nvg, 0.0f, 0.0f, m.timestamp, 0, 0) + 2.0f;
                InsCol tc = ins_pal::text_dim();
                nvg_FillColor(nvg, &tc);
                if (is_self) {
                    float tsx = un_r.x - tsw - 5.0f;
                    float min_x = row.x + (row_hov ? 60.0f : 2.0f);
                    if (tsx >= min_x) {
                        draw_text(window, InsRect{tsx, hy + 0.5f, tsw, 14.0f}, 2, 0, m.timestamp);
                    }
                } else {
                    float tsx = un_r.x + un_r.w + 5.0f;
                    float max_x = row.x + row.w - (row_hov ? 60.0f : 2.0f);
                    if (tsx + tsw <= max_x) {
                        draw_text(window, InsRect{tsx, hy + 0.5f, tsw, 14.0f}, 0, 0, m.timestamp);
                    }
                }
            }

            // Hover Quick Actions: [reply] and [@] on opposite side from avatar/name
            if (row_hov) {
                InsRect rp_btn, at_btn;
                if (is_self) {
                    rp_btn = InsRect{row.x, hy, 35.0f, 15.0f};
                    at_btn = InsRect{row.x + 38.0f, hy, 18.0f, 15.0f};
                } else {
                    at_btn = InsRect{row.x + row.w - 18.0f, hy, 18.0f, 15.0f};
                    rp_btn = InsRect{at_btn.x - 38.0f, hy, 35.0f, 15.0f};
                }

                bool at_hov = ins_pt_in(mx, my, at_btn);
                bool rp_hov = ins_pt_in(mx, my, rp_btn);

                ins_fill_rect(nvg, rp_btn.x, rp_btn.y, rp_btn.w, rp_btn.h, rp_hov ? ins_col(40, 40, 48, 255) : ins_col(22, 22, 28, 220), 2.0f);
                ins_stroke_rect(nvg, rp_btn.x, rp_btn.y, rp_btn.w, rp_btn.h, rp_hov ? accent : ins_col(46, 46, 54, 220), 1.0f, 2.0f);
                nvg_FontSize(nvg, 10.0f);
                InsCol rptc = rp_hov ? ins_pal::text_active() : ins_pal::text();
                nvg_FillColor(nvg, &rptc);
                draw_text(window, rp_btn, 1, 0, "reply");

                ins_fill_rect(nvg, at_btn.x, at_btn.y, at_btn.w, at_btn.h, at_hov ? ins_col(40, 40, 48, 255) : ins_col(22, 22, 28, 220), 2.0f);
                ins_stroke_rect(nvg, at_btn.x, at_btn.y, at_btn.w, at_btn.h, at_hov ? accent : ins_col(46, 46, 54, 220), 1.0f, 2.0f);
                InsCol attc = at_hov ? accent : ins_pal::text();
                nvg_FillColor(nvg, &attc);
                draw_text(window, at_btn, 1, 1, "@");

                if (irc_fresh_click(gui) && rp_hov) {
                    gui->click_consumed = 1;
                    irc_copy_str(g_irc.reply_user, sizeof(g_irc.reply_user), m.username);
                    irc_copy_str(g_irc.reply_preview, sizeof(g_irc.reply_preview), m.body);
                    g_irc.input_focused = true;
                } else if (irc_fresh_click(gui) && at_hov) {
                    gui->click_consumed = 1;
                    irc_insert_mention_user(m.username);
                }
            }

            float y_body = row.y + 16.0f;

            // Optional minimal inline quote line (no heavy box, aligned to message side)
            if (m.reply_user[0]) {
                char qprefix[64];
                libc_snprintf(qprefix, sizeof(qprefix), "reply @%s: ", m.reply_user);
                nvg_FontSize(nvg, 10.5f);
                set_draw_color(window, 0);
                float qpw = nvg_text_bounds(nvg, 0.0f, 0.0f, qprefix, 0, 0);
                float qmw = irc_draw_rich_inline(window, m.reply_preview, 0.0f, 0.0f, 14.0f, 10.5f, ins_pal::text_dim(), accent, false);
                float qtot = ins_minf(qpw + qmw, body_w - 6.0f);
                InsCol qc = ins_scale_col(accent, 0.9f, 0.9f);

                if (is_self) {
                    float qx = col_right - qtot - 5.0f;
                    ins_fill_rect(nvg, col_right - 1.5f, y_body + 2.0f, 1.5f, 10.0f, ins_scale_col(accent, 0.85f, 0.85f), 0.75f);
                    nvg_Save(nvg);
                    nvg_IntersectScissor(nvg, col_x, y_body, body_w - 4.0f, 14.0f);
                    nvg_FillColor(nvg, &qc);
                    draw_text(window, InsRect{qx, y_body, qpw + 2.0f, 14.0f}, 0, 0, qprefix);
                    irc_draw_rich_inline(window, m.reply_preview, qx + qpw, y_body, 14.0f, 10.5f, ins_pal::text_dim(), accent, true);
                    nvg_Restore(nvg);
                } else {
                    ins_fill_rect(nvg, col_left, y_body + 2.0f, 1.5f, 10.0f, ins_scale_col(accent, 0.85f, 0.85f), 0.75f);
                    nvg_Save(nvg);
                    nvg_IntersectScissor(nvg, col_left + 5.0f, y_body, body_w - 5.0f, 14.0f);
                    nvg_FillColor(nvg, &qc);
                    draw_text(window, InsRect{col_left + 5.0f, y_body, qpw + 2.0f, 14.0f}, 0, 0, qprefix);
                    irc_draw_rich_inline(window, m.reply_preview, col_left + 5.0f + qpw, y_body, 14.0f, 10.5f, ins_pal::text_dim(), accent, true);
                    nvg_Restore(nvg);
                }
                y_body += 16.0f;
            }

            // Message Body directly under username (right-aligned for self, left-aligned for others)
            irc_layout_rich_text(window, m.body, col_x, y_body, body_w, 12.0f, 16.0f,
                                 ins_col(224, 224, 232, 255), accent, true, my_name, is_self);
        }
        cur_y += rh + row_gap;
    }

    nvg_Restore(nvg);
    ins_scrollbar(nvg, feed_rect.x + feed_rect.w - 3.5f, feed_rect.y + 3.0f, feed_rect.h - 6.0f,
                  fscroll, g_irc.chat_scroll_max, feed_rect.h, accent);

    // Optional Active Reply Banner above composer
    float comp_y = feed_rect.y + feed_rect.h + 6.0f;
    if (has_reply) {
        InsRect rb = {cx_in, comp_y, cw_in, 18.0f};
        ins_fill_rect(nvg, rb.x, rb.y, rb.w, rb.h, ins_col(22, 22, 28, 255), 2.0f);
        ins_accent_fill_rect(nvg, rb.x, rb.y + 2.0f, 2.0f, rb.h - 4.0f, 1.0f, 1.0f, 1.0f);

        InsRect cancel_r = {rb.x + rb.w - 18.0f, rb.y, 18.0f, rb.h};
        bool chov = allow_hit && ins_pt_in(mx, my, cancel_r);
        InsCol xc = chov ? ins_pal::danger_hov() : ins_pal::text_dim();
        nvg_StrokeColor(nvg, &xc);
        nvg_StrokeWidth(nvg, 1.3f);
        nvg_BeginPath(nvg);
        nvg_MoveTo(nvg, cancel_r.x + 5.5f, cancel_r.y + 5.5f);
        nvg_LineTo(nvg, cancel_r.x + 12.5f, cancel_r.y + 12.5f);
        nvg_MoveTo(nvg, cancel_r.x + 12.5f, cancel_r.y + 5.5f);
        nvg_LineTo(nvg, cancel_r.x + 5.5f, cancel_r.y + 12.5f);
        nvg_Stroke(nvg);
        if (chov && irc_fresh_click(gui)) {
            gui->click_consumed = 1;
            g_irc.reply_user[0] = 0;
            g_irc.reply_preview[0] = 0;
        }

        nvg_Save(nvg);
        nvg_IntersectScissor(nvg, rb.x + 6.0f, rb.y, rb.w - 26.0f, rb.h);
        char rp_lbl[64];
        libc_snprintf(rp_lbl, sizeof(rp_lbl), "reply @%s: ", g_irc.reply_user);
        nvg_FontSize(nvg, 11.0f);
        set_draw_color(window, 0);
        float pw = nvg_text_bounds(nvg, 0.0f, 0.0f, rp_lbl, 0, 0);
        nvg_FillColor(nvg, &accent);
        draw_text(window, InsRect{rb.x + 6.0f, rb.y, pw + 2.0f, rb.h}, 0, 0, rp_lbl);
        irc_draw_rich_inline(window, g_irc.reply_preview, rb.x + 6.0f + pw, rb.y, rb.h, 11.0f, ins_pal::text_dim(), accent, true);
        nvg_Restore(nvg);
        comp_y += reply_bar_h;
    }

    // Bottom Composer Bar: [Text Input] [Emoji] [@] [鍙戦€乚
    const float send_w = 38.0f;
    const float icon_w = 22.0f;
    const float btn_gap = 4.0f;
    const float inp_w = ins_maxf(60.0f, cw_in - send_w - icon_w * 2.0f - btn_gap * 3.0f);

    InsRect inp_r   = {cx_in, comp_y, inp_w, composer_h};
    InsRect emo_r   = {inp_r.x + inp_r.w + btn_gap, comp_y, icon_w, composer_h};
    InsRect at_r    = {emo_r.x + emo_r.w + btn_gap, comp_y, icon_w, composer_h};
    InsRect send_r  = {at_r.x + at_r.w + btn_gap, comp_y, send_w, composer_h};

    g_irc.emoji_anchor = emo_r;
    g_irc.mention_anchor = InsRect{inp_r.x, comp_y, inp_w + btn_gap + icon_w + btn_gap + icon_w, composer_h};

    bool inp_hov = allow_hit && ins_pt_in(mx, my, inp_r);
    ins_frame(nvg, inp_r.x, inp_r.y, inp_r.w, inp_r.h, inp_hov || g_irc.input_focused);
    if (g_irc.input_focused) {
        ins_stroke_rect(nvg, inp_r.x, inp_r.y, inp_r.w, inp_r.h, ins_scale_col(accent, 0.9f, 0.78f), 1.0f, 1.0f);
    }

    if (allow_hit && irc_fresh_click(gui)) {
        if (inp_hov) {
            gui->click_consumed = 1;
            g_irc.input_focused = true;
            gui->input_mode = 0;
        } else if (!ins_pt_in(mx, my, emo_r) && !ins_pt_in(mx, my, at_r) && !ins_pt_in(mx, my, send_r) &&
                   !ins_pt_in(mx, my, online_list_rect)) {
            g_irc.input_focused = false;
        }
    }

    // Draw composer input text + inline Google Noto emojis + blinking caret
    nvg_Save(nvg);
    nvg_IntersectScissor(nvg, inp_r.x + 5.0f, inp_r.y + 1.0f, inp_r.w - 10.0f, inp_r.h - 2.0f);
    if (g_irc.input_buf[0]) {
        float full_w = irc_draw_rich_inline(window, g_irc.input_buf, 0.0f, 0.0f, inp_r.h, 12.0f, ins_pal::text_active(), accent, false);
        float vis_w = inp_r.w - 14.0f;
        float scroll_x = (full_w > vis_w) ? (full_w - vis_w) : 0.0f;
        irc_draw_rich_inline(window, g_irc.input_buf, inp_r.x + 6.0f - scroll_x, inp_r.y, inp_r.h, 12.0f, ins_pal::text_active(), accent, true);
        if (g_irc.input_focused) {
            int blink = ((int)(win->t * 2.0)) & 1;
            if (!blink) {
                ins_fill_rect(nvg, inp_r.x + 6.0f + full_w - scroll_x + 1.0f, inp_r.y + 5.0f, 1.2f, inp_r.h - 10.0f, accent, 0.0f);
            }
        }
    } else {
        nvg_FontSize(nvg, 11.5f);
        InsCol pc = ins_pal::text_dim();
        nvg_FillColor(nvg, &pc);
        draw_text(window, InsRect{inp_r.x + 6.0f, inp_r.y, inp_r.w - 12.0f, inp_r.h}, 0, 0,
                  "type a message... (enter to send)");
        if (g_irc.input_focused && (((int)(win->t * 2.0)) & 1) == 0) {
            ins_fill_rect(nvg, inp_r.x + 6.0f, inp_r.y + 5.0f, 1.2f, inp_r.h - 10.0f, accent, 0.0f);
        }
    }
    nvg_Restore(nvg);

    // Emoji Button (renders official Google Noto 馃榾 sprite!)
    bool emo_hov = allow_hit && ins_pt_in(mx, my, emo_r);
    ins_frame(nvg, emo_r.x, emo_r.y, emo_r.w, emo_r.h, emo_hov || g_irc.emoji_open);
    if (g_irc.emoji_open) ins_stroke_rect(nvg, emo_r.x, emo_r.y, emo_r.w, emo_r.h, accent, 1.0f, 1.0f);
    irc_draw_emoji(nvg, 0 /* Google Noto 馃榾 */, emo_r.x + 4.0f, emo_r.y + 5.0f, 14.0f, (emo_hov || g_irc.emoji_open) ? 1.0f : 0.88f);
    if (emo_hov && irc_fresh_click(gui)) {
        gui->click_consumed = 1;
        bool next = !g_irc.emoji_open;
        ins_irc_close_popups();
        ins_combo_close();
        g_irc.emoji_open = next;
        g_irc.emoji_opened_this_frame = true;
        g_irc.emoji_anim = 0.0f;
        g_irc.input_focused = true;
    }

    // @ Mention Button
    bool at_hov = allow_hit && ins_pt_in(mx, my, at_r);
    ins_frame(nvg, at_r.x, at_r.y, at_r.w, at_r.h, at_hov || g_irc.mention_open);
    if (g_irc.mention_open) ins_stroke_rect(nvg, at_r.x, at_r.y, at_r.w, at_r.h, accent, 1.0f, 1.0f);
    nvg_FontSize(nvg, 13.0f);
    InsCol atc = (at_hov || g_irc.mention_open) ? accent : ins_pal::text();
    nvg_FillColor(nvg, &atc);
    draw_text(window, at_r, 1, 1, "@");
    if (at_hov && irc_fresh_click(gui)) {
        gui->click_consumed = 1;
        bool next = !g_irc.mention_open;
        ins_irc_close_popups();
        ins_combo_close();
        g_irc.mention_open = next;
        g_irc.mention_opened_this_frame = true;
        g_irc.mention_anim = 0.0f;
        g_irc.mention_at_pos = -1;
        g_irc.input_focused = true;
    }

    // Send Button ("send")
    bool send_hov = allow_hit && ins_pt_in(mx, my, send_r);
    bool can_send = connected && g_irc.input_buf[0] != 0;
    InsCol send_acc = ins_accent_at(gui, send_r.x + send_r.w * 0.5f, send_r.y + send_r.h * 0.5f);
    if (can_send) {
        ins_fill_rect(nvg, send_r.x, send_r.y, send_r.w, send_r.h, ins_pal::frame_border(), 1.0f);
        ins_accent_slider_bar(nvg, send_r.x + 1.0f, send_r.y + 1.0f, send_r.w - 2.0f, send_r.h - 2.0f, send_hov);
    } else {
        ins_frame(nvg, send_r.x, send_r.y, send_r.w, send_r.h, send_hov);
    }
    nvg_FontSize(nvg, 11.5f);
    InsCol sfc = can_send ? ins_sel_text_for(send_acc) : ins_pal::text_dim();
    nvg_FillColor(nvg, &sfc);
    draw_text(window, send_r, 1, can_send ? 1 : 0, "send");
    if (send_hov && irc_fresh_click(gui)) {
        gui->click_consumed = 1;
        irc_send_current_input();
        g_irc.input_focused = true;
    }

    // =========================================================================
    // RIGHT TOP GROUPBOX: online (N)
    // =========================================================================
    char on_title[32];
    libc_snprintf(on_title, sizeof(on_title), "online (%d)", g_irc.user_count);
    ins_groupbox_frame(window, on_title, rx, top_y, right_w, online_box_h);

    const float u_row_h = 22.0f;
    float total_u_h = (float)g_irc.user_count * u_row_h + 6.0f;
    g_irc.user_scroll_max = ins_maxf(0.0f, total_u_h - online_list_rect.h);
    g_irc.user_scroll = ins_clampf(g_irc.user_scroll, 0.0f, g_irc.user_scroll_max);
    g_irc.user_scroll_vis = ins_ease_dt(g_irc.user_scroll_vis, g_irc.user_scroll, dt, 16.0f);
    float uscroll = g_irc.user_scroll_vis;

    bool in_online = allow_hit && ins_pt_in(mx, my, online_list_rect);
    nvg_Save(nvg);
    nvg_IntersectScissor(nvg, online_list_rect.x, online_list_rect.y, online_list_rect.w, online_list_rect.h);
    if (g_irc.user_count == 0) {
        nvg_FontSize(nvg, 11.5f);
        InsCol dc = ins_pal::text_dim();
        nvg_FillColor(nvg, &dc);
        draw_text(window, online_list_rect, 1, 0, "no users online");
    }
    for (int i = 0; i < g_irc.user_count; i++) {
        float uy = ins_floorf(online_list_rect.y + 3.0f + (float)i * u_row_h - uscroll);
        if (uy + u_row_h < online_list_rect.y || uy > online_list_rect.y + online_list_rect.h) continue;
        const IrcOnlineUser &u = g_irc.users[i];
        InsRect ur = {online_list_rect.x + 2.0f, uy, online_list_rect.w - 8.0f, u_row_h - 1.0f};
        bool uhov = in_online && ins_pt_in(mx, my, ur);
        if (uhov) {
            ins_fill_rect(nvg, ur.x, ur.y, ur.w, ur.h, ins_pal::item_hover(), 2.0f);
        }
        bool is_me = (my_name && my_name[0] && irc_ieq(u.username, my_name));
        irc_draw_avatar_circle(window, win->t, ur.x + 3.0f, ur.y + 2.5f, 16.0f, u.username, u.ign, u.is_admin != 0, is_me, accent);

        // Mini online dot on bottom-right of avatar
        InsCol od = ins_pal::online_green();
        nvg_BeginPath(nvg);
        nvg_Circle(nvg, ur.x + 17.0f, ur.y + 16.5f, 2.3f);
        nvg_FillColor(nvg, &od);
        nvg_Fill(nvg);

        // Username colored by role (admin = red, everyone else = #B4B4D0FF; no role badge)
        nvg_FontSize(nvg, 11.5f);
        InsCol utc = uhov ? irc_name_col_hov(u.is_admin != 0) : irc_name_col(u.is_admin != 0);
        nvg_FillColor(nvg, &utc);
        draw_text(window, InsRect{ur.x + 24.0f, ur.y, ins_maxf(10.0f, ur.w - 28.0f), ur.h}, 0, is_me ? 1 : 0, u.username);

        if (uhov && irc_fresh_click(gui)) {
            gui->click_consumed = 1;
            irc_insert_mention_user(u.username);
        }
    }
    nvg_Restore(nvg);
    ins_scrollbar(nvg, rx + right_w - 5.0f, online_list_rect.y + 2.0f, online_list_rect.h - 4.0f,
                  uscroll, g_irc.user_scroll_max, online_list_rect.h, accent);

    // =========================================================================
    // RIGHT BOTTOM GROUPBOX: irc settings (sound toggle, multi-select trigger dropdown, volume, test)
    // =========================================================================
    const float sy = top_y + online_box_h + 10.0f;
    ins_groupbox_frame(window, "irc settings", rx, sy, right_w, settings_box_h);

    float sx = rx + 10.0f;
    float sw = right_w - 20.0f;
    float cy = sy + 32.0f;
    bool settings_dirty = false;

    // 1. Enable notification sound
    if (irc_settings_checkbox(gui, window, InsRect{sx, cy, sw, 16.0f},
                              "sound alerts",
                              &g_irc.settings.sound_enabled, &g_irc.cb_anim[0], dt, accent)) {
        settings_dirty = true;
    }
    cy += 19.0f;

    // 2. Multi-select dropdown: Notification sound trigger conditions
    nvg_FontSize(nvg, 11.0f);
    InsCol slc = ins_pal::text();
    nvg_FillColor(nvg, &slc);
    draw_text(window, InsRect{sx, cy, sw, 12.0f}, 0, 0, "sound triggers");
    cy += 13.0f;

    InsRect dd_r = {sx, cy, sw, 17.0f};
    g_irc.sound_dd_anchor = dd_r;
    bool dd_hov = allow_hit && ins_pt_in(mx, my, dd_r);
    ins_frame(nvg, dd_r.x, dd_r.y, dd_r.w, dd_r.h, dd_hov || g_irc.sound_dd_open);
    if (g_irc.sound_dd_open) {
        ins_stroke_rect(nvg, dd_r.x, dd_r.y, dd_r.w, dd_r.h, accent, 1.0f, 1.0f);
    }

    char dd_sum[64];
    format_sound_mask_summary(g_irc.settings.sound_mask, dd_sum, sizeof(dd_sum));
    nvg_Save(nvg);
    nvg_IntersectScissor(nvg, dd_r.x + 4.0f, dd_r.y, dd_r.w - 20.0f, dd_r.h);
    nvg_FontSize(nvg, 11.0f);
    InsCol ddtc = (g_irc.settings.sound_mask == 0) ? ins_pal::text_dim()
                                                   : ((dd_hov || g_irc.sound_dd_open) ? ins_pal::text_active() : ins_pal::text());
    nvg_FillColor(nvg, &ddtc);
    draw_text(window, InsRect{dd_r.x + 6.0f, dd_r.y, dd_r.w - 20.0f, dd_r.h}, 0, 0, dd_sum);
    nvg_Restore(nvg);

    // Chevron
    {
        float chx = dd_r.x + dd_r.w - 9.0f;
        float chy = dd_r.y + dd_r.h * 0.5f;
        InsCol ac = (dd_hov || g_irc.sound_dd_open) ? ins_pal::text_active() : ins_pal::text_dim();
        nvg_StrokeColor(nvg, &ac);
        nvg_StrokeWidth(nvg, 1.2f);
        nvg_BeginPath(nvg);
        if (g_irc.sound_dd_open) {
            nvg_MoveTo(nvg, chx - 3.0f, chy + 1.5f);
            nvg_LineTo(nvg, chx,        chy - 1.5f);
            nvg_LineTo(nvg, chx + 3.0f, chy + 1.5f);
        } else {
            nvg_MoveTo(nvg, chx - 3.0f, chy - 1.5f);
            nvg_LineTo(nvg, chx,        chy + 1.5f);
            nvg_LineTo(nvg, chx + 3.0f, chy - 1.5f);
        }
        nvg_Stroke(nvg);
    }

    if (dd_hov && irc_fresh_click(gui)) {
        gui->click_consumed = 1;
        bool next = !g_irc.sound_dd_open;
        ins_irc_close_popups();
        ins_combo_close();
        g_irc.sound_dd_open = next;
        g_irc.sound_dd_opened_this_frame = true;
        g_irc.sound_dd_anim = 0.0f;
    }
    cy += 21.0f;

    // 3. Volume Slider (0% .. 100%)
    nvg_FontSize(nvg, 11.0f);
    nvg_FillColor(nvg, &slc);
    draw_text(window, InsRect{sx, cy, sw, 12.0f}, 0, 0, "alert volume");
    cy += 13.0f;

    InsRect vtrack = {sx, cy, sw, 10.0f};
    InsRect vhit   = {sx - 2.0f, cy - 3.0f, sw + 4.0f, 16.0f};
    bool vhov = (allow_hit && ins_pt_in(mx, my, vhit)) || g_irc.vol_dragging;
    if (allow_hit && irc_fresh_click(gui) && ins_pt_in(mx, my, vhit)) {
        gui->click_consumed = 1;
        g_irc.vol_dragging = true;
    }
    if (gui->click_capture == 0) {
        if (g_irc.vol_dragging) settings_dirty = true;
        g_irc.vol_dragging = false;
    }
    if (g_irc.vol_dragging) {
        float nv = ins_clampf((mx - vtrack.x) / ins_maxf(1.0f, vtrack.w), 0.0f, 1.0f);
        nv = (float)((int)(nv * 100.0f + 0.5f)) / 100.0f;
        if (nv != g_irc.settings.sound_volume) g_irc.settings.sound_volume = nv;
    }
    g_irc.vol_vis = ins_ease_dt(g_irc.vol_vis, g_irc.settings.sound_volume, dt, 22.0f);

    ins_fill_rect(nvg, vtrack.x, vtrack.y, vtrack.w, vtrack.h, ins_pal::frame_border(), 1.0f);
    ins_vgrad(nvg, vtrack.x + 1.0f, vtrack.y + 1.0f, vtrack.w - 2.0f, vtrack.h - 2.0f,
              vhov ? ins_col(28, 28, 30, 255) : ins_col(24, 24, 24, 255),
              vhov ? ins_col(18, 18, 20, 255) : ins_col(16, 16, 16, 255), 0.0f);
    float vfw = ins_floorf((vtrack.w - 2.0f) * g_irc.vol_vis);
    if (vfw > 0.0f) {
        ins_accent_slider_bar(nvg, vtrack.x + 1.0f, vtrack.y + 1.0f, vfw, vtrack.h - 2.0f, vhov);
    }
    char vbuf[16];
    libc_snprintf(vbuf, sizeof(vbuf), "%d%%", (int)(g_irc.settings.sound_volume * 100.0f + 0.5f));
    nvg_FontSize(nvg, 10.0f);
    InsCol vsh = ins_col(0, 0, 0, 220);
    nvg_FillColor(nvg, &vsh);
    draw_text(window, InsRect{vtrack.x + 1.0f, vtrack.y - 1.0f, vtrack.w, vtrack.h + 3.0f}, 1, 0, vbuf);
    InsCol vtc = vhov ? ins_pal::text_active() : ins_pal::text();
    nvg_FillColor(nvg, &vtc);
    draw_text(window, InsRect{vtrack.x, vtrack.y - 2.0f, vtrack.w, vtrack.h + 3.0f}, 1, 0, vbuf);
    cy += 15.0f;

    // 4. Popup HUD notifications toggle (top-left Insomnia toast!)
    if (irc_settings_checkbox(gui, window, InsRect{sx, cy, sw, 16.0f},
                              "popup alerts",
                              &g_irc.settings.popup_alerts, &g_irc.cb_anim[3], dt, accent)) {
        settings_dirty = true;
    }
    cy += 18.0f;

    // 5. Popup Duration Slider (2.0s .. 15.0s, default 6.0s)
    nvg_FontSize(nvg, 11.0f);
    nvg_FillColor(nvg, &slc);
    draw_text(window, InsRect{sx, cy, sw, 12.0f}, 0, 0, "popup duration");
    cy += 13.0f;

    InsRect dtrack = {sx, cy, sw, 10.0f};
    InsRect dhit   = {sx - 2.0f, cy - 3.0f, sw + 4.0f, 16.0f};
    bool dhov = (allow_hit && ins_pt_in(mx, my, dhit)) || g_irc.dur_dragging;
    if (allow_hit && irc_fresh_click(gui) && ins_pt_in(mx, my, dhit)) {
        gui->click_consumed = 1;
        g_irc.dur_dragging = true;
    }
    if (gui->click_capture == 0) {
        if (g_irc.dur_dragging) settings_dirty = true;
        g_irc.dur_dragging = false;
    }
    if (g_irc.dur_dragging) {
        float frac = ins_clampf((mx - dtrack.x) / ins_maxf(1.0f, dtrack.w), 0.0f, 1.0f);
        float sec = 2.0f + frac * 13.0f;
        sec = (float)((int)(sec * 2.0f + 0.5f)) * 0.5f; // 0.5s step
        if (sec != g_irc.settings.popup_duration) g_irc.settings.popup_duration = sec;
    }
    float dur_norm = ins_clampf((g_irc.settings.popup_duration - 2.0f) / 13.0f, 0.0f, 1.0f);
    g_irc.dur_vis = ins_ease_dt(g_irc.dur_vis, dur_norm, dt, 22.0f);

    ins_fill_rect(nvg, dtrack.x, dtrack.y, dtrack.w, dtrack.h, ins_pal::frame_border(), 1.0f);
    ins_vgrad(nvg, dtrack.x + 1.0f, dtrack.y + 1.0f, dtrack.w - 2.0f, dtrack.h - 2.0f,
              dhov ? ins_col(28, 28, 30, 255) : ins_col(24, 24, 24, 255),
              dhov ? ins_col(18, 18, 20, 255) : ins_col(16, 16, 16, 255), 0.0f);
    float dfw = ins_floorf((dtrack.w - 2.0f) * g_irc.dur_vis);
    if (dfw > 0.0f) {
        ins_accent_slider_bar(nvg, dtrack.x + 1.0f, dtrack.y + 1.0f, dfw, dtrack.h - 2.0f, dhov);
    }
    char dbuf[16];
    libc_snprintf(dbuf, sizeof(dbuf), "%.1fs", (double)g_irc.settings.popup_duration);
    nvg_FontSize(nvg, 10.0f);
    nvg_FillColor(nvg, &vsh);
    draw_text(window, InsRect{dtrack.x + 1.0f, dtrack.y - 1.0f, dtrack.w, dtrack.h + 3.0f}, 1, 0, dbuf);
    InsCol dtc = dhov ? ins_pal::text_active() : ins_pal::text();
    nvg_FillColor(nvg, &dtc);
    draw_text(window, InsRect{dtrack.x, dtrack.y - 2.0f, dtrack.w, dtrack.h + 3.0f}, 1, 0, dbuf);
    cy += 15.0f;

    // 6. Mute when ClickGUI is open
    if (irc_settings_checkbox(gui, window, InsRect{sx, cy, sw, 16.0f},
                              "mute when open",
                              &g_irc.settings.mute_when_gui_open, &g_irc.cb_anim[1], dt, accent)) {
        settings_dirty = true;
    }
    cy += 18.0f;

    // 7. Show timestamps
    if (irc_settings_checkbox(gui, window, InsRect{sx, cy, sw, 16.0f},
                              "show timestamps",
                              &g_irc.settings.show_timestamps, &g_irc.cb_anim[2], dt, accent)) {
        settings_dirty = true;
    }
    cy += 20.0f;

    // 8. Test Notification Sound Button (plays embedded 123.mp3 immediately at current volume!)
    if (ins_button(gui, window, "test sound", InsRect{sx, cy, sw, 18.0f}, false)) {
        StarlineIrc_PlayNotificationSound(g_irc.settings.sound_volume, 1);
    }

    if (settings_dirty) {
        StarlineIrc_SetSettings(&g_irc.settings);
    }
}

// =========================================================================
// Deferred Floating IRC Overlays (drawn outside all groupbox clips)
// =========================================================================
extern "C" void ins_irc_render_overlays(GuiState *gui, void *window, float screen_w, float screen_h) {
    if (!ins_irc_any_popup_open()) return;
    GWinIrc *win = (GWinIrc *)window;
    void *nvg = win->ig;
    InsCol accent = ins_accent(gui);
    float dt = g_ins.last_dt > 0.001f ? g_ins.last_dt : 0.016f;
    float mx = gui->mouse_scene.x;
    float my = gui->mouse_scene.y;
    bool fresh_click = (gui->click_capture == 1 && gui->click_consumed == 0);

    // -------------------------------------------------------------------------
    // 1. Multi-Select Sound Trigger Dropdown ("涓嬫媺澶氶€夋")
    // -------------------------------------------------------------------------
    if (g_irc.sound_dd_open) {
        g_irc.sound_dd_anim = ins_clampf(g_irc.sound_dd_anim + dt / 0.13f, 0.0f, 1.0f);
        float ae = ins_ease_out_cubic(g_irc.sound_dd_anim);

        float pw = ins_maxf(g_irc.sound_dd_anchor.w, 152.0f);
        float item_h = 20.0f;
        float ph = 10.0f + 5.0f * item_h;
        float px = g_irc.sound_dd_anchor.x;
        float py = g_irc.sound_dd_anchor.y + g_irc.sound_dd_anchor.h + 3.0f;
        bool open_above = false;
        if (py + ph > screen_h - 6.0f) {
            float above = g_irc.sound_dd_anchor.y - ph - 3.0f;
            if (above >= 6.0f) { py = above; open_above = true; }
            else py = screen_h - ph - 6.0f;
        }
        if (px + pw > screen_w - 6.0f) px = screen_w - pw - 6.0f;
        if (px < 6.0f) px = 6.0f;
        py += (open_above ? 5.0f : -5.0f) * (1.0f - ae);

        InsRect panel = {px, py, pw, ph};
        nvg_Save(nvg);
        nvg_GlobalAlpha(nvg, ae);
        ins_drop_shadow(nvg, px, py, pw, ph, 2.0f, 14.0f, 0.60f * ae);
        ins_fill_rect(nvg, px, py, pw, ph, ins_pal::popup_border(), 1.0f);
        ins_fill_rect(nvg, px + 1.0f, py + 1.0f, pw - 2.0f, ph - 2.0f, ins_pal::popup_bg(), 0.0f);

        bool hov_panel = ins_pt_in(mx, my, panel);
        for (int i = 0; i < 5; i++) {
            InsRect ir = {px + 5.0f, py + 5.0f + (float)i * item_h, pw - 10.0f, item_h - 1.0f};
            bool ihov = ins_pt_in(mx, my, ir);
            bool checked = (g_irc.settings.sound_mask & kSoundConds[i].bit) != 0;
            if (ihov) {
                ins_fill_rect(nvg, ir.x, ir.y, ir.w, ir.h, ins_pal::item_hover(), 1.0f);
                ins_fill_rect(nvg, ir.x, ir.y, ir.w, 1.0f, ins_pal::item_hover_edge(), 0.0f);
            }
            ins_checkbox_box(nvg, ir.x + 3.0f, ir.y + 2.5f, checked, ihov, accent);
            nvg_FontSize(nvg, 11.5f);
            InsCol tc = checked ? ins_pal::text_active() : (ihov ? ins_col(226, 226, 232, 255) : ins_pal::text());
            nvg_FillColor(nvg, &tc);
            draw_text(window, InsRect{ir.x + 22.0f, ir.y, ir.w - 24.0f, ir.h}, 0, checked ? 1 : 0, kSoundConds[i].label);

            // Multi-select: clicking toggles this bit and keeps dropdown open!
            if (ihov && fresh_click && !g_irc.sound_dd_opened_this_frame) {
                gui->click_consumed = 1;
                g_irc.settings.sound_mask ^= kSoundConds[i].bit;
                StarlineIrc_SetSettings(&g_irc.settings);
            }
        }
        nvg_Restore(nvg);

        if (fresh_click && !g_irc.sound_dd_opened_this_frame && !hov_panel) {
            g_irc.sound_dd_open = false;
            gui->click_consumed = 1;
        }
        g_irc.sound_dd_opened_this_frame = false;
    }

    // -------------------------------------------------------------------------
    // 2. Official Google Noto Color Emoji Picker Popup (6x6 grid, includes 馃悥!)
    // -------------------------------------------------------------------------
    if (g_irc.emoji_open) {
        g_irc.emoji_anim = ins_clampf(g_irc.emoji_anim + dt / 0.13f, 0.0f, 1.0f);
        float ae = ins_ease_out_cubic(g_irc.emoji_anim);

        const float cell = 28.0f;
        const float pad = 8.0f;
        const float hdr_h = 22.0f;
        const float pw = pad * 2.0f + (float)GOOGLE_EMOJI_COLS * cell;
        const float ph = hdr_h + pad * 2.0f + (float)GOOGLE_EMOJI_ROWS * cell;

        float px = g_irc.emoji_anchor.x + g_irc.emoji_anchor.w - pw + 24.0f;
        float py = g_irc.emoji_anchor.y - ph - 6.0f;
        if (py < 6.0f) py = g_irc.emoji_anchor.y + g_irc.emoji_anchor.h + 6.0f;
        if (px + pw > screen_w - 6.0f) px = screen_w - pw - 6.0f;
        if (px < 6.0f) px = 6.0f;
        py += 6.0f * (1.0f - ae);

        InsRect panel = {px, py, pw, ph};
        nvg_Save(nvg);
        nvg_GlobalAlpha(nvg, ae);
        ins_drop_shadow(nvg, px, py, pw, ph, 4.0f, 16.0f, 0.62f * ae);
        ins_ring(nvg, px, py, pw, ph, 4.0f, ins_pal::border_dark(), ins_pal::border_light(), ins_pal::popup_bg());
        ins_fill_rect(nvg, px + 2.0f, py + hdr_h, pw - 4.0f, 1.0f, ins_pal::group_light(), 0.0f);

        nvg_FontSize(nvg, 11.0f);
        InsCol hc = ins_pal::text_group();
        nvg_FillColor(nvg, &hc);
        draw_text(window, InsRect{px + 8.0f, py + 1.0f, pw - 16.0f, hdr_h - 1.0f}, 0, 1, "Google Noto Emoji");

        bool hov_panel = ins_pt_in(mx, my, panel);
        for (int i = 0; i < GOOGLE_EMOJI_COUNT; i++) {
            int col = i % GOOGLE_EMOJI_COLS;
            int row = i / GOOGLE_EMOJI_COLS;
            InsRect cr = {px + pad + (float)col * cell, py + hdr_h + pad + (float)row * cell, cell, cell};
            bool chov = ins_pt_in(mx, my, cr);
            if (chov) {
                ins_fill_rect(nvg, cr.x + 1.0f, cr.y + 1.0f, cr.w - 2.0f, cr.h - 2.0f, ins_pal::item_hover(), 3.0f);
                ins_stroke_rect(nvg, cr.x + 1.0f, cr.y + 1.0f, cr.w - 2.0f, cr.h - 2.0f, ins_scale_col(accent, 0.85f, 0.7f), 1.0f, 3.0f);
            }
            float esz = chov ? 22.0f : 19.0f;
            float eoff = (cell - esz) * 0.5f;
            irc_draw_emoji(nvg, i, cr.x + eoff, cr.y + eoff, esz, 1.0f);

            if (chov && fresh_click && !g_irc.emoji_opened_this_frame) {
                gui->click_consumed = 1;
                irc_input_append(kGoogleEmojis[i].utf8);
                g_irc.input_focused = true;
            }
        }
        nvg_Restore(nvg);

        if (fresh_click && !g_irc.emoji_opened_this_frame && !hov_panel) {
            g_irc.emoji_open = false;
            gui->click_consumed = 1;
        }
        g_irc.emoji_opened_this_frame = false;
    }

    // -------------------------------------------------------------------------
    // 3. @ Mention Autocomplete Popup
    // -------------------------------------------------------------------------
    if (g_irc.mention_open) {
        g_irc.mention_anim = ins_clampf(g_irc.mention_anim + dt / 0.12f, 0.0f, 1.0f);
        float ae = ins_ease_out_cubic(g_irc.mention_anim);

        const char *filter = "";
        int at_pos = irc_detect_active_at(g_irc.input_buf);
        if (at_pos >= 0) filter = g_irc.input_buf + at_pos + 1;

        // Collect matching candidates: index -1 = "@all", >=0 = g_irc.users[idx]
        int cands[10];
        int cand_n = 0;
        if (!filter[0] || irc_icontains("all", filter)) {
            cands[cand_n++] = -1;
        }
        for (int i = 0; i < g_irc.user_count && cand_n < 8; i++) {
            if (irc_icontains(g_irc.users[i].username, filter)) {
                cands[cand_n++] = i;
            }
        }

        const float item_h = 22.0f;
        const float hdr_h = 20.0f;
        const float pw = ins_minf(210.0f, ins_maxf(160.0f, g_irc.mention_anchor.w));
        const float ph = hdr_h + 8.0f + (float)(cand_n > 0 ? cand_n : 1) * item_h;
        float px = g_irc.mention_anchor.x;
        float py = g_irc.mention_anchor.y - ph - 6.0f;
        if (py < 6.0f) py = g_irc.mention_anchor.y + g_irc.mention_anchor.h + 6.0f;
        if (px + pw > screen_w - 6.0f) px = screen_w - pw - 6.0f;
        if (px < 6.0f) px = 6.0f;
        py += 6.0f * (1.0f - ae);

        InsRect panel = {px, py, pw, ph};
        nvg_Save(nvg);
        nvg_GlobalAlpha(nvg, ae);
        ins_drop_shadow(nvg, px, py, pw, ph, 4.0f, 14.0f, 0.60f * ae);
        ins_ring(nvg, px, py, pw, ph, 4.0f, ins_pal::border_dark(), ins_pal::border_light(), ins_pal::popup_bg());
        ins_fill_rect(nvg, px + 2.0f, py + hdr_h, pw - 4.0f, 1.0f, ins_pal::group_light(), 0.0f);

        nvg_FontSize(nvg, 11.0f);
        InsCol hc = ins_pal::text_group();
        nvg_FillColor(nvg, &hc);
        draw_text(window, InsRect{px + 8.0f, py + 1.0f, pw - 16.0f, hdr_h - 1.0f}, 0, 1,
                  "@ mention user");

        bool hov_panel = ins_pt_in(mx, my, panel);
        if (cand_n == 0) {
            nvg_FontSize(nvg, 11.5f);
            InsCol dc = ins_pal::text_dim();
            nvg_FillColor(nvg, &dc);
            draw_text(window, InsRect{px + 8.0f, py + hdr_h + 4.0f, pw - 16.0f, item_h}, 1, 0,
                      "no matching users");
        } else {
            const char *my_name = Starline_GetSessionUsername();
            for (int c = 0; c < cand_n; c++) {
                InsRect ir = {px + 5.0f, py + hdr_h + 4.0f + (float)c * item_h, pw - 10.0f, item_h - 1.0f};
                bool ihov = ins_pt_in(mx, my, ir);
                if (ihov) {
                    ins_fill_rect(nvg, ir.x, ir.y, ir.w, ir.h, ins_pal::item_hover(), 2.0f);
                }
                if (cands[c] == -1) {
                    nvg_FontSize(nvg, 12.0f);
                    InsCol tc = ihov ? accent : ins_pal::text_active();
                    nvg_FillColor(nvg, &tc);
                    draw_text(window, InsRect{ir.x + 6.0f, ir.y, ir.w - 12.0f, ir.h}, 0, 1,
                              "@all  (everyone)");
                    if (ihov && fresh_click && !g_irc.mention_opened_this_frame) {
                        gui->click_consumed = 1;
                        irc_insert_mention_user("all");
                        break;
                    }
                } else {
                    const IrcOnlineUser &u = g_irc.users[cands[c]];
                    bool is_me = (my_name && my_name[0] && irc_ieq(u.username, my_name));
                    irc_draw_avatar_circle(window, win->t, ir.x + 3.0f, ir.y + 2.5f, 16.0f, u.username, u.ign, u.is_admin != 0, is_me, accent);
                    nvg_FontSize(nvg, 12.0f);
                    InsCol tc = ihov ? irc_name_col_hov(u.is_admin != 0) : irc_name_col(u.is_admin != 0);
                    nvg_FillColor(nvg, &tc);
                    draw_text(window, InsRect{ir.x + 24.0f, ir.y, ir.w - 30.0f, ir.h}, 0, 0, u.username);

                    if (ihov && fresh_click && !g_irc.mention_opened_this_frame) {
                        gui->click_consumed = 1;
                        irc_insert_mention_user(u.username);
                        break;
                    }
                }
            }
        }
        nvg_Restore(nvg);

        if (g_irc.mention_open && fresh_click && !g_irc.mention_opened_this_frame && !hov_panel) {
            g_irc.mention_open = false;
            g_irc.mention_at_pos = -1;
            gui->click_consumed = 1;
        }
        g_irc.mention_opened_this_frame = false;
    }
}
