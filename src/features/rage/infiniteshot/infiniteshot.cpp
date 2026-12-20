// lang: C++, file: infiniteshot.cpp, target: Windows 11, MSVC
// 800 Hz write loop:
//   - zeroes every NumberValue / DoubleValue in equipped + backpack tools (fire cooldowns)
//   - maxes every IntValue / IntConstrainedValue (ammo)
//   - forces Tool.Enabled = true so the tool can't be locked by a cooldown script
//   - scans direct tool children AND one folder level deeper (handles Config subfolders)
//   - rescans every 15 ms, re-derives character fresh from local_player each time
//     (game::local_character is only set on cold-start and goes stale — never use it here)

#include "infiniteshot.h"

#include <game/game.h>
#include <sdk/sdk.h>
#include <memory/memory.h>
#include <Offsets/Offsets.hpp>
#include <settings.h>

#include <windows.h>
#include <mmsystem.h>
#include <vector>
#include <string>
#include <thread>
#include <chrono>

static constexpr double  COOLDOWN_ZERO = 0.0001;
static constexpr int32_t AMMO_MAX = 9999;
static constexpr int     RESCAN_MS = 15;
static constexpr double  TARGET_HZ = 800.0;

struct val_t { uint64_t addr; bool is_int; };

// Scan one container level for NumberValue/DoubleValue/IntValue,
// and one level deeper for Configuration/Folder children.
static void scan_level(const rbx::instance_t& container, std::vector<val_t>& out)
{
    if (!container.address) return;
    try
    {
        for (const auto& child : container.get_children())
        {
            if (!child.address) continue;
            std::string cls;
            try { cls = child.get_class_name(); }
            catch (...) { continue; }

            if (cls == "NumberValue" || cls == "DoubleValue")
                out.push_back({ child.address, false });
            else if (cls == "IntValue" || cls == "IntConstrainedValue")
                out.push_back({ child.address, true });
            else if (cls == "Configuration" || cls == "Folder")
            {
                try
                {
                    for (const auto& val : child.get_children())
                    {
                        if (!val.address) continue;
                        std::string vcls;
                        try { vcls = val.get_class_name(); }
                        catch (...) { continue; }

                        if (vcls == "NumberValue" || vcls == "DoubleValue")
                            out.push_back({ val.address, false });
                        else if (vcls == "IntValue" || vcls == "IntConstrainedValue")
                            out.push_back({ val.address, true });
                    }
                }
                catch (...) {}
            }
        }
    }
    catch (...) {}
}

// Collect values from a single tool and force its Enabled flag on.
static void process_tool(const rbx::instance_t& tool, std::vector<val_t>& out)
{
    if (!tool.address) return;
    try
    {
        // force Tool.Enabled = true — prevents fire-lock scripts from blocking the shot
        memory->write<uint8_t>(tool.address + Offsets::Tool::Enabled, 1);
        scan_level(tool, out);
    }
    catch (...) {}
}

// Walk a container (Character model or Backpack) and collect from every tool inside.
static void collect(const rbx::instance_t& container, std::vector<val_t>& out)
{
    if (!container.address) return;
    try
    {
        for (const auto& child : container.get_children())
        {
            if (!child.address) continue;
            std::string cls;
            try { cls = child.get_class_name(); }
            catch (...) { continue; }
            if (cls == "Tool" || cls == "HopperBin")
                process_tool(child, out);
        }
    }
    catch (...) {}
}

void rage::infiniteshot::run()
{
    std::vector<val_t> vals;
    vals.reserve(32);

    LARGE_INTEGER freq, last;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&last);
    timeBeginPeriod(1);

    const double target_dt = 1.0 / TARGET_HZ;
    auto last_scan = std::chrono::steady_clock::now() - std::chrono::seconds(1);

    while (true)
    {
        if (!settings::rage::infiniteshot::enabled || !game::datamodel.address)
        {
            vals.clear();
            last_scan = std::chrono::steady_clock::now() - std::chrono::seconds(1);
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            continue;
        }

        auto now = std::chrono::steady_clock::now();
        if (std::chrono::duration_cast<std::chrono::milliseconds>(now - last_scan).count() >= RESCAN_MS
            || vals.empty())
        {
            vals.clear();

            if (game::local_player.address)
            {
                try
                {
                    // --- derive character FRESH every rescan ---
                    // game::local_character is only set on cold-start and goes stale;
                    // read ModelInstance directly from local_player every time.
                    rbx::player_t lp{ game::local_player.address };
                    rbx::model_instance_t character = lp.get_model_instance();

                    // 1. equipped tool lives in Character
                    if (character.address)
                        collect(character, vals);

                    // 2. unequipped tools in Backpack
                    rbx::instance_t bp = lp.find_first_child("Backpack");
                    if (bp.address)
                        collect(bp, vals);
                }
                catch (...) {}
            }

            last_scan = std::chrono::steady_clock::now();
        }

        if (!vals.empty())
        {
            try
            {
                for (const val_t& v : vals)
                {
                    if (v.is_int)
                        memory->write<int32_t>(v.addr + Offsets::Misc::Value, AMMO_MAX);
                    else
                        memory->write<double>(v.addr + Offsets::Misc::Value, COOLDOWN_ZERO);
                }
            }
            catch (...) {}
        }

        // pace at 800 Hz
        LARGE_INTEGER cur;
        QueryPerformanceCounter(&cur);
        double elapsed = static_cast<double>(cur.QuadPart - last.QuadPart) / freq.QuadPart;
        if (elapsed < target_dt)
        {
            DWORD ms = static_cast<DWORD>((target_dt - elapsed) * 1000.0);
            if (ms > 0) Sleep(ms);
        }
        do {
            QueryPerformanceCounter(&cur);
            elapsed = static_cast<double>(cur.QuadPart - last.QuadPart) / freq.QuadPart;
        } while (elapsed < target_dt);
        last = cur;
        SwitchToThread();
    }
}