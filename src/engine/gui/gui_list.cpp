// ClickGUI List Tab: Live World/Match Player Roster + Official Hypixel API v2 Stats (BedWars & SkyWars)
// + Quick Actions (Search Stats, Report, Party Invite). Zero-CRT Insomnia-styled NanoVG page.
#include "starline/engine.h"
#include "starline/gui_state.h"
#include "starline/insomnia_ui.h"
#include "starline/player_list.h"
#include "starline/win32.h"

struct GWinList { void *ig; double t; void *pad10; float w, h, scale; };
struct InEvList { int type; union { int key; float wheel; }; union { int y; unsigned char ch[4]; }; unsigned char down; };

FN(void, nvg_Save, (void *nvg));
FN(void, nvg_Restore, (void *nvg));
FN(void, nvg_Scissor, (void *nvg, float x, float y, float w, float h));
FN(void, nvg_BeginPath, (void *nvg));
FN(void, nvg_Circle, (void *nvg, float x, float y, float r));
FN(void, nvg_FillColor, (void *nvg, InsCol *c));
FN(void, nvg_Fill, (void *nvg));
FN(void, nvg_FontSize, (void *nvg, float size));
FN(void, set_draw_color, (void *window, unsigned col));
FN(float, nvg_text_bounds, (void *nvg, float x, float y, const char *s, const char *end, float *bounds));
FN(float, draw_text, (void *window, InsRect r, unsigned align, unsigned font_slot, const char *text));
FN(bool, popup_is_open, (GuiState *gui));
FN(unsigned long long, libc_strlen, (const char *s));
FN(int, libc_snprintf, (char *buf, unsigned long long n, const char *fmt, ...));
FN(void *, libc_memcpy, (void *dst, const void *src, unsigned long long n));
FN(int, libc_strcmp, (const char *a, const char *b));

enum {
    LIST_FOCUS_NONE   = 0,
    LIST_FOCUS_SEARCH = 1,
    LIST_FOCUS_APIKEY = 2
};

struct ListUiState {
    PlayerListEntry players[PLIST_MAX_PLAYERS];
    int player_count;

    char selected_name[24];
    char selected_uuid[36];
    int  mode_tab; // 0 = BedWars, 1 = SkyWars

    int  focus;    // LIST_FOCUS_*
    char search_buf[32];
    char apikey_buf[96];
    bool apikey_inited;

    float scroll;
    float scroll_vis;
    float scroll_max;
};

static ListUiState g_list = {};

// ---- String helpers ----
static bool list_ieq(const char *a, const char *b) {
    if (!a || !b) return false;
    while (*a && *b) {
        char ca = (*a >= 'A' && *a <= 'Z') ? (char)(*a + 32) : *a;
        char cb = (*b >= 'A' && *b <= 'Z') ? (char)(*b + 32) : *b;
        if (ca != cb) return false;
        a++; b++;
    }
    return *a == 0 && *b == 0;
}

static bool list_icontains(const char *hay, const char *needle) {
    if (!needle || !needle[0]) return true;
    if (!hay || !hay[0]) return false;
    unsigned long long nl = libc_strlen(needle);
    unsigned long long hl = libc_strlen(hay);
    if (nl > hl) return false;
    for (unsigned long long i = 0; i + nl <= hl; i++) {
        bool match = true;
        for (unsigned long long j = 0; j < nl; j++) {
            char a = hay[i + j];
            char b = needle[j];
            if (a >= 'A' && a <= 'Z') a += 32;
            if (b >= 'A' && b <= 'Z') b += 32;
            if (a != b) { match = false; break; }
        }
        if (match) return true;
    }
    return false;
}

static void list_copy_str(char *dst, int cap, const char *src) {
    if (!dst || cap <= 0) return;
    if (!src) { dst[0] = 0; return; }
    int i = 0;
    while (src[i] && i + 1 < cap) { dst[i] = src[i]; i++; }
    dst[i] = 0;
}

static void list_buf_append(char *buf, int cap, const char *add) {
    if (!buf || !add || !add[0]) return;
    int cur = (int)libc_strlen(buf);
    for (int i = 0; add[i] && cur + 1 < cap; i++) {
        unsigned char c = (unsigned char)add[i];
        if (c >= 0x20u && c <= 0x7Eu) {
            buf[cur++] = (char)c;
        }
    }
    buf[cur] = 0;
}

static void list_buf_backspace(char *buf) {
    unsigned long long n = libc_strlen(buf);
    if (n > 0) buf[n - 1] = 0;
}

// ---- Win32 Clipboard Paste (for pasting Hypixel API key with Ctrl+V) ----
typedef BOOL (WINAPI *pfn_OpenClipboardL)(void *);
typedef void *(WINAPI *pfn_GetClipboardDataL)(unsigned int);
typedef BOOL (WINAPI *pfn_CloseClipboardL)(void);
typedef void *(WINAPI *pfn_GlobalLockL)(void *);
typedef BOOL (WINAPI *pfn_GlobalUnlockL)(void *);

static void list_paste_clipboard(char *dst, int cap) {
    HMODULE u32 = LoadLibraryA("user32.dll");
    HMODULE k32 = LoadLibraryA("kernel32.dll");
    if (!u32 || !k32) return;
    pfn_OpenClipboardL pOpen = (pfn_OpenClipboardL)GetProcAddress(u32, "OpenClipboard");
    pfn_GetClipboardDataL pGet = (pfn_GetClipboardDataL)GetProcAddress(u32, "GetClipboardData");
    pfn_CloseClipboardL pClose = (pfn_CloseClipboardL)GetProcAddress(u32, "CloseClipboard");
    pfn_GlobalLockL pLock = (pfn_GlobalLockL)GetProcAddress(k32, "GlobalLock");
    pfn_GlobalUnlockL pUnlock = (pfn_GlobalUnlockL)GetProcAddress(k32, "GlobalUnlock");
    if (!pOpen || !pGet || !pClose || !pLock || !pUnlock) return;

    if (!pOpen(0)) return;
    void *hMem = pGet(13u /* CF_UNICODETEXT */);
    if (hMem) {
        const wchar_t *ws = (const wchar_t *)pLock(hMem);
        if (ws) {
            char utf8[160] = {};
            int n = WideCharToMultiByte(65001, 0, ws, -1, utf8, (int)sizeof(utf8) - 1, 0, 0);
            if (n > 1) {
                // Trim whitespace/newlines cleanly when pasting API keys
                int s = 0;
                while (utf8[s] == ' ' || utf8[s] == '\t' || utf8[s] == '\r' || utf8[s] == '\n') s++;
                int e = (int)libc_strlen(utf8);
                while (e > s && (utf8[e - 1] == ' ' || utf8[e - 1] == '\t' || utf8[e - 1] == '\r' || utf8[e - 1] == '\n')) e--;
                utf8[e] = 0;
                list_buf_append(dst, cap, utf8 + s);
            }
            pUnlock(hMem);
        }
    }
    pClose();
}

// ---- Keyboard Input Handler (routed from handle_gui_input) ----
extern "C" bool ins_list_handle_input(GuiState *gui, void *in_ev) {
    if (!gui || !in_ev) return false;
    if (!ins_is_list_tab(gui)) return false;
    if (g_list.focus == LIST_FOCUS_NONE) return false;

    InEvList *in = (InEvList *)in_ev;
    int k = in->key;

    char *buf = (g_list.focus == LIST_FOCUS_SEARCH) ? g_list.search_buf : g_list.apikey_buf;
    int   cap = (g_list.focus == LIST_FOCUS_SEARCH) ? (int)sizeof(g_list.search_buf) : (int)sizeof(g_list.apikey_buf);

    // Escape: unfocus (and clear search if non-empty)
    if (k == 0x57) {
        if (g_list.focus == LIST_FOCUS_SEARCH && g_list.search_buf[0]) {
            g_list.search_buf[0] = 0;
        } else {
            g_list.focus = LIST_FOCUS_NONE;
        }
        return true;
    }

    // Enter: save API key or confirm search
    if (k == 0x55) {
        if (g_list.focus == LIST_FOCUS_APIKEY) {
            PlayerList_SetApiKey(g_list.apikey_buf);
            Starline_PushNotification(STARLINE_NOTE_INFO, "HYPIXEL",
                                     g_list.apikey_buf[0] ? "API key saved" : "API key cleared", 2.5f);
        }
        g_list.focus = LIST_FOCUS_NONE;
        return true;
    }

    // Backspace
    if (k == 0x53) {
        list_buf_backspace(buf);
        return true;
    }

    // Ctrl+V paste (client key V = 0x2F while ctrl held, or WM_CHAR 0x16)
    if ((gui->numeric_drag_enabled && k == 0x2F) || in->ch[0] == 0x16) {
        if (g_list.focus == LIST_FOCUS_APIKEY) buf[0] = 0; // replace whole key cleanly on paste
        list_paste_clipboard(buf, cap);
        return true;
    }

    // Printable ASCII chars
    if (in->ch[0] != 0) {
        unsigned char c0 = in->ch[0];
        if (c0 >= 0x20u && c0 <= 0x7Eu) {
            char tmp[2] = {(char)c0, 0};
            list_buf_append(buf, cap, tmp);
        }
        return true;
    }

    return true;
}

extern "C" void ins_list_on_gui_close(void) {
    g_list.focus = LIST_FOCUS_NONE;
}

// ---- Stat Color Tier Helpers ----
static InsCol list_col_fkdr(float v) {
    if (v >= 10.0f) return ins_col(242, 92, 98, 255);   // crimson sweat
    if (v >= 5.0f)  return ins_col(242, 196, 84, 255);  // gold
    if (v >= 2.0f)  return ins_col(112, 218, 146, 255); // emerald
    if (v >= 1.0f)  return ins_col(230, 230, 238, 255); // clean white
    return ins_col(142, 142, 150, 255);                 // dim
}

static InsCol list_col_kdr(float v) {
    if (v >= 4.0f)  return ins_col(242, 92, 98, 255);
    if (v >= 2.0f)  return ins_col(242, 196, 84, 255);
    if (v >= 1.2f)  return ins_col(112, 218, 146, 255);
    if (v >= 0.7f)  return ins_col(230, 230, 238, 255);
    return ins_col(142, 142, 150, 255);
}

static InsCol list_col_wr(float pct) {
    if (pct >= 65.0f) return ins_col(242, 92, 98, 255);
    if (pct >= 45.0f) return ins_col(242, 196, 84, 255);
    if (pct >= 25.0f) return ins_col(112, 218, 146, 255);
    if (pct >= 12.0f) return ins_col(230, 230, 238, 255);
    return ins_col(142, 142, 150, 255);
}

static InsCol list_col_bw_star(int stars) {
    if (stars >= 1000) return ins_col(238, 130, 238, 255); // rainbow/amethyst
    if (stars >= 600)  return ins_col(232, 88, 96, 255);   // ruby
    if (stars >= 400)  return ins_col(96, 214, 132, 255);  // emerald
    if (stars >= 300)  return ins_col(102, 216, 234, 255); // diamond
    if (stars >= 200)  return ins_col(242, 196, 84, 255);  // gold
    if (stars >= 100)  return ins_col(230, 230, 238, 255); // iron
    return ins_col(164, 164, 174, 255);                    // stone
}

static InsCol list_col_rank(const char *rank) {
    if (!rank) return ins_pal::text_dim();
    if (libc_strcmp(rank, "MVP++") == 0)   return ins_col(246, 194, 72, 255);
    if (libc_strcmp(rank, "MVP+") == 0 || libc_strcmp(rank, "MVP") == 0) return ins_col(94, 206, 235, 255);
    if (libc_strcmp(rank, "VIP+") == 0 || libc_strcmp(rank, "VIP") == 0) return ins_col(106, 218, 132, 255);
    if (libc_strcmp(rank, "YOUTUBE") == 0 || libc_strcmp(rank, "ADMIN") == 0) return ins_col(242, 92, 98, 255);
    return ins_col(146, 146, 154, 255);
}

static void list_draw_stat_card(void *window, void *nvg, float x, float y, float w, float h,
                                const char *label, const char *value, InsCol val_col) {
    ins_fill_rect(nvg, x, y, w, h, ins_col(11, 11, 13, 255), 2.0f);
    ins_stroke_rect(nvg, x, y, w, h, ins_col(28, 28, 32, 255), 1.0f, 2.0f);

    nvg_FontSize(nvg, 10.5f);
    set_draw_color(window, 0);
    InsCol lc = ins_pal::text_dim();
    nvg_FillColor(nvg, &lc);
    draw_text(window, InsRect{x + 8.0f, y + 4.0f, w - 16.0f, 14.0f}, 0, 0, label);

    nvg_FontSize(nvg, 14.5f);
    set_draw_color(window, 1);
    nvg_FillColor(nvg, &val_col);
    draw_text(window, InsRect{x + 8.0f, y + 19.0f, w - 16.0f, h - 22.0f}, 0, 1, value);
    set_draw_color(window, 0);
}

static bool list_clicked(GuiState *gui, InsRect r) {
    if (popup_is_open(gui) || ins_combo_is_blocking()) return false;
    if (!ins_pt_in(gui->mouse_scene.x, gui->mouse_scene.y, r)) return false;
    if (gui->click_capture == 1 && gui->click_consumed == 0) {
        gui->click_consumed = 1;
        return true;
    }
    return false;
}

static bool list_hovered(GuiState *gui, InsRect r) {
    if (popup_is_open(gui) || ins_combo_is_blocking()) return false;
    return ins_pt_in(gui->mouse_scene.x, gui->mouse_scene.y, r);
}

// =========================================================================
// Main List Tab Page Renderer
// =========================================================================
extern "C" void ins_draw_list_page(GuiState *gui, void *window_ptr, float dt) {
    GWinList *window = (GWinList *)window_ptr;
    void *nvg = window->ig;
    InsCol accent = ins_accent(gui);

    if (!g_list.apikey_inited) {
        g_list.apikey_inited = true;
        PlayerList_GetApiKey(g_list.apikey_buf, (int)sizeof(g_list.apikey_buf));
    }

    // Snapshot live match/world players
    g_list.player_count = PlayerList_GetPlayers(g_list.players, PLIST_MAX_PLAYERS);

    // Clear focus if clicking outside input fields (handled via per-field click below)
    bool clicked_any_input = false;

    const float pad_x = 14.0f;
    const float col_gap = 10.0f;
    const float top_y = g_ins.win_y + INS_HEADER_H;
    const float bot_y = g_ins.win_y + g_ins.win_h - 14.0f;
    const float box_h = bot_y - top_y;
    const float inner_w = g_ins.win_w - pad_x * 2.0f - col_gap;
    const float left_w = ins_floorf(inner_w * 0.40f);
    const float right_w = inner_w - left_w;
    const float lx = g_ins.win_x + pad_x;
    const float rx = lx + left_w + col_gap;

    // =========================================================================
    // LEFT GROUPBOX: Match / World Players Roster
    // =========================================================================
    char left_title[32];
    libc_snprintf(left_title, sizeof(left_title), "players (%d)", g_list.player_count);
    ins_groupbox_frame(window, left_title, lx, top_y, left_w, box_h);

    const float ix = lx + 9.0f;
    const float iw = left_w - 18.0f;

    // Search input field
    InsRect sr = {ix, top_y + 30.0f, iw, 19.0f};
    bool sr_hov = list_hovered(gui, sr);
    bool sr_foc = (g_list.focus == LIST_FOCUS_SEARCH);
    ins_frame(nvg, sr.x, sr.y, sr.w, sr.h, sr_hov || sr_foc);
    if (sr_foc) ins_stroke_rect(nvg, sr.x + 1.0f, sr.y + 1.0f, sr.w - 2.0f, sr.h - 2.0f, accent, 1.0f, 1.0f);
    if (list_clicked(gui, sr)) {
        g_list.focus = LIST_FOCUS_SEARCH;
        clicked_any_input = true;
    }
    nvg_FontSize(nvg, 11.5f);
    set_draw_color(window, 0);
    {
        char sdisp[40];
        if (g_list.search_buf[0]) {
            libc_snprintf(sdisp, sizeof(sdisp), "%s%s", g_list.search_buf, sr_foc ? "_" : "");
            InsCol tc = ins_pal::text_active();
            nvg_FillColor(nvg, &tc);
            draw_text(window, InsRect{sr.x + 6.0f, sr.y, sr.w - 12.0f, sr.h}, 0, 0, sdisp);
        } else {
            InsCol dc = sr_foc ? accent : ins_pal::text_dim();
            nvg_FillColor(nvg, &dc);
            draw_text(window, InsRect{sr.x + 6.0f, sr.y, sr.w - 12.0f, sr.h}, 0, 0,
                      sr_foc ? "_" : "search player...");
        }
    }

    // Filtered player indices
    int filt[PLIST_MAX_PLAYERS];
    int filt_n = 0;
    int selected_idx = -1;
    for (int i = 0; i < g_list.player_count; i++) {
        if (list_icontains(g_list.players[i].name, g_list.search_buf)) {
            filt[filt_n++] = i;
        }
        if (g_list.selected_name[0] && list_ieq(g_list.players[i].name, g_list.selected_name)) {
            selected_idx = i;
            // Keep UUID fresh if it became available
            if (g_list.players[i].uuid_hex[0]) {
                list_copy_str(g_list.selected_uuid, sizeof(g_list.selected_uuid), g_list.players[i].uuid_hex);
            }
        }
    }

    // Player list recessed well
    const float list_top = sr.y + sr.h + 6.0f;
    const float refresh_h = 19.0f;
    const float list_h = ins_maxf(60.0f, (top_y + box_h) - list_top - refresh_h - 14.0f);
    InsRect list_box = {ix, list_top, iw, list_h};

    float wheel = ins_consume_wheel();
    if (wheel != 0.0f && ins_pt_in(gui->mouse_scene.x, gui->mouse_scene.y, list_box)) {
        g_list.scroll = ins_clampf(g_list.scroll + wheel, 0.0f, g_list.scroll_max);
    }

    const float row_h = 20.0f;
    float total_h = (float)filt_n * row_h + 4.0f;
    g_list.scroll_max = ins_maxf(0.0f, total_h - list_h);
    g_list.scroll = ins_clampf(g_list.scroll, 0.0f, g_list.scroll_max);
    g_list.scroll_vis = ins_ease_dt(g_list.scroll_vis, g_list.scroll, dt, 16.0f);

    ins_fill_rect(nvg, ix, list_top, iw, list_h, ins_col(10, 10, 11, 255), 1.0f);
    ins_stroke_rect(nvg, ix, list_top, iw, list_h, ins_col(26, 26, 28, 255), 1.0f, 1.0f);

    nvg_Save(nvg);
    nvg_Scissor(nvg, ix + 1.0f, list_top + 1.0f, iw - 2.0f, list_h - 2.0f);

    bool mouse_in_list = ins_pt_in(gui->mouse_scene.x, gui->mouse_scene.y, list_box);
    if (filt_n == 0) {
        nvg_FontSize(nvg, 11.5f);
        InsCol dc = ins_pal::text_dim();
        nvg_FillColor(nvg, &dc);
        draw_text(window, InsRect{ix, list_top + list_h * 0.5f - 10.0f, iw, 20.0f}, 1, 0,
                  g_list.player_count == 0 ? "no players in world" : "no match");
    } else {
        for (int idx = 0; idx < filt_n; idx++) {
            const PlayerListEntry &pl = g_list.players[filt[idx]];
            float ry = ins_floorf(list_top + 2.0f + (float)idx * row_h - g_list.scroll_vis);
            if (ry + row_h < list_top || ry > list_top + list_h) continue;

            InsRect rr = {ix + 2.0f, ry, iw - 7.0f, row_h - 1.0f};
            bool sel = g_list.selected_name[0] && list_ieq(pl.name, g_list.selected_name);
            bool hov = mouse_in_list && list_hovered(gui, rr);

            if (sel) {
                ins_selected_bar(nvg, rr.x, rr.y, rr.w, rr.h, accent);
            } else if (hov) {
                ins_fill_rect(nvg, rr.x, rr.y, rr.w, rr.h, ins_pal::item_hover(), 0.0f);
                ins_fill_rect(nvg, rr.x, rr.y, rr.w, 1.0f, ins_pal::item_hover_edge(), 0.0f);
            }

            if (mouse_in_list && list_clicked(gui, rr)) {
                list_copy_str(g_list.selected_name, sizeof(g_list.selected_name), pl.name);
                list_copy_str(g_list.selected_uuid, sizeof(g_list.selected_uuid), pl.uuid_hex);
                g_list.focus = LIST_FOCUS_NONE;
            }

            // Presence dot: bright green if loaded in world, dim if tab-list only
            InsCol row_acc = ins_accent_at(gui, rr.x + rr.w * 0.5f, rr.y + rr.h * 0.5f);
            InsCol dotc = sel ? ins_sel_text_for(row_acc)
                              : (pl.in_world ? ins_pal::online_green() : ins_col(90, 90, 98, 255));
            nvg_BeginPath(nvg);
            nvg_Circle(nvg, rr.x + 7.5f, rr.y + rr.h * 0.5f, 2.3f);
            nvg_FillColor(nvg, &dotc);
            nvg_Fill(nvg);

            // Right-side badge (cached BW star / "you" / ping ms)
            char rtag[24] = "";
            InsCol rcol = sel ? ins_sel_text_for(row_acc) : ins_pal::text_dim();
            HypixelPlayerStats cached = {};
            if (PlayerList_GetCachedStats(pl.name, &cached) && cached.status == HSTATS_OK) {
                if (g_list.mode_tab == 0) {
                    libc_snprintf(rtag, sizeof(rtag), "%d*", cached.bw_stars);
                    if (!sel) rcol = list_col_bw_star(cached.bw_stars);
                } else {
                    libc_snprintf(rtag, sizeof(rtag), "L%d", cached.sw_level);
                    if (!sel) rcol = row_acc;
                }
            } else if (pl.is_self) {
                list_copy_str(rtag, sizeof(rtag), "you");
                if (!sel) rcol = row_acc;
            } else if (pl.ping > 0) {
                libc_snprintf(rtag, sizeof(rtag), "%dms", pl.ping);
            }

            float tag_w = 0.0f;
            if (rtag[0]) {
                nvg_FontSize(nvg, 10.5f);
                set_draw_color(window, 0);
                tag_w = nvg_text_bounds(nvg, 0.0f, 0.0f, rtag, 0, 0) + 6.0f;
                nvg_FillColor(nvg, &rcol);
                draw_text(window, InsRect{rr.x + rr.w - tag_w - 3.0f, rr.y, tag_w, rr.h}, 2, 0, rtag);
            }

            nvg_FontSize(nvg, 12.0f);
            set_draw_color(window, 0);
            InsCol nc = sel ? ins_sel_text_for(row_acc) : (hov ? ins_pal::text_active() : ins_pal::text());
            nvg_FillColor(nvg, &nc);
            draw_text(window, InsRect{rr.x + 14.0f, rr.y, ins_maxf(20.0f, rr.w - 18.0f - tag_w), rr.h}, 0, 0, pl.name);
        }
    }
    nvg_Restore(nvg);

    ins_scrollbar(nvg, ix + iw - 3.0f, list_top + 2.0f, list_h - 4.0f,
                  g_list.scroll_vis, g_list.scroll_max, list_h, accent);

    // Refresh button at bottom of left panel
    if (ins_button(gui, window, "refresh list", InsRect{ix, list_top + list_h + 6.0f, iw, refresh_h}, false)) {
        PlayerList_RequestRefresh();
    }

    // =========================================================================
    // RIGHT GROUPBOX: Hypixel API Key + Player Actions + BW/SW Stats
    // =========================================================================
    ins_groupbox_frame(window, "player actions & stats", rx, top_y, right_w, box_h);

    const float rix = rx + 10.0f;
    const float riw = right_w - 20.0f;
    float cy = top_y + 30.0f;

    // 1) Hypixel API Key input + Save button
    const float save_w = 46.0f;
    InsRect akr = {rix, cy, riw - save_w - 5.0f, 20.0f};
    bool ak_hov = list_hovered(gui, akr);
    bool ak_foc = (g_list.focus == LIST_FOCUS_APIKEY);
    ins_frame(nvg, akr.x, akr.y, akr.w, akr.h, ak_hov || ak_foc);
    if (ak_foc) ins_stroke_rect(nvg, akr.x + 1.0f, akr.y + 1.0f, akr.w - 2.0f, akr.h - 2.0f, accent, 1.0f, 1.0f);
    if (list_clicked(gui, akr)) {
        g_list.focus = LIST_FOCUS_APIKEY;
        clicked_any_input = true;
    }

    nvg_Save(nvg);
    nvg_Scissor(nvg, akr.x + 4.0f, akr.y, akr.w - 8.0f, akr.h);
    nvg_FontSize(nvg, 11.0f);
    set_draw_color(window, 0);
    if (g_list.apikey_buf[0]) {
        char kdisp[112];
        if (ak_foc) {
            libc_snprintf(kdisp, sizeof(kdisp), "%s_", g_list.apikey_buf);
        } else {
            unsigned long long kl = libc_strlen(g_list.apikey_buf);
            if (kl > 12) {
                char pre[7] = {};
                for (int i = 0; i < 6; i++) pre[i] = g_list.apikey_buf[i];
                libc_snprintf(kdisp, sizeof(kdisp), "key: %s...%s", pre, g_list.apikey_buf + (kl - 4));
            } else {
                libc_snprintf(kdisp, sizeof(kdisp), "key: %s", g_list.apikey_buf);
            }
        }
        InsCol kc = ak_foc ? ins_pal::text_active() : ins_pal::text();
        nvg_FillColor(nvg, &kc);
        draw_text(window, InsRect{akr.x + 6.0f, akr.y, akr.w - 12.0f, akr.h}, 0, 0, kdisp);
    } else {
        InsCol dc = ak_foc ? accent : ins_pal::text_dim();
        nvg_FillColor(nvg, &dc);
        draw_text(window, InsRect{akr.x + 6.0f, akr.y, akr.w - 12.0f, akr.h}, 0, 0,
                  ak_foc ? "paste api key (ctrl+v)_" : "hypixel api key (ctrl+v)");
    }
    nvg_Restore(nvg);

    if (ins_button(gui, window, "save", InsRect{akr.x + akr.w + 5.0f, cy, save_w, 20.0f}, false)) {
        PlayerList_SetApiKey(g_list.apikey_buf);
        g_list.focus = LIST_FOCUS_NONE;
        Starline_PushNotification(STARLINE_NOTE_INFO, "HYPIXEL",
                                 g_list.apikey_buf[0] ? "API key saved" : "API key cleared", 2.5f);
    }

    // If user clicked anywhere else inside the GUI, drop text input focus
    if (!clicked_any_input && gui->click_capture == 1 && gui->click_consumed == 0 && g_list.focus != LIST_FOCUS_NONE) {
        g_list.focus = LIST_FOCUS_NONE;
    }

    cy += 26.0f;
    if (ins_accent_is_gradient()) {
        ins_accent_fill_rect(nvg, rix, cy, riw, 1.0f, 0.0f, 0.95f, 0.55f);
    } else {
        ins_fill_rect(nvg, rix, cy, riw, 1.0f, ins_col(30, 30, 34, 255), 0.0f);
    }
    cy += 7.0f;

    // 2) Selected Player Header & Actions
    if (!g_list.selected_name[0]) {
        nvg_FontSize(nvg, 12.0f);
        InsCol dc = ins_pal::text_dim();
        nvg_FillColor(nvg, &dc);
        draw_text(window, InsRect{rix, cy + 70.0f, riw, 20.0f}, 1, 0, "Select a player from the list");
        return;
    }

    HypixelPlayerStats stats = {};
    bool has_cache = PlayerList_GetCachedStats(g_list.selected_name, &stats);
    bool is_loading = has_cache && (stats.status == HSTATS_LOADING);

    // Header line: [RANK] Username   (Lv.XX / nearby / tab)
    {
        float hx = rix;
        if (has_cache && stats.status == HSTATS_OK && stats.rank[0] && libc_strcmp(stats.rank, "NON") != 0) {
            char rbuf[28];
            libc_snprintf(rbuf, sizeof(rbuf), "[%s]", stats.rank);
            nvg_FontSize(nvg, 11.5f);
            set_draw_color(window, 1);
            float rw = nvg_text_bounds(nvg, 0.0f, 0.0f, rbuf, 0, 0);
            InsCol rc = list_col_rank(stats.rank);
            nvg_FillColor(nvg, &rc);
            draw_text(window, InsRect{hx, cy, rw + 4.0f, 18.0f}, 0, 1, rbuf);
            hx += rw + 5.0f;
        }

        const char *dname = (has_cache && stats.status == HSTATS_OK && stats.display_name[0])
                                ? stats.display_name
                                : g_list.selected_name;
        nvg_FontSize(nvg, 13.5f);
        set_draw_color(window, 1);
        InsCol nc = ins_pal::text_active();
        nvg_FillColor(nvg, &nc);
        draw_text(window, InsRect{hx, cy, riw - (hx - rix) - 70.0f, 18.0f}, 0, 1, dname);
        set_draw_color(window, 0);

        // Right-aligned subtitle: Hypixel Network Level or world distance
        char sub[40] = "";
        if (has_cache && stats.status == HSTATS_OK) {
            libc_snprintf(sub, sizeof(sub), "Net Lv.%.0f", stats.network_level);
        } else if (selected_idx >= 0) {
            const PlayerListEntry &pl = g_list.players[selected_idx];
            if (pl.in_world && pl.dist >= 0.0f) libc_snprintf(sub, sizeof(sub), "%.0fm away", pl.dist);
            else if (pl.ping > 0) libc_snprintf(sub, sizeof(sub), "%dms", pl.ping);
        }
        if (sub[0]) {
            nvg_FontSize(nvg, 11.0f);
            InsCol sc = ins_pal::text_dim();
            nvg_FillColor(nvg, &sc);
            draw_text(window, InsRect{rix + riw - 86.0f, cy + 1.0f, 86.0f, 16.0f}, 2, 0, sub);
        }
    }
    cy += 22.0f;

    // Action Buttons: [ search stats ]  [ report ]  [ party ]
    const float bgap = 6.0f;
    const float bw3 = ins_floorf((riw - bgap * 2.0f) / 3.0f);
    const char *qlabel = is_loading ? "loading..."
                       : ((has_cache && stats.status == HSTATS_OK) ? "refresh stats" : "search stats");
    if (ins_button(gui, window, qlabel, InsRect{rix, cy, bw3, 20.0f}, false)) {
        if (!is_loading) {
            PlayerList_QueryStats(g_list.selected_name, g_list.selected_uuid, 1);
        }
    }
    if (ins_button(gui, window, "report", InsRect{rix + bw3 + bgap, cy, bw3, 20.0f}, true)) {
        char cmd[96], nmsg[96];
        libc_snprintf(cmd, sizeof(cmd), "/report %s", g_list.selected_name);
        libc_snprintf(nmsg, sizeof(nmsg), "Sent %s", cmd);
        PlayerList_QueueCommand(cmd);
        Starline_PushNotification(STARLINE_NOTE_INFO, "LIST", nmsg, 2.5f);
    }
    if (ins_button(gui, window, "party", InsRect{rix + (bw3 + bgap) * 2.0f, cy, riw - (bw3 + bgap) * 2.0f, 20.0f}, false)) {
        char cmd[96], nmsg[96];
        libc_snprintf(cmd, sizeof(cmd), "/p %s", g_list.selected_name);
        libc_snprintf(nmsg, sizeof(nmsg), "Sent %s", cmd);
        PlayerList_QueueCommand(cmd);
        Starline_PushNotification(STARLINE_NOTE_INFO, "LIST", nmsg, 2.5f);
    }
    cy += 26.0f;

    // 3) Mode Sub-Tabs: BedWars | SkyWars
    const float tab_w = ins_floorf((riw - 6.0f) * 0.5f);
    const char *modes[2] = {"BedWars", "SkyWars"};
    for (int m = 0; m < 2; m++) {
        InsRect tr = {rix + (float)m * (tab_w + 6.0f), cy, m == 0 ? tab_w : (riw - tab_w - 6.0f), 20.0f};
        bool act = (g_list.mode_tab == m);
        bool hov = list_hovered(gui, tr);
        ins_fill_rect(nvg, tr.x, tr.y, tr.w, tr.h,
                      act ? ins_col(22, 22, 27, 255) : (hov ? ins_col(18, 18, 21, 255) : ins_col(12, 12, 14, 255)), 1.0f);
        InsCol tab_acc = ins_accent_at(gui, tr.x + tr.w * 0.5f, tr.y + tr.h * 0.5f);
        ins_stroke_rect(nvg, tr.x, tr.y, tr.w, tr.h,
                        act ? ins_scale_col(tab_acc, 0.7f, 0.9f) : ins_col(28, 28, 32, 255), 1.0f, 1.0f);
        if (act) {
            ins_accent_fill_rect(nvg, tr.x + 1.0f, tr.y + tr.h - 2.0f, tr.w - 2.0f, 2.0f, 0.0f, 1.0f, 1.0f);
        }
        if (list_clicked(gui, tr)) {
            g_list.mode_tab = m;
        }
        nvg_FontSize(nvg, 11.5f);
        set_draw_color(window, act ? 1 : 0);
        InsCol tc = act ? ins_pal::text_active() : (hov ? ins_pal::text() : ins_pal::text_dim());
        nvg_FillColor(nvg, &tc);
        draw_text(window, tr, 1, act ? 1 : 0, modes[m]);
        set_draw_color(window, 0);
    }
    cy += 26.0f;

    // 4) Stats Body Area
    float avail_h = (top_y + box_h) - cy - 10.0f;
    if (!has_cache || stats.status == HSTATS_IDLE) {
        nvg_FontSize(nvg, 11.5f);
        InsCol dc = ins_pal::text_dim();
        nvg_FillColor(nvg, &dc);
        draw_text(window, InsRect{rix, cy + avail_h * 0.42f, riw, 20.0f}, 1, 0,
                  g_list.apikey_buf[0] ? "Click 'search stats' to query Hypixel" : "Enter your Hypixel API key above");
        return;
    }
    if (stats.status == HSTATS_LOADING) {
        nvg_FontSize(nvg, 12.0f);
        nvg_FillColor(nvg, &accent);
        draw_text(window, InsRect{rix, cy + avail_h * 0.42f, riw, 20.0f}, 1, 0, "Querying api.hypixel.net...");
        return;
    }
    if (stats.status == HSTATS_NICKED) {
        nvg_FontSize(nvg, 12.0f);
        InsCol wc = ins_col(242, 196, 84, 255);
        nvg_FillColor(nvg, &wc);
        draw_text(window, InsRect{rix, cy + avail_h * 0.42f, riw, 20.0f}, 1, 0, "Not found on Hypixel (likely nicked)");
        return;
    }
    if (stats.status == HSTATS_ERROR) {
        nvg_FontSize(nvg, 11.5f);
        InsCol ec = ins_pal::danger();
        nvg_FillColor(nvg, &ec);
        draw_text(window, InsRect{rix, cy + avail_h * 0.42f, riw, 20.0f}, 1, 0,
                  stats.error_msg[0] ? stats.error_msg : "Query failed");
        return;
    }

    // 4x2 Stat Tile Grid
    const float ggap = 6.0f;
    const float cw = ins_floorf((riw - ggap) * 0.5f);
    const float cw_r = riw - cw - ggap;
    const float ch = ins_clampf(ins_floorf((avail_h - ggap * 3.0f) * 0.25f), 36.0f, 52.0f);

    char v0[48], v1[48], v2[48], v3[48], v4[48], v5[48], v6[48], v7[48];
    if (g_list.mode_tab == 0) {
        // ---- BedWars ----
        libc_snprintf(v0, sizeof(v0), "%d *", stats.bw_stars);
        libc_snprintf(v1, sizeof(v1), "%.2f", stats.bw_fkdr);
        libc_snprintf(v2, sizeof(v2), "%.1f%%", stats.bw_win_rate);
        libc_snprintf(v3, sizeof(v3), "%.2f", stats.bw_wlr);
        libc_snprintf(v4, sizeof(v4), "%lld / %lld", stats.bw_final_kills, stats.bw_final_deaths);
        libc_snprintf(v5, sizeof(v5), "%lld / %lld", stats.bw_wins, stats.bw_losses);
        libc_snprintf(v6, sizeof(v6), "%lld (%.2f)", stats.bw_beds_broken, stats.bw_bblr);
        if (stats.bw_has_winstreak) libc_snprintf(v7, sizeof(v7), "%lld", stats.bw_winstreak);
        else list_copy_str(v7, sizeof(v7), "Hidden");

        list_draw_stat_card(window, nvg, rix,           cy + (ch + ggap) * 0.0f, cw,   ch, "Stars",            v0, list_col_bw_star(stats.bw_stars));
        list_draw_stat_card(window, nvg, rix + cw+ggap, cy + (ch + ggap) * 0.0f, cw_r, ch, "FKDR",             v1, list_col_fkdr(stats.bw_fkdr));
        list_draw_stat_card(window, nvg, rix,           cy + (ch + ggap) * 1.0f, cw,   ch, "Win Rate",         v2, list_col_wr(stats.bw_win_rate));
        list_draw_stat_card(window, nvg, rix + cw+ggap, cy + (ch + ggap) * 1.0f, cw_r, ch, "WLR",              v3, list_col_fkdr(stats.bw_wlr * 1.5f));
        list_draw_stat_card(window, nvg, rix,           cy + (ch + ggap) * 2.0f, cw,   ch, "Finals (K / D)",   v4, ins_pal::text_active());
        list_draw_stat_card(window, nvg, rix + cw+ggap, cy + (ch + ggap) * 2.0f, cw_r, ch, "Wins / Losses",    v5, ins_pal::text_active());
        list_draw_stat_card(window, nvg, rix,           cy + (ch + ggap) * 3.0f, cw,   ch, "Beds (BBLR)",      v6, accent);
        list_draw_stat_card(window, nvg, rix + cw+ggap, cy + (ch + ggap) * 3.0f, cw_r, ch, "Winstreak",        v7,
                            stats.bw_has_winstreak ? ins_pal::online_green() : ins_pal::text_dim());
    } else {
        // ---- SkyWars ----
        libc_snprintf(v0, sizeof(v0), "Lv.%d", stats.sw_level);
        libc_snprintf(v1, sizeof(v1), "%.2f", stats.sw_kdr);
        libc_snprintf(v2, sizeof(v2), "%.1f%%", stats.sw_win_rate);
        libc_snprintf(v3, sizeof(v3), "%.2f", stats.sw_wlr);
        libc_snprintf(v4, sizeof(v4), "%lld / %lld", stats.sw_kills, stats.sw_deaths);
        libc_snprintf(v5, sizeof(v5), "%lld / %lld", stats.sw_wins, stats.sw_losses);
        libc_snprintf(v6, sizeof(v6), "%lld  (%.2f/g)", stats.sw_heads, stats.sw_kills_per_game);
        if (stats.sw_has_winstreak) libc_snprintf(v7, sizeof(v7), "%lld", stats.sw_winstreak);
        else list_copy_str(v7, sizeof(v7), "Hidden");

        list_draw_stat_card(window, nvg, rix,           cy + (ch + ggap) * 0.0f, cw,   ch, "SW Level",         v0, accent);
        list_draw_stat_card(window, nvg, rix + cw+ggap, cy + (ch + ggap) * 0.0f, cw_r, ch, "KDR",              v1, list_col_kdr(stats.sw_kdr));
        list_draw_stat_card(window, nvg, rix,           cy + (ch + ggap) * 1.0f, cw,   ch, "Win Rate",         v2, list_col_wr(stats.sw_win_rate));
        list_draw_stat_card(window, nvg, rix + cw+ggap, cy + (ch + ggap) * 1.0f, cw_r, ch, "WLR",              v3, list_col_kdr(stats.sw_wlr * 3.0f));
        list_draw_stat_card(window, nvg, rix,           cy + (ch + ggap) * 2.0f, cw,   ch, "Kills / Deaths",   v4, ins_pal::text_active());
        list_draw_stat_card(window, nvg, rix + cw+ggap, cy + (ch + ggap) * 2.0f, cw_r, ch, "Wins / Losses",    v5, ins_pal::text_active());
        list_draw_stat_card(window, nvg, rix,           cy + (ch + ggap) * 3.0f, cw,   ch, "Heads (Kills/G)",  v6, ins_col(242, 196, 84, 255));
        list_draw_stat_card(window, nvg, rix + cw+ggap, cy + (ch + ggap) * 3.0f, cw_r, ch, "Winstreak",        v7,
                            stats.sw_has_winstreak ? ins_pal::online_green() : ins_pal::text_dim());
    }
}
