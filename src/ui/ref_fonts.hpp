#pragma once

#include <imgui.h>

namespace ui::ref_fonts
{
    enum class Face
    {
        Regular = 0,
        Medium,
        SemiBold,
        Icon
    };

    bool load();
    void reset();
    ImFont* get(Face face);
}
