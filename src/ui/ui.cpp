// lang: C++17   file: ui.cpp   target: Windows 11, MSVC
// noir.wtf pixel-noir menu — full crime.cc/claudeai feature swap
// Replaces crime's lazyui-based ui.cpp; plugs into render_t::render_menu() via ui::render()

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#define IMGUI_DEFINE_MATH_OPERATORS
#include "ui.hpp"
#include "ref_fonts.hpp"
#include <imgui.h>
#include <imgui_internal.h>
#include <settings.h>
#include <features/keybind/keybind.h>
#include <features/spotify/spotify.h>
#include <cache/cache.h>
#include <memory/memory.h>
#include <Offsets/Offsets.hpp>
#include <game/game.h>
#include <gamesupport/gamesupport.h>

#include <features/esp/esp_preview.h>
#include <features/native_chams/NativeChams.h>
#include <features/highlight_chams/highlight_chams.h>

#include <cmath>
#include <cfloat>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <chrono>
#include <map>
#include <string>
#include <algorithm>
#include <vector>
#include <mutex>
#include <atomic>
#include <thread>
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <features/config/config.h>
#include <features/license/license.h>
#include <features/explorer/explorer.h>
#include <features/skinchanger/skinchanger.h>
#include <features/silentaim/raycast_silent.h>
#include <features/avatarmanager/avatarmanager.h>
#include <memory>
extern std::unique_ptr<AvatarManager> g_avatar_manager;  // defined in render.cpp — render.h has same extern

// ─── Palette (reference neutral dark + accent from settings) ────────────────
// Uniform window alpha — all surfaces share the same transparency level.
static constexpr float kA = 1.0f;   // fully opaque — uniform brightness on every surface

namespace T {
    static ImVec4 ACCENT{ 235 / 255.f, 35 / 255.f, 124 / 255.f, 1.f }; // synced from settings::ui::accent_color each frame
    static constexpr ImVec4 WINDOW{ 13 / 255.f,  14 / 255.f,  17 / 255.f, kA }; // root window fill
    static constexpr ImVec4 CARD{ 18 / 255.f,  20 / 255.f,  24 / 255.f, kA };   // card fill
    static constexpr ImVec4 RAISED{ 29 / 255.f,  30 / 255.f,  34 / 255.f, kA }; // raised control fill
    static constexpr ImVec4 HOVER{ 40 / 255.f,  42 / 255.f,  47 / 255.f, kA };  // hover fill
    static constexpr ImVec4 EDGE{ 38 / 255.f,  40 / 255.f,  44 / 255.f, 1.f };  // hairline / outline
    static constexpr ImVec4 KNOB{ 37 / 255.f,  38 / 255.f,  42 / 255.f, 1.f };
    static constexpr ImVec4 BRIGHT{ 243 / 255.f, 245 / 255.f, 249 / 255.f, 1.f };
    static constexpr ImVec4 LABEL{ 174 / 255.f, 175 / 255.f, 179 / 255.f, 1.f };
    static constexpr ImVec4 MUTED{ 119 / 255.f, 120 / 255.f, 124 / 255.f, 1.f };
    static constexpr ImVec4 FAINT{ 80 / 255.f,  81 / 255.f,  85 / 255.f, 1.f };
    static constexpr ImVec4 DARK{ 24 / 255.f,  25 / 255.f,  29 / 255.f, 1.f };
    static constexpr ImVec4 DANGER{ 244 / 255.f, 134 / 255.f, 142 / 255.f, 1.f };
    static constexpr ImVec4 SUCCESS{ 132 / 255.f, 204 / 255.f, 150 / 255.f, 1.f };
    // legacy aliases used throughout this file
    static constexpr ImVec4 GROUP = CARD;
    static constexpr ImVec4 CTRL = RAISED;
    static constexpr ImVec4 CTRLH = HOVER;
    static constexpr ImVec4 BORDER = EDGE;
    static constexpr ImVec4 TXT = BRIGHT;
    static constexpr ImVec4 DIM = MUTED;
    static constexpr ImVec4 GACC = LABEL;
    static constexpr ImVec4 RED = DANGER;
    static constexpr ImVec4 GREEN = SUCCESS;
}

// ─── Helpers ────────────────────────────────────────────────────────────────
static inline ImU32 U32(const ImVec4& c) { return ImGui::ColorConvertFloat4ToU32(c); }
static inline ImVec4 Lerp4(ImVec4 a, ImVec4 b, float t) {
    return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t };
}
static inline float Clamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }
// accent as ImU32 with a custom alpha (0-255) — any element using this follows the UI accent
static inline ImU32 AccA(int a) { ImVec4 c = T::ACCENT; c.w = (float)a / 255.f; return ImGui::ColorConvertFloat4ToU32(c); }
// lightened accent (for hover states), with a custom alpha
static inline ImU32 AccLight(int a) { ImVec4 c = Lerp4(T::ACCENT, ImVec4{ 1,1,1,1 }, 0.25f); c.w = (float)a / 255.f; return ImGui::ColorConvertFloat4ToU32(c); }
static inline ImU32 Mix32(ImU32 from, ImU32 to, float t) {
    return U32(Lerp4(ImGui::ColorConvertU32ToFloat4(from), ImGui::ColorConvertU32ToFloat4(to), t));
}
static inline ImU32 Mix32(ImU32 from, const ImVec4& to, float t) {
    return Mix32(from, U32(to), t);
}
// reference tone(): full colour while enabled, dimmed toward the card when disabled
static inline ImU32 Tone(ImU32 color, bool enabled, float disabledAmount = 0.63f) {
    return enabled ? color : Mix32(U32(T::CARD), color, disabledAmount);
}
static inline ImU32 Tone(const ImVec4& color, bool enabled, float disabledAmount = 0.63f) {
    return Tone(U32(color), enabled, disabledAmount);
}
// transparancy-aware surface colour: regular cards stay solid, transparent mode lets the scene through
static inline ImVec4 Surf(const ImVec4& c) {
    ImVec4 r = c;
    if (settings::ui::transparent) r.w *= 0.55f;
    return r;
}
static inline ImU32 OnAccent() {
    const float lum = 0.2126f * T::ACCENT.x + 0.7152f * T::ACCENT.y + 0.0722f * T::ACCENT.z;
    return lum > 0.55f ? U32(T::DARK) : IM_COL32(255, 255, 255, 255);
}
static float& HoverAnim(const char* id) {
    static std::map<std::string, float> g;
    return g[id];
}

// ─── Fonts / Lucide icon glyphs ──────────────────────────────────────────────
using RefFace = ui::ref_fonts::Face;
static ImFont* RefFont(RefFace face) {
    ImFont* f = ui::ref_fonts::get(face);
    return f ? f : ImGui::GetFont();
}
static void AddRefText(ImDrawList* dl, RefFace face, float size, ImVec2 pos, ImU32 col, const char* text) {
    if (!text || !text[0]) return;
    ImFont* f = ui::ref_fonts::get(face);
    if (f) dl->AddText(f, size, pos, col, text);
    else dl->AddText(pos, col, text);
}
static ImVec2 RefTextSize(RefFace face, float size, const char* text) {
    if (!text || !text[0]) return { 0.f, 0.f };
    ImFont* f = ui::ref_fonts::get(face);
    return f ? f->CalcTextSizeA(size, FLT_MAX, 0.f, text) : ImGui::CalcTextSize(text);
}
struct ScopedFont {
    bool pushed = false;
    ScopedFont(RefFace face, float size = 0.f) {
        if (ImFont* f = ui::ref_fonts::get(face)) { ImGui::PushFont(f, size); pushed = true; }
    }
    ~ScopedFont() { if (pushed) ImGui::PopFont(); }
    ScopedFont(const ScopedFont&) = delete;
    ScopedFont& operator=(const ScopedFont&) = delete;
};
// UTF-8 encoder for lucide private-use codepoints (avoids C++20 u8 literal char8_t issues)
static const char* Glyph(unsigned cp) {
    struct Slot { unsigned cp; char utf8[5]; };
    static Slot slots[96]{};
    for (auto& s : slots) if (s.cp == cp) return s.utf8;
    for (auto& s : slots) {
        if (s.cp != 0) continue;
        s.cp = cp;
        char* o = s.utf8;
        if (cp < 0x80) { *o++ = (char)cp; }
        else if (cp < 0x800) {
            *o++ = (char)(0xC0 | (cp >> 6));
            *o++ = (char)(0x80 | (cp & 0x3F));
        }
        else {
            *o++ = (char)(0xE0 | (cp >> 12));
            *o++ = (char)(0x80 | ((cp >> 6) & 0x3F));
            *o++ = (char)(0x80 | (cp & 0x3F));
        }
        *o = 0;
        return s.utf8;
    }
    return "";
}
namespace IC {
    static constexpr unsigned House = 0xE0F8, Crosshair = 0xE0B0, Zap = 0xE1B4, Eye = 0xE0BE, EyeOff = 0xE0BF;
    static constexpr unsigned Globe = 0xE0EB, Flame = 0xE0D7, Sliders = 0xE29A, Settings = 0xE158, Users = 0xE1A4;
    static constexpr unsigned User = 0xE19F, Activity = 0xE038, Timer = 0xE1E0, Gauge = 0xE1BF, Wifi = 0xE1AE;
    static constexpr unsigned Check = 0xE070, CircleCheck = 0xE226, ShieldCheck = 0xE1FF, Lock = 0xE10F, Search = 0xE155;
    static constexpr unsigned Code = 0xE097, Folder = 0xE0DC, FolderTree = 0xE340, ListTree = 0xE40D, Terminal = 0xE185;
    static constexpr unsigned Refresh = 0xE149, Trash = 0xE18E, Copy = 0xE0A2, Music = 0xE126;
    static constexpr unsigned Play = 0xE140, Pause = 0xE132, Send = 0xE156, CircleAlert = 0xE07B;
    static constexpr unsigned TriangleAlert = 0xE193, CircleX = 0xE088, ChevronDown = 0xE071, ChevronRight = 0xE073;
    static constexpr unsigned Sparkles = 0xE417, MousePointer = 0xE1C3, Server = 0xE157, Image = 0xE0F9;
    static constexpr unsigned Camera = 0xE068, Monitor = 0xE121, Cpu = 0xE0AD, Layers = 0xE104, Palette = 0xE1DD;
    static constexpr unsigned Key = 0xE102, Keyboard = 0xE284, CirclePlay = 0xE085, CircleDot = 0xE349;
    static constexpr unsigned Save = 0xE151, Load = 0xE0B6, FolderOpen = 0xE247, Power = 0xE144;
}

// ─── Reference surface helpers (card shadows, outlines, pills) ───────────────
static void RefShadow(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding) {
    // Measured against a dark backdrop at two-pixel intervals from the card.
    static constexpr int opacity[] = { 33, 23, 19, 16, 12, 8, 6 };
    for (int i = IM_ARRAYSIZE(opacity) - 1; i >= 0; --i) {
        const float spread = (float)((i + 1) * 2);
        dl->AddRectFilled({ a.x - spread, a.y - spread + 1.f }, { b.x + spread, b.y + spread + 1.f },
            IM_COL32(0, 0, 0, opacity[i]), rounding + spread);
    }
}
static void RefCard(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding = 18.f, bool shadow = true) {
    if (shadow) RefShadow(dl, a, b, rounding);
    dl->AddRectFilled(a, b, U32(Surf(T::CARD)), rounding);
    dl->AddRect(a, b, U32(T::EDGE), rounding, 0, 1.f);
}
static void RefPill(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 fill, ImU32 border = 0) {
    float r = (b.y - a.y) * 0.5f;
    dl->AddRectFilled(a, b, fill, r);
    if (border) dl->AddRect(a, b, border, r, 0, 1.f);
}
// popup style matching the reference combo/color popups
struct PopupStyle {
    bool fontPushed = false;
    explicit PopupStyle() {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.f, 6.f));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.f, 3.f));
        ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 9.f);
        ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.f);
        ImGui::PushStyleColor(ImGuiCol_PopupBg, U32(T::CARD));
        ImGui::PushStyleColor(ImGuiCol_Border, U32(T::EDGE));
        ImGui::PushStyleColor(ImGuiCol_Text, U32(T::BRIGHT));
        ImGui::PushStyleColor(ImGuiCol_Header, U32(T::RAISED));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, U32(T::HOVER));
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, U32(T::HOVER));
        if (ImFont* m = ui::ref_fonts::get(RefFace::Medium)) { ImGui::PushFont(m, 0.f); fontPushed = true; }
    }
    ~PopupStyle() {
        if (fontPushed) ImGui::PopFont();
        ImGui::PopStyleColor(6);
        ImGui::PopStyleVar(4);
    }
};
// Shared popup placement, matching the reference combo/swatch popups:
// opens under the row or flips above it when the viewport bottom is reached.
static void PlacePopup(float left, float cy, float gap, float width, float height) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 min = vp->WorkPos;
    const ImVec2 max{ min.x + vp->WorkSize.x, min.y + vp->WorkSize.y };
    ImVec2 pos{ left, cy + gap };
    pos.x = std::clamp(pos.x, min.x, std::max(min.x, max.x - width));
    const bool above = pos.y + height > max.y && (cy - gap - height) >= min.y;
    if (above) pos.y = cy - gap;
    ImGui::SetNextWindowPos(pos, ImGuiCond_Appearing, ImVec2(0.f, above ? 1.f : 0.f));
}
static std::string ShortenText(RefFace face, float size, const std::string& text, float maxWidth) {
    if (RefTextSize(face, size, text.c_str()).x <= maxWidth) return text;
    const float budget = maxWidth - RefTextSize(face, size, "...").x;
    std::string out = text;
    while (!out.empty() && RefTextSize(face, size, out.c_str()).x > budget) {
        size_t last = out.size() - 1;
        while (last && (static_cast<unsigned char>(out[last]) & 0xC0) == 0x80)
            --last;
        out.resize(last);
    }
    return out + "...";
}
// reference Ui::text(): y is the vertical centre, x is the left edge (or aligned)
static void RefText(ImDrawList* dl, RefFace face, float size, float x, float y, ImU32 col,
    const char* text, float align = 0.f) {
    if (!text || !text[0]) return;
    const float w = RefTextSize(face, size, text).x;
    dl->AddText(RefFont(face), size, { x - align * w, y - size * 0.5f }, col, text);
}
// Finish a widget row of height h; the next row starts h + 8 px below (32 px pitch for a 24 px row).
static void EndRefRow(ImVec2 p, float h) {
    ImGui::SetCursorScreenPos({ p.x, p.y + h });
    ImGui::Dummy({ 0.f, 1.f });
}

// ─── Window / nav state ─────────────────────────────────────────────────────
//  Menu visibility is driven by ui::g_menu_visible, which render_t::start_render()
//  sets after it toggles WS_EX_TRANSPARENT.  ui.cpp has NO INSERT handler — that
//  eliminates the dual-handler desync that blocked Roblox mouse input.
static int  g_tab = 0;   // 0=Home 1=Aimbot 2=Trigger 3=Silent 4=Visuals 5=World 6=Rage 7=Misc 8=Settings
static bool g_dex_enabled = false;  // dex explorer toggle
static bool s_rivals_rage_active = false;    // Rivals Rage: auto-find nearest, tp behind, kill
static bool          s_rg_tp_locked = false;
static math::vector3 s_rg_tp_lock_pos = {};
static uint64_t      s_rg_tp_lock_prim = 0;
static bool          s_rbot_tp_locked = false;
static math::vector3 s_rbot_tp_lock_pos = {};
static uint64_t      s_rbot_tp_lock_prim = 0;
// ─── Rage Bot keybind teleport ───────────────────────────────────────────────
static int  s_rbot_kb_activation = 1;   // 0=toggle 1=hold 2=always
static int  s_rbot_keybind = 0;
static bool s_rbot_kb_toggle_st = false; // toggle state

static constexpr float kW = 585.f;   // window size (-5px narrower)
static constexpr float kH = 735.f;   // (+5px taller)

// ─── ImGui Style helper ─────────────────────────────────────────────────────
static void apply_theme() {
    ImGuiStyle& s = ImGui::GetStyle();
    // reference neutral dark: rounded cards, pill buttons, slim borders
    s.WindowRounding = 18.f; s.ChildRounding = 18.f; s.FrameRounding = 7.f;
    s.ScrollbarRounding = 9.f; s.GrabRounding = 5.f; s.PopupRounding = 9.f;
    s.TabRounding = 7.f;
    s.WindowBorderSize = 0.f; s.FrameBorderSize = 0.f;
    s.ChildBorderSize = 1.f; s.PopupBorderSize = 1.f;
    s.WindowPadding = { 14.f,14.f }; s.FramePadding = { 9.f,5.f };
    s.ItemSpacing = { 8.f,7.f };  s.ItemInnerSpacing = { 6.f,4.f };
    s.CellPadding = { 4.f,3.f };
    s.ScrollbarSize = 6.f; s.GrabMinSize = 8.f;
    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg] = T::WINDOW;
    c[ImGuiCol_ChildBg] = ImVec4{ 0,0,0,0 };
    c[ImGuiCol_PopupBg] = T::CARD;
    c[ImGuiCol_MenuBarBg] = T::CARD;
    c[ImGuiCol_Border] = T::EDGE;
    c[ImGuiCol_BorderShadow] = ImVec4{ 0,0,0,0 };
    c[ImGuiCol_FrameBg] = T::RAISED;
    c[ImGuiCol_FrameBgHovered] = T::HOVER;
    c[ImGuiCol_FrameBgActive] = T::HOVER;
    c[ImGuiCol_Header] = T::RAISED;
    c[ImGuiCol_HeaderHovered] = T::HOVER;
    c[ImGuiCol_HeaderActive] = T::HOVER;
    c[ImGuiCol_Button] = T::RAISED;
    c[ImGuiCol_ButtonHovered] = T::HOVER;
    c[ImGuiCol_ButtonActive] = T::HOVER;
    c[ImGuiCol_SliderGrab] = T::ACCENT;
    c[ImGuiCol_SliderGrabActive] = Lerp4(T::ACCENT, { 1,1,1,1 }, 0.2f);
    c[ImGuiCol_CheckMark] = T::KNOB;
    c[ImGuiCol_Text] = T::BRIGHT;
    c[ImGuiCol_TextDisabled] = T::MUTED;
    c[ImGuiCol_TextSelectedBg] = ImVec4{ T::ACCENT.x, T::ACCENT.y, T::ACCENT.z, 0.35f };
    c[ImGuiCol_ScrollbarBg] = ImVec4{ 0,0,0,0 };
    c[ImGuiCol_ScrollbarGrab] = T::RAISED;
    c[ImGuiCol_ScrollbarGrabHovered] = T::HOVER;
    c[ImGuiCol_ScrollbarGrabActive] = T::LABEL;
    c[ImGuiCol_TitleBg] = T::CARD;
    c[ImGuiCol_TitleBgActive] = T::CARD;
    c[ImGuiCol_TitleBgCollapsed] = T::CARD;
    c[ImGuiCol_Separator] = T::EDGE;
    c[ImGuiCol_SeparatorHovered] = T::LABEL;
    c[ImGuiCol_SeparatorActive] = T::ACCENT;
    c[ImGuiCol_ResizeGrip] = T::RAISED;
    c[ImGuiCol_ResizeGripHovered] = T::HOVER;
    c[ImGuiCol_ResizeGripActive] = T::ACCENT;
    c[ImGuiCol_Tab] = T::RAISED;
    c[ImGuiCol_TabHovered] = T::HOVER;
    c[ImGuiCol_TabSelected] = T::HOVER;
    c[ImGuiCol_NavCursor] = T::LABEL;
    c[ImGuiCol_ModalWindowDimBg] = ImVec4{ 0,0,0,0.45f };
}

// ─── draw-list text helper ───────────────────────────────────────────────────
static void OText(ImDrawList* dl, ImVec2 pos, ImU32 col, const char* s) {
    dl->AddText(pos, col, s);
}

// ─── Widgets ────────────────────────────────────────────────────────────────
static void Sep() { ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing(); }

// ── reference check / toggle rows ───────────────────────────────────────────
// Default: 18x18 rounded check box with a dark tick, label on the right.
// Master "Enable…" rows use the reference pill toggle on the right edge.
static bool Checkbox(const char* id, const char* label, bool& v, float height = 18.f) {
    (void)height;
    ImGui::PushID(id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float th = ImGui::GetTextLineHeight();
    const char* lab = label ? label : "";
    const bool hasLabel = lab[0] != 0;
    ImVec2 p = ImGui::GetCursorScreenPos();
    float avail = ImGui::GetContentRegionAvail().x;
    if (avail < 60.f) avail = 60.f;
    bool changed = false;
    // 25px tall item + 7px ItemSpacing = the reference's 32px row pitch.
    const float rowH = std::max(25.f, th);
    const float cy = p.y + rowH * 0.5f;

    if (hasLabel && strncmp(lab, "Enable", 6) == 0) {
        // ── pill toggle (reference Ui::toggle), right-aligned track ──────────
        const float trackX = p.x + avail - 38.f;
        const float labW = RefTextSize(RefFace::Medium, 13.f, lab).x;

        ImGui::SetCursorScreenPos({ p.x, p.y - 0.5f });
        const bool labelPressed = ImGui::InvisibleButton("##label", { labW + 5.f, 26.f });
        ImGui::SetCursorScreenPos({ trackX - 2.f, p.y - 0.5f });
        const bool trackPressed = ImGui::InvisibleButton("##track", { 42.f, 26.f });
        const bool hover = ImGui::IsItemHovered();
        if (labelPressed || trackPressed) { v = !v; changed = true; }

        const float target = v ? 1.f : 0.f;
        const ImGuiID slideId = ImGui::GetID("position");
        ImGuiStorage* storage = ImGui::GetStateStorage();
        float position = storage->GetFloat(slideId, target);
        position = target + (position - target) * expf(-24.f * ImGui::GetIO().DeltaTime);
        if (fabsf(position - target) < 0.001f) position = target;
        storage->SetFloat(slideId, position);

        RefText(dl, RefFace::Medium, 13.f, p.x, cy + 1.f,
            Tone(v ? T::BRIGHT : T::MUTED, true), lab);
        const ImU32 trackCol = Tone(Mix32(hover ? U32(T::HOVER) : U32(T::RAISED),
            U32(T::ACCENT), position), true);
        dl->AddRectFilled({ trackX, cy - 11.f }, { trackX + 38.f, cy + 11.f }, trackCol, 11.f);
        const float knobX = trackX + 11.f + 16.f * position;
        const ImU32 knobCol = Tone(Mix32(IM_COL32(111, 112, 117, 255), U32(T::KNOB), position), true);
        dl->AddCircleFilled({ knobX, cy }, 8.5f, knobCol, 24);
        ImGui::PopID();
        return changed;
    }

    // ── check row (reference Ui::check) ──────────────────────────────────────
    const float labW = hasLabel ? RefTextSize(RefFace::Medium, 13.f, lab).x : 0.f;

    ImGui::SetCursorScreenPos({ p.x, p.y });
    if (ImGui::InvisibleButton("##cb", { labW + 31.f, rowH })) { v = !v; changed = true; }
    const bool hov = ImGui::IsItemHovered();

    const ImU32 surface = v ? Tone(U32(T::ACCENT), true, 0.29f) : Tone(U32(hov ? T::HOVER : T::RAISED), true);
    dl->AddRectFilled({ p.x, cy - 9.f }, { p.x + 18.f, cy + 9.f }, surface, 5.5f);
    if (v) {
        const ImVec2 pts[] = {
            { p.x + 9.f - 4.9f, cy },
            { p.x + 9.f - 1.5f, cy + 3.3f },
            { p.x + 9.f + 5.2f, cy - 4.0f },
        };
        dl->AddPolyline(pts, 3, U32(T::KNOB), ImDrawFlags_None, 1.9f);
    }
    else {
        dl->AddRect({ p.x, cy - 9.f }, { p.x + 18.f, cy + 9.f }, U32(T::EDGE), 5.5f, 0, 1.f);
    }
    if (hasLabel)
        RefText(dl, RefFace::Medium, 13.f, p.x + 28.f, cy + 1.f,
            Tone(v ? T::BRIGHT : T::MUTED, true), lab);

    ImGui::PopID();
    return changed;
}

// ── reference slider row: label + value, slim track 22 px below, round handle
static bool SliderFImpl(const char* id, const char* label, float& v, float lo, float hi,
    const char* fmt, bool is_int) {
    ImGui::PushID(id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float th = ImGui::GetTextLineHeight();
    float avail = ImGui::GetContentRegionAvail().x;
    if (avail < 40.f) avail = 40.f;
    ImVec2 p = ImGui::GetCursorScreenPos();
    const float textCy = p.y + th * 0.5f;
    const float cy = textCy + 22.f;
    const float left = p.x + 5.f;
    const float right = p.x + avail - 5.f;

    bool changed = false;
    ImGui::SetCursorScreenPos({ p.x, cy - 11.f });
    ImGui::InvisibleButton("##sl", { avail, 22.f });
    const bool active = ImGui::IsItemActive();
    if (active && right > left) {
        const float t = Clamp01((ImGui::GetIO().MousePos.x - left) / (right - left));
        float nv = lo + (hi - lo) * t;
        if (is_int) nv = (float)((int)(nv + 0.5f));
        if (nv != v) { v = nv; changed = true; }
    }
    if (v < lo) v = lo;
    if (v > hi) v = hi;

    const float frac = (hi > lo) ? Clamp01((v - lo) / (hi - lo)) : 0.f;
    std::string akey = std::string(id) + "##slfrac";
    float& disp = HoverAnim(akey.c_str());
    const float dt = ImGui::GetIO().DeltaTime;
    if (active) disp = frac;
    else {
        disp += (frac - disp) * Clamp01(dt * 14.f);
        if (fabsf(disp - frac) < 0.0015f) disp = frac;
    }
    if (disp < 0.f) disp = 0.f;
    if (disp > 1.f) disp = 1.f;

    if (label && label[0])
        RefText(dl, RefFace::Regular, 13.f, p.x, textCy, Tone(T::LABEL, true), label);
    char val[64];
    snprintf(val, sizeof(val), fmt, v);
    RefText(dl, RefFace::Medium, 13.f, p.x + avail, textCy, Tone(T::MUTED, true), val, 1.f);

    dl->AddRectFilled({ left, cy - 3.f }, { right, cy + 3.f }, U32(T::EDGE), 2.f);
    if (disp > 0.001f && right > left)
        dl->AddRectFilled({ left, cy - 3.f }, { left + (right - left) * disp, cy + 3.f },
            U32(T::ACCENT), 2.f);

    const float cx = left + (right - left) * disp;
    dl->AddCircleFilled({ cx, cy + 0.75f }, 7.5f, IM_COL32(0, 0, 0, 80), 24);
    dl->AddCircleFilled({ cx, cy }, 7.f, IM_COL32(255, 255, 255, 255), 24);
    dl->AddCircleFilled({ cx, cy }, 2.35f, U32(T::DARK), 16);

    ImGui::PopID();
    return changed;
}
static bool SliderF(const char* id, const char* label, float& v, float lo, float hi, const char* fmt = "%.2f") {
    return SliderFImpl(id, label, v, lo, hi, fmt, false);
}
static bool SliderI(const char* id, const char* label, int& v, int lo, int hi) {
    float f = (float)v;
    bool r = SliderFImpl(id, label, f, (float)lo, (float)hi, "%.0f", true);
    v = (int)(f + (f < 0.f ? -0.5f : 0.5f));
    return r;
}

// ── reference choice row: label left, rounded select field right, popup list ─
static bool ComboI(const char* id, const char* label, const char* const* items, int cnt, int& v) {
    ImGui::PushID(id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float avail = ImGui::GetContentRegionAvail().x;
    if (avail < 60.f) avail = 60.f;
    ImVec2 p = ImGui::GetCursorScreenPos();
    const bool hasLabel = label && label[0];
    const float labW = hasLabel ? RefTextSize(RefFace::Regular, 13.f, label).x : 0.f;
    float fieldWidth = std::min(124.f, avail);
    const float fitWidth = avail - labW - 8.f;
    if (fieldWidth > fitWidth) fieldWidth = std::max(64.f, fitWidth);
    if (fieldWidth > avail) fieldWidth = avail;
    const float left = p.x + avail - fieldWidth;
    const float cy = p.y + 12.f;   // 24 px row, 32 px pitch

    if (hasLabel)
        RefText(dl, RefFace::Regular, 13.f, p.x, cy + 1.f, Tone(T::LABEL, true), label);

    std::string preview = (v >= 0 && v < cnt && items && items[v]) ? items[v] : "None";
    preview = ShortenText(RefFace::Regular, 13.f, preview, std::max(20.f, fieldWidth - 30.f));

    ImGui::SetCursorScreenPos({ left, cy - 12.f });
    if (ImGui::InvisibleButton("##choices", { fieldWidth, 24.f }))
        ImGui::OpenPopup("##list");
    const bool hover = ImGui::IsItemHovered();
    dl->AddRectFilled({ left, cy - 12.f }, { left + fieldWidth, cy + 12.f },
        Tone(hover ? U32(T::HOVER) : U32(T::RAISED), true), 8.f);
    RefText(dl, RefFace::Regular, 13.f, left + 9.f, cy + 1.f, Tone(T::BRIGHT, true), preview.c_str());
    const float cx = left + fieldWidth - 12.f;
    const ImVec2 chevron[] = {
        { cx - 3.2f, cy - 1.5f }, { cx, cy + 1.5f }, { cx + 3.2f, cy - 1.5f }
    };
    dl->AddPolyline(chevron, 3, Tone(T::MUTED, true), ImDrawFlags_None, 1.f);

    bool changed = false;
    if (ImGui::IsPopupOpen("##list")) {
        PopupStyle ps;
        PlacePopup(left, cy, 15.f, fieldWidth, 12.f + 24.f * (float)cnt);
        ImGui::SetNextWindowSizeConstraints({ fieldWidth, 0.f }, { FLT_MAX, FLT_MAX });
        if (ImGui::BeginPopup("##list")) {
            for (int i = 0; i < cnt; ++i) {
                const bool selected = (i == v);
                if (ImGui::Selectable(items[i], selected, ImGuiSelectableFlags_None, { 0.f, 21.f })) {
                    v = i;
                    changed = true;
                }
                if (selected) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndPopup();
        }
    }
    ImGui::SetCursorScreenPos({ p.x, p.y + 24.f });
    ImGui::Dummy({ 0.f, 1.f });
    ImGui::PopID();
    return changed;
}

// ── reference swatch: 23x14 rounded chip with alpha checker + picker popup ──
// With a label: label left, chip flush right on a 32 px row.
// Empty label (inline): chip sits on the current SameLine row, right after the
// previous control, and leaves the ImGui line cursor there for further SameLine.
static bool ColorChip(const char* id, const char* label, float col[4]) {
    ImGui::PushID(id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool hasLabel = label && label[0];
    const float avail = ImGui::GetContentRegionAvail().x;
    ImVec2 p = ImGui::GetCursorScreenPos();
    float cy, sx;
    if (hasLabel) {
        cy = p.y + 12.f;
        sx = p.x + std::max(avail, 23.f) - 23.f;
        RefText(dl, RefFace::Regular, 13.f, p.x, cy + 1.f, Tone(T::LABEL, true), label);
    }
    else {
        // Inline: align vertically to the previous item's row, start at cursor.
        const ImVec2 rmin = ImGui::GetItemRectMin();
        const ImVec2 rsz = ImGui::GetItemRectSize();
        cy = (rsz.y > 1.f) ? (rmin.y + rsz.y * 0.5f) : (p.y + 12.5f);
        sx = p.x + 1.f;
    }

    const ImU32 u32 = ImGui::ColorConvertFloat4ToU32({ col[0], col[1], col[2], col[3] });
    const float opacity = (float)((u32 >> IM_COL32_A_SHIFT) & 0xFF) / 255.f;

    ImGui::SetCursorScreenPos({ sx - 1.f, cy - 10.f });
    const bool clicked = ImGui::InvisibleButton("##sw", { 25.f, 20.f });
    const bool hover = ImGui::IsItemHovered();
    if (clicked) ImGui::OpenPopup("##picker");

    constexpr float w = 23.f, h = 14.f;
    const float top = cy - h * 0.5f;
    const ImU32 solid = u32 | IM_COL32_A_MASK;
    dl->AddRectFilled({ sx, top }, { sx + w, top + h },
        Tone(Mix32(U32(T::DARK), solid, opacity), true), 4.f);
    if (opacity < 1.f) {
        const ImU32 light = Tone(Mix32(IM_COL32(108, 110, 120, 255), solid, opacity), true);
        for (int row = 0; row < 4; ++row) {
            for (int c = row % 2; c < 6; c += 2) {
                ImDrawFlags corners = ImDrawFlags_None;
                if (row == 0 && c == 0) corners |= ImDrawFlags_RoundCornersTopLeft;
                if (row == 3 && c == 5) corners |= ImDrawFlags_RoundCornersBottomRight;
                const float dx = (float)c * 4.f, dy = (float)row * 4.f;
                dl->AddRectFilled({ sx + dx, top + dy },
                    { sx + std::min(dx + 4.f, w), top + std::min(dy + 4.f, h) },
                    light, corners ? 4.f : 0.f, corners);
            }
        }
    }
    if (hover) dl->AddRect({ sx, top }, { sx + w, top + h }, U32(T::LABEL), 4.f, 0, 1.f);

    bool changed = false;
    if (ImGui::IsPopupOpen("##picker")) {
        PopupStyle ps;
        PlacePopup(sx + w - 212.f, cy, 12.f, 212.f, 240.f);
        if (ImGui::BeginPopup("##picker")) {
            ImGui::SetNextItemWidth(200.f);
            ImVec4 rgba = ImGui::ColorConvertU32ToFloat4(u32);
            if (ImGui::ColorPicker4("##rgba", &rgba.x,
                ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_NoSidePreview |
                ImGuiColorEditFlags_DisplayRGB | ImGuiColorEditFlags_NoLabel)) {
                col[0] = rgba.x; col[1] = rgba.y; col[2] = rgba.z; col[3] = rgba.w;
                changed = true;
            }
            ImGui::EndPopup();
        }
    }

    if (hasLabel) {
        // 24 px row + 1 px filler + 7 px spacing = 32 px pitch (reference).
        ImGui::SetCursorScreenPos({ p.x, p.y + 24.f });
        ImGui::Dummy({ 0.f, 1.f });
    }
    ImGui::PopID();
    return changed;
}

// reference group card: neutral rounded card with Semibold title; nested groups indent
static int g_grp_depth = 0;
static void GBegin(const char* label) {
    if (g_grp_depth == 0) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, Surf(T::CARD));
        ImGui::PushStyleColor(ImGuiCol_Border, U32(T::EDGE));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 18.f);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 14.f, 14.f });
        float avail = ImGui::GetContentRegionAvail().x;
        ImGui::BeginChild(label, { avail, 0.f },
            ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Border | ImGuiChildFlags_AlwaysUseWindowPadding);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 tp = ImGui::GetCursorScreenPos();
        RefText(dl, RefFace::SemiBold, 14.f, tp.x, tp.y + 8.f, U32(T::BRIGHT), label);
        // Reserve the title block so the card grows with it and content starts below.
        ImGui::Dummy({ std::max(1.f, ImGui::GetContentRegionAvail().x), 18.f });
    }
    else {
        // inner group — indent only
        ImGui::Indent(8.f);
        ScopedFont sf(RefFace::SemiBold);
        ImGui::TextColored(T::LABEL, "%s", label);
        ImGui::Indent(4.f);
    }
    ++g_grp_depth;
}
static void GEnd() {
    --g_grp_depth;
    if (g_grp_depth == 0) {
        ImGui::Spacing();
        ImGui::EndChild();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(2);
        ImGui::Spacing();
    }
    else {
        ImGui::Unindent(4.f);
        ImGui::Unindent(8.f);
    }
}

// Keybind widget — shows current key name, click to capture
static void vk_to_name(int vk, char* buf, size_t sz) {
    if (vk == 0) { snprintf(buf, sz, "None"); return; }
    switch (vk) {
    case VK_LBUTTON:  snprintf(buf, sz, "LMB");   return;
    case VK_RBUTTON:  snprintf(buf, sz, "RMB");   return;
    case VK_MBUTTON:  snprintf(buf, sz, "MMB");   return;
    case VK_XBUTTON1: snprintf(buf, sz, "MB4");   return;
    case VK_XBUTTON2: snprintf(buf, sz, "MB5");   return;
    default: break;
    }
    UINT sc = MapVirtualKeyA((UINT)vk, MAPVK_VK_TO_VSC);
    if (sc) {
        LONG lp = (LONG)((sc & 0xFF) << 16);
        // Extended-key flag for nav/arrow/numlock keys so GetKeyNameTextA names them correctly.
        switch (vk) {
        case VK_INSERT: case VK_DELETE: case VK_HOME: case VK_END:
        case VK_PRIOR:  case VK_NEXT:   case VK_UP:   case VK_DOWN:
        case VK_LEFT:   case VK_RIGHT:  case VK_NUMLOCK:
        case VK_DIVIDE: case VK_RCONTROL: case VK_RMENU:
            lp |= (1L << 24); break;
        default: break;
        }
        if (GetKeyNameTextA(lp, buf, (int)sz) > 0)
            return;
    }
    snprintf(buf, sz, "0x%02X", vk);
}

// reference keybind: label left, right-aligned 20 px pill-ish key box
static void KeyBindVk(const char* id, const char* label, int& vk) {
    static const char* s_capturing_id = nullptr;
    static bool        s_capture_armed = false;   // wait for the opening click to be released

    char preview[64];
    vk_to_name(vk, preview, sizeof(preview));
    const bool wasCapturing = (s_capturing_id == id);

    ImGui::PushID(id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float avail = ImGui::GetContentRegionAvail().x;
    if (avail < 60.f) avail = 60.f;
    ImVec2 p = ImGui::GetCursorScreenPos();
    const float cy = p.y + 12.f;
    const float labW = (label && label[0]) ? RefTextSize(RefFace::Regular, 13.f, label).x : 0.f;

    const char* shown = wasCapturing ? "..." : preview;
    float boxw = std::max(52.f, RefTextSize(RefFace::Medium, 12.5f, shown).x + 18.f);
    // Keep the box width stable across preview <-> "..." by also sizing for the key name.
    boxw = std::max(boxw, std::max(52.f, RefTextSize(RefFace::Medium, 12.5f, preview).x + 18.f));
    const float maxBox = std::max(34.f, avail - labW - 8.f);
    if (boxw > maxBox) boxw = maxBox;
    const float bx = p.x + avail - boxw;

    if (label && label[0])
        RefText(dl, RefFace::Regular, 13.f, p.x, cy + 1.f, Tone(T::LABEL, true), label);

    ImGui::SetCursorScreenPos({ bx, cy - 10.f });
    ImGui::InvisibleButton("##kb", { boxw, 20.f });
    const bool hover = ImGui::IsItemHovered();
    if (ImGui::IsItemClicked()) { s_capturing_id = id; s_capture_armed = false; }

    // Capture loop (arming preserved from the original implementation).
    if (wasCapturing) {
        // Arm only after the mouse button that opened the capture is released —
        // otherwise the opening LMB is instantly captured and rebinding breaks.
        bool mouse_down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) ||
            (GetAsyncKeyState(VK_RBUTTON) & 0x8000) ||
            (GetAsyncKeyState(VK_MBUTTON) & 0x8000);
        if (!s_capture_armed) {
            if (!mouse_down) s_capture_armed = true;
        }
        else {
            for (int k = 1; k < 256; ++k) {
                if (k == VK_ESCAPE) {
                    if (GetAsyncKeyState(k) & 0x8000) { vk = 0; s_capturing_id = nullptr; break; }
                    continue;
                }
                if (GetAsyncKeyState(k) & 0x8000) { vk = k; s_capturing_id = nullptr; break; }
            }
        }
    }

    const bool listening = (s_capturing_id == id);
    const char* name = listening ? "..." : preview;
    const std::string display = ShortenText(RefFace::Medium, 12.5f, name, std::max(8.f, boxw - 5.f));

    dl->AddRectFilled({ bx, cy - 10.f }, { bx + boxw, cy + 10.f },
        Tone((hover || listening) ? U32(T::HOVER) : U32(T::RAISED), true), 5.f);
    if (listening)
        dl->AddRect({ bx, cy - 10.f }, { bx + boxw, cy + 10.f }, U32(T::MUTED), 5.f, 0, 1.f);
    RefText(dl, RefFace::Medium, 12.5f, bx + boxw * 0.5f + 1.f, cy, U32(T::LABEL),
        display.c_str(), 0.5f);
    if (hover && display != name) ImGui::SetItemTooltip("%s", name);

    ImGui::SetCursorScreenPos({ p.x, p.y + 24.f });
    ImGui::Dummy({ 0.f, 1.f });
    ImGui::PopID();
}

// ── reference pill action button (Ui::button) ───────────────────────────────
enum class RefBtnKind { Normal, Primary, Danger };
static bool RefButton(const char* label_id, float w, float h, RefBtnKind kind = RefBtnKind::Normal,
    const char* glyph = nullptr, float fontSize = 13.f)
{
    const char* hash = strstr(label_id, "##");
    const size_t n = hash ? static_cast<size_t>(hash - label_id) : strlen(label_id);
    char label[96];
    const size_t copy = std::min(n, sizeof(label) - 1);
    memcpy(label, label_id, copy);
    label[copy] = '\0';

    ImGui::PushID(label_id);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton("##btn", { w, h }, ImGuiButtonFlags_EnableNav);
    const bool disabled = (ImGui::GetItemFlags() & ImGuiItemFlags_Disabled) != 0;
    const bool hover = !disabled && ImGui::IsItemHovered();
    ImGui::PopID();

    const ImU32 bg = kind == RefBtnKind::Primary
        ? (hover ? Mix32(U32(T::ACCENT), IM_COL32(255, 255, 255, 255), 0.35f) : U32(T::ACCENT))
        : (hover ? U32(T::HOVER) : U32(T::RAISED));
    const ImU32 fg = disabled ? U32(T::FAINT)
        : kind == RefBtnKind::Primary ? U32(T::DARK)
        : kind == RefBtnKind::Danger ? U32(T::DANGER)
        : U32(T::LABEL);

    dl->AddRectFilled(p, { p.x + w, p.y + h }, bg, h * 0.5f);
    const float cy = p.y + h * 0.5f;
    const float labelW = RefTextSize(RefFace::Medium, fontSize, label).x;
    const float iconSize = fontSize + 1.f;
    const bool hasGlyph = glyph && glyph[0] && (labelW + iconSize + 7.f <= w - 8.f);
    const float iconW = hasGlyph ? iconSize : 0.f;
    const float textAvail = std::max(8.f, w - 10.f - (hasGlyph ? iconW + 7.f : 0.f));
    const std::string shownLabel = labelW > textAvail
        ? ShortenText(RefFace::Medium, fontSize, label, textAvail) : std::string(label);
    const float shownW = labelW > textAvail
        ? RefTextSize(RefFace::Medium, fontSize, shownLabel.c_str()).x : labelW;
    float sx = p.x + (w - (shownW + (hasGlyph ? iconW + 7.f : 0.f))) * 0.5f;
    if (hasGlyph) {
        RefText(dl, RefFace::Icon, iconSize, sx + iconW * 0.5f, cy, fg, glyph, 0.5f);
        sx += iconW + 7.f;
    }
    RefText(dl, RefFace::Medium, fontSize, sx, cy + 1.f, fg, shownLabel.c_str());
    return clicked && !disabled;
}

// ── reference text input (Ui::input): rounded raised field + save glyph ─────
static bool RefInput(const char* id, char* buf, size_t capacity, float h = 30.f,
    ImGuiInputTextFlags flags = 0, const char* hint = nullptr)
{
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float avail = std::max(60.f, ImGui::GetContentRegionAvail().x);
    const ImVec2 p = ImGui::GetCursorScreenPos();

    dl->AddRectFilled(p, { p.x + avail, p.y + h }, U32(Surf(T::RAISED)), 8.f);
    RefText(dl, RefFace::Icon, 14.f, p.x + 16.f, p.y + h * 0.5f, U32(T::FAINT), Glyph(IC::Save), 0.5f);

    ImGui::PushID(id);
    ImGui::SetCursorScreenPos(p);
    const bool iconClicked = ImGui::InvisibleButton("##icon", { 25.f, h }, ImGuiButtonFlags_EnableNav);
    ImGui::PopID();
    if (iconClicked)
        ImGui::SetKeyboardFocusHere();

    ImGui::SetCursorScreenPos({ p.x + 25.f, p.y });
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.f, 0.f, 0.f, 0.f));
    ImGui::PushStyleColor(ImGuiCol_Text, U32(T::BRIGHT));
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, U32(T::FAINT));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, { 7.f, (h - 13.f) * 0.5f });
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.f);
    ImGui::SetNextItemWidth(std::max(1.f, avail - 25.f));
    bool result;
    {
        ScopedFont sf(RefFace::Medium, 13.f);
        if (hint)
            result = ImGui::InputTextWithHint(id, hint, buf, capacity, flags);
        else
            result = ImGui::InputText(id, buf, capacity, flags);
    }
    const bool active = ImGui::IsItemActive();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);
    if (active)
        dl->AddRect(p, { p.x + avail, p.y + h }, U32(T::MUTED), 8.f, 0, 1.f);
    return result;
}

// ─── Constant arrays ────────────────────────────────────────────────────────
static const char* kPartNames[] = { "Head","HumanoidRootPart","Torso","Left Arm","Right Arm","Left Leg","Right Leg","Nearest" };
static const int   kPartCount = 8;
static const char* kSmoothStyle[] = { "Linear","Ease","Bezier" };
static const int   kSmoothCount = 3;
static const char* kAimMode[] = { "Mouse","Camera" };
static const int   kAimCount = 2;
static const char* kActMode[] = { "Toggle","Hold","Always" };
static const int   kActCount = 3;
static const char* kBoxType[] = { "Full","Corner" };
static const int   kBoxCount = 2;
static const char* kFillStyle[] = { "Full", "Corner to Corner", "Bottom to Top" };
static const int   kFillStyleCnt = 3;
static const char* kNameType[] = { "Ingame","Display","Username" };
static const int   kNameTypeCount = 3;
static const char* kNameDisp[] = { "Normal","Outlined","Shadowed" };
static const int   kNameDispCount = 3;
static const char* kDistMeas[] = { "Studs","Feet","Meters" };
static const int   kDistMeasCount = 3;
static const char* kTrcOrigin[] = { "Bottom","Top","Center" };
static const int   kTrcOriginCnt = 3;
static const char* kSepType[] = { " | "," - "," / "," :: ","  " };
static const int   kSepCount = 5;
static const char* kHitsoundType[] = { "Default","Roblox","Custom" };
static const int   kHitsoundTypeCnt = 3;
static const char* kSpeedMode[] = { "Velocity","BodyForce","WalkSpeed" };
static const int   kSpeedModeCount = 3;
static const char* kFlyMode[] = { "BodyVelocity","LinearVelocity" };
static const int   kFlyModeCount = 2;
static const char* kOrbitType[] = { "Player","Target","Fixed Point" };
static const int   kOrbitTypeCnt = 3;
static const char* kEspFont[] = { "Tahoma","SP7","Arial" };
static const int   kEspFontCount = 3;
static const char* kFireMode[] = { "Click","Hold" };
static const int   kFireModeCount = 2;

// ─── Tab content: HOME ──────────────────────────────────────────────────────
static void TabHome() {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float avail = ImGui::GetContentRegionAvail().x;

    // ── time-based greeting ──────────────────────────────────────────────────
    const char* greeting_word = "good evening";
    {
        auto sys_now = std::chrono::system_clock::now();
        auto tt = std::chrono::system_clock::to_time_t(sys_now);
        tm lt; localtime_s(&lt, &tt);
        if (lt.tm_hour < 12)       greeting_word = "good morning";
        else if (lt.tm_hour < 18)  greeting_word = "good afternoon";
    }

    // ── merged greeting + license card ───────────────────────────────────────
    ImGui::PushStyleColor(ImGuiCol_ChildBg, Surf(T::CARD));
    ImGui::PushStyleColor(ImGuiCol_Border, U32(T::EDGE));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 18.f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 14.f, 14.f });
    ImGui::BeginChild("##home_greeting_license", { avail, 0.f },
        ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Border | ImGuiChildFlags_AlwaysUseWindowPadding);
    {
        ImDrawList* ldl = ImGui::GetWindowDrawList();
        {
            const ImVec2 hp = ImGui::GetCursorScreenPos();
            const float lavail = std::max(60.f, ImGui::GetContentRegionAvail().x);
            const float gh = 28.f;
            RefText(ldl, RefFace::SemiBold, 16.f, hp.x, hp.y + gh * 0.5f,
                U32(T::BRIGHT), greeting_word);

            const bool connected = game::datamodel.address != 0;
            const char* stag = connected ? "CONNECTED" : "WAITING";
            const ImU32 stcol = connected ? U32(T::SUCCESS) : U32(T::MUTED);
            const float stw = RefTextSize(RefFace::Medium, 11.f, stag).x;
            const float pillW = stw + 26.f, pillH = 22.f;
            ImVec2 pa{ hp.x + lavail - pillW, hp.y + (gh - pillH) * 0.5f };
            ldl->AddRectFilled(pa, { pa.x + pillW, pa.y + pillH }, U32(T::RAISED), pillH * 0.5f);
            ldl->AddCircleFilled({ pa.x + 11.f, pa.y + pillH * 0.5f }, 3.f, stcol);
            RefText(ldl, RefFace::Medium, 11.f, pa.x + 18.f, pa.y + pillH * 0.5f + 1.f, stcol, stag);

            ldl->AddLine({ hp.x, hp.y + gh + 6.f }, { hp.x + lavail, hp.y + gh + 6.f }, U32(T::EDGE), 1.f);
            ImGui::Dummy({ lavail, gh + 14.f });
        }

        struct LicenseWorker
        {
            std::atomic<bool> pending{ false };
            std::atomic<bool> has_result{ false };
            std::mutex mutex;
            license::ValidationResult result;
        };
        static std::shared_ptr<LicenseWorker> s_lic_worker = std::make_shared<LicenseWorker>();
        static char s_lic_input[128]{};
        static bool s_lic_input_init = false;
        static std::string s_lic_feedback;
        static bool s_lic_feedback_ok = false;

        if (!s_lic_input_init)
        {
            s_lic_input_init = true;
            const license::SessionInfo session = license::GetSession();
            const std::string prefill = session.validated ? session.key : license::LoadSavedKey();
            strncpy_s(s_lic_input, sizeof(s_lic_input), prefill.c_str(), _TRUNCATE);
        }

        if (s_lic_worker->has_result.exchange(false))
        {
            license::ValidationResult result;
            {
                std::lock_guard<std::mutex> lock(s_lic_worker->mutex);
                result = s_lic_worker->result;
            }
            if (result.success)
            {
                license::SetSession(result);
                const bool saved = license::SaveSavedKey(result.key);
                s_lic_feedback_ok = true;
                s_lic_feedback = saved
                    ? "Lisensi berhasil divalidasi."
                    : "Lisensi valid, tetapi key gagal disimpan.";
                strncpy_s(s_lic_input, sizeof(s_lic_input), result.key.c_str(), _TRUNCATE);
            }
            else
            {
                s_lic_feedback_ok = false;
                s_lic_feedback = result.message;
            }
        }

        const license::SessionInfo session = license::GetSession();
        {
            const float lavail = std::max(60.f, ImGui::GetContentRegionAvail().x);
            const ImVec2 p0 = ImGui::GetCursorScreenPos();

            auto parseIsoUtc = [](const std::string& raw, long long& epoch_sec) -> bool {
                int y = 0, mo = 0, d = 0, h = 0, mi = 0, se = 0;
                if (raw.size() < 19) return false;
                if (sscanf_s(raw.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d",
                        &y, &mo, &d, &h, &mi, &se) != 6)
                    return false;
                if (mo < 1 || mo > 12 || d < 1 || d > 31 || h < 0 || h > 23 ||
                    mi < 0 || mi > 59 || se < 0 || se > 59)
                    return false;
                size_t pos = 19;
                if (pos < raw.size() && raw[pos] == '.') {
                    ++pos;
                    while (pos < raw.size() && raw[pos] >= '0' && raw[pos] <= '9') ++pos;
                }
                long long offset_sec = 0;
                if (pos < raw.size()) {
                    const char tz = raw[pos];
                    if (tz == 'Z' || tz == 'z') {
                        // UTC
                    }
                    else if (tz == '+' || tz == '-') {
                        int oh = 0, om = 0;
                        if (sscanf_s(raw.c_str() + pos + 1, "%2d:%2d", &oh, &om) != 2 &&
                            sscanf_s(raw.c_str() + pos + 1, "%2d%2d", &oh, &om) != 2)
                            return false;
                        if (oh < 0 || oh > 23 || om < 0 || om > 59) return false;
                        offset_sec = (tz == '+' ? 1LL : -1LL) * (oh * 3600LL + om * 60LL);
                    }
                    else return false;
                }
                std::tm t{};
                t.tm_year = y - 1900;
                t.tm_mon = mo - 1;
                t.tm_mday = d;
                t.tm_hour = h;
                t.tm_min = mi;
                t.tm_sec = se;
                const std::time_t utc = _mkgmtime(&t);
                if (utc == static_cast<std::time_t>(-1)) return false;
                epoch_sec = static_cast<long long>(utc) - offset_sec;
                return true;
            };

            std::string expired_in = "-";
            if (session.validated) {
                if (session.expires_at.empty()) {
                    expired_in = "Lifetime";
                }
                else {
                    long long exp_sec = 0;
                    if (parseIsoUtc(session.expires_at, exp_sec)) {
                        const auto now_sec = std::chrono::duration_cast<std::chrono::seconds>(
                            std::chrono::system_clock::now().time_since_epoch()).count();
                        const long long remaining_sec = exp_sec - static_cast<long long>(now_sec);
                        const long long remaining_min = remaining_sec > 0
                            ? (remaining_sec + 59) / 60
                            : 0;
                        expired_in = std::to_string(remaining_min) + " menit";
                    }
                }
            }

            float ry = p0.y;
            auto infoRow = [&](const char* label, const std::string& val) {
                RefText(ldl, RefFace::Regular, 13.f, p0.x, ry + 10.f, U32(T::LABEL), label);
                const float lw = RefTextSize(RefFace::Regular, 13.f, label).x;
                const std::string shown = ShortenText(RefFace::Regular, 12.5f, val,
                    std::max(20.f, lavail - lw - 14.f));
                const float vw = RefTextSize(RefFace::Regular, 12.5f, shown.c_str()).x;
                RefText(ldl, RefFace::Regular, 12.5f, p0.x + lavail - vw, ry + 10.f, U32(T::MUTED), shown.c_str());
                ry += 20.f;
            };
            infoRow("Key", session.validated ? session.key : std::string("-"));
            infoRow("Expired In :", expired_in);
            ImGui::SetCursorScreenPos({ p0.x, ry });
            ImGui::Dummy({ 0.f, 1.f });
        }

        ImGui::Spacing();
        const bool pending = s_lic_worker->pending.load();
        if (pending)
            ImGui::BeginDisabled();
        const bool enter_pressed = RefInput("##lic.input", s_lic_input, sizeof(s_lic_input), 30.f,
            ImGuiInputTextFlags_CharsUppercase | ImGuiInputTextFlags_EnterReturnsTrue);
        if (pending)
            ImGui::EndDisabled();

        ImGui::Spacing();
        const float lic_bw = std::max(60.f, ImGui::GetContentRegionAvail().x);
        bool trigger = enter_pressed;
        if (RefButton("Logout", lic_bw, 28.f, RefBtnKind::Danger, Glyph(IC::Power)))
        {
            license::ClearSavedKey();
            license::ClearSession();
            ExitProcess(0);
        }

        if (trigger && !pending)
        {
            const std::string normalized = license::NormalizeKey(s_lic_input);
            if (!license::IsValidKeyFormat(normalized))
            {
                s_lic_feedback_ok = false;
                s_lic_feedback = std::string("Format serial key tidak valid. Contoh: ") +
                    license::KeyPrefix() + "-XXXX-XXXX.";
            }
            else if (!license::IsValidHwid(license::GetHwid()))
            {
                s_lic_feedback_ok = false;
                s_lic_feedback = "Gagal membaca HWID perangkat.";
            }
            else
            {
                s_lic_worker->has_result = false;
                s_lic_worker->pending = true;
                s_lic_feedback.clear();
                auto state = s_lic_worker;
                const std::string hwid = license::GetHwid();
                std::thread([state, normalized, hwid]() {
                    license::ValidationResult result = license::ValidateKey(normalized, hwid);
                    {
                        std::lock_guard<std::mutex> lock(state->mutex);
                        state->result = result;
                    }
                    state->has_result = true;
                    state->pending = false;
                }).detach();
            }
        }

        if (pending)
        {
            ImGui::TextColored(T::DIM, "Memeriksa lisensi...");
        }
        else if (!s_lic_feedback.empty())
        {
            ImGui::PushStyleColor(ImGuiCol_Text, s_lic_feedback_ok ? T::GREEN : T::RED);
            ImGui::PushTextWrapPos(0.f);
            ImGui::TextUnformatted(s_lic_feedback.c_str());
            ImGui::PopTextWrapPos();
            ImGui::PopStyleColor();
        }

        ImGui::Spacing();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    ImGui::Spacing();

    // ── uptime clock ────────────────────────────────────────────────────────
    static auto s_boot = std::chrono::steady_clock::now();
    auto elapsed = std::chrono::steady_clock::now() - s_boot;
    long long total_sec = std::chrono::duration_cast<std::chrono::seconds>(elapsed).count();
    long long up_h = total_sec / 3600;
    long long up_m = (total_sec % 3600) / 60;
    long long up_s = total_sec % 60;

    // ── cached game name + nearby players (refresh every 500ms, not every frame) ──
    struct nearby_entry_t { std::string name; float dist; };
    static std::vector<nearby_entry_t> s_nearby;
    static char s_game_name[64] = "---";
    static int  s_player_count = 0;
    static auto s_last_refresh = std::chrono::steady_clock::time_point{};
    // player-count history for the "Player Activity" sparkline — one sample
    // per refresh tick (500ms), capped so the graph covers the last ~2 minutes
    static std::vector<float> s_activity_hist;
    static constexpr size_t   kActivityHistCap = 240;

    auto now_tp = std::chrono::steady_clock::now();
    if (std::chrono::duration_cast<std::chrono::milliseconds>(now_tp - s_last_refresh).count() > 500) {
        s_last_refresh = now_tp;

        // game name via gamesupport detection
        if (game::datamodel.address) {
            std::uint64_t gid = memory->read<std::uint64_t>(game::datamodel.address + Offsets::DataModel::GameId);
            std::uint64_t pid = memory->read<std::uint64_t>(game::datamodel.address + Offsets::DataModel::PlaceId);
            auto det = gamesupport::detect(gid, pid);
            strncpy_s(s_game_name, sizeof(s_game_name), det.name.data(), _TRUNCATE);
        }
        else {
            strncpy_s(s_game_name, sizeof(s_game_name), "not in game", _TRUNCATE);
        }

        // snapshot players + compute distances
        struct snap_t { std::string nm; std::uint64_t hrp_addr; };
        std::vector<snap_t> snaps;
        std::uint64_t local_hrp = 0;
        {
            std::lock_guard<std::mutex> lk(cache::mtx);
            s_player_count = (int)cache::cached_players.size();
            s_activity_hist.push_back((float)s_player_count);
            if (s_activity_hist.size() > kActivityHistCap)
                s_activity_hist.erase(s_activity_hist.begin());
            auto lit = cache::cached_local_player.parts.find("HumanoidRootPart");
            if (lit != cache::cached_local_player.parts.end())
                local_hrp = lit->second.address;
            for (auto& p : cache::cached_players) {
                auto pit = p.parts.find("HumanoidRootPart");
                if (pit == p.parts.end() || !pit->second.address) continue;
                snaps.push_back({ p.display_name.empty() ? p.name : p.display_name, pit->second.address });
            }
        }

        // read positions outside lock
        math::vector3 local_pos{};
        if (local_hrp) {
            std::uint64_t lp = memory->read<std::uint64_t>(local_hrp + Offsets::BasePart::Primitive);
            if (lp) local_pos = memory->read<math::vector3>(lp + Offsets::Primitive::Position);
        }

        s_nearby.clear();
        for (auto& s : snaps) {
            std::uint64_t prim = memory->read<std::uint64_t>(s.hrp_addr + Offsets::BasePart::Primitive);
            if (!prim) continue;
            math::vector3 pos = memory->read<math::vector3>(prim + Offsets::Primitive::Position);
            float dx = pos.x - local_pos.x;
            float dy = pos.y - local_pos.y;
            float dz = pos.z - local_pos.z;
            float d = sqrtf(dx * dx + dy * dy + dz * dz);
            s_nearby.push_back({ s.nm, d });
        }
        std::sort(s_nearby.begin(), s_nearby.end(),
            [](const nearby_entry_t& a, const nearby_entry_t& b) { return a.dist < b.dist; });
    }

    // ── stat tiles: STATUS | UPTIME | PLAYERS ────────────────────────────────
    // (GAME tile dropped — gamesupport detection wasn't resolving a name here,
    // just showing "Unknown", so it's gone rather than left dead.)
    {
        const char* tile_labels[3] = { "STATUS", "UPTIME", "PLAYERS" };
        char        tile_vals[3][32];
        bool connected = game::datamodel.address != 0;
        strncpy_s(tile_vals[0], connected ? "ACTIVE" : "IDLE", _TRUNCATE);
        snprintf(tile_vals[1], 32, "%lldh %02lldm %02llds", up_h, up_m, up_s);
        snprintf(tile_vals[2], 32, "%d", s_player_count);

        ImVec4 tile_cols[3] = {
            connected ? T::GREEN : T::DIM,
            T::TXT,
            T::TXT
        };

        // UPTIME tick flash — same "snap to 1, decay via the dt*14 lerp" animation
        // the checkbox knob / tab fade use, fired once per second when the clock ticks.
        static long long s_last_up_s = -1;
        static float     s_uptime_flash = 0.f;
        if (up_s != s_last_up_s) {
            s_last_up_s = up_s;
            s_uptime_flash = 1.f;
        }
        s_uptime_flash += (0.f - s_uptime_flash) * Clamp01(ImGui::GetIO().DeltaTime * 14.f);
        if (s_uptime_flash < 0.004f) s_uptime_flash = 0.f;
        tile_cols[1] = Lerp4(T::BRIGHT, T::ACCENT, s_uptime_flash);

        const float gap = 8.f;
        const float tw = (avail - gap * 2.f) / 3.f;
        const float th = 62.f;

        for (int i = 0; i < 3; ++i) {
            ImVec2 sp = ImGui::GetCursorScreenPos();
            // neutral rounded stat card: label on top, Medium value below
            RefCard(dl, sp, { sp.x + tw, sp.y + th }, 14.f);

            RefText(dl, RefFace::Regular, 11.5f, sp.x + tw * 0.5f, sp.y + 18.f,
                U32(T::MUTED), tile_labels[i], 0.5f);

            // UPTIME value gets a tiny scale pop on each tick, same lerp-driven feel
            float value_fs = 18.f * (i == 1 ? (1.f + s_uptime_flash * 0.06f) : 1.f);
            RefText(dl, RefFace::Medium, value_fs, sp.x + tw * 0.5f, sp.y + 40.f,
                U32(tile_cols[i]), tile_vals[i], 0.5f);

            char iid[16]; snprintf(iid, sizeof(iid), "##htile%d", i);
            ImGui::InvisibleButton(iid, { tw, th });
            if (i < 2) ImGui::SameLine(0.f, gap);
        }
    }

    ImGui::Spacing();
    ImGui::Spacing();

    // ── player activity sparkline (player-count history over the last ~2 min) ─
    {
        const float ph = 92.f;
        ImVec2 sp = ImGui::GetCursorScreenPos();
        float cw = avail;
        dl = ImGui::GetWindowDrawList();
        RefCard(dl, sp, { sp.x + cw, sp.y + ph }, 14.f);

        // title + live count, top row inside the card
        const float hx = sp.x + 16.f, hy = sp.y + 20.f;
        RefText(dl, RefFace::Icon, 13.f, hx, hy, U32(T::MUTED), Glyph(IC::Activity), 0.5f);
        RefText(dl, RefFace::Medium, 12.f, hx + 12.f, hy + 1.f, U32(T::LABEL), "PLAYER ACTIVITY");

        char cnt_buf[16];
        snprintf(cnt_buf, sizeof(cnt_buf), "%d", s_player_count);
        RefText(dl, RefFace::SemiBold, 13.f, sp.x + cw - 16.f, hy + 1.f, U32(T::BRIGHT), cnt_buf, 1.f);

        // graph area
        ImVec2 ga{ sp.x + 16.f, sp.y + 34.f };
        ImVec2 gb{ sp.x + cw - 16.f, sp.y + ph - 12.f };

        if (s_activity_hist.size() < 2) {
            // not enough samples yet — flat baseline, same look as the reference's quiet graph
            float midy = (ga.y + gb.y) * 0.5f;
            dl->AddLine({ ga.x, midy }, { gb.x, midy }, U32(T::EDGE), 1.f);
        }
        else {
            float maxv = 1.f;
            for (float v : s_activity_hist) if (v > maxv) maxv = v;

            size_t n = s_activity_hist.size();
            auto point_at = [&](size_t i) -> ImVec2 {
                float t = (n > 1) ? (float)i / (float)(n - 1) : 0.f;
                float x = ga.x + (gb.x - ga.x) * t;
                float frac = s_activity_hist[i] / maxv;
                float y = gb.y - (gb.y - ga.y) * frac;
                return { x, y };
                };

            // subtle area under the line, accent family
            for (size_t i = 0; i + 1 < n; ++i) {
                ImVec2 p0 = point_at(i), p1 = point_at(i + 1);
                ImVec2 quad[4] = { p0, p1, { p1.x, gb.y }, { p0.x, gb.y } };
                dl->AddConvexPolyFilled(quad, 4, AccA(26));
            }
            for (size_t i = 0; i + 1 < n; ++i)
                dl->AddLine(point_at(i), point_at(i + 1), U32(T::ACCENT), 1.5f);

            // live dot on the last sample
            ImVec2 last = point_at(n - 1);
            dl->AddCircleFilled(last, 3.f, U32(T::ACCENT), 12);
        }

        ImGui::Dummy({ cw, ph });
    }

    ImGui::Spacing();

    // ── two-column: nearby players  |  active features ───────────────────────
    float col_w = (avail - 8.f) / 2.f;
    const ImVec2 colP = ImGui::GetCursorScreenPos();
    const float colH = 206.f;

    // left — nearby players with distances
    ImGui::PushStyleColor(ImGuiCol_ChildBg, Surf(T::CARD));
    ImGui::PushStyleColor(ImGuiCol_Border, U32(T::EDGE));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 14.f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 14.f, 12.f });
    ImGui::SetCursorScreenPos(colP);
    ImGui::BeginChild("##home_nearby", { col_w, colH },
        ImGuiChildFlags_Border | ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
    {
        ImVec2 sp = ImGui::GetCursorScreenPos();
        float cw = ImGui::GetContentRegionAvail().x;
        dl = ImGui::GetWindowDrawList();

        RefText(dl, RefFace::Icon, 13.f, sp.x + 6.f, sp.y + 9.f, U32(T::MUTED), Glyph(IC::Users), 0.5f);
        RefText(dl, RefFace::Medium, 12.f, sp.x + 18.f, sp.y + 10.f, U32(T::LABEL), "NEARBY PLAYERS");
        dl->AddLine({ sp.x, sp.y + 24.f }, { sp.x + cw, sp.y + 24.f }, U32(T::EDGE), 1.f);
        ImGui::Dummy({ cw, 28.f });

        if (s_nearby.empty()) {
            RefText(dl, RefFace::Regular, 12.5f, sp.x + 2.f, sp.y + 46.f, U32(T::MUTED), "No nearby players");
            ImGui::Dummy({ cw, 24.f });
        }
        else {
            int show = (int)s_nearby.size();
            if (show > 12) show = 12;
            for (int ni = 0; ni < show; ++ni) {
                char dist_buf[32];
                snprintf(dist_buf, sizeof(dist_buf), "%.0f studs", s_nearby[ni].dist);
                const float rowH = 22.f;
                ImVec2 rp = ImGui::GetCursorScreenPos();
                const float rcy = rp.y + rowH * 0.5f;
                RefText(dl, RefFace::Regular, 12.5f, rp.x + 2.f, rcy,
                    (ni == 0) ? U32(T::BRIGHT) : U32(T::LABEL), s_nearby[ni].name.c_str());
                RefText(dl, RefFace::Medium, 11.5f, rp.x + cw, rcy, U32(T::MUTED), dist_buf, 1.f);
                ImGui::Dummy({ cw, rowH });
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);

    ImGui::SameLine(0.f, 8.f);

    // right — active feature quick-status
    ImGui::PushStyleColor(ImGuiCol_ChildBg, Surf(T::CARD));
    ImGui::PushStyleColor(ImGuiCol_Border, U32(T::EDGE));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 14.f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 14.f, 12.f });
    ImGui::BeginChild("##home_feat", { col_w, colH },
        ImGuiChildFlags_Border | ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
    {
        ImVec2 sp = ImGui::GetCursorScreenPos();
        float cw = ImGui::GetContentRegionAvail().x;
        dl = ImGui::GetWindowDrawList();

        RefText(dl, RefFace::Icon, 13.f, sp.x + 6.f, sp.y + 9.f, U32(T::MUTED), Glyph(IC::Zap), 0.5f);
        RefText(dl, RefFace::Medium, 12.f, sp.x + 18.f, sp.y + 10.f, U32(T::LABEL), "ACTIVE FEATURES");
        dl->AddLine({ sp.x, sp.y + 24.f }, { sp.x + cw, sp.y + 24.f }, U32(T::EDGE), 1.f);
        ImGui::Dummy({ cw, 28.f });

        const char* feat_names[8] = {
            "Aimbot", "Silent Aim", "Combat TP", "No Clip",
            "Fly", "Speed", "Freecam", "ESP"
        };
        bool feat_on[8] = {
            settings::aimbot::enabled,
            settings::silentaim::enabled,
            settings::rage::autokill::enabled,
            settings::rage::noclip,
            settings::movement::flyhack::enabled,
            settings::movement::speedhack::enabled,
            settings::movement::freecam::enabled,
            settings::visuals::box,
        };
        for (int fi = 0; fi < 8; ++fi) {
            bool on = feat_on[fi];
            const float rowH = 22.f;
            ImVec2 rp = ImGui::GetCursorScreenPos();
            const float rcy = rp.y + rowH * 0.5f;
            // status dot + name
            dl->AddCircleFilled({ rp.x + 5.f, rcy }, 3.f, on ? U32(T::SUCCESS) : U32(T::FAINT), 12);
            RefText(dl, RefFace::Regular, 12.5f, rp.x + 16.f, rcy,
                on ? U32(T::BRIGHT) : U32(T::MUTED), feat_names[fi]);
            RefText(dl, RefFace::Medium, 11.f, rp.x + cw, rcy,
                on ? U32(T::SUCCESS) : U32(T::FAINT), on ? "ON" : "OFF", 1.f);
            ImGui::Dummy({ cw, rowH });
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);

}

// ─── Tab content: AIM ───────────────────────────────────────────────────────
// ─── Tab content: AIMBOT ─────────────────────────────────────────────────────
// Aimbot + Crosshair. Silent Aim lives on its own "Silent" tab; the normal
// Triggerbot and SA Triggerbot share the "Trigger" tab.
static void TabAimbot() {
    float hw = (ImGui::GetContentRegionAvail().x - 8.f) / 2.f;

    ImGui::BeginChild("##ab_L", { hw, 0.f });
    GBegin("Aimbot");
    Checkbox("ab.en", "Enable", settings::aimbot::enabled);
    KeyBindVk("ab.kb", "Keybind", settings::aimbot::keybind);
    ComboI("ab.act", "Activation", kActMode, kActCount, settings::aimbot::activation_mode);
    ComboI("ab.mode", "Aim Mode", kAimMode, kAimCount, settings::aimbot::mode);
    ComboI("ab.part", "Target Part", kPartNames, kPartCount, settings::aimbot::target_part);
    Sep();
    Checkbox("ab.fov", "Use FOV", settings::aimbot::use_fov);
    if (settings::aimbot::use_fov) {
        SliderF("ab.fovv", "FOV Size", settings::aimbot::fov, 10.f, 500.f, "%.0f");
        Checkbox("ab.dfov", "Draw FOV", settings::aimbot::draw_fov);
        ColorChip("ab.fovcol", "FOV Color", settings::aimbot::fov_circle_colour);
        ColorChip("ab.fovout", "FOV Outline Color", settings::aimbot::fov_outline_colour);
    }
    Sep();
    Checkbox("ab.sm", "Smoothing", settings::aimbot::smoothing);
    if (settings::aimbot::smoothing) {
        ComboI("ab.sms", "Smooth Style", kSmoothStyle, kSmoothCount, settings::aimbot::smoothing_style);
        SliderF("ab.smy", "Smooth Y", settings::aimbot::smoothingy, 1.f, 30.f);
        SliderF("ab.smx", "Smooth X", settings::aimbot::smoothingx, 1.f, 30.f);
    }
    Checkbox("ms.sens", "Aimbot Sensitivity", settings::misc::sensitivity_enabled);
    if (settings::misc::sensitivity_enabled) {
        SliderF("ms.sensv", "Sensitivity", settings::misc::sensitivity, 0.1f, 10.f);
    }
    Sep();
    Checkbox("ab.pred", "Prediction", settings::aimbot::enable_prediction);
    if (settings::aimbot::enable_prediction) {
        SliderF("ab.px", "Prediction X", settings::aimbot::prediction_x, 1.f, 30.f);
        SliderF("ab.py", "Prediction Y", settings::aimbot::prediction_y, 1.f, 30.f);
    }
    Checkbox("ab.airp", "Air Prediction", settings::aimbot::air_prediction_enabled);
    if (settings::aimbot::air_prediction_enabled) {
        SliderF("ab.apx", "Air Pred X", settings::aimbot::air_prediction_x, 1.f, 30.f);
        SliderF("ab.apy", "Air Pred Y", settings::aimbot::air_prediction_y, 1.f, 30.f);
    }
    Sep();
    Checkbox("ab.tc", "Team Check", settings::aimbot::teamcheck);
    Checkbox("ab.kc", "Knock Check", settings::aimbot::knock_check);
    Checkbox("ab.ak", "Anti Katana", settings::aimbot::anti_katana);
    Checkbox("ab.hc", "Health Check", settings::aimbot::health_check_enabled);
    if (settings::aimbot::health_check_enabled)
        SliderF("ab.mh", "Min Health", settings::aimbot::min_health, 0.f, 100.f, "%.0f%%");
    Checkbox("ab.sticky", "Sticky Aim", settings::aimbot::sticky_aim);
    Checkbox("ab.vis", "Visible Check", settings::aimbot::visible_check);
    GEnd();
    ImGui::EndChild();

    ImGui::SameLine(0, 8.f);

    ImGui::BeginChild("##ab_R", { hw, 0.f });
    GBegin("Crosshair");
    Checkbox("cx.en", "Enable", settings::aimbot::crosshair);
    if (settings::aimbot::crosshair) {
        Sep();
        Checkbox("cx.dot", "Center Dot", settings::aimbot::crosshair_dot);
        if (settings::aimbot::crosshair_dot)
            SliderF("cx.ds", "Dot Size", settings::aimbot::crosshair_dot_size, 1.f, 10.f, "%.1f");
        Checkbox("cx.bars", "Bars", settings::aimbot::crosshair_bars);
        if (settings::aimbot::crosshair_bars)
            SliderF("cx.ll", "Line Length", settings::aimbot::crosshair_line_length, 4.f, 40.f, "%.0f");
        ColorChip("cx.col", "Color", settings::aimbot::crosshair_color);
        Sep();
        Checkbox("cx.lb", "Show Label", settings::aimbot::crosshair_label);
        if (settings::aimbot::crosshair_label) {
            RefInput("##cx.lbt", settings::aimbot::crosshair_label_text,
                sizeof(settings::aimbot::crosshair_label_text));
        }
    }
    GEnd();

    // View Hitbox (was in Visuals) + Hitbox Expander (was in Rage) — both
    // moved here since this tab now covers hit-related config in one place.
    GBegin("Hitbox");
    Checkbox("mv.vh", "View Hitbox", settings::visuals::view_hitbox);
    if (settings::visuals::view_hitbox)
        ColorChip("mv.vhc", "View Hitbox Color", settings::visuals::view_hitbox_color);
    Sep();
    Checkbox("hbe.en", "Hitbox Expander", settings::rage::hitbox_expander::enabled);
    if (settings::rage::hitbox_expander::enabled) {
        ComboI("hbe.pt", "Target Part", kPartNames, kPartCount, settings::rage::hitbox_expander::target_part);
        SliderF("hbe.sx", "Size X", settings::rage::hitbox_expander::size_x, 0.5f, 10.f);
        SliderF("hbe.sy", "Size Y", settings::rage::hitbox_expander::size_y, 0.5f, 10.f);
        SliderF("hbe.sz", "Size Z", settings::rage::hitbox_expander::size_z, 0.5f, 10.f);
        Checkbox("hbe.kc", "Knock Check", settings::rage::hitbox_expander::knock_check);
    }
    GEnd();
    ImGui::EndChild();
}

// ─── Tab content: TRIGGER (merged: Triggerbot + SA Triggerbot) ──────────────
static void TabTrigger() {
    float hw = (ImGui::GetContentRegionAvail().x - 8.f) / 2.f;

    ImGui::BeginChild("##trg_L", { hw, 0.f });
    GBegin("Triggerbot");
    Checkbox("tb.en", "Enable", settings::aimbot::triggerbot::enabled);
    KeyBindVk("tb.kb", "Keybind", settings::aimbot::triggerbot::keybind);
    ComboI("tb.act", "Activation", kActMode, kActCount, settings::aimbot::triggerbot::activation_mode);
    ComboI("tb.fm", "Fire Mode", kFireMode, kFireModeCount, settings::aimbot::triggerbot::fire_mode);
    SliderF("tb.react", "Reaction (ms)", settings::aimbot::triggerbot::reaction_ms, 1.f, 300.f, "%.0f ms");
    Checkbox("tb.wc", "Wallcheck", settings::aimbot::triggerbot::wallcheck);
    Checkbox("tb.vis", "Visible Check", settings::aimbot::triggerbot::visible_check);
    GEnd();
    ImGui::EndChild();

    ImGui::SameLine(0, 8.f);

    ImGui::BeginChild("##trg_R", { hw, 0.f });
    GBegin("SA Triggerbot");
    Checkbox("sat.en", "Enabled", settings::silentaim::triggerbot::enabled);
    KeyBindVk("sat.kb", "Keybind", settings::silentaim::triggerbot::keybind);
    ComboI("sat.act", "Activation", kActMode, kActCount, settings::silentaim::triggerbot::activation_mode);
    ComboI("sat.fm", "Fire Mode", kFireMode, kFireModeCount, settings::silentaim::triggerbot::fire_mode);
    SliderF("sat.cps", "Clicks/s", settings::silentaim::triggerbot::clicks_per_second, 1.f, 30.f, "%.1f");
    SliderF("sat.hold", "Hold", settings::silentaim::triggerbot::hold_duration, 0.05f, 0.5f, "%.2f s");
    SliderF("sat.react", "Reaction", settings::silentaim::triggerbot::reaction_ms, 0.f, 300.f, "%.0f ms");
    Checkbox("sat.wc", "Wallcheck", settings::silentaim::triggerbot::wallcheck);
    Checkbox("sat.vis", "Visible Check", settings::silentaim::triggerbot::visible_check);
    Checkbox("sat.md", "Max Distance", settings::silentaim::triggerbot::max_distance_enabled);
    if (settings::silentaim::triggerbot::max_distance_enabled)
        SliderF("sat.mdv", "Distance", settings::silentaim::triggerbot::max_distance, 10.f, 1000.f, "%.0f");
    GEnd();
    ImGui::EndChild();
}

// ─── Tab content: SILENT AIM ─────────────────────────────────────────────────
static void TabSilent() {
    float hw = (ImGui::GetContentRegionAvail().x - 8.f) / 2.f;

    ImGui::BeginChild("##sil_L", { hw, 0.f });
    GBegin("Silent Aim");
    Checkbox("sa.en", "Enabled", settings::silentaim::enabled);
    KeyBindVk("sa.kb", "Keybind", settings::silentaim::keybind);
    ComboI("sa.act", "Activation", kActMode, kActCount, settings::silentaim::activation_mode);
    ComboI("sa.pt", "Target Part", kPartNames, kPartCount, settings::silentaim::target_part);
    Checkbox("sa.uat", "Use Aimbot Target", settings::silentaim::use_aimbot_target);
    Checkbox("sa.as", "Auto Switch", settings::silentaim::auto_switch);
    Checkbox("sa.sm", "Spoof Mouse", settings::silentaim::spoof_mouse);
    Sep();
    Checkbox("sa.fov", "Use FOV", settings::silentaim::use_fov);
    if (settings::silentaim::use_fov) {
        SliderF("sa.fovv", "FOV", settings::silentaim::fov, 10.f, 500.f, "%.0f");
        Checkbox("sa.dfov", "Draw FOV", settings::silentaim::draw_fov);
        Checkbox("sa.afov", "Attach FOV to Target", settings::silentaim::attach_fov_to_target);
        ColorChip("sa.fovcol", "FOV Color", settings::silentaim::fov_circle_colour);
        ColorChip("sa.fovout", "FOV Outline", settings::silentaim::fov_outline_colour);
    }
    Sep();
    Checkbox("sa.pred", "Prediction", settings::silentaim::enable_prediction);
    if (settings::silentaim::enable_prediction) {
        SliderF("sa.px", "Pred X", settings::silentaim::prediction_x, 0.f, 20.f);
        SliderF("sa.py", "Pred Y", settings::silentaim::prediction_y, 0.f, 20.f);
    }
    Sep();
    Checkbox("sa.hch", "Hitchance", settings::silentaim::hitchance_enabled);
    if (settings::silentaim::hitchance_enabled)
        SliderF("sa.hchv", "Hitchance %", settings::silentaim::hitchance, 0.f, 100.f, "%.0f%%");
    SliderF("sa.yoff", "Y Offset (studs)", settings::aimbot::ai_silent_y_offset, -5.f, 5.f);
    Sep();
    Checkbox("sa.tc", "Team Check", settings::silentaim::teamcheck);
    Checkbox("sa.gc", "Gun Check", settings::silentaim::guncheck);
    Checkbox("sa.kc", "Knock Check", settings::silentaim::knock_check);
    Checkbox("sa.hc", "Health Check", settings::silentaim::health_check_enabled);
    if (settings::silentaim::health_check_enabled)
        SliderF("sa.mh", "Min Health", settings::silentaim::min_health, 0.f, 100.f, "%.0f%%");
    Checkbox("sa.sticky", "Sticky Aim", settings::silentaim::sticky_aim);
    Sep();
    Checkbox("sa.wb", "Wallbang", settings::silentaim::wallbang_enabled);
    GEnd();
    ImGui::EndChild();

    ImGui::SameLine(0, 8.f);

    ImGui::BeginChild("##sil_R", { hw, 0.f });
    GBegin("Magic Bullet");
    Checkbox("mb.en", "Enabled", settings::magicbullet::enabled);
    KeyBindVk("mb.kb", "Keybind", settings::magicbullet::keybind);
    ComboI("mb.act", "Activation", kActMode, kActCount, settings::magicbullet::activation_mode);
    SliderF("mb.od", "Offset Distance", settings::magicbullet::offset_distance, 0.f, 20.f);
    SliderI("mb.hm", "Hold ms", settings::magicbullet::hold_ms, 10, 500);
    SliderI("mb.it", "TP Iterations", settings::magicbullet::tp_iterations, 100, 20000);
    GEnd();

    GBegin("Desync");
    Checkbox("ds.en", "Enabled", settings::desync::enabled);
    KeyBindVk("ds.kb", "Keybind", settings::desync::keybind);
    ComboI("ds.km", "Keybind Mode", kActMode, kActCount, settings::desync::keybind_mode);
    Checkbox("ds.viz", "Visualizer", settings::desync::visualizer::enabled);
    if (settings::desync::visualizer::enabled) {
        ColorChip("ds.vc", "Viz Color", settings::desync::visualizer::color);
        SliderF("ds.vt", "Thickness", settings::desync::visualizer::thickness, 0.5f, 5.f);
        Checkbox("ds.vp", "Pulse", settings::desync::visualizer::pulse);
    }
    GEnd();
    ImGui::EndChild();
}

// ─── Tab content: COLORS ─────────────────────────────────────────────────────
// All colour pickers live here; Visuals holds only toggles/sliders/combos.
static void TabColors() {
    float hw = (ImGui::GetContentRegionAvail().x - 8.f) / 2.f;

    ImGui::BeginChild("##col_L", { hw, 0.f });
    GBegin("Enemy ESP");
    ColorChip("esp.boxc", "Box", settings::visuals::box_color);
    ColorChip("esp.bxfc", "Box Fill", settings::visuals::box_fill_color);
    Sep();
    ColorChip("esp.nmc", "Name", settings::visuals::name_color);
    ColorChip("esp.nmbs", "Name Blend Lo", settings::visuals::name_color_blend_start);
    ColorChip("esp.nmbe", "Name Blend Hi", settings::visuals::name_color_blend_end);
    Sep();
    ColorChip("esp.hbc", "Health Bar", settings::visuals::healthbar_color);
    ColorChip("esp.hbgs", "HP Gradient Lo", settings::visuals::gradient_healthbar_color_start);
    ColorChip("esp.hbge", "HP Gradient Hi", settings::visuals::gradient_healthbar_color_end);
    ColorChip("esp.hpc", "Health %", settings::visuals::health_percent_color);
    ColorChip("esp.abc", "Armor Bar", settings::visuals::armorbar_color);
    Sep();
    ColorChip("esp.dc", "Distance", settings::visuals::distance_color);
    ColorChip("esp.tc2", "Tool", settings::visuals::tool_color);
    ColorChip("esp.trc", "Tracer", settings::visuals::tracer_color);
    ColorChip("esp.troc", "Tracer Outline", settings::visuals::tracer_outline_color);
    Sep();
    ColorChip("esp.chf", "Highlight Fill", settings::visuals::chams_fill_color);
    ColorChip("esp.cho", "Highlight Outline", settings::visuals::chams_outline_color);
    ColorChip("esp.acf", "Chams Color", settings::visuals::actual_chams_color);
    ColorChip("esp.wrc", "Water Ripple", settings::visuals::water_ripple_color);
    ColorChip("esp.skc", "Skeleton", settings::visuals::skeleton_color);
    ColorChip("esp.oac", "Offscreen Arrows", settings::visuals::offscreen_arrows_color);
    ColorChip("esp.hdc", "Head Dot", settings::visuals::headdot_color);
    ColorChip("esp.hdoc", "Head Dot Outline", settings::visuals::headdot_outline_color);
    ColorChip("esp.flc", "Flags", settings::visuals::flags_state_colour);
    GEnd();
    ImGui::EndChild();

    ImGui::SameLine(0, 8.f);

    ImGui::BeginChild("##col_R", { hw, 0.f });
    GBegin("Self ESP");
    ColorChip("lp.boxc", "Box", settings::visuals::client_box_color);
    ColorChip("lp.bxfc", "Box Fill", settings::visuals::client_box_fill_color);
    Sep();
    ColorChip("lp.nmc", "Name", settings::visuals::client_name_color);
    ColorChip("lp.nmbs", "Name Blend Lo", settings::visuals::client_name_color_blend_start);
    ColorChip("lp.nmbe", "Name Blend Hi", settings::visuals::client_name_color_blend_end);
    Sep();
    ColorChip("lp.hbc", "Health Bar", settings::visuals::client_healthbar_color);
    ColorChip("lp.hbgs", "HP Gradient Lo", settings::visuals::client_gradient_healthbar_color_start);
    ColorChip("lp.hbge", "HP Gradient Hi", settings::visuals::client_gradient_healthbar_color_end);
    ColorChip("lp.hpc", "Health %", settings::visuals::client_health_percent_color);
    ColorChip("lp.abc", "Armor Bar", settings::visuals::client_armorbar_color);
    Sep();
    ColorChip("lp.dc", "Distance", settings::visuals::client_distance_color);
    ColorChip("lp.tc2", "Tool", settings::visuals::client_tool_color);
    ColorChip("lp.trc", "Tracer", settings::visuals::client_tracer_color);
    ColorChip("lp.troc", "Tracer Outline", settings::visuals::client_tracer_outline_color);
    Sep();
    ColorChip("lp.chf", "Highlight Fill", settings::visuals::client_chams_fill_color);
    ColorChip("lp.cho", "Highlight Outline", settings::visuals::client_chams_outline_color);
    ColorChip("lp.acf", "Chams Color", settings::visuals::client_actual_chams_color);
    ColorChip("lp.wrc", "Water Ripple", settings::visuals::client_water_ripple_color);
    ColorChip("lp.skc", "Skeleton", settings::visuals::client_skeleton_color);
    ColorChip("lp.oac", "Offscreen Arrows", settings::visuals::client_offscreen_arrows_color);
    ColorChip("lp.hdc2", "Head Dot", settings::visuals::client_headdot_color);
    ColorChip("lp.hdoc", "Head Dot Outline", settings::visuals::client_headdot_outline_color);
    ColorChip("lp.glc", "Glow", settings::visuals::client_glow_color);
    ColorChip("lp.flc", "Flags", settings::visuals::client_flags_state_colour);
    GEnd();

    GBegin("Misc");
    ColorChip("mv.htc", "Hit Tracers", settings::visuals::hit_tracers_color);
    GEnd();
    ImGui::EndChild();
}

// ─── Tab content: VISUALS ────────────────────────────────────────────────────
// Colors are inline — small color-chip to the right of each feature checkbox.
static void TabVisuals() {
    float hw = (ImGui::GetContentRegionAvail().x - 8.f) / 2.f;

    ImGui::BeginChild("##vis_L", { hw, 0.f });
    GBegin("Enemy ESP");
    Checkbox("esp.on", "Enable Enemy ESP", settings::visuals::enable_enemies);
    ComboI("esp.fnt", "ESP Font", kEspFont, kEspFontCount, settings::visuals::esp_font);
    Sep();
    Checkbox("esp.box", "Box", settings::visuals::box);
    ImGui::SameLine(); ColorChip("##esp.boxc", "", settings::visuals::box_color);
    if (settings::visuals::box) {
        ComboI("esp.bxt", "Box Style", kBoxType, kBoxCount, settings::visuals::box_type);
        Checkbox("esp.boxf", "Fill", settings::visuals::box_fill);
        ImGui::SameLine(); ColorChip("##esp.bxfc", "", settings::visuals::box_fill_color);
        if (settings::visuals::box_fill)
            ComboI("esp.bxfs", "Fill Style", kFillStyle, kFillStyleCnt, settings::visuals::box_fill_style);
    }
    Checkbox("esp.nm", "Name", settings::visuals::name);
    ImGui::SameLine(); ColorChip("##esp.nmc", "", settings::visuals::name_color);
    if (settings::visuals::name) {
        ComboI("esp.nmt", "Name Type", kNameType, kNameTypeCount, settings::visuals::name_type);
        ComboI("esp.nmdt", "Display Style", kNameDisp, kNameDispCount, settings::visuals::name_display_type);
        Checkbox("esp.nmbl", "Blend Color", settings::visuals::blend);
        if (settings::visuals::blend) {
            ImGui::SameLine(); ColorChip("##esp.nmbs", "", settings::visuals::name_color_blend_start);
            ImGui::SameLine(); ColorChip("##esp.nmbe", "", settings::visuals::name_color_blend_end);
        }
        Checkbox("esp.nmav", "Avatar", settings::visuals::avatar);
    }
    Checkbox("esp.hb", "Health Bar", settings::visuals::healthbar);
    ImGui::SameLine(); ColorChip("##esp.hbc", "", settings::visuals::healthbar_color);
    if (settings::visuals::healthbar) {
        settings::visuals::health_based_healthbar = true;
        Checkbox("esp.hbg", "Gradient", settings::visuals::gradient_healthbar);
        if (settings::visuals::gradient_healthbar) {
            ImGui::SameLine(); ColorChip("##esp.hbgs", "", settings::visuals::gradient_healthbar_color_start);
            ImGui::SameLine(); ColorChip("##esp.hbge", "", settings::visuals::gradient_healthbar_color_end);
        }
    }
    Checkbox("esp.hp", "Health %", settings::visuals::health_percent);
    ImGui::SameLine(); ColorChip("##esp.hpc", "", settings::visuals::health_percent_color);
    Checkbox("esp.ab", "Armor Bar", settings::visuals::armorbar);
    ImGui::SameLine(); ColorChip("##esp.abc", "", settings::visuals::armorbar_color);
    Checkbox("esp.dist", "Distance", settings::visuals::distance);
    ImGui::SameLine(); ColorChip("##esp.dc", "", settings::visuals::distance_color);
    if (settings::visuals::distance)
        ComboI("esp.dm", "Measurement", kDistMeas, kDistMeasCount, settings::visuals::distance_measurement);
    Checkbox("esp.tool", "Tool", settings::visuals::tool);
    ImGui::SameLine(); ColorChip("##esp.tc2", "", settings::visuals::tool_color);
    Checkbox("esp.trace", "Tracer", settings::visuals::tracer);
    ImGui::SameLine(); ColorChip("##esp.trc", "", settings::visuals::tracer_color);
    if (settings::visuals::tracer) {
        SliderF("esp.trt", "Thickness", settings::visuals::tracer_thickness, 0.5f, 4.f);
        ComboI("esp.tro", "Origin", kTrcOrigin, kTrcOriginCnt, settings::visuals::tracer_origin);
        Checkbox("esp.trout", "Outline", settings::visuals::tracer_outline);
        if (settings::visuals::tracer_outline)
        {
            ImGui::SameLine(); ColorChip("##esp.troc", "", settings::visuals::tracer_outline_color);
        }
    }
    Checkbox("esp.sk", "Skeleton", settings::visuals::skeleton);
    ImGui::SameLine(); ColorChip("##esp.skc", "", settings::visuals::skeleton_color);
    if (settings::visuals::skeleton) {
        Checkbox("esp.sko", "Skeleton Outline", settings::visuals::skeleton_outline);
        if (settings::visuals::skeleton_outline) {
            ImGui::SameLine(); ColorChip("##esp.skoc", "", settings::visuals::skeleton_outline_color);
        }
    }
    Checkbox("esp.oa", "Offscreen Arrows", settings::visuals::offscreen_arrows);
    ImGui::SameLine(); ColorChip("##esp.oac", "", settings::visuals::offscreen_arrows_color);
    Checkbox("esp.wr", "Water Ripple", settings::visuals::water_ripple);
    ImGui::SameLine(); ColorChip("##esp.wrc", "", settings::visuals::water_ripple_color);
    Checkbox("esp.glow", "Glow", settings::visuals::glow);
    ImGui::SameLine(); ColorChip("##esp.glc", "", settings::visuals::glow_color);
    Checkbox("esp.hd", "Head Dot", settings::visuals::headdot);
    ImGui::SameLine(); ColorChip("##esp.hdc", "", settings::visuals::headdot_color);
    if (settings::visuals::headdot) {
        SliderF("esp.hdt", "Thickness", settings::visuals::headdot_thickness, 1.f, 6.f, "%.1f");
        Checkbox("esp.hdf", "Fill", settings::visuals::headdot_fill);
        Checkbox("esp.hdoe", "Outline", settings::visuals::headdot_outline);
        if (settings::visuals::headdot_outline)
        {
            ImGui::SameLine(); ColorChip("##esp.hdoc", "", settings::visuals::headdot_outline_color);
        }
    }
    Checkbox("esp.ch", "Highlight", settings::visuals::chams);
    ImGui::SameLine(); ColorChip("##esp.chf", "", settings::visuals::chams_fill_color);
    if (settings::visuals::chams) {
        Checkbox("esp.chfe", "Fill", settings::visuals::chams_fill_enabled);
        Checkbox("esp.choe", "Outline", settings::visuals::chams_outline_enabled);
        if (settings::visuals::chams_outline_enabled)
        {
            ImGui::SameLine(); ColorChip("##esp.cho", "", settings::visuals::chams_outline_color);
        }
    }
    Checkbox("esp.ac", "Chams", settings::visuals::actual_chams);
    ImGui::SameLine(); ColorChip("##esp.acf", "", settings::visuals::actual_chams_color);
    GEnd();

    // ── Native Chams ──────────────────────────────────────────────────────────
    GBegin("Native Chams");
    Checkbox("esp.nch", "Native Chams", settings::visuals::native_chams);
    if (settings::visuals::native_chams)
    {
        // shader mode selector
        {
            const int n = NativeChams::ShaderNameCount();
            // build a static names array for ImGui combo
            static const char* s_shader_names[9] = {
                "Flat","Lit","Clay","Glass","Crystal","Ice","Prism","Heat","Core"
            };
            ComboI("esp.nchm", "Shader", s_shader_names, n, settings::visuals::native_chams_mode);
        }
        ColorChip("esp.nchc", "Color", settings::visuals::native_chams_color);
        Checkbox("esp.nchg", "Glow", settings::visuals::native_chams_glow);
        if (settings::visuals::native_chams_glow)
        {
            ColorChip("esp.nchgc", "Glow Color", settings::visuals::native_chams_glow_color);
            SliderF("esp.nchgs", "Glow Strength",
                settings::visuals::native_chams_glow_strength, 0.f, 1.f, "%.2f");
        }
    }
    GEnd();

    // ── Highlight Chams (Maple-style) ──────────────────────────────────
    GBegin("Highlight Chams");
    Checkbox("esp.hlc", "Highlight Chams", settings::visuals::highlight_chams_enabled);
    if (settings::visuals::highlight_chams_enabled)
    {
        ColorChip("esp.hlcf", "Fill Color", settings::visuals::highlight_chams_fill_color);
        Checkbox("esp.hlco", "Outline", settings::visuals::highlight_chams_outline_enabled);
        if (settings::visuals::highlight_chams_outline_enabled)
        {
            ImGui::SameLine(); ColorChip("##esp.hlcoc", "", settings::visuals::highlight_chams_outline_color);
        }
        Checkbox("esp.hlcw", "Through Walls", settings::visuals::highlight_chams_through_walls);
        Checkbox("esp.hlct", "Teammates", settings::visuals::highlight_chams_teammates);
    }
    GEnd();

    GBegin("Extras");
    Checkbox("esp.fl", "Flags", settings::visuals::flags);
    ImGui::SameLine(); ColorChip("##esp.flc", "", settings::visuals::flags_state_colour);
    Checkbox("esp.radar", "Radar", settings::visuals::radar_enabled);
    if (settings::visuals::radar_enabled)
        SliderF("esp.rsz", "Radar Size", settings::visuals::radar_size, 50.f, 400.f, "%.0f");
    Checkbox("esp.twi", "Target Warning Icon", settings::visuals::target_warning_icon);
    if (settings::visuals::target_warning_icon)
        SliderF("esp.twis", "Icon Size", settings::visuals::target_warning_icon_size, 8.f, 64.f, "%.0f");
    Sep();
    Checkbox("esp.tc", "Team Check", settings::visuals::teamcheck);
    Checkbox("esp.md", "Max Distance", settings::visuals::max_distance_enabled);
    if (settings::visuals::max_distance_enabled)
        SliderF("esp.mdv", "Distance", settings::visuals::max_distance, 10.f, 2000.f, "%.0f");
    GEnd();
    ImGui::EndChild();

    ImGui::SameLine(0, 8.f);

    ImGui::BeginChild("##vis_R", { hw, 0.f });
    Checkbox("esp.prev", "Esp Preview", settings::visuals::esp_preview);
    if (settings::visuals::esp_preview)
        EspPreview3D::Draw();
    GBegin("Self ESP");
    Checkbox("lp.on", "Enable Self ESP", settings::visuals::enable_client);
    Sep();
    Checkbox("lp.box", "Box", settings::visuals::client_box);
    ImGui::SameLine(); ColorChip("##lp.boxc", "", settings::visuals::client_box_color);
    if (settings::visuals::client_box) {
        ComboI("lp.bxt", "Box Style", kBoxType, kBoxCount, settings::visuals::client_box_type);
        Checkbox("lp.boxf", "Fill", settings::visuals::client_box_fill);
        ImGui::SameLine(); ColorChip("##lp.bxfc", "", settings::visuals::client_box_fill_color);
        if (settings::visuals::client_box_fill)
            ComboI("lp.bxfs", "Fill Style", kFillStyle, kFillStyleCnt, settings::visuals::client_box_fill_style);
    }
    Checkbox("lp.nm", "Name", settings::visuals::client_name);
    ImGui::SameLine(); ColorChip("##lp.nmc", "", settings::visuals::client_name_color);
    if (settings::visuals::client_name) {
        ComboI("lp.nmt", "Name Type", kNameType, kNameTypeCount, settings::visuals::client_name_type);
        ComboI("lp.nmdt", "Display Style", kNameDisp, kNameDispCount, settings::visuals::client_name_display_type);
        Checkbox("lp.nmbl", "Blend Color", settings::visuals::client_blend);
        if (settings::visuals::client_blend) {
            ImGui::SameLine(); ColorChip("##lp.nmbs", "", settings::visuals::client_name_color_blend_start);
            ImGui::SameLine(); ColorChip("##lp.nmbe", "", settings::visuals::client_name_color_blend_end);
        }
        Checkbox("lp.nmav", "Avatar", settings::visuals::client_avatar);
    }
    Checkbox("lp.hb", "Health Bar", settings::visuals::client_healthbar);
    ImGui::SameLine(); ColorChip("##lp.hbc", "", settings::visuals::client_healthbar_color);
    if (settings::visuals::client_healthbar) {
        Checkbox("lp.hbg", "Gradient", settings::visuals::client_gradient_healthbar);
        if (settings::visuals::client_gradient_healthbar) {
            ImGui::SameLine(); ColorChip("##lp.hbgs", "", settings::visuals::client_gradient_healthbar_color_start);
            ImGui::SameLine(); ColorChip("##lp.hbge", "", settings::visuals::client_gradient_healthbar_color_end);
        }
    }
    Checkbox("lp.hp", "Health %", settings::visuals::client_health_percent);
    ImGui::SameLine(); ColorChip("##lp.hpc", "", settings::visuals::client_health_percent_color);
    Checkbox("lp.ab", "Armor Bar", settings::visuals::client_armorbar);
    ImGui::SameLine(); ColorChip("##lp.abc", "", settings::visuals::client_armorbar_color);
    Checkbox("lp.dist", "Distance", settings::visuals::client_distance);
    ImGui::SameLine(); ColorChip("##lp.dc", "", settings::visuals::client_distance_color);
    if (settings::visuals::client_distance)
        ComboI("lp.dm", "Measurement", kDistMeas, kDistMeasCount, settings::visuals::client_distance_measurement);
    Checkbox("lp.tl", "Tool", settings::visuals::client_tool);
    ImGui::SameLine(); ColorChip("##lp.tc2", "", settings::visuals::client_tool_color);
    Checkbox("lp.tr", "Tracer", settings::visuals::client_tracer);
    ImGui::SameLine(); ColorChip("##lp.trc", "", settings::visuals::client_tracer_color);
    if (settings::visuals::client_tracer) {
        SliderF("lp.trt", "Thickness", settings::visuals::client_tracer_thickness, 0.5f, 4.f);
        ComboI("lp.tro", "Origin", kTrcOrigin, kTrcOriginCnt, settings::visuals::client_tracer_origin);
        Checkbox("lp.trout", "Outline", settings::visuals::client_tracer_outline);
        if (settings::visuals::client_tracer_outline)
        {
            ImGui::SameLine(); ColorChip("##lp.troc", "", settings::visuals::client_tracer_outline_color);
        }
    }
    Checkbox("lp.sk", "Skeleton", settings::visuals::client_skeleton);
    ImGui::SameLine(); ColorChip("##lp.skc", "", settings::visuals::client_skeleton_color);
    if (settings::visuals::client_skeleton) {
        Checkbox("lp.sko", "Skeleton Outline", settings::visuals::client_skeleton_outline);
        if (settings::visuals::client_skeleton_outline) {
            ImGui::SameLine(); ColorChip("##lp.skoc", "", settings::visuals::client_skeleton_outline_color);
        }
    }
    Checkbox("lp.oa", "Offscreen Arrows", settings::visuals::client_offscreen_arrows);
    ImGui::SameLine(); ColorChip("##lp.oac", "", settings::visuals::client_offscreen_arrows_color);
    Checkbox("lp.wr", "Water Ripple", settings::visuals::client_water_ripple);
    ImGui::SameLine(); ColorChip("##lp.wrc", "", settings::visuals::client_water_ripple_color);
    Checkbox("lp.glow", "Glow", settings::visuals::client_glow);
    ImGui::SameLine(); ColorChip("##lp.glc", "", settings::visuals::client_glow_color);
    Checkbox("lp.hd2", "Head Dot", settings::visuals::client_headdot);
    ImGui::SameLine(); ColorChip("##lp.hdc", "", settings::visuals::client_headdot_color);
    if (settings::visuals::client_headdot) {
        SliderF("lp.hdt", "Thickness", settings::visuals::client_headdot_thickness, 1.f, 6.f, "%.1f");
        Checkbox("lp.hdf", "Fill", settings::visuals::client_headdot_fill);
        Checkbox("lp.hdoe", "Outline", settings::visuals::client_headdot_outline);
        if (settings::visuals::client_headdot_outline)
        {
            ImGui::SameLine(); ColorChip("##lp.hdoc", "", settings::visuals::client_headdot_outline_color);
        }
    }
    Checkbox("lp.ch", "Highlight", settings::visuals::client_chams);
    ImGui::SameLine(); ColorChip("##lp.chf", "", settings::visuals::client_chams_fill_color);
    if (settings::visuals::client_chams) {
        Checkbox("lp.chfe", "Fill", settings::visuals::client_chams_fill_enabled);
        Checkbox("lp.choe", "Outline", settings::visuals::client_chams_outline_enabled);
        if (settings::visuals::client_chams_outline_enabled)
        {
            ImGui::SameLine(); ColorChip("##lp.cho", "", settings::visuals::client_chams_outline_color);
        }
    }
    Checkbox("lp.ac", "Chams", settings::visuals::client_actual_chams);
    ImGui::SameLine(); ColorChip("##lp.acf", "", settings::visuals::client_actual_chams_color);
    GEnd();

    // ── Client Native Chams ──────────────────────────────────────────────
    GBegin("Self Native Chams");
    Checkbox("lp.nch", "Native Chams", settings::visuals::client_native_chams);
    if (settings::visuals::client_native_chams)
    {
        {
            static const char* s_shader_names[9] = {
                "Flat","Lit","Clay","Glass","Crystal","Ice","Prism","Heat","Core"
            };
            const int n = NativeChams::ShaderNameCount();
            ComboI("lp.nchm", "Shader", s_shader_names, n, settings::visuals::client_native_chams_mode);
        }
        ColorChip("lp.nchc", "Color", settings::visuals::client_native_chams_color);
        Checkbox("lp.nchg", "Glow", settings::visuals::client_native_chams_glow);
        if (settings::visuals::client_native_chams_glow)
        {
            ColorChip("lp.nchgc", "Glow Color", settings::visuals::client_native_chams_glow_color);
            SliderF("lp.nchgs", "Glow Strength",
                settings::visuals::client_native_chams_glow_strength, 0.f, 1.f, "%.2f");
        }
    }
    GEnd();

    // ── Client Highlight Chams (Maple-style) ─────────────────────────────
    GBegin("Self Highlight Chams");
    Checkbox("lp.hlc", "Highlight Chams", settings::visuals::client_highlight_chams_enabled);
    if (settings::visuals::client_highlight_chams_enabled)
    {
        ColorChip("lp.hlcf", "Fill Color", settings::visuals::client_highlight_chams_fill_color);
        Checkbox("lp.hlco", "Outline", settings::visuals::client_highlight_chams_outline_enabled);
        if (settings::visuals::client_highlight_chams_outline_enabled)
        {
            ImGui::SameLine(); ColorChip("##lp.hlcoc", "", settings::visuals::client_highlight_chams_outline_color);
        }
        Checkbox("lp.hlcw", "Through Walls", settings::visuals::client_highlight_chams_through_walls);
    }
    GEnd();

    GBegin("Self Extras");
    Checkbox("lp.fl", "Flags", settings::visuals::client_flags);
    ImGui::SameLine(); ColorChip("##lp.flc", "", settings::visuals::client_flags_state_colour);
    Checkbox("lp.radar", "Radar", settings::visuals::client_radar_enabled);
    if (settings::visuals::client_radar_enabled)
        SliderF("lp.rsz", "Radar Size", settings::visuals::client_radar_size, 50.f, 400.f, "%.0f");
    Checkbox("lp.twi", "Target Warning Icon", settings::visuals::client_target_warning_icon);
    if (settings::visuals::client_target_warning_icon)
        SliderF("lp.twis", "Icon Size", settings::visuals::client_target_warning_icon_size, 8.f, 64.f, "%.0f");
    Sep();
    Checkbox("lp.hd", "Headless", settings::visuals::client_headless);
    Checkbox("lp.kb", "Korblox", settings::visuals::client_korblox);
    GEnd();

    GBegin("Animation Changer");
    Checkbox("ac.en", "Enable", settings::troll::animchanger);
    if (settings::troll::animchanger) {
        static const char* kIdleNames[] = {
            "R15 Default","R15 Alt","R15 Alt2","R15 Alt3",
            "Rthro","Rthro Alt","Robot","Ninja","Superhero",
            "Levitation","Stylish","Cartoony","Knight",
            "Pirate","Zombie","Werewolf","Vampire",
            "Astronaut","Mage","Toon","Classic Crouch"
        };
        static const char* kRunNames[] = {
            "R15 Default","R15 Alt","Rthro","Rthro Alt",
            "Robot","Ninja","Superhero","Levitation",
            "Stylish","Cartoony","Classic"
        };
        static const char* kWalkNames[] = {
            "R15 Default","R15 Alt","Rthro","Rthro Alt",
            "Robot","Ninja","Superhero","Levitation",
            "Stylish","Cartoony","Classic"
        };
        static const char* kJumpNames[] = {
            "R15 Default","R15 Alt","Rthro","Rthro Alt",
            "Robot","Ninja","Superhero","Levitation",
            "Stylish","Cartoony","Classic"
        };
        static const char* kFallNames[] = {
            "R15 Default","R15 Alt","Rthro","Rthro Alt",
            "Robot","Ninja","Superhero","Levitation",
            "Stylish","Cartoony","Classic"
        };
        static const char* kClimbNames[] = {
            "R15 Default","R15 Alt","Rthro","Rthro Alt","Classic"
        };
        static const char* kSwimNames[] = {
            "R15 Default","R15 Alt","Rthro","Rthro Alt","Classic"
        };
        ComboI("ac.id", "Idle", kIdleNames, 21, settings::troll::anim_idle);
        ComboI("ac.ru", "Run", kRunNames, 11, settings::troll::anim_run);
        ComboI("ac.wk", "Walk", kWalkNames, 11, settings::troll::anim_walk);
        ComboI("ac.jp", "Jump", kJumpNames, 11, settings::troll::anim_jump);
        ComboI("ac.fa", "Fall", kFallNames, 11, settings::troll::anim_fall);
        ComboI("ac.cl", "Climb", kClimbNames, 5, settings::troll::anim_climb);
        ComboI("ac.sw", "Swim", kSwimNames, 5, settings::troll::anim_swim);
    }
    GEnd();

    GBegin("Misc");
    Checkbox("mv.wm", "Watermark", settings::ui::watermark);
    Checkbox("mv.hit", "Hit Tracers", settings::visuals::hit_tracers_enabled);
    if (settings::visuals::hit_tracers_enabled)
        SliderF("mv.htd", "Duration", settings::visuals::hit_tracers_duration, 0.1f, 5.f);
    SliderF("mv.fis", "Fade In Speed", settings::visuals::fade_in_speed, 0.5f, 20.f);
    SliderF("mv.fos", "Fade Out Speed", settings::visuals::fade_out_speed, 0.5f, 20.f);
    GEnd();
    ImGui::EndChild();
}

// ─── Tab content: RAGE ───────────────────────────────────────────────────────
static void TabRage() {
    float hw = (ImGui::GetContentRegionAvail().x - 8.f) / 2.f;

    ImGui::BeginChild("##rage_L", { hw, 0.f });
    GBegin("Rage");
    Checkbox("rg.hs", "Hit Sounds", settings::rage::hitsounds);
    if (settings::rage::hitsounds) {
        ComboI("rg.hst", "Sound Type", kHitsoundType, kHitsoundTypeCnt, settings::rage::hitsound_type);
        ComboI("rg.hsm", "Method", kActMode, 2, settings::rage::hitsound_method);
    }
    Checkbox("rg.rf", "Rapid Fire", settings::rage::rapidfire);
    Sep();
    Checkbox("rg.ht", "Hit Tracers", settings::rage::hit_tracers);
    if (settings::rage::hit_tracers) {
        ColorChip("rg.htc", "Tracer Color", settings::rage::hit_tracers_color);
        SliderF("rg.htd", "Opacity", settings::rage::hit_tracers_duration, 0.1f, 5.f);
    }
    GEnd();

    GBegin("Spin 360");
    Checkbox("sp.en", "Enabled", settings::rage::spin360::enabled);
    if (settings::rage::spin360::enabled) {
        SliderF("sp.spd", "Speed", settings::rage::spin360::speed, 0.5f, 20.f);
        ComboI("sp.act", "Activation", kActMode, kActCount, settings::rage::spin360::activation_mode);
        KeyBindVk("sp.kb", "Keybind", settings::rage::spin360::keybind);
    }
    GEnd();
    ImGui::EndChild();

    ImGui::SameLine(0, 8.f);

    ImGui::BeginChild("##rage_R", { hw, 0.f });
    GBegin("Hip Height");
    Checkbox("hh.en", "Enabled", settings::rage::hipheight::enabled);
    if (settings::rage::hipheight::enabled)
        SliderF("hh.h", "Height", settings::rage::hipheight::height, 0.f, 10.f);
    GEnd();

    GBegin("Combat Teleport");
    Checkbox("ak.en", "Combat Teleport", settings::rage::autokill::enabled);
    if (settings::rage::autokill::enabled) {
        ComboI("ak.act", "Activation", kActMode, kActCount, settings::rage::autokill::activation_mode);
        KeyBindVk("ak.kb", "Keybind", settings::rage::autokill::keybind);
    }
    GEnd();

    GBegin("Orbit");
    Checkbox("orb.en", "Enabled", settings::movement::orbit::enabled);
    if (settings::movement::orbit::enabled) {
        ComboI("orb.act", "Activation", kActMode, kActCount, settings::movement::orbit::activation_mode);
        KeyBindVk("orb.kb", "Keybind", settings::movement::orbit::keybind);
        ComboI("orb.tp", "Orbit Type", kOrbitType, kOrbitTypeCnt, settings::movement::orbit::orbit_type);
        SliderF("orb.spd", "Speed", settings::movement::orbit::speed, 1.f, 100.f, "%.1f");
        SliderF("orb.r", "Radius", settings::movement::orbit::radius, 1.f, 50.f);
        SliderF("orb.h", "Height Offset", settings::movement::orbit::height_offset, -20.f, 20.f);
        Checkbox("orb.st", "Spectate Target", settings::movement::orbit::spectate_target);
        Checkbox("orb.rnd", "Randomize", settings::movement::orbit::randomize);
        if (settings::movement::orbit::randomize) {
            SliderF("orb.rx", "Rand X", settings::movement::orbit::randomize_x, 0.f, 20.f);
            SliderF("orb.ry", "Rand Y", settings::movement::orbit::randomize_y, 0.f, 20.f);
        }
    }
    GEnd();

    ImGui::EndChild();
}

// ─── Tab content: WORLD ──────────────────────────────────────────────────────
static void TabWorld() {
    float hw = (ImGui::GetContentRegionAvail().x - 8.f) / 2.f;

    ImGui::BeginChild("##world_L", { hw, 0.f });
    GBegin("Lighting");
    Checkbox("lg.fog", "Fog", settings::lighting::fog::enabled);
    if (settings::lighting::fog::enabled) {
        SliderF("lg.fgs", "Fog Start", settings::lighting::fog::fog_start, 0.f, 500.f, "%.0f");
        SliderF("lg.fge", "Fog End", settings::lighting::fog::fog_end, 0.f, 2000.f, "%.0f");
        static float fog_col[4];
        fog_col[0] = settings::lighting::fog::fog_r;
        fog_col[1] = settings::lighting::fog::fog_g;
        fog_col[2] = settings::lighting::fog::fog_b;
        fog_col[3] = 1.f;
        if (ColorChip("lg.fgc", "Fog Color", fog_col)) {
            settings::lighting::fog::fog_r = fog_col[0];
            settings::lighting::fog::fog_g = fog_col[1];
            settings::lighting::fog::fog_b = fog_col[2];
        }
    }
    Checkbox("lg.sh", "Disable Shadows", settings::lighting::shadows::disable);
    Sep();
    Checkbox("lg.ct", "Override Clock", settings::lighting::clocktime::enabled);
    if (settings::lighting::clocktime::enabled)
        SliderF("lg.ctv", "Time", settings::lighting::clocktime::clock_time, 0.f, 24.f, "%.1f h");
    Checkbox("lg.ex", "Override Exposure", settings::lighting::exposure::enabled);
    if (settings::lighting::exposure::enabled)
        SliderF("lg.exv", "Exposure", settings::lighting::exposure::exposure, -3.f, 3.f);
    Sep();
    Checkbox("lg.amb", "Ambient Override", settings::lighting::ambient::enabled);
    if (settings::lighting::ambient::enabled) {
        static float amb_col[4];
        amb_col[0] = settings::lighting::ambient::color[0];
        amb_col[1] = settings::lighting::ambient::color[1];
        amb_col[2] = settings::lighting::ambient::color[2];
        amb_col[3] = 1.f;
        if (ColorChip("lg.ambc", "Ambient Color", amb_col)) {
            settings::lighting::ambient::color[0] = amb_col[0];
            settings::lighting::ambient::color[1] = amb_col[1];
            settings::lighting::ambient::color[2] = amb_col[2];
        }
    }
    GEnd();
    ImGui::EndChild();

    ImGui::SameLine(0, 8.f);

    ImGui::BeginChild("##world_R", { hw, 0.f });
    GBegin("Weather");
    Checkbox("lg.ltng", "Lightning", settings::visuals::lightning::enabled);
    if (settings::visuals::lightning::enabled)
        SliderF("lg.ltng.iv", "Interval (s)", settings::visuals::lightning::interval, 5.f, 20.f, "%.0f s");
    Checkbox("rg.snow", "Snow Mode", settings::rage::snow_mode);
    GEnd();

    GBegin("Sky Shader");
    static const char* kSkyStyles[] = { "Liquid", "Aurora", "Stars", "Galaxy", "Retrowave", "Sunset", "Plasma" };
    Checkbox("ws.ss", "Sky Shader", settings::visuals::sky_shader);
    if (settings::visuals::sky_shader) {
        ComboI("ws.sss", "Style", kSkyStyles, 7, settings::visuals::sky_shader_style);
        ColorChip("##ws.sst", "Tint", settings::visuals::sky_shader_tint);
    }
    GEnd();
    ImGui::EndChild();
}

// ─── Tab content: MISC ───────────────────────────────────────────────────────
static void TabMisc() {
    float hw = (ImGui::GetContentRegionAvail().x - 8.f) / 2.f;

    ImGui::BeginChild("##move_L", { hw, 0.f });
    GBegin("Misc");
    Checkbox("ms2.nc", "Noclip", settings::rage::noclip);
    GEnd();

    GBegin("Speed Hack");
    Checkbox("sp.en", "Enabled", settings::movement::speedhack::enabled);
    if (settings::movement::speedhack::enabled) {
        ComboI("sp.md", "Mode", kSpeedMode, kSpeedModeCount, settings::movement::speedhack::mode);
        SliderF("sp.spd", "Speed", settings::movement::speedhack::speed, 1.f, 500.f, "%.0f");
        ComboI("sp.act", "Activation", kActMode, kActCount, settings::movement::speedhack::activation_mode);
        KeyBindVk("sp.kb", "Keybind", settings::movement::speedhack::keybind);
    }
    GEnd();

    GBegin("Jump Hack");
    Checkbox("jh.en", "Enabled", settings::movement::jumphack::enabled);
    if (settings::movement::jumphack::enabled) {
        SliderF("jh.v", "Jump Power", settings::movement::jumphack::value, 1.f, 300.f, "%.0f");
        ComboI("jh.act", "Activation", kActMode, kActCount, settings::movement::jumphack::activation_mode);
        KeyBindVk("jh.kb", "Keybind", settings::movement::jumphack::keybind);
    }
    Checkbox("jh.nc", "No Jump Cooldown", settings::movement::nojumpcooldown::enabled);
    GEnd();

    GBegin("Bunny Hop");
    Checkbox("bhop.en", "Enabled", settings::movement::bhop::enabled);
    if (settings::movement::bhop::enabled) {
        ComboI("bhop.act", "Activation", kActMode, kActCount, settings::movement::bhop::activation_mode);
        if (settings::movement::bhop::activation_mode != 2)
            KeyBindVk("bhop.kb", "Keybind", settings::movement::bhop::keybind);
    }
    GEnd();

    GBegin("Fly Hack");
    Checkbox("fly.en", "Enabled", settings::movement::flyhack::enabled);
    if (settings::movement::flyhack::enabled) {
        ComboI("fly.md", "Mode", kFlyMode, kFlyModeCount, settings::movement::flyhack::mode);
        SliderF("fly.spd", "Speed", settings::movement::flyhack::speed, 1.f, 300.f, "%.0f");
        ComboI("fly.act", "Activation", kActMode, kActCount, settings::movement::flyhack::activation_mode);
        KeyBindVk("fly.kb", "Keybind", settings::movement::flyhack::keybind);
    }
    GEnd();

    GBegin("Exploits");
    Checkbox("ex.afk", "Anti AFK", settings::exploits::antiafk::enabled);
    Checkbox("ex.fp", "Freeze Player", settings::exploits::freezeplayer::enabled);
    if (settings::exploits::freezeplayer::enabled) {
        ComboI("ex.fpact", "Activation", kActMode, kActCount, settings::exploits::freezeplayer::activation_mode);
        KeyBindVk("ex.fpkb", "Keybind", settings::exploits::freezeplayer::keybind);
    }
    GEnd();
    ImGui::EndChild();

    ImGui::SameLine(0, 8.f);

    ImGui::BeginChild("##move_R", { hw, 0.f });
    GBegin("Tickrate");
    Checkbox("tk.en", "Enabled", settings::movement::tickrate::enabled);
    if (settings::movement::tickrate::enabled)
        SliderF("tk.v", "FPS Cap", settings::movement::tickrate::value, 30.f, 1000.f, "%.0f");
    GEnd();

    GBegin("Gravity");
    Checkbox("gv.en", "Enabled", settings::movement::gravity::enabled);
    if (settings::movement::gravity::enabled)
        SliderF("gv.v", "Gravity", settings::movement::gravity::value, 0.f, 800.f, "%.1f");
    GEnd();

    GBegin("Freecam");
    Checkbox("fc.en", "Enabled", settings::movement::freecam::enabled);
    if (settings::movement::freecam::enabled) {
        SliderF("fc.spd", "Speed", settings::movement::freecam::speed, 5.f, 200.f, "%.0f");
        SliderF("fc.sns", "Sensitivity", settings::movement::freecam::sensitivity, 0.0005f, 0.01f, "%.4f");
    }
    GEnd();

    GBegin("Camera FOV");
    Checkbox("cfov.en", "Enabled", settings::misc::camera_fov::enabled);
    if (settings::misc::camera_fov::enabled)
        SliderF("cfov.v", "FOV", settings::misc::camera_fov::fov, 10.f, 120.f, "%.0f");
    GEnd();

    GBegin("Misc");
    Checkbox("ms.ns", "Name Spoofer", settings::misc::name_spoofer);
    if (settings::misc::name_spoofer) {
        RefInput("##ms.dn", settings::misc::spoof_display_name,
            sizeof(settings::misc::spoof_display_name));
    }
    GEnd();
    ImGui::EndChild();
}

// ─── Panel: Settings ─────────────────────────────────────────────────────────
static void PanelSettings() {
    // ── Config system ────────────────────────────────────────────────────────
    // dialogs run on a worker thread so the DX11 render loop never blocks
    enum class CfgDialogType { None, Save, Load };
    static std::atomic<CfgDialogType> s_dialog_type{ CfgDialogType::None };
    static std::atomic<bool>          s_dialog_ready{ false };
    static std::string                s_dialog_result;
    static std::mutex                 s_dialog_mtx;
    static std::atomic<bool>          s_dialog_running{ false };

    static std::vector<config::config_info_t> s_cfg_list;
    static int  s_cfg_sel = -1;
    static bool s_cfg_dirty = true;

    if (s_cfg_dirty) {
        s_cfg_list = config::get_config_list();
        s_cfg_dirty = false;
    }

    // poll result from worker thread
    if (s_dialog_ready.exchange(false)) {
        std::string name;
        { std::lock_guard<std::mutex> lk(s_dialog_mtx); name = s_dialog_result; }
        if (!name.empty()) {
            if (s_dialog_type == CfgDialogType::Save) {
                config::save_config(name);
                s_cfg_dirty = true;
            }
            else {
                config::load_config(name);
            }
        }
        s_dialog_type = CfgDialogType::None;
    }

    // spawn dialog on a worker thread — never blocks the render thread
    auto launch_dialog = [](CfgDialogType type) {
        if (s_dialog_running.exchange(true)) return; // already open
        s_dialog_type = type;
        std::thread([type]() {
            config::ensure_config_directory();
            char szFile[MAX_PATH] = {};
            const std::string config_dir = config::get_config_directory();

            OPENFILENAMEA ofn = {};
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = nullptr;
            ofn.lpstrFilter = "JSON Config\0*.json\0All Files\0*.*\0";
            ofn.lpstrFile = szFile;
            ofn.nMaxFile = MAX_PATH;
            ofn.lpstrInitialDir = config_dir.empty() ? nullptr : config_dir.c_str();
            ofn.Flags = OFN_NOCHANGEDIR;

            bool ok = false;
            if (type == CfgDialogType::Save) {
                ofn.lpstrTitle = "Save Config";
                ofn.Flags |= OFN_OVERWRITEPROMPT;
                ofn.lpstrDefExt = "json";
                ok = GetSaveFileNameA(&ofn);
            }
            else {
                ofn.lpstrTitle = "Load Config";
                ofn.Flags |= OFN_FILEMUSTEXIST;
                ok = GetOpenFileNameA(&ofn);
            }

            std::string result;
            if (ok) {
                std::string full = szFile;
                size_t sl = full.find_last_of("\\/");
                result = (sl != std::string::npos) ? full.substr(sl + 1) : full;
                size_t dot = result.rfind('.');
                if (dot != std::string::npos) result = result.substr(0, dot);
            }

            { std::lock_guard<std::mutex> lk(s_dialog_mtx); s_dialog_result = result; }
            s_dialog_running = false;
            s_dialog_ready = true;
            }).detach();
        };

    bool dialog_busy = s_dialog_running.load();
    float hw = (ImGui::GetContentRegionAvail().x - 8.f) / 2.f;

    ImGui::BeginChild("##set_L", { hw, 0.f });
    GBegin("Configs");
    float bw2 = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;

    if (dialog_busy) ImGui::BeginDisabled();
    if (RefButton("Save##cfgs", bw2, 28.f, RefBtnKind::Normal, Glyph(IC::Save), 12.f))
        launch_dialog(CfgDialogType::Save);
    ImGui::SameLine();
    if (RefButton("Load##cfgl", bw2, 28.f, RefBtnKind::Normal, Glyph(IC::Load), 12.f))
        launch_dialog(CfgDialogType::Load);
    if (dialog_busy) ImGui::EndDisabled();

    // saved config list — reference 32 px rows with rounded highlight
    if (!s_cfg_list.empty()) {
        Sep();
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, { 8.f, 4.f });
        for (int i = 0; i < (int)s_cfg_list.size(); ++i) {
            const bool sel = (s_cfg_sel == i);
            ImGui::PushID(i);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const float ravail = std::max(60.f, ImGui::GetContentRegionAvail().x);
            const ImVec2 rp = ImGui::GetCursorScreenPos();
            const float rh = 28.f;
            const bool clicked = ImGui::InvisibleButton(s_cfg_list[i].name.c_str(), { ravail, rh });
            const bool hover = ImGui::IsItemHovered();
            if (sel) dl->AddRectFilled(rp, { rp.x + ravail, rp.y + rh }, U32(T::RAISED), 7.f);
            else if (hover) dl->AddRectFilled(rp, { rp.x + ravail, rp.y + rh }, U32(T::HOVER), 7.f);
            RefText(dl, RefFace::Icon, 13.f, rp.x + 15.f, rp.y + rh * 0.5f,
                sel ? U32(T::ACCENT) : U32(T::MUTED), Glyph(IC::Folder), 0.5f);
            const std::string shown = ShortenText(RefFace::Medium, 12.5f,
                s_cfg_list[i].name, std::max(20.f, ravail - 34.f));
            RefText(dl, RefFace::Medium, 12.5f, rp.x + 26.f, rp.y + rh * 0.5f + 1.f,
                sel ? U32(T::BRIGHT) : U32(T::LABEL), shown.c_str());
            if (clicked) s_cfg_sel = i;
            ImGui::PopID();
        }
        ImGui::PopStyleVar();
        if (s_cfg_sel >= 0 && s_cfg_sel < (int)s_cfg_list.size()) {
            Sep();
            if (RefButton("Load selected##cfgls", bw2, 28.f, RefBtnKind::Normal, Glyph(IC::Load), 12.f))
                config::load_config(s_cfg_list[s_cfg_sel].name);
            ImGui::SameLine();
            if (RefButton("Delete##cfgd", bw2, 28.f, RefBtnKind::Danger, Glyph(IC::Trash), 12.f)) {
                config::delete_config(s_cfg_list[s_cfg_sel].name);
                s_cfg_sel = -1;
                s_cfg_dirty = true;
            }
        }
    }
    else {
        Sep();
        ImGui::TextDisabled("No saved configs");
    }
    GEnd();

    GBegin("Menu");
    KeyBindVk("mn.kb", "Menu Keybind", settings::menu::menu_keybind);
    KeyBindVk("mn.pk", "Panic Key", settings::menu::panic_key);
    Checkbox("mn.sp", "Streamproof", settings::menu::streamproof);
    Checkbox("mn.vs", "VSync", settings::menu::vsync);
    Checkbox("mn.hc", "Hide Console", settings::menu::hide_console);
    Checkbox("mn.pm", "Performance Mode", settings::menu::performance_mode);
    GEnd();

    GBegin("Performance");
    Checkbox("pc.fps", "FPS Cap", settings::cilent::fpscaps::enabled);
    Checkbox("pc.key", "Show Keybinds", settings::ui::keybinds);
    GEnd();

    ImGui::EndChild();

    ImGui::SameLine(0, 8.f);

    ImGui::BeginChild("##set_R", { hw, 0.f });
    GBegin("Watermark");
    Checkbox("wm.on", "Show Watermark", settings::ui::watermark);
    if (settings::ui::watermark) {
        Sep();
        Checkbox("wm.cn", "Cheat Name", settings::watermark::show_cheat_name);
        Checkbox("wm.dn", "Display Name", settings::watermark::show_display_name);
        Checkbox("wm.un", "Username", settings::watermark::show_username);
        Checkbox("wm.fps", "FPS", settings::watermark::show_fps);
        Checkbox("wm.ip", "Server IP", settings::watermark::show_server_ip);
        Sep();
        ComboI("wm.sep", "Separator", kSepType, kSepCount, settings::watermark::separator_type);
        ColorChip("wm.col", "Text Color", settings::watermark::text_color);
        Checkbox("wm.rb", "Rainbow", settings::watermark::rainbow);
        if (settings::watermark::rainbow)
            SliderF("wm.rbs", "Rainbow Speed", settings::watermark::rainbow_speed, 0.1f, 10.f);
    }
    GEnd();

    GBegin("Theme");
    ColorChip("th.ac", "Accent Color", settings::ui::accent_color);
    Checkbox("th.tr", "Transparent", settings::ui::transparent);
    GEnd();

    GBegin("Music Player");
    Checkbox("sp.en", "Show Music Player", spotify::enabled);
    GEnd();
    ImGui::EndChild();
}

// ─── Rage Bot tab: player list, one-click tp-behind + shoot ─────────────────
static void TabRageBot() {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2      p0 = ImGui::GetCursorScreenPos();
    float       avw = ImGui::GetContentRegionAvail().x;
    (void)p0; (void)avw;

    static constexpr float RB_ROW_H = 30.f;
    static constexpr float RB_BTN_W = 90.f;

    // ── Keybind teleport settings ─────────────────────────────────────────────
    GBegin("Auto Teleport");
    ComboI("rbt.act", "Activation", kActMode, kActCount, s_rbot_kb_activation);
    KeyBindVk("rbt.kb", "Keybind", s_rbot_keybind);
    GEnd();

    std::vector<cache::entity_t> snap;
    {
        std::lock_guard<std::mutex> lk(cache::mtx);
        snap = cache::cached_players;
    }

    ImGui::BeginChild("##rbot_scroll", { 0.f, 0.f }, ImGuiChildFlags_None);

    if (snap.empty()) {
        ImVec2 av = ImGui::GetContentRegionAvail();
        const char* msg = "No players in range";
        ImVec2 ts = ImGui::CalcTextSize(msg);
        ImGui::SetCursorPos({ (av.x - ts.x) * 0.5f, (av.y - ts.y) * 0.5f });
        ImGui::TextColored(T::DIM, "%s", msg);
    }

    int row = 0;
    for (auto& ent : snap) {
        auto hrp_it = ent.parts.find("HumanoidRootPart");
        if (hrp_it == ent.parts.end() || !hrp_it->second.address) { ++row; continue; }

        ImGui::PushID(row);
        ImVec2 rp = ImGui::GetCursorScreenPos();
        float  rw = ImGui::GetContentRegionAvail().x;

        bool hov = ImGui::IsMouseHoveringRect(rp, { rp.x + rw, rp.y + RB_ROW_H });
        ImU32 bg = hov ? IM_COL32(8, 30, 48, 220)
            : (row % 2 == 0 ? IM_COL32(0, 12, 24, 120) : IM_COL32(2, 16, 30, 105));
        dl->AddRectFilled(rp, { rp.x + rw, rp.y + RB_ROW_H }, bg);
        if (hov) dl->AddRectFilled(rp, { rp.x + 2.f, rp.y + RB_ROW_H }, U32(T::ACCENT));

        const std::string& dname = ent.display_name.empty() ? ent.name : ent.display_name;
        std::string disp = dname.size() > 28 ? dname.substr(0, 26) + ".." : dname;
        {
            ImVec2 txt_pos = { rp.x + 10.f, rp.y + (RB_ROW_H - ImGui::GetFontSize()) * 0.5f };
            ImGui::SetCursorScreenPos(txt_pos);
            if (ent.knocked) {
                ImGui::TextColored(ImVec4(0.78f, 0.23f, 0.23f, 1.f), "%s", disp.c_str());
            }
            else {
                ImVec4 ac = T::ACCENT;
                ac.w = 1.f;
                ac.x = ac.x * 0.85f + 0.05f;
                ac.y = ac.y * 0.85f + 0.05f;
                ac.z = ac.z * 0.85f + 0.05f;
                ImGui::TextColored(ac, "%s", disp.c_str());
            }
        }

        float bx = rp.x + rw - RB_BTN_W - 6.f;
        float by = rp.y + (RB_ROW_H - 20.f) * 0.5f;
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 3.f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.f, 0.f));
        ImGui::SetCursorScreenPos({ bx, by });
        ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(0, 16, 29, 255));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, AccA(50));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, AccA(120));
        ImGui::PushStyleColor(ImGuiCol_Text, AccA(230));

        if (ImGui::Button("TELEPORT##rbt", { RB_BTN_W, 20.f })) {
            do {
                try {
                    auto tgt_prim = hrp_it->second.get_primitive();
                    if (!tgt_prim.address) break;

                    auto tgt_pos = memory->read<math::vector3>(
                        tgt_prim.address + Offsets::Primitive::Position);

                    // default: shift Z, override with actual forward if readable
                    math::vector3 behind = { tgt_pos.x, tgt_pos.y, tgt_pos.z + 3.f };
                    try {
                        auto rot = memory->read<math::matrix3>(
                            tgt_prim.address + Offsets::Primitive::Rotation);
                        math::vector3 fwd = rot.forward();
                        behind = { tgt_pos.x - fwd.x * 3.f, tgt_pos.y, tgt_pos.z - fwd.z * 3.f };
                    }
                    catch (...) {}

                    {
                        std::lock_guard<std::mutex> lk2(cache::mtx);
                        auto lit = cache::cached_local_player.parts.find("HumanoidRootPart");
                        if (lit == cache::cached_local_player.parts.end() || !lit->second.address) break;
                        auto loc_prim = lit->second.get_primitive();
                        if (!loc_prim.address) break;
                        math::vector3 zero{};
                        memory->write<math::vector3>(
                            loc_prim.address + Offsets::Primitive::Position, behind);
                        memory->write<math::vector3>(
                            loc_prim.address + Offsets::Primitive::AssemblyLinearVelocity, zero);
                        s_rbot_tp_locked = true;
                        s_rbot_tp_lock_pos = behind;
                        s_rbot_tp_lock_prim = loc_prim.address;
                    }

                    math::vector3 head_pos = tgt_pos;
                    auto head_it = ent.parts.find("Head");
                    if (head_it != ent.parts.end() && head_it->second.address) {
                        try {
                            auto hp = head_it->second.get_primitive();
                            if (hp.address)
                                head_pos = memory->read<math::vector3>(
                                    hp.address + Offsets::Primitive::Position);
                        }
                        catch (...) {}
                    }
                    if (raycast_silent::installed())
                        raycast_silent::set_active(true, head_pos, false);

                    INPUT inp[2]{};
                    inp[0].type = INPUT_MOUSE; inp[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
                    inp[1].type = INPUT_MOUSE; inp[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
                    SendInput(2, inp, sizeof(INPUT));
                }
                catch (...) {}
            } while (false);
        }

        ImGui::PopStyleColor(4);
        ImGui::PopStyleVar(2);

        dl->AddLine({ rp.x, rp.y + RB_ROW_H }, { rp.x + rw, rp.y + RB_ROW_H }, U32(T::BORDER));
        ImGui::SetCursorScreenPos({ rp.x, rp.y + RB_ROW_H });
        ImGui::Dummy({ rw, 0.f });
        ImGui::PopID();
        ++row;
    }

    ImGui::EndChild();

    // ── Rage bot / teleport ───────────────────────────────────────────────────
    ImGui::Spacing();
    TabRageBot();
}


// ─── Skin Changer tab ────────────────────────────────────────────────────────
static void TabSkinChanger() {
    float hw = (ImGui::GetContentRegionAvail().x - 8.f) / 2.f;

    ImGui::BeginChild("##skin_L", { hw, 0.f });

    GBegin("Skin Changer");
    Checkbox("sk.en", "Enabled", settings::skinchanger::enabled);
    Checkbox("sk.reap", "Auto Reapply", settings::skinchanger::auto_reapply);
    SliderF("sk.interval", "Reapply Interval", settings::skinchanger::reapply_interval, 0.1f, 5.0f, "%.1fs");
    KeyBindVk("sk.probe", "Probe Key", settings::skinchanger::probe_keybind);
    GEnd();

    GBegin("Status");
    ImGui::TextColored(T::GACC, "%s", features::skinchanger::last_status());
    if (ImGui::Button("Probe Held Weapon")) {
        features::skinchanger::probe_held_tool("probed_skin");
    }
    ImGui::SameLine();
    if (ImGui::Button("Restore All")) {
        features::skinchanger::restore_all();
    }
    GEnd();

    ImGui::EndChild();

    ImGui::SameLine(0, 8.f);

    ImGui::BeginChild("##skin_R", { hw, 0.f });

    // weapon skin selectors — scrollable list
    GBegin("Weapon Skins");
    static int scroll_weapon = 0;
    constexpr int kWeaponCount = static_cast<int>(RivalsWeapon::COUNT);
    constexpr int kPageSize = 8;

    // nav buttons
    {
        char pg[32];
        snprintf(pg, sizeof(pg), "%d/%d", scroll_weapon / kPageSize + 1,
            (kWeaponCount + kPageSize - 1) / kPageSize);
        ImGui::Text("%s", pg);
        ImGui::SameLine();
        if (ImGui::SmallButton("<##skp")) {
            scroll_weapon -= kPageSize;
            if (scroll_weapon < 0) scroll_weapon = 0;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton(">##skn")) {
            scroll_weapon += kPageSize;
            if (scroll_weapon >= kWeaponCount) scroll_weapon = kWeaponCount - kPageSize;
            if (scroll_weapon < 0) scroll_weapon = 0;
        }
    }

    for (int i = scroll_weapon; i < scroll_weapon + kPageSize && i < kWeaponCount; ++i) {
        auto weapon = static_cast<RivalsWeapon>(i);
        auto skins = get_skins_for_weapon(weapon);
        int skin_count = static_cast<int>(skins.size());

        // build combo items
        static thread_local std::vector<const char*> items;
        items.clear();
        for (auto& s : skins) items.push_back(s.c_str());

        char id[32]; snprintf(id, sizeof(id), "sk.w%d", i);
        ComboI(id, weapon_display_names[i], items.data(), skin_count,
            settings::skinchanger::skin_selection[i]);
    }
    GEnd();

    ImGui::EndChild();
}

// ─── Tab bar draw ─────────────────────────────────────────────────────────────
static const char* kTabNames[] = { "Home", "Aimbot", "Trigger", "Silent", "Visuals", "World", "Rage", "Misc", "Settings" };
static const int   kTabCount = 9;

static void DrawTabBar() {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float avail = ImGui::GetContentRegionAvail().x;
    const float th = 30.f;
    const float pad = 3.f;
    const float tw = (avail - pad * 2.f) / kTabCount;
    const float pillH = th - pad * 2.f;

    // neutral rounded pill nav strip (reference style)
    dl->AddRectFilled(p, { p.x + avail, p.y + th }, U32(Surf(T::CARD)), th * 0.5f);
    dl->AddRect(p, { p.x + avail, p.y + th }, U32(T::EDGE), th * 0.5f, 0, 1.f);

    for (int i = 0; i < kTabCount; ++i) {
        const float x0 = p.x + pad + i * tw;
        const float y0 = p.y + pad;
        const bool active = (g_tab == i);
        char tbid[16]; snprintf(tbid, sizeof(tbid), "##tab%d", i);

        float& a = HoverAnim(tbid);
        const bool hov = ImGui::IsMouseHoveringRect({ x0, y0 }, { x0 + tw, y0 + pillH });
        a = Clamp01(a + ImGui::GetIO().DeltaTime * 8.f * (hov ? 1.f : -1.f));

        if (active) {
            dl->AddRectFilled({ x0, y0 }, { x0 + tw, y0 + pillH }, U32(T::RAISED), pillH * 0.5f);
            dl->AddRect({ x0, y0 }, { x0 + tw, y0 + pillH },
                Mix32(U32(T::EDGE), U32(T::ACCENT), 0.55f), pillH * 0.5f, 0, 1.f);
        }
        else if (a > 0.01f) {
            dl->AddRectFilled({ x0, y0 }, { x0 + tw, y0 + pillH },
                Mix32(U32(Surf(T::CARD)), U32(T::RAISED), a), pillH * 0.5f);
        }

        RefText(dl, RefFace::Medium, 12.f, x0 + tw * 0.5f, y0 + pillH * 0.5f + 0.5f,
            U32(active ? T::BRIGHT : Lerp4(T::MUTED, T::LABEL, a)), kTabNames[i], 0.5f);

        ImGui::SetCursorScreenPos({ x0, y0 });
        ImGui::InvisibleButton(tbid, { tw, pillH });
        if (ImGui::IsItemClicked()) g_tab = i;
    }

    ImGui::SetCursorScreenPos({ p.x, p.y + th + 6.f });
}

// ─── Slim top strip: DEX + PLAYERS only (no title bar) ──────────────────────
static void DrawSlimHeader(float w) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float avail = std::max(120.f, std::min(w, ImGui::GetContentRegionAvail().x));
    const float nh = 26.f;

    // neutral rounded header band
    dl->AddRectFilled(p, { p.x + avail, p.y + nh }, U32(Surf(T::CARD)), nh * 0.5f);
    dl->AddRect(p, { p.x + avail, p.y + nh }, U32(T::EDGE), nh * 0.5f, 0, 1.f);

    // title top-left — per-letter sine wave (noir.wtf signature), reference face
    const char* kTitle = "noir.wtf";
    ImFont* tfnt = RefFont(RefFace::SemiBold);
    const float tfs = 14.5f;
    const float wtime = (float)ImGui::GetTime() * 3.0f;
    float tcx = p.x + 12.f;
    const float tcy = p.y + (nh - tfs) * 0.5f;
    for (int i = 0; kTitle[i] != '\0'; ++i) {
        char ch[2] = { kTitle[i], '\0' };
        const float yo = sinf(wtime - (float)i * 0.6f) * 1.8f;
        const ImVec2 cp(tcx, tcy + yo);
        dl->AddText(tfnt, tfs, { cp.x + 1.f, cp.y + 1.f }, IM_COL32(0, 0, 0, 170), ch);
        dl->AddText(tfnt, tfs, cp, U32(T::BRIGHT), ch);
        tcx += tfnt->CalcTextSizeA(tfs, 10000.f, 0.f, ch).x;
    }

    // Right buttons: "DEX" "PLAYERS" — clicking sets g_tab (9=Players, 10=DEX), toggle back to 0
    const char* rbtn[] = { "DEX", "PLAYERS" };
    const int   rtab[] = { 10, 9 };
    const float pillH = 20.f;
    float rx = p.x + avail - 3.f;
    for (int i = 1; i >= 0; --i) {
        const float tw = RefTextSize(RefFace::Medium, 11.5f, rbtn[i]).x;
        const float bw = tw + 22.f;
        rx -= bw;
        const float py = p.y + (nh - pillH) * 0.5f;
        const bool active = (g_tab == rtab[i]);
        char bid[16]; snprintf(bid, sizeof(bid), "##shn%d", rtab[i]);
        float& a = HoverAnim(bid);
        const bool hov = ImGui::IsMouseHoveringRect({ rx, py }, { rx + bw, py + pillH });
        a = Clamp01(a + ImGui::GetIO().DeltaTime * 8.f * (hov ? 1.f : -1.f));

        const ImU32 pbg = active ? U32(T::ACCENT)
            : Mix32(U32(Surf(T::CARD)), U32(T::RAISED), a);
        dl->AddRectFilled({ rx, py }, { rx + bw, py + pillH }, pbg, pillH * 0.5f);
        if (!active && a > 0.01f)
            dl->AddRect({ rx, py }, { rx + bw, py + pillH }, U32(T::EDGE), pillH * 0.5f, 0, 1.f);
        RefText(dl, RefFace::Medium, 11.5f, rx + bw * 0.5f, py + pillH * 0.5f + 0.5f,
            active ? OnAccent() : U32(Lerp4(T::MUTED, T::BRIGHT, a)), rbtn[i], 0.5f);

        ImGui::SetCursorScreenPos({ rx, py });
        ImGui::InvisibleButton(bid, { bw, pillH });
        if (ImGui::IsItemClicked()) g_tab = (g_tab == rtab[i]) ? 0 : rtab[i];
        rx -= 4.f;
    }

    ImGui::SetCursorScreenPos({ p.x, p.y + nh + 2.f });
}

// ─── ui::render & ui::frame_size ─────────────────────────────────────────────
namespace ui {

    ImVec2 frame_size() { return { kW, kH }; }

    void render() {
        // render_t::start_render() owns the INSERT key, WS_EX_TRANSPARENT toggle, and F7 panic kill.
        // We just read the result — zero desync, zero double-handler.
        // ── Rivals Rage: tp-lock re-write (every frame, keeps us glued behind target) ──
        if (s_rg_tp_locked && s_rg_tp_lock_prim) {
            try {
                math::vector3 zero{};
                memory->write<math::vector3>(s_rg_tp_lock_prim + Offsets::Primitive::Position, s_rg_tp_lock_pos);
                memory->write<math::vector3>(s_rg_tp_lock_prim + Offsets::Primitive::AssemblyLinearVelocity, zero);
            }
            catch (...) { s_rg_tp_locked = false; s_rg_tp_lock_prim = 0; }
        }
        if (!s_rivals_rage_active) { s_rg_tp_locked = false; s_rg_tp_lock_prim = 0; }
        // Bot tab tp-lock re-write
        if (s_rbot_tp_locked && s_rbot_tp_lock_prim) {
            try {
                math::vector3 zero{};
                memory->write<math::vector3>(s_rbot_tp_lock_prim + Offsets::Primitive::Position, s_rbot_tp_lock_pos);
                memory->write<math::vector3>(s_rbot_tp_lock_prim + Offsets::Primitive::AssemblyLinearVelocity, zero);
            }
            catch (...) { s_rbot_tp_locked = false; s_rbot_tp_lock_prim = 0; }
        }

        // ── Rage Bot keybind teleport tick ───────────────────────────────────────
        // Fires tp-behind-nearest on keybind (toggle/hold/always), same logic as
        // the per-row TELEPORT button but driven by the activation mode.
        {
            keybind::keybind_t rbt_kb{};
            rbt_kb.key = s_rbot_keybind;
            rbt_kb.mode = static_cast<keybind::activation_mode>(s_rbot_kb_activation);

            bool kb_fire = false;
            if (s_rbot_keybind != 0) {
                bool is_now_active = keybind::is_active(rbt_kb);
                if (s_rbot_kb_activation == 0) {
                    // toggle: fire once per press edge
                    static bool s_rbt_prev = false;
                    if (is_now_active && !s_rbt_prev) {
                        s_rbot_kb_toggle_st = !s_rbot_kb_toggle_st;
                    }
                    s_rbt_prev = is_now_active;
                    kb_fire = s_rbot_kb_toggle_st;
                }
                else {
                    // hold (1) or always (2)
                    kb_fire = is_now_active;
                }
            }

            if (kb_fire) {
                using clk_rbt = std::chrono::steady_clock;
                static auto s_rbt_last = clk_rbt::now();
                auto rbt_now = clk_rbt::now();
                if (std::chrono::duration_cast<std::chrono::milliseconds>(rbt_now - s_rbt_last).count() >= 100) {
                    s_rbt_last = rbt_now;
                    do {
                        // Snapshot players without holding the lock during memory reads.
                        std::vector<cache::entity_t> snap;
                        cache::entity_t loc_snap;
                        {
                            std::lock_guard<std::mutex> lk(cache::mtx);
                            snap = cache::cached_players;
                            loc_snap = cache::cached_local_player;
                        }

                        // Get local position for distance sort.
                        math::vector3 loc_pos{};
                        {
                            auto lit = loc_snap.parts.find("HumanoidRootPart");
                            if (lit != loc_snap.parts.end() && lit->second.address) {
                                try {
                                    auto lp = lit->second.get_primitive();
                                    if (lp.address)
                                        loc_pos = memory->read<math::vector3>(
                                            lp.address + Offsets::Primitive::Position);
                                }
                                catch (...) {}
                            }
                        }

                        // Find nearest alive enemy.
                        cache::entity_t nearest{};
                        float min_dsq = 1e18f;
                        for (const auto& ent : snap) {
                            if (ent.instance.address == loc_snap.instance.address) continue;
                            if (ent.knocked || ent.health <= 0.0f) continue;
                            auto hit = ent.parts.find("HumanoidRootPart");
                            if (hit == ent.parts.end() || !hit->second.address) continue;
                            try {
                                auto pp = hit->second.get_primitive();
                                if (!pp.address) continue;
                                auto pos = memory->read<math::vector3>(
                                    pp.address + Offsets::Primitive::Position);
                                float dx = pos.x - loc_pos.x, dy = pos.y - loc_pos.y, dz = pos.z - loc_pos.z;
                                float dsq = dx * dx + dy * dy + dz * dz;
                                if (dsq < min_dsq) { min_dsq = dsq; nearest = ent; }
                            }
                            catch (...) {}
                        }
                        if (!nearest.instance.address) break;

                        // Teleport behind nearest.
                        auto hrp_it = nearest.parts.find("HumanoidRootPart");
                        if (hrp_it == nearest.parts.end() || !hrp_it->second.address) break;
                        try {
                            auto tgt_prim = hrp_it->second.get_primitive();
                            if (!tgt_prim.address) break;
                            auto tgt_pos = memory->read<math::vector3>(
                                tgt_prim.address + Offsets::Primitive::Position);

                            math::vector3 behind = { tgt_pos.x, tgt_pos.y, tgt_pos.z + 3.f };
                            try {
                                auto rot = memory->read<math::matrix3>(
                                    tgt_prim.address + Offsets::Primitive::Rotation);
                                math::vector3 fwd = rot.forward();
                                behind = { tgt_pos.x - fwd.x * 3.f, tgt_pos.y, tgt_pos.z - fwd.z * 3.f };
                            }
                            catch (...) {}

                            auto lit = loc_snap.parts.find("HumanoidRootPart");
                            if (lit == loc_snap.parts.end() || !lit->second.address) break;
                            auto loc_prim = lit->second.get_primitive();
                            if (!loc_prim.address) break;
                            math::vector3 zero{};
                            memory->write<math::vector3>(loc_prim.address + Offsets::Primitive::Position, behind);
                            memory->write<math::vector3>(loc_prim.address + Offsets::Primitive::AssemblyLinearVelocity, zero);
                            s_rbot_tp_locked = true;
                            s_rbot_tp_lock_pos = behind;
                            s_rbot_tp_lock_prim = loc_prim.address;

                            // aim at head + shoot
                            math::vector3 head_pos = tgt_pos;
                            auto head_it = nearest.parts.find("Head");
                            if (head_it != nearest.parts.end() && head_it->second.address) {
                                try {
                                    auto hp = head_it->second.get_primitive();
                                    if (hp.address)
                                        head_pos = memory->read<math::vector3>(
                                            hp.address + Offsets::Primitive::Position);
                                }
                                catch (...) {}
                            }
                            if (raycast_silent::installed())
                                raycast_silent::set_active(true, head_pos, false);
                            INPUT inp[2]{};
                            inp[0].type = INPUT_MOUSE; inp[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
                            inp[1].type = INPUT_MOUSE; inp[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
                            SendInput(2, inp, sizeof(INPUT));
                        }
                        catch (...) {}
                    } while (false);
                }
            }
        }

        // ── Rivals Rage tick: uses player-list selected target, tp behind, kill ────
        // Enable rage AFTER selecting a player in the Players tab — same target source.
        if (s_rivals_rage_active) {
            using clk_rg = std::chrono::steady_clock;
            static auto s_rg_last = clk_rg::now();
            auto rg_now = clk_rg::now();
            if (std::chrono::duration_cast<std::chrono::milliseconds>(rg_now - s_rg_last).count() >= 100) {
                s_rg_last = rg_now;
                do {
                    // need a selected player from the player list
                    const uint64_t sel_addr = settings::rage::playerlist::selected_address;
                    if (!sel_addr) break;

                    // get local HRP prim
                    uint64_t local_prim_addr = 0;
                    {
                        std::lock_guard<std::mutex> lk(cache::mtx);
                        auto lit = cache::cached_local_player.parts.find("HumanoidRootPart");
                        if (lit != cache::cached_local_player.parts.end() && lit->second.address) {
                            try {
                                auto lp = lit->second.get_primitive();
                                if (lp.address) local_prim_addr = lp.address;
                            }
                            catch (...) {}
                        }
                    }
                    if (!local_prim_addr) break;

                    // find selected player in cache by HRP address
                    std::lock_guard<std::mutex> lk(cache::mtx);
                    for (auto& ent : cache::cached_players) {
                        auto hrp_it = ent.parts.find("HumanoidRootPart");
                        if (hrp_it == ent.parts.end()) continue;
                        if (hrp_it->second.address != sel_addr) continue;
                        try {
                            auto tgt_prim = hrp_it->second.get_primitive();
                            if (!tgt_prim.address) break;

                            auto tgt_pos = memory->read<math::vector3>(
                                tgt_prim.address + Offsets::Primitive::Position);

                            // head for silent aim
                            math::vector3 head_pos = tgt_pos;
                            auto head_it = ent.parts.find("Head");
                            if (head_it != ent.parts.end() && head_it->second.address) {
                                try {
                                    auto hp = head_it->second.get_primitive();
                                    if (hp.address)
                                        head_pos = memory->read<math::vector3>(hp.address + Offsets::Primitive::Position);
                                }
                                catch (...) {}
                            }

                            // behind: read HRP rotation, step opposite of forward
                            math::vector3 behind_pos = { tgt_pos.x, tgt_pos.y, tgt_pos.z + 3.f };
                            try {
                                auto rot = memory->read<math::matrix3>(
                                    tgt_prim.address + Offsets::Primitive::Rotation);
                                math::vector3 fwd = rot.forward();
                                behind_pos = {
                                    tgt_pos.x - fwd.x * 3.f,
                                    tgt_pos.y,
                                    tgt_pos.z - fwd.z * 3.f
                                };
                            }
                            catch (...) {}

                            // teleport local player behind target
                            math::vector3 zero{};
                            memory->write<math::vector3>(local_prim_addr + Offsets::Primitive::Position, behind_pos);
                            memory->write<math::vector3>(local_prim_addr + Offsets::Primitive::AssemblyLinearVelocity, zero);
                            // lock position to fight server snap-back
                            s_rg_tp_locked = true;
                            s_rg_tp_lock_pos = behind_pos;
                            s_rg_tp_lock_prim = local_prim_addr;

                            // aim + shoot
                            if (raycast_silent::installed())
                                raycast_silent::set_active(true, head_pos, false);
                            INPUT inp[2]{};
                            inp[0].type = INPUT_MOUSE; inp[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
                            inp[1].type = INPUT_MOUSE; inp[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
                            SendInput(2, inp, sizeof(INPUT));
                        }
                        catch (...) {}
                        break;
                    }
                } while (false);
            }
        }

        if (!ui::g_menu_visible) return;

        // ── loverboy defaults — applied once ─────────────────────────────────
        static bool s_lb_defaults = false;
        if (!s_lb_defaults) {
            s_lb_defaults = true;
            // base UI accent → loverboy azure (only if still the stock mint default #53D6B9)
            float* ac = settings::ui::accent_color;
            if (fabsf(ac[0] - 83 / 255.f) < 0.03f && fabsf(ac[1] - 214 / 255.f) < 0.03f &&
                fabsf(ac[2] - 185 / 255.f) < 0.03f) {
                ac[0] = 10 / 255.f; ac[1] = 164 / 255.f; ac[2] = 223 / 255.f; ac[3] = 1.f;
            }
            // transparent mode OFF by default
            settings::ui::transparent = false;
            // box fill → soft pink instead of grey (only if still the stock grey default)
            float* bf = settings::visuals::box_fill_color;
            if (fabsf(bf[0] - 0.2f) < 0.04f && fabsf(bf[1] - 0.2f) < 0.04f && fabsf(bf[2] - 0.2f) < 0.04f)
            {
                bf[0] = 1.0f; bf[1] = 0.55f; bf[2] = 0.80f;
            }
            float* cbf = settings::visuals::client_box_fill_color;
            if (fabsf(cbf[0] - 0.2f) < 0.04f && fabsf(cbf[1] - 0.2f) < 0.04f && fabsf(cbf[2] - 0.2f) < 0.04f)
            {
                cbf[0] = 1.0f; cbf[1] = 0.55f; cbf[2] = 0.80f;
            }
            // music player OFF by default
            spotify::enabled = false;
        }
        T::ACCENT = ImVec4(settings::ui::accent_color[0], settings::ui::accent_color[1],
            settings::ui::accent_color[2], settings::ui::accent_color[3]);
        apply_theme();

        ImGuiIO& io = ImGui::GetIO();


        // Transparent mode: scale alpha of every background/panel colour so the
        // entire window breathes through — not just the outer frame.
        if (settings::ui::transparent) {
            static const int kBgSlots[] = {
                ImGuiCol_WindowBg, ImGuiCol_ChildBg, ImGuiCol_PopupBg,
                ImGuiCol_FrameBg,  ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive,
                ImGuiCol_TitleBg,  ImGuiCol_TitleBgActive,
                ImGuiCol_ScrollbarBg, ImGuiCol_Header,
            };
            ImVec4* c = ImGui::GetStyle().Colors;
            for (int s : kBgSlots) c[s].w = 0.5f;
        }

        ImVec2 center = { io.DisplaySize.x / 2.f - kW / 2.f, io.DisplaySize.y / 2.f - kH / 2.f };

        ImGui::SetNextWindowPos(center, ImGuiCond_Once);
        ImGui::SetNextWindowSize({ kW, kH }, ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(settings::ui::transparent ? 0.5f : 1.f);

        ImGuiWindowFlags wflags =
            ImGuiWindowFlags_NoTitleBar |
            ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoScrollbar |
            ImGuiWindowFlags_NoScrollWithMouse;

        if (!ImGui::Begin("##noir", nullptr, wflags)) { ImGui::End(); return; }

        float win_w = ImGui::GetWindowWidth();

        // ── reference neutral window frame: soft shadow + hairline edge ────────
        {
            ImVec2 wp = ImGui::GetWindowPos();
            ImVec2 ws = ImGui::GetWindowSize();
            ImVec2 wmin = wp, wmax{ wp.x + ws.x, wp.y + ws.y };
            RefShadow(ImGui::GetBackgroundDrawList(), wmin, wmax, 18.f);
            ImDrawList* wdl = ImGui::GetWindowDrawList();
            wdl->AddRect({ wmin.x + 0.5f, wmin.y + 0.5f }, { wmax.x - 0.5f, wmax.y - 0.5f },
                U32(T::EDGE), 18.f, 0, 1.f);
        }

        // clamp saved g_tab to valid tab range
        if (g_tab >= 0 && g_tab < 10 && g_tab >= kTabCount) g_tab = 0;

        DrawSlimHeader(win_w);
        DrawTabBar();

        float content_h = ImGui::GetContentRegionAvail().y;

        if (g_tab == 10) {
            // ── Dex Explorer panel ────────────────────────────────────────────────
            ImGui::BeginChild("##dex_pane", { win_w - ImGui::GetStyle().WindowPadding.x * 2.f, content_h },
                ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);

            // enable toggle
            Checkbox("dex.en", "Enable Explorer", g_dex_enabled);

            if (g_dex_enabled) {
                ImGui::SameLine();
                explorer::explorer->render_settings();   // Refresh button

                // Load the tree on first open and when the DataModel changes.
                bool need_refresh = false;
                {
                    std::lock_guard<std::mutex> lock(explorer::explorer->tree_mutex);
                    need_refresh = (explorer::explorer->root == nullptr) ||
                        (game::datamodel.address != 0 &&
                            explorer::explorer->cached_datamodel != game::datamodel.address);
                }
                if (game::datamodel.address != 0 && need_refresh)
                    explorer::explorer->request_refresh();

                ImGui::Separator();

                float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
                float avail_h = ImGui::GetContentRegionAvail().y;

                // left pane: tree
                ImGui::BeginChild("##dex_tree", { half, avail_h }, ImGuiChildFlags_Border);
                {
                    std::lock_guard<std::mutex> lock(explorer::explorer->tree_mutex);
                    if (explorer::explorer->root)
                        explorer::explorer->render_node(explorer::explorer->root);
                    else if (explorer::explorer->is_refreshing.load())
                        ImGui::TextDisabled("Loading...");
                    else
                        ImGui::TextDisabled("No data available");
                }
                ImGui::EndChild();

                ImGui::SameLine();

                // right pane: properties
                ImGui::BeginChild("##dex_props", { half, avail_h }, ImGuiChildFlags_Border);
                {
                    std::lock_guard<std::mutex> lock(explorer::explorer->tree_mutex);
                    if (explorer::explorer->selected_node) {
                        explorer::explorer->render_properties();
                    }
                    else {
                        ImGui::TextDisabled("Select a node");
                    }
                }
                ImGui::EndChild();
            }

            ImGui::EndChild();
        }
        else if (g_tab == 9) {
            // ── Players panel ──────────────────────────────────────────────────────
            // spectate state: address of HumanoidRootPart we are tracking (0 = none)
            static uint64_t g_spectate_hrp = 0;
            static bool     g_spectate_cam_saved = false;
            static int      g_spectate_orig_camtype = 0;

            // teleport lock: re-write position every 150 ms to prevent server snap-back
            static bool          g_tp_locked = false;
            static math::vector3 g_tp_lock_pos = {};
            static uint64_t      g_tp_lock_prim = 0;

            // ── teleport lock write ────────────────────────────────────────────────
            if (g_tp_locked && g_tp_lock_prim) {
                using clk_tp = std::chrono::steady_clock;
                static auto s_tp_last = clk_tp::now();
                auto tp_now = clk_tp::now();
                if (std::chrono::duration_cast<std::chrono::milliseconds>(tp_now - s_tp_last).count() >= 150) {
                    s_tp_last = tp_now;
                    try {
                        math::vector3 zero{};
                        memory->write<math::vector3>(g_tp_lock_prim + Offsets::Primitive::Position, g_tp_lock_pos);
                        memory->write<math::vector3>(g_tp_lock_prim + Offsets::Primitive::AssemblyLinearVelocity, zero);
                    }
                    catch (...) { g_tp_locked = false; g_tp_lock_prim = 0; }
                }
            }

            // column layout: col_name=8..col_hp, col_hp=col_dist, col_dist=col_btns, col_btns=end
            static constexpr float COL_HP = 210.f;
            static constexpr float COL_DIST = 340.f;
            static constexpr float BTN_W = 74.f;   // width of each button
            static constexpr float BTN_GAP = 4.f;    // gap between buttons
            static constexpr float ROW_H = 32.f;
            static constexpr float HDR_H = 26.f;

            ImGui::BeginChild("##players_pane",
                { win_w - ImGui::GetStyle().WindowPadding.x * 2.f, content_h },
                ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);

            ImDrawList* pl_dl = ImGui::GetWindowDrawList();
            ImVec2 pane_p = ImGui::GetCursorScreenPos();
            float  pane_w = ImGui::GetContentRegionAvail().x;

            // ── neutral rounded header strip ─────────────────────────────────────
            pl_dl->AddRectFilled(pane_p, { pane_p.x + pane_w, pane_p.y + HDR_H },
                U32(Surf(T::RAISED)), 8.f);
            pl_dl->AddRect(pane_p, { pane_p.x + pane_w, pane_p.y + HDR_H },
                U32(T::EDGE), 8.f, 0, 1.f);

            auto hdr_text = [&](float x, const char* s) {
                RefText(pl_dl, RefFace::Medium, 11.f, pane_p.x + x, pane_p.y + HDR_H * 0.5f,
                    U32(T::MUTED), s);
            };
            hdr_text(12.f, "PLAYER");
            hdr_text(COL_HP, "HP");
            hdr_text(COL_DIST, "DIST");
            hdr_text(COL_DIST + 80.f, "ACTIONS");

            // TP LOCK dismiss — neutral pill with accent tint
            if (g_tp_locked) {
                const char* lbl = "TP LOCK  [X]";
                const float lbl_w = RefTextSize(RefFace::Medium, 11.f, lbl).x + 18.f;
                const float lbl_h = 20.f;
                const ImVec2 lbl_pos = { pane_p.x + pane_w - lbl_w - 4.f, pane_p.y + (HDR_H - lbl_h) * 0.5f };
                pl_dl->AddRectFilled(lbl_pos, { lbl_pos.x + lbl_w, lbl_pos.y + lbl_h },
                    Mix32(U32(T::RAISED), U32(T::ACCENT), 0.22f), lbl_h * 0.5f);
                pl_dl->AddRect(lbl_pos, { lbl_pos.x + lbl_w, lbl_pos.y + lbl_h },
                    Mix32(U32(T::EDGE), U32(T::ACCENT), 0.45f), lbl_h * 0.5f, 0, 1.f);
                RefText(pl_dl, RefFace::Medium, 11.f, lbl_pos.x + lbl_w * 0.5f,
                    lbl_pos.y + lbl_h * 0.5f + 0.5f, U32(T::BRIGHT), lbl, 0.5f);
                ImGui::SetCursorScreenPos(lbl_pos);
                ImGui::InvisibleButton("##tpcancel", { lbl_w, lbl_h });
                if (ImGui::IsItemClicked()) { g_tp_locked = false; g_tp_lock_prim = 0; }
            }

            ImGui::SetCursorScreenPos(pane_p);
            ImGui::Dummy({ pane_w, HDR_H });

            // ── snapshot ───────────────────────────────────────────────────────────
            std::vector<cache::entity_t> snap;
            {
                std::lock_guard<std::mutex> lk(cache::mtx);
                snap = cache::cached_players;
            }

            math::vector3 local_pos{};
            bool has_local = false;
            {
                std::lock_guard<std::mutex> lk(cache::mtx);
                auto it = cache::cached_local_player.parts.find("HumanoidRootPart");
                if (it != cache::cached_local_player.parts.end() && it->second.address) {
                    try {
                        auto prim = it->second.get_primitive();
                        if (prim.address) {
                            local_pos = memory->read<math::vector3>(
                                prim.address + Offsets::Primitive::Position);
                            has_local = true;
                        }
                    }
                    catch (...) {}
                }
            }

            // ── scrollable list ────────────────────────────────────────────────────
            ImGui::BeginChild("##pl_scroll", { 0.f, 0.f }, ImGuiChildFlags_None);

            if (snap.empty()) {
                float avail_w = ImGui::GetContentRegionAvail().x;
                float avail_h = ImGui::GetContentRegionAvail().y;
                const char* msg = "No players in range";
                ImVec2 ts = ImGui::CalcTextSize(msg);
                ImGui::SetCursorPos({ (avail_w - ts.x) * 0.5f, (avail_h - ts.y) * 0.5f });
                ImGui::TextColored(T::DIM, "%s", msg);
            }

            int row = 0;
            for (auto& ent : snap) {
                auto hrp_it = ent.parts.find("HumanoidRootPart");
                if (hrp_it == ent.parts.end() || !hrp_it->second.address) { ++row; continue; }

                ImGui::PushID(row);
                ImDrawList* rdl = ImGui::GetWindowDrawList();
                ImVec2 rp = ImGui::GetCursorScreenPos();
                float  rw = ImGui::GetContentRegionAvail().x;

                // row background — reference rounded row highlight
                const bool row_hov = ImGui::IsMouseHoveringRect(rp, { rp.x + rw, rp.y + ROW_H });
                if (row % 2 == 1)
                    rdl->AddRectFilled(rp, { rp.x + rw, rp.y + ROW_H }, U32(Surf(T::CARD)), 7.f);
                if (row_hov)
                    rdl->AddRectFilled(rp, { rp.x + rw, rp.y + ROW_H }, U32(Surf(T::RAISED)), 7.f);

                // ── name ──────────────────────────────────────────────────────────
                const std::string& dname = ent.display_name.empty() ? ent.name : ent.display_name;
                // truncate at 22 chars to keep inside column
                std::string disp = dname.size() > 22 ? dname.substr(0, 20) + ".." : dname;

                // knocked = danger, alive = bright text
                ImU32 name_col = ent.knocked ? U32(T::DANGER) : U32(T::BRIGHT);
                const bool has_uname = !ent.name.empty() && ent.name != ent.display_name;
                const float name_y = has_uname ? rp.y + 3.f : rp.y + (ROW_H - ImGui::GetFontSize()) * 0.5f;
                rdl->AddText({ rp.x + 14.f, name_y }, name_col, disp.c_str());

                // username underneath in dimmed small style (if different from display_name)
                if (has_uname) {
                    std::string uname = "@" + (ent.name.size() > 18 ? ent.name.substr(0, 16) + ".." : ent.name);
                    rdl->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 0.80f,
                        { rp.x + 14.f, rp.y + 17.f }, U32(T::MUTED), uname.c_str());
                }

                // ── health bar ─────────────────────────────────────────────────────
                {
                    float frac = (ent.max_health > 0.f)
                        ? std::max(0.f, std::min(1.f, ent.health / ent.max_health))
                        : 1.f;
                    float bx = rp.x + COL_HP, by = rp.y + (ROW_H - 10.f) * 0.5f;
                    float bw2 = 90.f, bh2 = 10.f;

                    rdl->AddRectFilled({ bx, by }, { bx + bw2, by + bh2 },
                        U32(Surf(T::RAISED)), bh2 * 0.5f);
                    ImU32 hp_col = frac > 0.6f ? U32(T::SUCCESS)
                        : frac > 0.3f ? IM_COL32(226, 178, 74, 255)
                        : U32(T::DANGER);
                    if (frac > 0.f)
                        rdl->AddRectFilled({ bx, by }, { bx + bw2 * frac, by + bh2 }, hp_col, bh2 * 0.5f);
                    rdl->AddRect({ bx, by }, { bx + bw2, by + bh2 }, U32(T::EDGE), bh2 * 0.5f, 0, 1.f);

                    char hp_str[16];
                    snprintf(hp_str, sizeof(hp_str), "%.0f", ent.health);
                    RefText(rdl, RefFace::Medium, 12.f, bx + bw2 + 8.f, rp.y + ROW_H * 0.5f,
                        U32(T::BRIGHT), hp_str);
                }

                // ── distance ──────────────────────────────────────────────────────
                if (has_local) {
                    try {
                        auto prim2 = hrp_it->second.get_primitive();
                        if (prim2.address) {
                            auto tpos = memory->read<math::vector3>(
                                prim2.address + Offsets::Primitive::Position);
                            float ddx = tpos.x - local_pos.x,
                                ddy = tpos.y - local_pos.y,
                                ddz = tpos.z - local_pos.z;
                            float dist = std::sqrtf(ddx * ddx + ddy * ddy + ddz * ddz);
                            char dist_str[20];
                            snprintf(dist_str, sizeof(dist_str), "%.0f stds", dist);
                            RefText(rdl, RefFace::Regular, 12.5f, rp.x + COL_DIST, rp.y + ROW_H * 0.5f,
                                U32(T::MUTED), dist_str);
                        }
                    }
                    catch (...) {}
                }

                // ── action buttons: TELEPORT + RAGE + SPECTATE/UNSPECTATE ─────────────
                const float btns_total = BTN_W * 2.f + BTN_GAP;
                float btn_x = rp.x + rw - btns_total - 6.f;
                float btn_y = rp.y + (ROW_H - 20.f) * 0.5f;
                const uint64_t this_hrp = hrp_it->second.address;
                const bool is_spectating_this = (g_spectate_hrp != 0 && g_spectate_hrp == this_hrp);

                // ── TELEPORT ──
                ImGui::SetCursorScreenPos({ btn_x, btn_y });
                if (RefButton("TELEPORT##tp", BTN_W, 20.f, RefBtnKind::Normal, nullptr, 11.f)) {
                    try {
                        auto tgt_prim = hrp_it->second.get_primitive();
                        if (tgt_prim.address) {
                            auto tgt_pos = memory->read<math::vector3>(
                                tgt_prim.address + Offsets::Primitive::Position);
                            tgt_pos.x += 3.f;
                            std::lock_guard<std::mutex> lk2(cache::mtx);
                            auto lit = cache::cached_local_player.parts.find("HumanoidRootPart");
                            if (lit != cache::cached_local_player.parts.end()
                                && lit->second.address) {
                                auto loc_prim = lit->second.get_primitive();
                                if (loc_prim.address) {
                                    math::vector3 zero{};
                                    memory->write<math::vector3>(
                                        loc_prim.address + Offsets::Primitive::Position, tgt_pos);
                                    memory->write<math::vector3>(
                                        loc_prim.address + Offsets::Primitive::AssemblyLinearVelocity, zero);
                                    // lock: server will try to snap back — keep re-writing to win
                                    g_tp_locked = true;
                                    g_tp_lock_pos = tgt_pos;
                                    g_tp_lock_prim = loc_prim.address;
                                }
                            }
                        }
                    }
                    catch (...) {}
                }

                // ── SPECTATE / UNSPECTATE ──
                ImGui::SetCursorScreenPos({ btn_x + BTN_W + BTN_GAP, btn_y });
                if (is_spectating_this) {
                    // watching this player — freecam camera follows, character stays put
                    if (RefButton("WATCHING##sp", BTN_W, 20.f, RefBtnKind::Primary, nullptr, 11.f)) {
                        g_spectate_hrp = 0;
                        // restore original camera type
                        if (g_spectate_cam_saved && game::camera) {
                            try { memory->write<int>(game::camera + Offsets::Camera::CameraType, g_spectate_orig_camtype); }
                            catch (...) {}
                            g_spectate_cam_saved = false;
                        }
                    }

                    // freecam follow: write camera CFrame toward target — purely client-side, no server writes
                    {
                        using clk = std::chrono::steady_clock;
                        static auto s_last_spec = clk::now();
                        auto now = clk::now();
                        if (std::chrono::duration_cast<std::chrono::milliseconds>(now - s_last_spec).count() >= 33) {
                            s_last_spec = now;
                            try {
                                auto tgt_prim = hrp_it->second.get_primitive();
                                if (tgt_prim.address && game::camera) {
                                    auto tp = memory->read<math::vector3>(
                                        tgt_prim.address + Offsets::Primitive::Position);
                                    // camera offset: 8 units behind, 5 up
                                    math::vector3 cam_pos{ tp.x, tp.y + 5.f, tp.z + 8.f };
                                    // look direction: cam → target
                                    float dx = tp.x - cam_pos.x;
                                    float dy = tp.y - cam_pos.y;
                                    float dz = tp.z - cam_pos.z;
                                    float dlen = sqrtf(dx * dx + dy * dy + dz * dz);
                                    if (dlen > 0.001f) {
                                        dx /= dlen; dy /= dlen; dz /= dlen;
                                        float pitch = asinf(std::clamp(dy, -1.f, 1.f));
                                        float yaw = atan2f(dx, -dz);
                                        float cp = cosf(pitch);
                                        math::vector3 look{ sinf(yaw) * cp, sinf(pitch), -cosf(yaw) * cp };
                                        math::vector3 wup{ 0.f, 1.f, 0.f };
                                        math::vector3 right = look.cross(wup);
                                        float rlen = right.length();
                                        if (rlen > 0.000001f) {
                                            right = right * (1.f / rlen);
                                            math::vector3 up = right.cross(look);
                                            float ulen = up.length();
                                            if (ulen > 0.000001f) {
                                                up = up * (1.f / ulen);
                                                math::vector3 back = look * -1.f;
                                                struct Rot9 { float v[9]; };
                                                Rot9 rot{ { -right.x, up.x, back.x,
                                                           -right.y, up.y, back.y,
                                                           -right.z, up.z, back.z } };
                                                memory->write_buffer(game::camera + Offsets::Camera::Rotation, &rot, sizeof(rot));
                                                memory->write<math::vector3>(game::camera + Offsets::Camera::Position, cam_pos);
                                            }
                                        }
                                    }
                                }
                            }
                            catch (...) { g_spectate_hrp = 0; }
                        }
                    }
                }
                else {
                    // not watching — neutral pill, click to start spectating
                    if (RefButton("SPECTATE##sp", BTN_W, 20.f, RefBtnKind::Normal, nullptr, 11.f)) {
                        g_spectate_hrp = this_hrp;
                        // set camera to Scriptable so Roblox doesn't fight the position writes
                        if (game::camera) {
                            try {
                                g_spectate_orig_camtype = memory->read<int>(game::camera + Offsets::Camera::CameraType);
                                memory->write<int>(game::camera + Offsets::Camera::CameraType, 6); // Scriptable
                                g_spectate_cam_saved = true;
                            }
                            catch (...) {}
                        }
                    }
                }

                // advance cursor past the full row height
                ImGui::SetCursorScreenPos({ rp.x, rp.y + ROW_H });
                ImGui::Dummy({ rw, 0.f });

                ImGui::PopID();
                ++row;
            }

            ImGui::EndChild(); // ##pl_scroll
            ImGui::EndChild(); // ##players_pane
        }
        else if (g_tab != 9 && g_tab != 10) {
            // Normal tab content (0-8)
            ImGui::BeginChild("##tab_content", { 0.f, 0.f }, ImGuiChildFlags_None,
                ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_AlwaysUseWindowPadding);
            switch (g_tab) {
            case 0:  TabHome();        break;
            case 1:  TabAimbot();      break;
            case 2:  TabTrigger();     break;
            case 3:  TabSilent();      break;
            case 4:  TabVisuals();     break;
            case 5:  TabWorld();       break;
            case 6:  TabRage();        break;
            case 7:  TabMisc();        break;
            case 8:  PanelSettings();  break;
            }
            ImGui::EndChild();
        }

        // Spotify album-art island — floats to the right of the main menu window.
        // Gated by the "Show Music Player" toggle so OFF hides it completely.
        void DrawSpotifyIsland();
        if (spotify::enabled)
            DrawSpotifyIsland();

        // ── custom cursor (loverboy-style filled arrow) ───────────────────────
        {
            ImVec2 wp = ImGui::GetWindowPos();
            ImVec2 ws = ImGui::GetWindowSize();
            ImVec2 mp = ImGui::GetIO().MousePos;
            bool over_menu = (mp.x >= wp.x && mp.x <= wp.x + ws.x &&
                mp.y >= wp.y && mp.y <= wp.y + ws.y);
            if (over_menu) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_None); // hide system cursor
                ImDrawList* fg = ImGui::GetForegroundDrawList();
                // filled arrow — 7 points, classic pointer shape
                const float s = 1.0f; // scale
                ImVec2 pts[] = {
                    { mp.x,             mp.y },              // tip
                    { mp.x,             mp.y + 17.f * s },   // left edge down
                    { mp.x + 4.f * s,   mp.y + 13.f * s },   // notch
                    { mp.x + 7.f * s,   mp.y + 19.f * s },   // tail right
                    { mp.x + 10.f * s,  mp.y + 18.f * s },   // tail tip
                    { mp.x + 6.5f * s,  mp.y + 12.f * s },   // notch right
                    { mp.x + 11.f * s,  mp.y + 12.f * s },   // wing
                };
                fg->AddConvexPolyFilled(pts, 7, U32(T::ACCENT));
                // outline
                fg->AddPolyline(pts, 7, IM_COL32(0, 0, 0, 200), ImDrawFlags_Closed, 1.2f);
            }
        }

        ImGui::End();

    }

} // namespace ui