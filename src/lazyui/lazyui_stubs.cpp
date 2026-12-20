// lazyui_stubs.cpp
// framework_blur and image_texture were implemented in the original crime ui.cpp
// as part of the D3D blur/image framework setup. Since the new noir ui.cpp replaces
// that entirely and never calls lazyui rendering, these are dead-path stubs for linkage.

#ifndef IMGUI_DEFINE_MATH_OPERATORS
#define IMGUI_DEFINE_MATH_OPERATORS
#endif
#include "runtime.hpp"

namespace lazyui
{
    // No blur pipeline — new ui doesn't use lazyui rendering
    void framework_blur( ImDrawList*, ImVec2, ImVec2, const corner_radii& ) { }

    // No image registry — new ui doesn't use lazyui images
    bool image_texture( std::size_t, texture_handle& ) { return false; }
}
