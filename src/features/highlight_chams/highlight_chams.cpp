// lang: C++17, file: highlight_chams.cpp, target: Windows 11, MSVC
// highlight-based chams — ported from Maple's HighlightEngine for Noir
// uses Noir's memory_t, cache, settings, game globals
#include "highlight_chams.h"
#include "instance_create.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <memory/memory.h>
#include <game/game.h>
#include <cache/cache.h>
#include <Offsets/Offsets.hpp>
#include <sdk/sdk.h>
#include <settings.h>

namespace highlight_chams
{
    namespace
    {
        constexpr std::int32_t k_depth_always_on_top = 0;
        constexpr std::int32_t k_depth_occluded      = 1;

        struct Style
        {
            std::array<float, 3> fill{};
            std::array<float, 3> line{};
            float fill_t  = 0.f;
            float line_t  = 1.f;
            std::int32_t depth = k_depth_occluded;

            bool operator==(const Style&) const = default;
        };

        struct Entity
        {
            std::uint64_t inst      = 0;  // highlight instance address
            std::uint64_t character = 0;  // character model address
            std::uint64_t player    = 0;  // player instance address (key)
            Style style{};
        };

        inline bool addr_ok(std::uint64_t a)
        {
            return a >= 0x10000 && a < 0x7FFFFFFFFFFFull;
        }

        inline float clamp01(float v)
        {
            return std::isfinite(v) ? std::clamp(v, 0.0f, 1.0f) : 0.0f;
        }

        bool alive(std::uint64_t inst)
        {
            if (!addr_ok(inst) || !memory)
                return false;
            return memory->read<std::uint64_t>(inst) != 0;
        }

        const char* StatusToStr(Status s)
        {
            switch (s)
            {
            case Status::Disabled:              return "disabled";
            case Status::WaitingForGame:        return "waiting for game";
            case Status::WaitingForCharacters:  return "waiting for characters";
            case Status::NoAvailableIds:        return "could not create highlight";
            case Status::MemoryUnavailable:     return "scene memory unavailable";
            case Status::Active:                return "active";
            }
            return "unknown";
        }

        // get character model address from a Noir cache entity
        // entity.instance is the Player instance — walk Player::ModelInstance
        std::uint64_t get_character_address(const cache::entity_t& e)
        {
            if (!e.instance.address || !memory)
                return 0;
            std::uint64_t model = memory->read<std::uint64_t>(
                e.instance.address + Offsets::Player::ModelInstance);
            return addr_ok(model) ? model : 0;
        }

        // build a Style from Noir's highlight chams settings
        Style build_style()
        {
            Style s{};
            for (int i = 0; i < 3; ++i)
            {
                s.fill[i] = clamp01(settings::visuals::highlight_chams_fill_color[i]);
                s.line[i] = settings::visuals::highlight_chams_outline_enabled
                    ? clamp01(settings::visuals::highlight_chams_outline_color[i])
                    : s.fill[i];
            }
            s.fill_t = clamp01(1.0f - settings::visuals::highlight_chams_fill_color[3]);
            s.line_t = settings::visuals::highlight_chams_outline_enabled
                ? clamp01(1.0f - settings::visuals::highlight_chams_outline_color[3])
                : 1.0f;
            s.depth = settings::visuals::highlight_chams_through_walls
                ? k_depth_always_on_top
                : k_depth_occluded;
            return s;
        }

        bool write_style(std::uint64_t inst, const Style& s)
        {
            if (!addr_ok(inst) || !memory)
                return false;
            std::uint8_t enabled = 1;
            bool ok = true;
            ok &= (memory->write_buffer(inst + Offsets::Highlight::FillColor,
                s.fill.data(), sizeof(float) * 3), true);
            ok &= (memory->write_buffer(inst + Offsets::Highlight::OutlineColor,
                s.line.data(), sizeof(float) * 3), true);
            ok &= (memory->write_buffer(inst + Offsets::Highlight::FillTransparency,
                &s.fill_t, sizeof(float)), true);
            ok &= (memory->write_buffer(inst + Offsets::Highlight::OutlineTransparency,
                &s.line_t, sizeof(float)), true);
            ok &= (memory->write_buffer(inst + Offsets::Highlight::DepthMode,
                &s.depth, sizeof(std::int32_t)), true);
            ok &= (memory->write_buffer(inst + Offsets::Highlight::Enabled,
                &enabled, sizeof(enabled)), true);
            return ok;
        }

        // ── engine ──────────────────────────────────────────────────────────

        class HighlightEngine
        {
        public:
            Status status = Status::Disabled;
            std::size_t player_count = 0;
            std::unordered_map<std::uint64_t, Entity> live;
            std::unordered_map<std::uint64_t, std::chrono::steady_clock::time_point> retry;
            std::mutex mtx;
            std::chrono::steady_clock::time_point last_apply{};

            void Drop(Entity& e)
            {
                if (addr_ok(e.inst) && memory)
                    InstanceCreate::SetParent(e.inst, 0);
                e.inst = 0;
            }

            void StopAll()
            {
                for (auto& [key, e] : live)
                    Drop(e);
                live.clear();
                retry.clear();
                player_count = 0;
                status = Status::Disabled;
            }

            bool Spawn(std::uint64_t character, const Style& st, std::uint64_t& out)
            {
                out = 0;
                if (!addr_ok(character) || !memory)
                    return false;

                const std::uint64_t base = memory->get_module_address();
                if (!base)
                    return false;

                const std::uint64_t creator = base + Offsets::Highlight::Creator;
                if (!Offsets::Highlight::Creator)
                    return false;

                std::uint64_t inst = 0;
                if (!InstanceCreate::NewFromCreator(creator, character, &inst) || !addr_ok(inst))
                    return false;

                write_style(inst, st);
                out = inst;
                return true;
            }

            bool Refresh(std::uint64_t inst, std::uint64_t parent, const Style& st)
            {
                if (!alive(inst) || !parent)
                    return false;
                write_style(inst, st);
                InstanceCreate::SetParent(inst, 0);
                return InstanceCreate::SetParent(inst, parent);
            }

            void Tick()
            {
                std::lock_guard<std::mutex> lock(mtx);

                if (!settings::visuals::highlight_chams_enabled)
                {
                    if (status != Status::Disabled)
                        StopAll();
                    return;
                }

                if (!memory)
                {
                    StopAll();
                    status = Status::WaitingForGame;
                    return;
                }

                // grab player list from Noir's cache
                std::vector<cache::entity_t> players_copy;
                {
                    std::lock_guard<std::mutex> cache_lock(cache::mtx);
                    players_copy = cache::cached_players;
                }

                if (players_copy.empty())
                {
                    StopAll();
                    status = Status::WaitingForCharacters;
                    return;
                }

                const std::uint64_t local_addr = cache::cached_local_player.instance.address;
                const std::uint64_t local_team = cache::cached_local_player.team;

                const Style st = build_style();
                const auto now = std::chrono::steady_clock::now();
                const bool may_apply = last_apply.time_since_epoch().count() == 0 ||
                    now - last_apply >= std::chrono::milliseconds(150);

                std::unordered_set<std::uint64_t> seen;

                for (const auto& e : players_copy)
                {
                    if (!e.instance.address)
                        continue;

                    // skip local player
                    if (local_addr && e.instance.address == local_addr)
                        continue;

                    // skip dead
                    if (e.health <= 0.f && e.max_health > 0.f)
                        continue;

                    // skip teammates if setting says so
                    if (!settings::visuals::highlight_chams_teammates &&
                        local_team != 0 && e.team != 0 && e.team == local_team)
                    {
                        // skip unless MM2 or Arsenal (FFA games)
                        if (!game::is_murder_mystery_2 && !game::is_phantom_forces)
                            continue;
                    }

                    const std::uint64_t key = e.instance.address;
                    seen.insert(key);

                    const std::uint64_t character = get_character_address(e);
                    if (!character)
                        continue;

                    auto it = live.find(key);
                    if (it != live.end())
                    {
                        Entity& rec = it->second;
                        if (rec.character == character && alive(rec.inst))
                        {
                            if (may_apply && !(rec.style == st))
                            {
                                if (Refresh(rec.inst, rec.character, st))
                                    rec.style = st;
                                else
                                {
                                    Drop(rec);
                                    live.erase(it);
                                }
                            }
                            continue;
                        }
                        Drop(rec);
                        live.erase(it);
                    }

                    // retry cooldown
                    auto wait = retry.find(key);
                    if (wait != retry.end() && now < wait->second)
                        continue;

                    std::uint64_t inst = 0;
                    if (!Spawn(character, st, inst))
                    {
                        retry[key] = now + std::chrono::milliseconds(1500);
                        continue;
                    }
                    retry.erase(key);

                    Entity rec{};
                    rec.inst      = inst;
                    rec.character = character;
                    rec.player    = key;
                    rec.style     = st;
                    live[key] = rec;
                }

                // remove stale entries
                for (auto it = live.begin(); it != live.end();)
                {
                    if (seen.find(it->first) == seen.end())
                    {
                        Drop(it->second);
                        retry.erase(it->first);
                        it = live.erase(it);
                    }
                    else
                        ++it;
                }

                player_count = live.size();
                if (may_apply)
                    last_apply = now;

                status = live.empty() ? Status::WaitingForCharacters : Status::Active;
            }
        };

        HighlightEngine g_engine{};
    }

    void Tick()
    {
        g_engine.Tick();
    }

    void Run()
    {
        for (;;)
        {
            try { Tick(); }
            catch (...) {}
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
    }

    void Stop()
    {
        std::lock_guard<std::mutex> lock(g_engine.mtx);
        g_engine.StopAll();
    }

    bool Active()
    {
        return g_engine.status == Status::Active;
    }

    Status GetStatus()
    {
        return g_engine.status;
    }

    std::size_t GetEntityCount()
    {
        std::lock_guard<std::mutex> lock(g_engine.mtx);
        return g_engine.live.size();
    }

    std::size_t GetPlayerCount()
    {
        std::lock_guard<std::mutex> lock(g_engine.mtx);
        return g_engine.player_count;
    }

    const char* StatusString()
    {
        return StatusToStr(g_engine.status);
    }
}
