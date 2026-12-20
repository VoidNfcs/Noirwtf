// lang: C++17, file: fling.cpp, target: Windows 11 / Roblox, MSVC
// fling — writes AssemblyLinearVelocity on target's HumanoidRootPart primitive
// activation modes: 0=toggle, 1=hold, 2=always
// re-derive Offsets::Primitive::AssemblyLinearVelocity after each game update

#include "fling.h"
#include <settings.h>
#include <cache/cache.h>
#include <memory/memory.h>
#include <Offsets/Offsets.hpp>
#include <sdk/sdk.h>
#include <sdk/math/math.h>
#include <windows.h>
#include <thread>
#include <chrono>
#include <cmath>

namespace rage
{
    namespace fling_feature
    {
        // ── toggle state ─────────────────────────────────────────────────────
        static bool s_toggle_active = false;
        static bool s_key_was_down = false;

        static bool is_active()
        {
            if (!settings::rage::fling)
                return false;

            const int mode = settings::rage::fling_activation_mode;
            const int vk = settings::rage::fling_keybind;

            if (mode == 2) // always
                return true;

            if (vk == 0) // no key bound — off unless Always
                return false;

            const bool key_down = (GetAsyncKeyState(vk) & 0x8000) != 0;

            if (mode == 1) // hold
                return key_down;

            // mode == 0: toggle — edge-detect key press
            if (key_down && !s_key_was_down)
                s_toggle_active = !s_toggle_active;
            s_key_was_down = key_down;
            return s_toggle_active;
        }

        // ── pick nearest enemy ───────────────────────────────────────────────
        // iterates cached_players, skips local + teammates, picks closest by HRP position
        static const cache::entity_t* pick_target(const math::vector3& local_pos)
        {
            const cache::entity_t* best = nullptr;
            float                  best_dsq = 1e18f;

            std::lock_guard<std::mutex> lock(cache::mtx);

            for (const cache::entity_t& e : cache::cached_players)
            {
                if (e.instance.address == 0)
                    continue;
                if (e.instance.address == cache::cached_local_player.instance.address)
                    continue;
                // team check
                if (settings::visuals::teamcheck &&
                    e.team != 0 &&
                    e.team == cache::cached_local_player.team)
                    continue;

                auto it = e.parts.find("HumanoidRootPart");
                if (it == e.parts.end() || !it->second.address)
                    continue;

                rbx::primitive_t prim = it->second.get_primitive();
                if (!prim.address)
                    continue;

                math::vector3 pos = prim.get_position();
                float dx = pos.x - local_pos.x;
                float dy = pos.y - local_pos.y;
                float dz = pos.z - local_pos.z;
                float dsq = dx * dx + dy * dy + dz * dz;

                if (dsq < best_dsq)
                {
                    best_dsq = dsq;
                    best = &e;
                }
            }

            return best;
        }

        void run()
        {
            while (true)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(500));

                if (!is_active())
                    continue;

                // get local position
                math::vector3 local_pos{};
                bool has_local = false;
                {
                    std::lock_guard<std::mutex> lock(cache::mtx);
                    auto lp_it = cache::cached_local_player.parts.find("HumanoidRootPart");
                    if (lp_it == cache::cached_local_player.parts.end() || !lp_it->second.address)
                        lp_it = cache::cached_local_player.parts.find("Head");
                    if (lp_it != cache::cached_local_player.parts.end() && lp_it->second.address)
                    {
                        rbx::primitive_t lp_prim = lp_it->second.get_primitive();
                        if (lp_prim.address)
                        {
                            local_pos = lp_prim.get_position();
                            has_local = true;
                        }
                    }
                }
                if (!has_local)
                    continue;

                const cache::entity_t* target = pick_target(local_pos);
                if (!target)
                    continue;

                // resolve target HRP primitive
                auto hrp_it = target->parts.find("HumanoidRootPart");
                if (hrp_it == target->parts.end() || !hrp_it->second.address)
                    continue;

                rbx::primitive_t prim = hrp_it->second.get_primitive();
                if (!prim.address)
                    continue;

                // direction away from local, bias upward
                math::vector3 tgt_pos = prim.get_position();
                float dx = tgt_pos.x - local_pos.x;
                float dz = tgt_pos.z - local_pos.z;
                const float len = std::sqrtf(dx * dx + dz * dz);
                if (len > 0.001f) { dx /= len; dz /= len; }

                const math::vector3 vel{ dx * 9999.f, 9999.f, dz * 9999.f };
                memory->write<math::vector3>(
                    prim.address + Offsets::Primitive::AssemblyLinearVelocity, vel);
            }
        }

    } // namespace fling_feature
} // namespace rage 