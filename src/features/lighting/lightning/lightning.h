// lang: C++, file: lightning.h, target: Windows 11 x64, MSVC
// overlay lightning bolt — draws jagged bolt via ImGui every N seconds
// run()    → background timer thread, launch once at startup
// render() → call each ImGui frame before ImGui::Render()

#pragma once

namespace lighting::lightning {

    void run();     // background thread: fires strikes on interval
    void render();  // per-frame draw: draws active bolt via BackgroundDrawList

} // namespace lighting::lightning
