#pragma once
// ui.hpp — noir.wtf menu swap for crime.cc/claudeai
// Declares what render.cpp and main.cpp need; fonts.hpp lives in the same ui:: namespace

#ifndef IMGUI_DEFINE_MATH_OPERATORS
#define IMGUI_DEFINE_MATH_OPERATORS
#endif
#include <imgui.h>
#include "fonts.hpp"   // ui::load_fonts, ui::reset_fonts, ui::fonts_ready, ui::draw_glyph_run

namespace ui
{
    ImVec2 frame_size();
    void   render();

    // Set by render_t::start_render() after it toggles WS_EX_TRANSPARENT.
    // ui::render() reads this instead of running its own INSERT handler —
    // eliminates the dual-handler desync that blocked Roblox mouse input.
    inline bool g_menu_visible = false;
}