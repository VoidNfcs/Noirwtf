#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <d3d11.h>
#include <cstdint>

namespace spotify {
	extern bool enabled;

	auto init(ID3D11Device* device, ID3D11DeviceContext* device_context) -> void;
	auto tick() -> void;         // updates WinRT state every frame, always runs
	auto render() -> void;
	auto shutdown() -> void;
	auto reset_fade() -> void;   // resets the fade-in alpha so it fades in fresh
}

// ── Extern symbols consumed by menu.cpp ─────────────────────────────────────
extern int64_t sp_position_ms;
extern int64_t sp_duration_ms;
extern bool    sp_playing;
extern float   sp_smooth_ms;    // gelato-style smoothed playback position (ms)

// Returns the WinRT-decoded album art SRV (null if not loaded).
// Safe to call from menu.cpp without including any WinRT headers.
ID3D11ShaderResourceView* sp_get_album_art_srv();

void sp_cmd_prev();
void sp_cmd_playpause();
void sp_cmd_next();
void sp_cmd_seek(int64_t ms);
