// lang: C++, file: lightning.cpp, target: Windows 11 x64, MSVC
// screen lightning — bolt converges to a ground-impact point on map sides

#include "lightning.h"
#include <settings.h>
#include <imgui/imgui.h>

#include <chrono>
#include <random>
#include <vector>
#include <algorithm>
#include <cmath>

namespace lighting::lightning {

    struct v2 { float x, y; };

    static std::vector<v2>  g_pts;
    static float            g_alpha = 0.f;
    static float            g_impact_x = 0.f;  // ground impact X
    static float            g_impact_y = 0.f;  // ground impact Y (near bottom)
    static bool             g_active = false;
    static bool             g_was_on = false;

    using clk = std::chrono::steady_clock;
    static clk::time_point  g_next_fire = clk::now();

    static void spawn(float sw, float sh)
    {
        std::mt19937 rng{ std::random_device{}() };

        // Impact point — left 8–23% or right 77–92% of screen, near bottom (82–96%)
        std::uniform_int_distribution<int> side_d(0, 1);
        float impact_x, start_x;
        if (side_d(rng) == 0) {
            std::uniform_real_distribution<float> rx(sw * 0.08f, sw * 0.23f);
            impact_x = rx(rng);
            // bolt enters from slightly different angle at top
            std::uniform_real_distribution<float> sx(sw * 0.05f, sw * 0.30f);
            start_x = sx(rng);
        }
        else {
            std::uniform_real_distribution<float> rx(sw * 0.77f, sw * 0.92f);
            impact_x = rx(rng);
            std::uniform_real_distribution<float> sx(sw * 0.70f, sw * 0.95f);
            start_x = sx(rng);
        }
        std::uniform_real_distribution<float> iy(sh * 0.82f, sh * 0.96f);
        float impact_y = iy(rng);

        g_impact_x = impact_x;
        g_impact_y = impact_y;

        // Build zigzag — each point drifts toward impact_x as we descend.
        // Jitter shrinks as we get closer to ground (bolt "finds its mark").
        g_pts.clear();
        const int   steps = 14;
        const float step_h = impact_y / steps;
        float cx = start_x;

        std::uniform_real_distribution<float> jit_full(-50.f, 50.f);

        for (int i = 0; i <= steps; ++i) {
            float t = (float)i / (float)steps;      // 0 = top, 1 = ground
            float y = step_h * i;

            // Blend current X toward impact_x — stronger pull near the bottom
            float pull = t * t * 0.45f;               // quadratic pull
            cx = cx + (impact_x - cx) * pull;

            // Jitter shrinks to zero at last two steps — clean final strike
            float jitter_scale = (t < 0.85f) ? (1.f - t * 0.6f) : 0.f;
            if (i < steps) cx += jit_full(rng) * jitter_scale;

            g_pts.push_back({ cx, y });
        }
        // Force last point exactly on impact
        g_pts.back() = { impact_x, impact_y };

        g_alpha = 1.f;
        g_active = true;
        float iv = settings::visuals::lightning::interval;
        g_next_fire = clk::now() + std::chrono::milliseconds((int)(iv * 1000.f));
    }

    void render()
    {
        if (!settings::visuals::lightning::enabled) {
            if (g_was_on) {
                g_active = false;
                g_alpha = 0.f;
                g_was_on = false;
                g_next_fire = clk::now(); // fire immediately on next enable
            }
            return;
        }
        g_was_on = true;

        ImGuiIO& io = ImGui::GetIO();

        if (!g_active && clk::now() >= g_next_fire)
            spawn(io.DisplaySize.x, io.DisplaySize.y);

        if (!g_active || g_pts.size() < 2) return;

        g_alpha -= io.DeltaTime / 0.9f;
        if (g_alpha <= 0.f) { g_active = false; g_alpha = 0.f; return; }

        float a = std::clamp(g_alpha, 0.f, 1.f);
        ImDrawList* dl = ImGui::GetForegroundDrawList();

        // Brief full-screen flash at strike moment
        if (a > 0.88f) {
            float flash = (a - 0.88f) / 0.12f * 0.10f;
            dl->AddRectFilled({ 0.f, 0.f }, io.DisplaySize,
                IM_COL32(255, 255, 255, (int)(flash * 255)));
        }

        // Bolt — three layers (glow → mid → core)
        for (size_t i = 1; i < g_pts.size(); ++i) {
            ImVec2 p0{ g_pts[i - 1].x, g_pts[i - 1].y };
            ImVec2 p1{ g_pts[i].x, g_pts[i].y };
            dl->AddLine(p0, p1, IM_COL32(180, 210, 255, (int)(a * 50)), 22.f);  // outer glow
            dl->AddLine(p0, p1, IM_COL32(200, 225, 255, (int)(a * 120)), 6.f);  // mid
            dl->AddLine(p0, p1, IM_COL32(255, 255, 255, (int)(a * 255)), 2.f);  // core
        }

        // Ground impact flash — bright circle where bolt hits the map
        {
            float impact_a = std::clamp(a * 1.4f, 0.f, 1.f);  // fades faster than bolt
            float r_outer = 28.f * impact_a;
            float r_inner = 12.f * impact_a;
            ImVec2 ip{ g_impact_x, g_impact_y };

            // Outer diffuse glow
            dl->AddCircleFilled(ip, r_outer, IM_COL32(180, 210, 255, (int)(impact_a * 60)));
            // Inner bright core
            dl->AddCircleFilled(ip, r_inner, IM_COL32(240, 248, 255, (int)(impact_a * 200)));
            // White hot centre
            dl->AddCircleFilled(ip, r_inner * 0.45f, IM_COL32(255, 255, 255, (int)(impact_a * 255)));
        }
    }

} // namespace lighting::lightning