#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>

#include "license_ui.h"

#include <render/render.h>
#include <settings.h>
#include <features/config/config.h>
#include <ui/ref_fonts.hpp>

#include <imgui.h>

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace license_ui
{
    namespace
    {
        struct GateWorker
        {
            std::atomic<bool> pending{ false };
            std::atomic<bool> has_result{ false };
            std::mutex mutex;
            license::ValidationResult result;
        };

        struct GatePalette
        {
            ImVec4 accent;
            ImVec4 accent_hover;
            ImVec4 window;
            ImVec4 border;
            ImVec4 card;
            ImVec4 ctrl;
            ImVec4 ctrl_hover;
            ImVec4 edge;
            ImVec4 knob;
            ImVec4 text;
            ImVec4 label;
            ImVec4 dim;
            ImVec4 faint;
            ImVec4 dark;
            ImVec4 red;
            ImVec4 success;
            ImVec4 on_accent;
        };

        ImVec4 Mix4(const ImVec4& a, const ImVec4& b, float t)
        {
            return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t,
                a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
        }

        GatePalette Palette()
        {
            GatePalette p;
            p.accent = ImVec4(settings::ui::accent_color[0], settings::ui::accent_color[1],
                settings::ui::accent_color[2], 1.f);
            p.accent_hover = Mix4(p.accent, ImVec4(1.f, 1.f, 1.f, 1.f), 0.3f);
            p.window = ImVec4(18 / 255.f, 20 / 255.f, 24 / 255.f, 0.985f);   // CARD
            p.border = ImVec4(38 / 255.f, 40 / 255.f, 44 / 255.f, 1.f);      // EDGE
            p.card = ImVec4(18 / 255.f, 20 / 255.f, 24 / 255.f, 1.f);
            p.ctrl = ImVec4(29 / 255.f, 30 / 255.f, 34 / 255.f, 1.f);        // RAISED
            p.ctrl_hover = ImVec4(40 / 255.f, 42 / 255.f, 47 / 255.f, 1.f);  // HOVER
            p.edge = p.border;
            p.knob = ImVec4(37 / 255.f, 38 / 255.f, 42 / 255.f, 1.f);
            p.text = ImVec4(243 / 255.f, 245 / 255.f, 249 / 255.f, 1.f);     // BRIGHT
            p.label = ImVec4(174 / 255.f, 175 / 255.f, 179 / 255.f, 1.f);    // LABEL
            p.dim = ImVec4(119 / 255.f, 120 / 255.f, 124 / 255.f, 1.f);      // MUTED
            p.faint = ImVec4(80 / 255.f, 81 / 255.f, 85 / 255.f, 1.f);       // FAINT
            p.dark = ImVec4(24 / 255.f, 25 / 255.f, 29 / 255.f, 1.f);        // DARK
            p.red = ImVec4(244 / 255.f, 134 / 255.f, 142 / 255.f, 1.f);      // DANGER
            p.success = ImVec4(132 / 255.f, 204 / 255.f, 150 / 255.f, 1.f);  // SUCCESS
            const float lum = 0.2126f * p.accent.x + 0.7152f * p.accent.y + 0.0722f * p.accent.z;
            p.on_accent = lum > 0.55f ? p.dark : ImVec4(1.f, 1.f, 1.f, 1.f);
            return p;
        }

        void ApplyGateStyle(const GatePalette& p)
        {
            ImGuiStyle& s = ImGui::GetStyle();
            s.WindowRounding = 18.f;
            s.ChildRounding = 18.f;
            s.FrameRounding = 8.f;
            s.PopupRounding = 9.f;
            s.ScrollbarRounding = 9.f;
            s.GrabRounding = 5.f;
            s.TabRounding = 7.f;
            s.WindowBorderSize = 1.f;
            s.FrameBorderSize = 0.f;
            s.ChildBorderSize = 1.f;
            s.PopupBorderSize = 1.f;
            s.WindowPadding = ImVec2(24.f, 22.f);
            s.FramePadding = ImVec2(11.f, 8.f);
            s.ItemSpacing = ImVec2(10.f, 9.f);
            s.ItemInnerSpacing = ImVec2(6.f, 5.f);
            s.ScrollbarSize = 6.f;
            s.GrabMinSize = 8.f;

            ImVec4* c = s.Colors;
            c[ImGuiCol_Text] = p.text;
            c[ImGuiCol_TextDisabled] = p.dim;
            c[ImGuiCol_WindowBg] = p.window;
            c[ImGuiCol_ChildBg] = ImVec4(0.f, 0.f, 0.f, 0.f);
            c[ImGuiCol_PopupBg] = p.card;
            c[ImGuiCol_Border] = p.border;
            c[ImGuiCol_BorderShadow] = ImVec4(0.f, 0.f, 0.f, 0.f);
            c[ImGuiCol_FrameBg] = p.ctrl;
            c[ImGuiCol_FrameBgHovered] = p.ctrl_hover;
            c[ImGuiCol_FrameBgActive] = p.ctrl_hover;
            c[ImGuiCol_Button] = p.ctrl;
            c[ImGuiCol_ButtonHovered] = p.ctrl_hover;
            c[ImGuiCol_ButtonActive] = p.ctrl_hover;
            c[ImGuiCol_Separator] = p.border;
            c[ImGuiCol_CheckMark] = p.accent;
            c[ImGuiCol_TextSelectedBg] = ImVec4(p.accent.x, p.accent.y, p.accent.z, 0.35f);
            c[ImGuiCol_NavCursor] = p.label;
            c[ImGuiCol_ScrollbarBg] = ImVec4(0.f, 0.f, 0.f, 0.f);
            c[ImGuiCol_ScrollbarGrab] = p.ctrl;
            c[ImGuiCol_ScrollbarGrabHovered] = p.ctrl_hover;
            c[ImGuiCol_ScrollbarGrabActive] = p.label;
            c[ImGuiCol_SliderGrab] = p.accent;
            c[ImGuiCol_SliderGrabActive] = p.accent_hover;
        }

        constexpr unsigned kGlyphShieldCheck = 0xE1FF;  // lucide shield-check
        constexpr unsigned kGlyphKey = 0xE102;          // lucide key

        // UTF-8 encoder for lucide private-use codepoints (narrow chars, no u8 literals)
        const char* GateGlyph(unsigned cp)
        {
            struct Slot { unsigned cp; char utf8[5]; };
            static Slot slots[16]{};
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

        ImU32 GateU32(const ImVec4& c)
        {
            return ImGui::ColorConvertFloat4ToU32(c);
        }

        void GateText(ImDrawList* dl, ui::ref_fonts::Face face, float size, ImVec2 pos,
            const ImVec4& col, const char* text)
        {
            if (!text || !text[0])
                return;
            if (ImFont* f = ui::ref_fonts::get(face))
                dl->AddText(f, size, pos, GateU32(col), text);
            else
                dl->AddText(pos, GateU32(col), text);
        }

        float GateTextW(ui::ref_fonts::Face face, float size, const char* text)
        {
            if (!text || !text[0])
                return 0.f;
            if (ImFont* f = ui::ref_fonts::get(face))
                return f->CalcTextSizeA(size, FLT_MAX, 0.f, text).x;
            return ImGui::CalcTextSize(text).x;
        }

        void GateShadow(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding)
        {
            static constexpr int opacity[] = { 33, 23, 19, 16, 12, 8, 6 };
            for (int i = IM_ARRAYSIZE(opacity) - 1; i >= 0; --i) {
                const float spread = (float)((i + 1) * 2);
                dl->AddRectFilled({ a.x - spread, a.y - spread + 1.f },
                    { b.x + spread, b.y + spread + 1.f },
                    IM_COL32(0, 0, 0, opacity[i]), rounding + spread);
            }
        }
    }

    GateResult RunStartupGate(const std::string& prefill,
                              const std::string& hwid,
                              const std::string& initial_error,
                              const std::string& initial_code)
    {
        GateResult output;
        (void)initial_code;
        const GatePalette palette = Palette();
        const ImGuiStyle saved_style = ImGui::GetStyle();
        ApplyGateStyle(palette);

        auto worker = std::make_shared<GateWorker>();
        char key_buf[128]{};
        strncpy_s(key_buf, sizeof(key_buf), prefill.c_str(), _TRUNCATE);

        std::string status_error = initial_error;
        bool focus_input = true;

        HWND hwnd = render && render->detail ? render->detail->window : nullptr;

        auto start_validation = [&]() {
            if (worker->pending.load())
                return;

            const std::string normalized = license::NormalizeKey(key_buf);
            if (!license::IsValidKeyFormat(normalized))
            {
                status_error = "Format serial key tidak valid. Contoh: " +
                    license::KeyPrefix() + "-XXXX-XXXX.";
                focus_input = true;
                return;
            }
            if (!license::IsValidHwid(hwid))
            {
                status_error = "HWID perangkat tidak valid.";
                return;
            }

            status_error.clear();
            worker->has_result = false;
            worker->pending = true;

            auto state = worker;
            const std::string key_to_check = normalized;
            const std::string hwid_copy = hwid;
            std::thread([state, key_to_check, hwid_copy]() {
                license::ValidationResult result = license::ValidateKey(key_to_check, hwid_copy);
                {
                    std::lock_guard<std::mutex> lock(state->mutex);
                    state->result = result;
                }
                state->has_result = true;
                state->pending = false;
            }).detach();
        };

        for (;;)
        {
            MSG msg{};
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
            {
                if (msg.message == WM_QUIT)
                {
                    output.outcome = GateOutcome::Cancelled;
                    output.validation.success = false;
                    output.validation.code = "cancelled";
                    output.validation.message = "Jendela lisensi ditutup.";
                    ImGui::GetStyle() = saved_style;
                    return output;
                }
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }

            if (!render || !render->detail || !render->detail->window ||
                !IsWindow(render->detail->window) || !render->detail->device_context ||
                !render->detail->render_target_view)
            {
                output.outcome = GateOutcome::Cancelled;
                output.validation.success = false;
                output.validation.code = "cancelled";
                output.validation.message = "Jendela lisensi tidak tersedia.";
                ImGui::GetStyle() = saved_style;
                return output;
            }

            if (worker->has_result.exchange(false))
            {
                license::ValidationResult result;
                {
                    std::lock_guard<std::mutex> lock(worker->mutex);
                    result = worker->result;
                }
                if (result.success)
                {
                    output.outcome = GateOutcome::Validated;
                    output.validation = result;
                    break;
                }
                status_error = result.message;
                focus_input = true;
            }

            ImGui_ImplDX11_NewFrame();
            ImGui_ImplWin32_NewFrame();
            ImGui::NewFrame();

            const ImVec2 display = ImGui::GetIO().DisplaySize;
            ImDrawList* bg = ImGui::GetBackgroundDrawList();
            bg->AddRectFilled(ImVec2(0.f, 0.f), display, IM_COL32(0, 0, 0, 150));

            ImGui::SetNextWindowPos(ImVec2(display.x * 0.5f, display.y * 0.5f),
                ImGuiCond_Always, ImVec2(0.5f, 0.5f));
            ImGui::SetNextWindowSize(ImVec2(540.f, 0.f), ImGuiCond_Always);
            const ImGuiWindowFlags flags =
                ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize;

            bool clicked_validate = false;
            bool clicked_exit = false;
            bool enter_pressed = false;
            bool enter_trigger = false;

            if (ImGui::Begin("##noir_license_gate", nullptr, flags))
            {
                const ImU32 accent_u32 = GateU32(palette.accent);
                ImDrawList* dl = ImGui::GetWindowDrawList();
                const ImVec2 wp = ImGui::GetWindowPos();
                const ImVec2 ws = ImGui::GetWindowSize();
                // soft card shadow behind the modal + neutral hairline edge
                GateShadow(bg, wp, { wp.x + ws.x, wp.y + ws.y }, 18.f);
                dl->AddRect({ wp.x + 0.5f, wp.y + 0.5f }, { wp.x + ws.x - 0.5f, wp.y + ws.y - 0.5f },
                    GateU32(palette.border), 18.f, 0, 1.f);

                // header: accent badge + product / License + instruction
                {
                    const ImVec2 hp = ImGui::GetCursorScreenPos();
                    const float badge = 36.f;
                    dl->AddRectFilled(hp, { hp.x + badge, hp.y + badge },
                        GateU32(Mix4(palette.ctrl, palette.accent, 0.20f)), 10.f);
                    dl->AddRect(hp, { hp.x + badge, hp.y + badge },
                        GateU32(Mix4(palette.border, palette.accent, 0.45f)), 10.f, 0, 1.f);
                    if (ImFont* icon = ui::ref_fonts::get(ui::ref_fonts::Face::Icon)) {
                        const char* gl = GateGlyph(kGlyphShieldCheck);
                        const float gw = icon->CalcTextSizeA(18.f, FLT_MAX, 0.f, gl).x;
                        dl->AddText(icon, 18.f,
                            { hp.x + (badge - gw) * 0.5f, hp.y + (badge - 18.f) * 0.5f - 1.f },
                            accent_u32, gl);
                    }
                    const float tx = hp.x + badge + 12.f;
                    const char* name = external_config::cheat_name.c_str();
                    const char* slash = "/ License";
                    const char* hint = "Masukkan serial key untuk melanjutkan.";
                    const float name_w = GateTextW(ui::ref_fonts::Face::SemiBold, 17.f, name);
                    GateText(dl, ui::ref_fonts::Face::SemiBold, 17.f, { tx, hp.y + 1.f },
                        palette.accent, name);
                    GateText(dl, ui::ref_fonts::Face::Regular, 12.5f,
                        { tx + name_w + 7.f, hp.y + 5.f }, palette.dim, slash);
                    GateText(dl, ui::ref_fonts::Face::Regular, 12.5f,
                        { tx, hp.y + 22.f }, palette.label, hint);
                    ImGui::Dummy({ 0.f, badge });
                }

                // serial key label
                {
                    ImFont* medium = ui::ref_fonts::get(ui::ref_fonts::Face::Medium);
                    if (medium)
                        ImGui::PushFont(medium, 11.f);
                    ImGui::PushStyleColor(ImGuiCol_Text, palette.label);
                    ImGui::TextUnformatted("Serial Key");
                    ImGui::PopStyleColor();
                    if (medium)
                        ImGui::PopFont();
                }

                const bool pending_now = worker->pending.load();
                const float in_h = 40.f;
                const float icon_w = 34.f;
                const ImVec2 inp = ImGui::GetCursorScreenPos();
                const float in_w = std::max(120.f, ImGui::GetContentRegionAvail().x);
                const ImU32 field_bg = pending_now
                    ? GateU32(Mix4(palette.ctrl, palette.card, 0.35f))
                    : GateU32(palette.ctrl);
                dl->AddRectFilled(inp, { inp.x + in_w, inp.y + in_h }, field_bg, 10.f);
                dl->AddRect(inp, { inp.x + in_w, inp.y + in_h }, GateU32(palette.border), 10.f, 0, 1.f);
                if (ImFont* icon = ui::ref_fonts::get(ui::ref_fonts::Face::Icon)) {
                    const char* gl = GateGlyph(kGlyphKey);
                    const float gw = icon->CalcTextSizeA(16.f, FLT_MAX, 0.f, gl).x;
                    dl->AddText(icon, 16.f,
                        { inp.x + (icon_w - gw) * 0.5f, inp.y + (in_h - 16.f) * 0.5f - 1.f },
                        GateU32(pending_now ? palette.faint : palette.label), gl);
                }
                // clicking the leading glyph strip focuses the input
                ImGui::PushID("##lic.icon");
                ImGui::SetCursorScreenPos(inp);
                if (!pending_now && ImGui::InvisibleButton("##icon", { icon_w, in_h },
                        ImGuiButtonFlags_EnableNav))
                    ImGui::SetKeyboardFocusHere();
                ImGui::PopID();

                ImGui::SetCursorScreenPos({ inp.x + icon_w, inp.y });
                if (focus_input)
                    ImGui::SetKeyboardFocusHere();
                if (pending_now)
                    ImGui::BeginDisabled();
                ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.f, 0.f, 0.f, 0.f));
                ImGui::PushStyleColor(ImGuiCol_Text, palette.text);
                ImGui::PushStyleColor(ImGuiCol_TextDisabled, palette.faint);
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.f, (in_h - 14.f) * 0.5f));
                ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.f);
                ImGui::SetNextItemWidth(std::max(40.f, in_w - icon_w - 12.f));
                ImFont* input_font = ui::ref_fonts::get(ui::ref_fonts::Face::Medium);
                if (input_font)
                    ImGui::PushFont(input_font, 14.f);
                enter_pressed = ImGui::InputText("##serial_key", key_buf, sizeof(key_buf),
                    ImGuiInputTextFlags_CharsUppercase | ImGuiInputTextFlags_EnterReturnsTrue |
                    ImGuiInputTextFlags_AutoSelectAll);
                const bool input_active = ImGui::IsItemActive();
                if (pending_now)
                    ImGui::EndDisabled();
                if (input_font)
                    ImGui::PopFont();
                ImGui::PopStyleVar(2);
                ImGui::PopStyleColor(3);
                if (input_active)
                    dl->AddRect({ inp.x + 0.5f, inp.y + 0.5f },
                        { inp.x + in_w - 0.5f, inp.y + in_h - 0.5f },
                        GateU32(palette.label), 10.f, 0, 1.f);
                if (focus_input && input_active)
                    focus_input = false;

                ImGui::Spacing();
                const float spacing = ImGui::GetStyle().ItemSpacing.x;
                const float button_w = (ImGui::GetContentRegionAvail().x - spacing) / 2.f;
                const ImVec2 button_size(button_w > 40.f ? button_w : 40.f, 34.f);

                // pill CTAs: accent primary validate, danger-tinted exit
                ImFont* btn_font = ui::ref_fonts::get(ui::ref_fonts::Face::Medium);
                if (btn_font)
                    ImGui::PushFont(btn_font, 13.f);
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, button_size.y * 0.5f);

                if (pending_now)
                    ImGui::BeginDisabled();
                ImGui::PushStyleColor(ImGuiCol_Button, palette.accent);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, palette.accent_hover);
                ImGui::PushStyleColor(ImGuiCol_ButtonActive,
                    Mix4(palette.accent, ImVec4(1.f, 1.f, 1.f, 1.f), 0.15f));
                ImGui::PushStyleColor(ImGuiCol_Text, palette.on_accent);
                clicked_validate = ImGui::Button(
                    pending_now ? "Memeriksa..." : "Validasi", button_size);
                ImGui::PopStyleColor(4);
                if (pending_now)
                    ImGui::EndDisabled();
                ImGui::SameLine();

                ImGui::PushStyleColor(ImGuiCol_Button, palette.ctrl);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, palette.ctrl_hover);
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, palette.ctrl_hover);
                ImGui::PushStyleColor(ImGuiCol_Text, palette.red);
                clicked_exit = ImGui::Button("Keluar", button_size);
                ImGui::PopStyleColor(4);

                ImGui::PopStyleVar();
                if (btn_font)
                    ImGui::PopFont();

                const bool enter_key = ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
                    ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
                enter_trigger = enter_key && !ImGui::IsAnyItemActive();

                ImGui::Spacing();
                if (pending_now)
                {
                    ImGui::TextColored(palette.accent, "Memeriksa lisensi...");
                }
                else if (!status_error.empty())
                {
                    ImGui::PushStyleColor(ImGuiCol_Text, palette.red);
                    ImGui::PushTextWrapPos(0.f);
                    ImGui::TextUnformatted(status_error.c_str());
                    ImGui::PopTextWrapPos();
                    ImGui::PopStyleColor();
                }
            }
            ImGui::End();

            ImGui::Render();

            ID3D11DeviceContext* context = render->detail->device_context;
            ID3D11RenderTargetView* target = render->detail->render_target_view;
            const float clear_color[4] = { 0.f, 0.f, 0.f, 0.f };
            context->OMSetRenderTargets(1, &target, nullptr);
            context->ClearRenderTargetView(target, clear_color);
            ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
            if (render->detail->swap_chain)
                render->detail->swap_chain->Present(1, 0);

            if (clicked_exit)
            {
                output.outcome = GateOutcome::Cancelled;
                output.validation.success = false;
                output.validation.code = "cancelled";
                output.validation.message = status_error.empty()
                    ? std::string("Lisensi tidak divalidasi. Aplikasi ditutup.")
                    : status_error;
                break;
            }

            const bool trigger = !worker->pending.load() &&
                (enter_pressed || clicked_validate || enter_trigger);
            if (trigger)
                start_validation();

            if (!IsWindow(hwnd))
            {
                output.outcome = GateOutcome::Cancelled;
                output.validation.success = false;
                output.validation.code = "cancelled";
                output.validation.message = status_error.empty()
                    ? std::string("Jendela lisensi ditutup.")
                    : status_error;
                break;
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }

        ImGui::GetStyle() = saved_style;
        return output;
    }
}
