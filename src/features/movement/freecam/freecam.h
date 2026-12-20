// lang: C++, file: freecam.h, target: Windows 11, MSVC
// External freecam — WASD + mouse look, anchors HRP, sets scriptable camera type.
#pragma once
#include <atomic>

namespace movement
{
    namespace freecam
    {
        void run();
        void thread_main(std::atomic<bool>& stop);
    }
}
