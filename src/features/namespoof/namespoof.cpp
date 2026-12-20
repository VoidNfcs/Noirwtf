// lang: C++17   file: namespoof.cpp   target: Windows 11, MSVC
// noir.wtf — standalone name spoofer
// previously esp.cpp only changed the ESP overlay text (name_to_display) — didn't touch memory.
// this writes the spoofed name directly into Roblox process memory so the rename shows up
// in scoreboards, kill-feeds, in-game UI (Rivals, Blade Ball, etc.) — not just our overlay.
//
// offsets: version-5a21b87bbc2641cf — re-derive on game update
// call run() from main loop (render_t::render_visuals or a dedicated update thread)

#include "namespoof.h"

#include <settings.h>
#include <game/game.h>
#include <cache/cache.h>
#include <memory/memory.h>

#include <chrono>
#include <string>
#include <cstdint>

namespace namespoof {

// ── offset constants ────────────────────────────────────────────────────────
// matched to version-5a21b87bbc2641cf dump — recheck after game updates
static constexpr uintptr_t kOffLocalPlayer      = 0x118;  // Players → LocalPlayer ptr
static constexpr uintptr_t kOffName             = 0x68;   // Instance NameContainer
static constexpr uintptr_t kOffDisplayName      = 0x120;  // Player DisplayName
static constexpr uintptr_t kOffHumanoidDispName = 0xa0;   // Humanoid DisplayName

// ── helpers ─────────────────────────────────────────────────────────────────
static void try_write(uint64_t addr, const std::string& s)
{
    if (!addr) return;
    try { memory->write_string(addr, s); }
    catch (...) {}
}

// ── public ───────────────────────────────────────────────────────────────────
void run()
{
    if (!settings::misc::name_spoofer || settings::misc::spoof_display_name[0] == '\0')
        return;

    // throttle: write at most every 150 ms — no need to hammer every frame
    static auto s_last = std::chrono::steady_clock::time_point{};
    const auto  now    = std::chrono::steady_clock::now();
    if (s_last != std::chrono::steady_clock::time_point{} &&
        std::chrono::duration_cast<std::chrono::milliseconds>(now - s_last).count() < 150)
        return;
    s_last = now;

    const std::string spoof{ settings::misc::spoof_display_name };

    // ── resolve LocalPlayer instance address ─────────────────────────────────
    uint64_t lp_addr = 0;
    try { lp_addr = memory->read<uint64_t>(game::players.address + kOffLocalPlayer); }
    catch (...) { return; }
    if (!lp_addr) return;

    // ── write Name + DisplayName on the Player instance ──────────────────────
    // Name (0x68)  — the "username" shown in scoreboards and kill-feeds
    try_write(lp_addr + kOffName,        spoof);
    // DisplayName (0x120) — the display name shown above other fields
    try_write(lp_addr + kOffDisplayName, spoof);

    // ── write HumanoidDisplayName ─────────────────────────────────────────────
    // some games (Rivals) read this off the Humanoid directly rather than the Player
    const uint64_t hum_addr = cache::cached_local_player.humanoid.address;
    try_write(hum_addr + kOffHumanoidDispName, spoof);
}

} // namespace namespoof
