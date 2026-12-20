// lang: C++, file: bhop.cpp, target: Windows 11 x64, MSVC
// external bhop — reads FloorMaterial from humanoid, fires Jump write when grounded + keybind active
// activation modes: toggle / hold / always (default: always)
// re-derive FloorMaterial and Jump offsets per Roblox update (Offsets.hpp)

#include "bhop.h"

#include <game/game.h>
#include <cache/cache.h>
#include <sdk/sdk.h>
#include <memory/memory.h>
#include <Offsets/Offsets.hpp>
#include <settings.h>
#include <features/keybind/keybind.h>

#include <windows.h>
#include <thread>
#include <chrono>

// FloorMaterial == 0 → Humanoid is airborne (Roblox Enum.Material.Air)
static constexpr int MATERIAL_AIR = 0;

void movement::bhop::run()
{
    keybind::keybind_t bhop_kb{};

    for (;;)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));

        if (!settings::movement::bhop::enabled)
            continue;

        // Sync keybind config every tick (user may change it in menu)
        bhop_kb.key = settings::movement::bhop::keybind;
        bhop_kb.mode = static_cast<keybind::activation_mode>(settings::movement::bhop::activation_mode);

        if (!keybind::is_active(bhop_kb))
            continue;

        // Resolve humanoid
        std::uint64_t humanoid_addr = 0;
        try
        {
            if (game::local_character.address != 0)
            {
                rbx::instance_t hum = game::local_character.find_first_child("Humanoid");
                humanoid_addr = hum.address;
            }
        }
        catch (...) {}

        if (humanoid_addr == 0)
            humanoid_addr = cache::cached_local_player.humanoid.address;

        if (humanoid_addr == 0)
            continue;

        // Read FloorMaterial — non-zero = grounded
        int floor_mat = 0;
        try { floor_mat = memory->read<int>(humanoid_addr + Offsets::Humanoid::FloorMaterial); }
        catch (...) { continue; }

        if (floor_mat == MATERIAL_AIR)
            continue;

        // Grounded + keybind active → fire jump.
        // Write UseJumpPower=true and respect configured JumpPower so bhop
        // jumps at the same height as jump hack (or Roblox default 50 if JH off).
        float jump_power = settings::movement::jumphack::enabled
            ? settings::movement::jumphack::value
            : 50.f;

        try { memory->write<bool>(humanoid_addr + Offsets::Humanoid::UseJumpPower, true); }
        catch (...) {}
        try { memory->write<float>(humanoid_addr + Offsets::Humanoid::JumpPower, jump_power); }
        catch (...) {}
        try { memory->write<bool>(humanoid_addr + Offsets::Humanoid::Jump, true); }
        catch (...) {}
    }
}