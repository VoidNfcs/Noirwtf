// lang: C++17   file: esp_preview.h   target: Windows 11, MSVC/D3D11
// 3D ESP Preview — renders the tung_tung_sahur GLB model in a D3D11 offscreen
// texture and displays it via ImGui::Image with current ESP color settings.
#pragma once

#include <d3d11.h>

namespace EspPreview3D {

// Call once after the D3D11 device is ready (render_t::create_device completes).
void Init(ID3D11Device* dev, ID3D11DeviceContext* ctx);

// Call each ImGui frame while drawing TabVisuals() right column.
// Renders the "ESP Preview" child panel with the spinning 3D model when
// settings::visuals::esp_preview is true; draws nothing when false.
void Draw();

// Call on shutdown / device reset before releasing the D3D11 device.
void Cleanup();

} // namespace EspPreview3D
