// lang: C++, file: skinchanger.cpp, target: Windows 11 / Roblox, MSVC
// Rivals skin changer — Wraith-style probe/replay adapted for Noir.
// Uses Noir's memory_t, rbx::instance_t SDK, and Offsets:: namespace.

#include "skinchanger.h"

#include <game/game.h>
#include <cache/cache.h>
#include <sdk/sdk.h>
#include <memory/memory.h>
#include <Offsets/Offsets.hpp>
#include <settings.h>

#include <string>
#include <vector>
#include <mutex>
#include <chrono>
#include <fstream>
#include <unordered_map>
#include <sstream>

// ─── weapon lookup ───────────────────────────────────────────────────────────

static std::unordered_map<std::string, RivalsWeapon> s_lookup;

static void init_lookup() {
    if (!s_lookup.empty()) return;
    for (int i = 0; i < static_cast<int>(RivalsWeapon::COUNT); i++) {
        auto w = static_cast<RivalsWeapon>(i);
        s_lookup[weapon_display_names[i]] = w;
    }
    s_lookup["Energy Pistol"]   = RivalsWeapon::ENERGY_PISTOL;
    s_lookup["Augmented Rifle"] = RivalsWeapon::ENERGY_RIFLE;
}

RivalsWeapon weapon_from_tool_name(const std::string& name) {
    init_lookup();
    auto it = s_lookup.find(name);
    return it != s_lookup.end() ? it->second : RivalsWeapon::COUNT;
}

// ─── skin database ───────────────────────────────────────────────────────────

std::vector<std::string> get_universal_skin_names() {
    return {
        "Default (Stock)",   // 0
        "Glorious",          // 1
        "Neon Blue",         // 2
        "Neon Green",        // 3
        "Neon Pink",         // 4
        "Aurora",            // 5
        "Chrome",            // 6
        "Cyberpunk",         // 7
        "Festive",           // 8
        "Frostbite",         // 9
        "Galaxy",            // 10
        "Gingerbread",       // 11
        "Gold 1",            // 12
        "Gold 2",            // 13
        "Gold 3",            // 14
        "Marble",            // 15
        "Obsidian",          // 16
        "Rainbow",           // 17
        "Sapphire",          // 18
        "Sunset",            // 19
        "Candy Cane",        // 20
        "Lava Lamp",         // 21
        "Ice Cream",         // 22
        "Neon Lights",       // 23
        "Aurora Blue",       // 24
    };
}

std::vector<std::string> get_skins_for_weapon(RivalsWeapon weapon) {
    auto skins = get_universal_skin_names();
    switch (weapon) {
        case RivalsWeapon::CROSSBOW:
            skins.push_back("Arch Crossbow");
            skins.push_back("Pixel Crossbow");
            skins.push_back("Frostbite Crossbow");
            break;
        case RivalsWeapon::KATANA:
            skins.push_back("Arch Katana");
            skins.push_back("Crystal Katana");
            skins.push_back("Pixel Katana");
            break;
        case RivalsWeapon::MOLOTOV:
            skins.push_back("Arch Molotov");
            break;
        case RivalsWeapon::UZI:
            skins.push_back("Arch Uzi");
            skins.push_back("Demon Uzi");
            skins.push_back("Electro Uzi");
            break;
        case RivalsWeapon::SHOTGUN:
            skins.push_back("Balloon Shotgun");
            skins.push_back("Hyper Shotgun");
            skins.push_back("Wrapped Shotgun");
            break;
        case RivalsWeapon::BOW:
            skins.push_back("Balloon Bow");
            skins.push_back("Frostbite Bow");
            break;
        case RivalsWeapon::SHORTY:
            skins.push_back("Balloon Shorty");
            skins.push_back("Demon Shorty");
            skins.push_back("Wrapped Shorty");
            break;
        case RivalsWeapon::REVOLVER:
            skins.push_back("Boneclaw Revolver");
            break;
        case RivalsWeapon::SPRAY:
            skins.push_back("Boneclaw Spray");
            break;
        case RivalsWeapon::DAGGERS:
            skins.push_back("Crystal Daggers");
            break;
        case RivalsWeapon::SCYTHE:
            skins.push_back("Crystal Scythe");
            break;
        case RivalsWeapon::DISTORTION:
            skins.push_back("Cyber Distortion");
            skins.push_back("Electropunk Distortion");
            skins.push_back("Plasma Distortion");
            break;
        case RivalsWeapon::WARPSTONE:
            skins.push_back("Cyber Warpstone");
            skins.push_back("Electropunk Warpstone");
            break;
        case RivalsWeapon::WARPER:
            skins.push_back("Electropunk Warper");
            skins.push_back("Frost Warper");
            break;
        case RivalsWeapon::ENERGY_RIFLE:
            skins.push_back("Electro Rifle");
            skins.push_back("Boneclaw Rifle");
            skins.push_back("Void Rifle");
            skins.push_back("Gingerbread Augmented Rifle");
            break;
        case RivalsWeapon::FISTS:
            skins.push_back("Festive Fists");
            break;
        case RivalsWeapon::HANDGUN:
            skins.push_back("Gingerbread Handgun");
            skins.push_back("Pixel Handgun");
            break;
        case RivalsWeapon::SNIPER:
            skins.push_back("Gingerbread Sniper");
            skins.push_back("Hyper Sniper");
            skins.push_back("Pixel Sniper");
            break;
        case RivalsWeapon::GUNBLADE:
            skins.push_back("Hyper Gunblade");
            break;
        case RivalsWeapon::FLAMETHROWER:
            skins.push_back("Pixel Flamethrower");
            skins.push_back("Rainbowthrower");
            break;
        case RivalsWeapon::FLASHBANG:
            skins.push_back("Pixel Flashbang");
            break;
        case RivalsWeapon::MINIGUN:
            skins.push_back("Pixel Minigun");
            skins.push_back("Wrapped Minigun");
            break;
        case RivalsWeapon::WILDCAT:
            skins.push_back("Plasma Wildcat");
            skins.push_back("Shadow Wildcat");
            break;
        case RivalsWeapon::WAR_HORN:
            skins.push_back("Boneclaw Horn");
            break;
        case RivalsWeapon::BURST_RIFLE:
            skins.push_back("Pixel Burst");
            break;
        case RivalsWeapon::MAUL:
            skins.push_back("Ice Maul");
            break;
        case RivalsWeapon::PERMAFROST:
            skins.push_back("Ice Permafrost");
            break;
        case RivalsWeapon::FLARE_GUN:
            skins.push_back("Wrapped Flare Gun");
            break;
        case RivalsWeapon::FREEZE_RAY:
            skins.push_back("Wrapped Freeze Ray");
            break;
        case RivalsWeapon::BATTLE_AXE:
            skins.push_back("Balloon Axe");
            break;
        case RivalsWeapon::GRENADE_LAUNCHER:
            skins.push_back("Balloon Launcher");
            break;
        case RivalsWeapon::ENERGY_PISTOL:
            skins.push_back("Void Pistols");
            break;
        case RivalsWeapon::CHAINSAW:
            skins.push_back("Festive Buzzsaw");
            break;
        default:
            break;
    }
    return skins;
}

// ─── internal state ──────────────────────────────────────────────────────────

static features::skinchanger::ProbeCache s_cache;
static std::unordered_map<std::string, SkinRecord> s_original_cache;
static std::chrono::steady_clock::time_point s_last_tick;
static char s_status[128] = "idle";

features::skinchanger::ProbeCache& features::skinchanger::get_cache() { return s_cache; }
const char* features::skinchanger::last_status() { return s_status; }

// ─── helpers ─────────────────────────────────────────────────────────────────

static SkinRecord probe_tool_instance(rbx::instance_t tool, const std::string& skin_name,
                                       const std::string& weapon_name) {
    SkinRecord record;
    record.skin_name   = skin_name;
    record.weapon_name = weapon_name;

    auto children = tool.get_children();
    for (auto& child : children) {
        if (!child.address) continue;
        try {
            std::string cls  = child.get_class_name();
            std::string name = child.get_name();

            SkinRegion region;
            region.part_name  = name;
            region.class_name = cls;

            if (cls == "MeshPart") {
                region.mesh_offset    = static_cast<uint32_t>(Offsets::MeshPart::MeshId);
                region.texture_offset = static_cast<uint32_t>(Offsets::MeshPart::Texture);
                region.mesh_id    = memory->read_string(child.address + Offsets::MeshPart::MeshId);
                region.texture_id = memory->read_string(child.address + Offsets::MeshPart::Texture);
                record.regions.push_back(region);

                // check SurfaceAppearance child
                rbx::instance_t surf = child.find_first_child_by_class("SurfaceAppearance");
                if (surf.address) {
                    SkinRegion sa;
                    sa.part_name     = name + ".SurfaceAppearance";
                    sa.class_name    = "SurfaceAppearance";
                    sa.mesh_offset   = static_cast<uint32_t>(Offsets::SurfaceAppearance::ColorMap);
                    sa.texture_offset = static_cast<uint32_t>(Offsets::SurfaceAppearance::NormalMap);
                    sa.mesh_id       = memory->read_string(surf.address + Offsets::SurfaceAppearance::ColorMap);
                    sa.texture_id    = memory->read_string(surf.address + Offsets::SurfaceAppearance::NormalMap);
                    record.regions.push_back(sa);
                }
            }
            else if (cls == "Part" || cls == "BasePart") {
                rbx::instance_t smesh = child.find_first_child_by_class("SpecialMesh");
                if (smesh.address) {
                    region.class_name    = "SpecialMesh";
                    region.mesh_offset   = static_cast<uint32_t>(Offsets::SpecialMesh::MeshId);
                    region.texture_offset = 0;
                    region.mesh_id       = memory->read_string(smesh.address + Offsets::SpecialMesh::MeshId);
                    record.regions.push_back(region);
                }
            }

            // one level of nesting for parts inside Handle etc.
            auto grandchildren = child.get_children();
            for (auto& gc : grandchildren) {
                if (!gc.address) continue;
                std::string gc_cls  = gc.get_class_name();
                std::string gc_name = gc.get_name();
                if (gc_cls == "MeshPart") {
                    SkinRegion gr;
                    gr.part_name      = name + "." + gc_name;
                    gr.class_name     = "MeshPart";
                    gr.mesh_offset    = static_cast<uint32_t>(Offsets::MeshPart::MeshId);
                    gr.texture_offset = static_cast<uint32_t>(Offsets::MeshPart::Texture);
                    gr.mesh_id    = memory->read_string(gc.address + Offsets::MeshPart::MeshId);
                    gr.texture_id = memory->read_string(gc.address + Offsets::MeshPart::Texture);
                    record.regions.push_back(gr);
                }
                else if (gc_cls == "SpecialMesh") {
                    SkinRegion gr;
                    gr.part_name      = name + "." + gc_name;
                    gr.class_name     = "SpecialMesh";
                    gr.mesh_offset    = static_cast<uint32_t>(Offsets::SpecialMesh::MeshId);
                    gr.texture_offset = 0;
                    gr.mesh_id        = memory->read_string(gc.address + Offsets::SpecialMesh::MeshId);
                    record.regions.push_back(gr);
                }
            }
        }
        catch (...) {}
    }

    record.complete = !record.regions.empty();
    return record;
}

static void write_region(rbx::instance_t part, const SkinRegion& region) {
    if (!region.mesh_id.empty() && region.mesh_offset > 0)
        memory->write_string(part.address + region.mesh_offset, region.mesh_id);
    if (!region.texture_id.empty() && region.texture_offset > 0)
        memory->write_string(part.address + region.texture_offset, region.texture_id);
}

static void apply_record(rbx::instance_t tool, const SkinRecord& record) {
    auto children = tool.get_children();

    for (const auto& region : record.regions) {
        for (auto& child : children) {
            if (!child.address) continue;
            try {
                std::string name = child.get_name();
                std::string cls  = child.get_class_name();

                if (name == region.part_name && cls == region.class_name) {
                    write_region(child, region);
                    break;
                }

                // nested match "Parent.Child"
                auto dot = region.part_name.find('.');
                if (dot != std::string::npos) {
                    std::string parent_name = region.part_name.substr(0, dot);
                    std::string child_name  = region.part_name.substr(dot + 1);

                    if (name == parent_name) {
                        if (child_name == "SurfaceAppearance") {
                            rbx::instance_t sa = child.find_first_child_by_class("SurfaceAppearance");
                            if (sa.address) write_region(sa, region);
                        } else {
                            rbx::instance_t nested = child.find_first_child(child_name);
                            if (nested.address) write_region(nested, region);
                        }
                        break;
                    }
                }
            }
            catch (...) {}
        }
    }
}

static std::vector<std::pair<rbx::instance_t, RivalsWeapon>> find_all_tools() {
    std::vector<std::pair<rbx::instance_t, RivalsWeapon>> result;

    auto scan = [&](rbx::instance_t container) {
        if (!container.address) return;
        auto children = container.get_children();
        for (auto& child : children) {
            if (!child.address) continue;
            try {
                std::string cls = child.get_class_name();
                if (cls == "Tool") {
                    std::string name = child.get_name();
                    RivalsWeapon w = weapon_from_tool_name(name);
                    result.push_back({ child, w });
                }
            }
            catch (...) {}
        }
    };

    // backpack (unequipped)
    rbx::instance_t backpack = game::local_player.find_first_child("Backpack");
    scan(backpack);

    // character (equipped)
    rbx::model_instance_t character = rbx::player_t{ game::local_player.address }.get_model_instance();
    scan(rbx::instance_t{ character.address });

    return result;
}

// ─── probe ───────────────────────────────────────────────────────────────────

SkinRecord features::skinchanger::probe_held_tool(const std::string& skin_name) {
    if (!game::local_player.address) {
        snprintf(s_status, sizeof(s_status), "no local player");
        return {};
    }

    rbx::model_instance_t character = rbx::player_t{ game::local_player.address }.get_model_instance();
    if (!character.address) {
        snprintf(s_status, sizeof(s_status), "no character");
        return {};
    }

    auto children = rbx::instance_t{ character.address }.get_children();
    for (auto& child : children) {
        if (!child.address) continue;
        try {
            std::string cls = child.get_class_name();
            if (cls == "Tool") {
                std::string tool_name = child.get_name();
                RivalsWeapon wep = weapon_from_tool_name(tool_name);
                std::string wep_name = (wep != RivalsWeapon::COUNT)
                    ? weapon_display_names[static_cast<int>(wep)]
                    : tool_name;

                auto record = probe_tool_instance(child, skin_name, wep_name);
                if (record.complete) {
                    std::lock_guard lock(s_cache.mtx);
                    s_cache.records[wep_name][skin_name] = record;
                    snprintf(s_status, sizeof(s_status), "probed %s: %zu regions",
                             wep_name.c_str(), record.regions.size());
                }
                else {
                    snprintf(s_status, sizeof(s_status), "probe empty on %s", wep_name.c_str());
                }
                return record;
            }
        }
        catch (...) {}
    }

    snprintf(s_status, sizeof(s_status), "no tool equipped");
    return {};
}

// ─── restore ─────────────────────────────────────────────────────────────────

void features::skinchanger::restore_all() {
    if (!game::local_player.address) return;
    auto tools = find_all_tools();
    for (auto& [tool, wep] : tools) {
        std::string name = tool.get_name();
        auto it = s_original_cache.find(name);
        if (it != s_original_cache.end())
            apply_record(tool, it->second);
    }
    snprintf(s_status, sizeof(s_status), "restored all");
}

// ─── tick ────────────────────────────────────────────────────────────────────

void features::skinchanger::tick() {
    if (!settings::skinchanger::enabled) return;
    if (!game::local_player.address) return;

    auto now = std::chrono::steady_clock::now();
    float dt = std::chrono::duration<float>(now - s_last_tick).count();
    if (dt < settings::skinchanger::reapply_interval) return;
    s_last_tick = now;

    // probe keybind
    if (settings::skinchanger::probe_keybind != 0) {
        if (GetAsyncKeyState(settings::skinchanger::probe_keybind) & 1) {
            probe_held_tool("probed_skin");
        }
    }

    auto tools = find_all_tools();
    for (auto& [tool, weapon] : tools) {
        if (weapon == RivalsWeapon::COUNT) continue;

        int wep_idx = static_cast<int>(weapon);
        int skin_idx = settings::skinchanger::skin_selection[wep_idx];
        if (skin_idx == 0) continue; // stock, no swap

        std::string weapon_name = weapon_display_names[wep_idx];
        auto skin_list = get_skins_for_weapon(weapon);
        if (skin_idx < 0 || skin_idx >= static_cast<int>(skin_list.size())) continue;
        std::string skin_name = skin_list[skin_idx];

        // backup original
        std::string tool_name = tool.get_name();
        if (s_original_cache.find(tool_name) == s_original_cache.end()) {
            auto backup = probe_tool_instance(tool, "##original", weapon_name);
            if (backup.complete) s_original_cache[tool_name] = backup;
        }

        // look for cached record
        {
            std::lock_guard lock(s_cache.mtx);
            auto it_wep = s_cache.records.find(weapon_name);
            if (it_wep != s_cache.records.end()) {
                auto it_skin = it_wep->second.find(skin_name);
                if (it_skin != it_wep->second.end() && it_skin->second.complete) {
                    apply_record(tool, it_skin->second);
                    continue;
                }
            }
        }

        // no probe data — need to probe first (equip the skin in-game, hit probe key)
    }
}
