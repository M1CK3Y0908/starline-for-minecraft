// Insomnia-style ImGui primitives for Starline Loader (exact palette & 3-ring geometry
// matching insomnia/src/menu/widgets.h and Starline/Starline ClickGUI).
#pragma once
#define IMGUI_DEFINE_MATH_OPERATORS
#include "imgui.h"
#include "imgui_internal.h"
#include <cmath>
#include <unordered_map>

namespace ins {

namespace col {
constexpr ImU32 window_bg       = IM_COL32(13, 13, 13, 255);
constexpr ImU32 border_dark     = IM_COL32(3, 2, 2, 255);
constexpr ImU32 border_light    = IM_COL32(36, 34, 33, 255);
constexpr ImU32 group_dark      = IM_COL32(0, 0, 0, 255);
constexpr ImU32 group_light     = IM_COL32(36, 36, 37, 255);
constexpr ImU32 line            = IM_COL32(180, 180, 185, 255);
constexpr ImU32 frame_border    = IM_COL32(0, 0, 0, 255);
constexpr ImU32 frame_top       = IM_COL32(20, 20, 20, 255);
constexpr ImU32 frame_bottom    = IM_COL32(17, 17, 17, 255);
constexpr ImU32 frame_top_hov   = IM_COL32(28, 28, 31, 255);
constexpr ImU32 frame_bot_hov   = IM_COL32(22, 22, 25, 255);
constexpr ImU32 field_bg        = IM_COL32(13, 15, 13, 255);
constexpr ImU32 box_off_top     = IM_COL32(18, 18, 18, 255);
constexpr ImU32 box_off_mid     = IM_COL32(20, 20, 20, 255);
constexpr ImU32 box_off_bot     = IM_COL32(17, 17, 17, 255);
constexpr ImU32 accent          = IM_COL32(180, 180, 208, 255);
constexpr ImU32 accent_hi       = IM_COL32(198, 198, 226, 255);
constexpr ImU32 accent_lo       = IM_COL32(120, 122, 154, 255);
constexpr ImU32 sel_top         = IM_COL32(166, 170, 204, 255);
constexpr ImU32 sel_mid         = IM_COL32(124, 130, 168, 255);
constexpr ImU32 sel_bot         = IM_COL32(86, 92, 118, 255);
constexpr ImU32 text            = IM_COL32(199, 199, 199, 255);
constexpr ImU32 text_active     = IM_COL32(255, 255, 255, 255);
constexpr ImU32 text_title      = IM_COL32(224, 224, 236, 255);
constexpr ImU32 text_dim        = IM_COL32(128, 128, 132, 255);
constexpr ImU32 text_tab        = IM_COL32(180, 180, 184, 255);
constexpr ImU32 text_group      = IM_COL32(186, 186, 198, 255);
constexpr ImU32 text_selected   = IM_COL32(10, 10, 20, 255);
constexpr ImU32 ok_col          = IM_COL32(134, 214, 156, 255);
constexpr ImU32 err_col         = IM_COL32(236, 98, 98, 255);
constexpr ImU32 warn_col        = IM_COL32(232, 190, 108, 255);
} // namespace col

static inline float EaseExp(float cur, float target, float speed, float dt) {
    float k = 1.0f - std::exp(-speed * (dt > 0.05f ? 0.05f : dt));
    return cur + (target - cur) * k;
}

static inline ImU32 MulAlpha(ImU32 c, float a) {
    int alpha = (int)(((c >> 24) & 0xFF) * ImClamp(a, 0.0f, 1.0f));
    return (c & 0x00FFFFFFu) | ((ImU32)alpha << 24);
}

static inline ImU32 LerpCol(ImU32 a, ImU32 b, float t) {
    ImVec4 va = ImGui::ColorConvertU32ToFloat4(a);
    ImVec4 vb = ImGui::ColorConvertU32ToFloat4(b);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(
        va.x + (vb.x - va.x) * t,
        va.y + (vb.y - va.y) * t,
        va.z + (vb.z - va.z) * t,
        va.w + (vb.w - va.w) * t));
}

static inline void DrawRing(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float r, ImU32 outer, ImU32 mid, ImU32 inner) {
    dl->AddRectFilled(p0, p1, outer, r);
    dl->AddRectFilled(ImVec2(p0.x + 1, p0.y + 1), ImVec2(p1.x - 1, p1.y - 1), mid, r > 1.0f ? r - 1.0f : 0.0f);
    dl->AddRectFilled(ImVec2(p0.x + 2, p0.y + 2), ImVec2(p1.x - 2, p1.y - 2), inner, r > 2.0f ? r - 2.0f : 0.0f);
}

static inline void DrawFrame(ImDrawList *dl, ImVec2 p0, ImVec2 p1, ImU32 top, ImU32 bot, ImU32 border = col::frame_border) {
    dl->AddRectFilled(p0, p1, border, 1.0f);
    dl->AddRectFilledMultiColor(ImVec2(p0.x + 1, p0.y + 1), ImVec2(p1.x - 1, p1.y - 1), top, top, bot, bot);
}

static inline void DrawAccentBar(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float alpha = 1.0f) {
    dl->AddRectFilled(p0, p1, MulAlpha(col::frame_border, alpha), 1.0f);
    float ym = std::floor((p0.y + p1.y) * 0.5f);
    ImVec2 i0(p0.x + 1, p0.y + 1), i1(p1.x - 1, p1.y - 1);
    dl->AddRectFilledMultiColor(i0, ImVec2(i1.x, ym),
                                MulAlpha(col::sel_top, alpha), MulAlpha(col::sel_top, alpha),
                                MulAlpha(col::sel_mid, alpha), MulAlpha(col::sel_mid, alpha));
    dl->AddRectFilledMultiColor(ImVec2(i0.x, ym), i1,
                                MulAlpha(col::sel_mid, alpha), MulAlpha(col::sel_mid, alpha),
                                MulAlpha(col::sel_bot, alpha), MulAlpha(col::sel_bot, alpha));
}

// Smooth per-ID hover animation helper
static inline float AnimHover(ImGuiID id, bool target, float speed = 16.0f) {
    static std::unordered_map<ImGuiID, float> s_anim;
    float &v = s_anim[id];
    v = EaseExp(v, target ? 1.0f : 0.0f, speed, ImGui::GetIO().DeltaTime);
    return v;
}

// Insomnia GroupBox: 3-ring rounded border, centered header title, 1px col::line separator
static inline void BeginGroupBox(const char *id, const char *title, ImVec2 pos, ImVec2 size, float alpha = 1.0f) {
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 p0(std::floor(pos.x), std::floor(pos.y));
    ImVec2 p1(p0.x + std::floor(size.x), p0.y + std::floor(size.y));

    DrawRing(dl, p0, p1, 6.0f,
             MulAlpha(col::group_dark, alpha),
             MulAlpha(col::group_light, alpha),
             MulAlpha(col::window_bg, alpha));
    dl->AddRectFilled(ImVec2(p0.x + 2, p0.y + 26), ImVec2(p1.x - 2, p0.y + 27), MulAlpha(col::line, alpha));

    ImVec2 ts = ImGui::CalcTextSize(title);
    dl->AddText(ImVec2(std::floor(p0.x + (size.x - ts.x) * 0.5f), std::floor(p0.y + (26.0f - ts.y) * 0.5f)),
                MulAlpha(col::text_group, alpha), title);

    ImGui::SetCursorScreenPos(ImVec2(p0.x + 12.0f, p0.y + 34.0f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    ImGui::BeginChild(id, ImVec2(size.x - 24.0f, size.y - 44.0f), 0, ImGuiWindowFlags_NoScrollbar);
}

static inline void BeginGroupBoxScroll(const char *id, const char *title, ImVec2 pos, ImVec2 size, float alpha = 1.0f) {
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 p0(std::floor(pos.x), std::floor(pos.y));
    ImVec2 p1(p0.x + std::floor(size.x), p0.y + std::floor(size.y));

    DrawRing(dl, p0, p1, 6.0f,
             MulAlpha(col::group_dark, alpha),
             MulAlpha(col::group_light, alpha),
             MulAlpha(col::window_bg, alpha));
    dl->AddRectFilled(ImVec2(p0.x + 2, p0.y + 26), ImVec2(p1.x - 2, p0.y + 27), MulAlpha(col::line, alpha));

    ImVec2 ts = ImGui::CalcTextSize(title);
    dl->AddText(ImVec2(std::floor(p0.x + (size.x - ts.x) * 0.5f), std::floor(p0.y + (26.0f - ts.y) * 0.5f)),
                MulAlpha(col::text_group, alpha), title);

    ImGui::SetCursorScreenPos(ImVec2(p0.x + 10.0f, p0.y + 33.0f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    ImGui::BeginChild(id, ImVec2(size.x - 20.0f, size.y - 42.0f), 0, ImGuiWindowFlags_AlwaysVerticalScrollbar);
}

static inline void EndGroupBox() {
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

// Insomnia Checkbox (14x14 square bevel box, lavender accent fill when ON)
static inline bool Checkbox(const char *label, bool *v) {
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImVec2 ts = ImGui::CalcTextSize(label);
    float h = 18.0f;
    float w = 22.0f + ts.x;
    ImGui::InvisibleButton(label, ImVec2(w, h));
    bool hov = ImGui::IsItemHovered();
    bool clicked = ImGui::IsItemClicked();
    if (clicked) *v = !*v;
    float ht = AnimHover(ImGui::GetItemID(), hov);

    float by = std::floor(p.y + (h - 14.0f) * 0.5f);
    ImVec2 b0(std::floor(p.x), by), b1(b0.x + 14.0f, by + 14.0f);
    dl->AddRectFilled(b0, b1, col::frame_border, 1.0f);
    if (*v) {
        ImU32 top = LerpCol(col::accent, col::accent_hi, ht * 0.5f);
        ImU32 bot = LerpCol(IM_COL32(165, 165, 195, 255), col::accent, ht * 0.5f);
        dl->AddRectFilledMultiColor(ImVec2(b0.x + 1, b0.y + 1), ImVec2(b1.x - 1, b1.y - 1), top, top, bot, bot);
    } else {
        ImU32 t = LerpCol(col::box_off_top, IM_COL32(28, 28, 32, 255), ht);
        ImU32 m = LerpCol(col::box_off_mid, IM_COL32(30, 30, 34, 255), ht);
        ImU32 b = LerpCol(col::box_off_bot, IM_COL32(24, 24, 28, 255), ht);
        dl->AddRectFilledMultiColor(ImVec2(b0.x + 1, b0.y + 1), ImVec2(b1.x - 1, b0.y + 7), t, t, m, m);
        dl->AddRectFilledMultiColor(ImVec2(b0.x + 1, b0.y + 7), ImVec2(b1.x - 1, b1.y - 1), m, m, b, b);
    }
    ImU32 tc = *v ? col::text_active : LerpCol(col::text, col::text_active, ht * 0.6f);
    dl->AddText(ImVec2(b0.x + 21.0f, std::floor(p.y + (h - ts.y) * 0.5f)), tc, label);
    return clicked;
}

// Insomnia framed button (primary = lavender accent gradient bar; secondary = dark gradient frame)
static inline bool Button(const char *label, ImVec2 size, bool primary = false, bool disabled = false) {
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    if (size.x <= 0.0f) size.x = ImGui::GetContentRegionAvail().x;
    if (size.y <= 0.0f) size.y = 26.0f;

    ImGui::InvisibleButton(label, size);
    bool hov = !disabled && ImGui::IsItemHovered();
    bool active = !disabled && ImGui::IsItemActive();
    bool clicked = !disabled && ImGui::IsItemClicked();
    float ht = AnimHover(ImGui::GetItemID(), hov);

    ImVec2 p0(std::floor(p.x), std::floor(p.y));
    ImVec2 p1(p0.x + std::floor(size.x), p0.y + std::floor(size.y));

    if (primary && !disabled) {
        float ym = std::floor((p0.y + p1.y) * 0.5f);
        ImU32 top = LerpCol(col::sel_top, col::accent_hi, ht * 0.6f);
        ImU32 mid = LerpCol(col::sel_mid, col::accent, ht * 0.4f);
        ImU32 bot = LerpCol(col::sel_bot, col::sel_mid, ht * 0.4f);
        if (active) { top = col::sel_mid; mid = col::sel_bot; }
        dl->AddRectFilled(p0, p1, col::frame_border, 1.0f);
        dl->AddRectFilledMultiColor(ImVec2(p0.x + 1, p0.y + 1), ImVec2(p1.x - 1, ym), top, top, mid, mid);
        dl->AddRectFilledMultiColor(ImVec2(p0.x + 1, ym), ImVec2(p1.x - 1, p1.y - 1), mid, mid, bot, bot);
        dl->AddRectFilled(ImVec2(p0.x + 1, p0.y + 1), ImVec2(p1.x - 1, p0.y + 2), IM_COL32(220, 224, 248, 80));
    } else {
        ImU32 top = LerpCol(col::frame_top, col::frame_top_hov, ht);
        ImU32 bot = LerpCol(col::frame_bottom, col::frame_bot_hov, ht);
        ImU32 bdr = LerpCol(col::frame_border, IM_COL32(62, 62, 74, 255), ht);
        DrawFrame(dl, p0, p1, top, bot, bdr);
    }

    const char *disp_end = ImGui::FindRenderedTextEnd(label);
    ImVec2 ts = ImGui::CalcTextSize(label, disp_end);
    ImU32 tc = disabled ? col::text_dim
                        : (primary ? col::text_selected : LerpCol(col::text, col::text_active, ht));
    dl->AddText(ImVec2(std::floor(p0.x + (size.x - ts.x) * 0.5f), std::floor(p0.y + (size.y - ts.y) * 0.5f)),
                tc, label, disp_end);
    return clicked;
}

// Insomnia labeled text input field
static inline bool InputField(const char *label, const char *id, char *buf, size_t buf_sz,
                              const char *hint, ImGuiInputTextFlags flags = 0, float custom_w = 0.0f) {
    ImDrawList *dl = ImGui::GetWindowDrawList();
    if (label && label[0]) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(col::text));
        ImGui::TextUnformatted(label);
        ImGui::PopStyleColor();
        ImGui::Dummy(ImVec2(0, 1));
    }

    float w = custom_w > 0.0f ? custom_w : ImGui::GetContentRegionAvail().x;
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImVec2 p1(p0.x + w, p0.y + 26.0f);

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 5));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(col::text_active));
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, ImGui::ColorConvertU32ToFloat4(col::text_dim));

    // Draw Insomnia bordered frame underneath input
    ImGuiID iid = ImGui::GetID(id);
    bool focused = (ImGui::GetActiveID() == iid);
    float ft = AnimHover(iid ^ 0x55AA1234u, focused, 18.0f);
    ImU32 bdr = LerpCol(col::group_light, col::accent, ft);
    dl->AddRectFilled(p0, p1, col::frame_border, 1.0f);
    dl->AddRectFilled(ImVec2(p0.x + 1, p0.y + 1), ImVec2(p1.x - 1, p1.y - 1), col::field_bg);
    dl->AddRect(ImVec2(p0.x + 1, p0.y + 1), ImVec2(p1.x - 1, p1.y - 1), bdr, 0.0f, 0, 1.0f);

    ImGui::SetNextItemWidth(w);
    bool enter = ImGui::InputTextWithHint(id, hint ? hint : "", buf, buf_sz, flags);

    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar(3);
    return enter;
}

// Insomnia framed progress bar with lavender gradient fill + shimmer animation
static inline void ProgressBar(float frac, const char *text, float time_sec) {
    ImDrawList *dl = ImGui::GetWindowDrawList();
    float w = ImGui::GetContentRegionAvail().x;
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImVec2 p1(p0.x + std::floor(w), p0.y + 18.0f);
    ImGui::Dummy(ImVec2(w, 18.0f));

    dl->AddRectFilled(p0, p1, col::frame_border, 1.0f);
    dl->AddRectFilledMultiColor(ImVec2(p0.x + 1, p0.y + 1), ImVec2(p1.x - 1, p1.y - 1),
                                IM_COL32(24, 24, 24, 255), IM_COL32(24, 24, 24, 255),
                                IM_COL32(16, 16, 16, 255), IM_COL32(16, 16, 16, 255));

    float fw = std::floor((w - 2.0f) * ImClamp(frac, 0.0f, 1.0f));
    if (fw > 0.0f) {
        ImVec2 f0(p0.x + 1, p0.y + 1), f1(p0.x + 1 + fw, p1.y - 1);
        dl->AddRectFilledMultiColor(f0, f1,
                                    IM_COL32(174, 174, 200, 255), IM_COL32(174, 174, 200, 255),
                                    IM_COL32(115, 117, 140, 255), IM_COL32(115, 117, 140, 255));
        // Subtle animated shimmer while in progress
        if (frac > 0.01f && frac < 0.99f) {
            float sx = std::fmod(time_sec * 110.0f, fw + 60.0f) - 30.0f;
            dl->PushClipRect(f0, f1, true);
            dl->AddRectFilledMultiColor(ImVec2(f0.x + sx, f0.y), ImVec2(f0.x + sx + 28.0f, f1.y),
                                        IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 45),
                                        IM_COL32(255, 255, 255, 45), IM_COL32(255, 255, 255, 0));
            dl->PopClipRect();
        }
    }

    if (text && text[0]) {
        ImVec2 ts = ImGui::CalcTextSize(text);
        ImVec2 tp(std::floor(p0.x + (w - ts.x) * 0.5f), std::floor(p0.y + (18.0f - ts.y) * 0.5f));
        dl->AddText(ImVec2(tp.x + 1, tp.y + 1), IM_COL32(0, 0, 0, 220), text);
        dl->AddText(tp, col::text_active, text);
    }
}

// Modern rounded status badge pill
static inline void BadgePill(ImDrawList *dl, ImVec2 pos, const char *text, ImU32 accent_col, float alpha = 1.0f,
                             ImFont *font = nullptr, float *out_w = nullptr) {
    if (font) ImGui::PushFont(font);
    ImVec2 ts = ImGui::CalcTextSize(text);
    const float px = 7.0f;
    const float h = ts.y + 4.0f;
    const float w = ts.x + px * 2.0f;
    ImVec2 p0(std::floor(pos.x), std::floor(pos.y));
    ImVec2 p1(p0.x + std::floor(w), p0.y + std::floor(h));
    ImVec4 av = ImGui::ColorConvertU32ToFloat4(accent_col);
    ImU32 bg = ImGui::ColorConvertFloat4ToU32(ImVec4(av.x * 0.20f, av.y * 0.20f, av.z * 0.20f, 0.90f * alpha));
    ImU32 bdr = ImGui::ColorConvertFloat4ToU32(ImVec4(av.x, av.y, av.z, 0.42f * alpha));
    dl->AddRectFilled(p0, p1, bg, h * 0.5f);
    dl->AddRect(p0, p1, bdr, h * 0.5f, 0, 1.0f);
    dl->AddText(ImVec2(p0.x + px, p0.y + 2.0f), MulAlpha(accent_col, alpha), text);
    if (font) ImGui::PopFont();
    if (out_w) *out_w = w;
}

// Sleek modern surface card (subtle dark elevation + thin border)
static inline void DrawCard(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float rounding = 5.0f,
                            ImU32 bg = IM_COL32(18, 18, 21, 255), ImU32 border = IM_COL32(38, 38, 44, 255),
                            float alpha = 1.0f) {
    dl->AddRectFilled(p0, p1, MulAlpha(bg, alpha), rounding);
    dl->AddRect(p0, p1, MulAlpha(border, alpha), rounding, 0, 1.0f);
}

// Inline toast banner (bottom overlay with smooth fade alpha)
static inline void ToastBanner(ImDrawList *dl, const char *msg, bool is_error, ImVec2 pos, float w, float alpha) {
    if (!msg || !msg[0] || alpha <= 0.01f) return;
    ImVec2 ts = ImGui::CalcTextSize(msg, nullptr, false, w - 22.0f);
    float h = ts.y + 10.0f;
    ImVec2 p0(std::floor(pos.x), std::floor(pos.y));
    ImVec2 p1(p0.x + std::floor(w), p0.y + std::floor(h));
    ImU32 stripe = MulAlpha(is_error ? col::err_col : col::ok_col, alpha);
    ImU32 bg = MulAlpha(is_error ? IM_COL32(30, 15, 17, 245) : IM_COL32(15, 27, 20, 245), alpha);
    ImU32 bdr = MulAlpha(is_error ? IM_COL32(95, 38, 42, 220) : IM_COL32(42, 88, 58, 220), alpha);
    dl->AddRectFilled(p0, p1, bg, 4.0f);
    dl->AddRect(p0, p1, bdr, 4.0f, 0, 1.0f);
    dl->AddRectFilled(ImVec2(p0.x + 1, p0.y + 3), ImVec2(p0.x + 3.5f, p1.y - 3), stripe, 1.5f);
    dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(),
                ImVec2(p0.x + 10.0f, p0.y + 5.0f), stripe, msg, nullptr, w - 18.0f);
}

// Inline status banner (error/success)
static inline void StatusBanner(const char *msg, bool is_error) {
    if (!msg || !msg[0]) return;
    ImDrawList *dl = ImGui::GetWindowDrawList();
    float w = ImGui::GetContentRegionAvail().x;
    ImVec2 ts = ImGui::CalcTextSize(msg, nullptr, false, w - 18.0f);
    float h = ts.y + 12.0f;
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImVec2 p1(p0.x + w, p0.y + h);
    ImGui::Dummy(ImVec2(w, h));

    ImU32 stripe = is_error ? col::err_col : col::ok_col;
    ImU32 bg = is_error ? IM_COL32(28, 14, 15, 255) : IM_COL32(14, 24, 18, 255);
    dl->AddRectFilled(p0, p1, col::frame_border, 2.0f);
    dl->AddRectFilled(ImVec2(p0.x + 1, p0.y + 1), ImVec2(p1.x - 1, p1.y - 1), bg, 1.0f);
    dl->AddRectFilled(ImVec2(p0.x + 1, p0.y + 1), ImVec2(p0.x + 3, p1.y - 1), stripe);
    dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(p0.x + 10, p0.y + 6), stripe, msg, nullptr, w - 16.0f);
}

} // namespace ins
