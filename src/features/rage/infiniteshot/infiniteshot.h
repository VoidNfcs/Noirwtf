// lang: C++, file: infiniteshot.h, target: Windows 11, MSVC
// Removes all shooting cooldowns, maxes ammo, forces Tool.Enabled on
// every equipped and backpack tool. Runs at 800 Hz.
#pragma once

namespace rage
{
    namespace infiniteshot
    {
        void run();
    }
}