// glue/render_spotify.cpp
// Snippets pulled from render.cpp. Paste into your D3D11 + ImGui render loop.
// Not a standalone translation unit.

#include "spotify.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <windows.h>
#include <windowsx.h>

// ---------------------------------------------------------------------------
// Hit-test so clicks on the pill reach ImGui when the overlay is click-through
// ---------------------------------------------------------------------------
static RECT s_spotify_rect    = {};
static bool s_spotify_visible = false;

// In WM_NCHITTEST, when the rest of the overlay is passthrough:
//
//   if (s_spotify_visible)
//   {
//       POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
//       if (PtInRect(&s_spotify_rect, pt))
//           return HTCLIENT;
//   }
//   return HTTRANSPARENT;

// ---------------------------------------------------------------------------
// After the D3D11 device exists
// ---------------------------------------------------------------------------
void spotify_glue_init(ID3D11Device* device, ID3D11DeviceContext* ctx)
{
    spotify::init(device, ctx);
}

// ---------------------------------------------------------------------------
// On teardown
// ---------------------------------------------------------------------------
void spotify_glue_shutdown()
{
    spotify::shutdown();
}

// ---------------------------------------------------------------------------
// Every frame, before ImGui::Render()
//   menu_open = true  -> hide the floating pill (menu island can still run)
//   menu_open = false -> show the floating pill
// ---------------------------------------------------------------------------
void spotify_glue_frame(bool menu_open)
{
    spotify::tick();

    static bool s_prev_menu_open = false;
    if (s_prev_menu_open && !menu_open)
        spotify::reset_fade();
    s_prev_menu_open = menu_open;

    if (!menu_open)
    {
        spotify::enabled = true;
        spotify::render();
    }
}

// ---------------------------------------------------------------------------
// After ImGui_ImplDX11_RenderDrawData
// ---------------------------------------------------------------------------
void spotify_glue_update_hittest(bool menu_open)
{
    ImGuiWindow* sw = ImGui::FindWindowByName("##spotify_widget");
    if (sw && !sw->Hidden && !menu_open)
    {
        s_spotify_rect.left   = (int)sw->Pos.x;
        s_spotify_rect.top    = (int)sw->Pos.y;
        s_spotify_rect.right  = (int)(sw->Pos.x + sw->Size.x);
        s_spotify_rect.bottom = (int)(sw->Pos.y + sw->Size.y);
        s_spotify_visible = true;
    }
    else
    {
        s_spotify_visible = false;
        s_spotify_rect = {};
    }
}
