// lang: C++, file: skinchanger.h, target: Windows 11 / Roblox, MSVC
// Rivals skin changer — Wraith-style probe/replay system adapted for Noir.
// Walks Tool children, captures MeshId/TextureId per part, replays on demand.

#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>
#include <mutex>
#include <chrono>

// ─── weapon enum ─────────────────────────────────────────────────────────────
enum class RivalsWeapon : int {
    ASSAULT_RIFLE = 0, HANDGUN, SNIPER, KATANA, REVOLVER,
    SCYTHE, KNIFE, SHOTGUN, UZI, WAR_HORN,
    WILDCAT, GRENADE, ENERGY_PISTOL, WARPER, BOW,
    BURST_RIFLE, CHAINSAW, DAGGERS, JUMP_PAD, PERMAFROST,
    EXOGUN, MAUL, FLARE_GUN, FLASHBANG, FREEZE_RAY,
    FLAMETHROWER, ENERGY_RIFLE, GUNBLADE, SPEAR, MEDKIT,
    MINIGUN, MOLOTOV, PAINTBALL_GUN, RPG, RIOT_SHIELD,
    SATCHEL, SHORTY, SLINGSHOT, SMOKE_GRENADE, CROSSBOW,
    SPRAY, BATTLE_AXE, TROWEL, GRENADE_LAUNCHER, WARPSTONE,
    DISTORTION, SUBSPACE_TRIPMINE, FISTS, GRAPPLER,
    COUNT
};

inline const char* weapon_display_names[] = {
    "Assault Rifle", "Handgun", "Sniper", "Katana", "Revolver",
    "Scythe", "Knife", "Shotgun", "Uzi", "War Horn",
    "Wildcat", "Grenade", "Energy Pistols", "Warper", "Bow",
    "Burst Rifle", "Chainsaw", "Daggers", "Jump Pad", "Permafrost",
    "Exogun", "Maul", "Flare Gun", "Flashbang", "Freeze Ray",
    "Flamethrower", "Energy Rifle", "Gunblade", "Spear", "Medkit",
    "Minigun", "Molotov", "Paintball Gun", "RPG", "Riot Shield",
    "Satchel", "Shorty", "Slingshot", "Smoke Grenade", "Crossbow",
    "Spray", "Battle Axe", "Trowel", "Grenade Launcher", "Warpstone",
    "Distortion", "Subspace Tripmine", "Fists", "Grappler"
};

RivalsWeapon weapon_from_tool_name(const std::string& name);

// ─── skin region ─────────────────────────────────────────────────────────────
struct SkinRegion {
    std::string part_name;
    std::string class_name;
    std::string mesh_id;
    std::string texture_id;
    std::uint32_t mesh_offset   = 0;
    std::uint32_t texture_offset = 0;
};

struct SkinRecord {
    std::string skin_name;
    std::string weapon_name;
    std::vector<SkinRegion> regions;
    bool complete = false;
};

// ─── skin database ───────────────────────────────────────────────────────────
std::vector<std::string> get_universal_skin_names();
std::vector<std::string> get_skins_for_weapon(RivalsWeapon weapon);

// ─── public API ──────────────────────────────────────────────────────────────
namespace features::skinchanger
{
    void tick();

    // probe: capture mesh/tex from currently held tool
    SkinRecord probe_held_tool(const std::string& skin_name);

    // restore all tools to original state
    void restore_all();

    // get the record cache for UI display
    struct ProbeCache {
        std::mutex mtx;
        // weapon_name -> skin_name -> record
        std::unordered_map<std::string, std::unordered_map<std::string, SkinRecord>> records;
    };
    ProbeCache& get_cache();

    // status for UI
    const char* last_status();
}
