// lang: C++17   file: namespoof.h   target: Windows 11, MSVC
// noir.wtf — standalone name spoofer
// writes spoofed name to Roblox LocalPlayer memory so it shows in scoreboards (Rivals, etc.)
// call namespoof::run() from the main render/update loop

#pragma once

namespace namespoof {
    // throttled internally — safe to call every frame
    void run();
}
