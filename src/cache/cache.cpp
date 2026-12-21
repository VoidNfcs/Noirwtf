#include "cache.h"
#include <thread>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cfloat>
#include <cstring>
#include <fstream>
#include <functional>
#include <sstream>
#include <unordered_set>
#include <game/game.h>
#include <memory/memory.h>
#include <Offsets/Offsets.hpp>
#include <gamesupport/gamesupport.h>
#include <runtime_paths.hpp>
#include <settings.h>

// Roblox BrickColor ID -> RGB (0-1 float). Covers the most common team colors.
static bool brickcolor_to_rgb(int id, float out[3])
{
	switch (id)
	{
	case 1:   out[0] = 0.949f; out[1] = 0.953f; out[2] = 0.953f; return true; // White
	case 5:   out[0] = 0.843f; out[1] = 0.773f; out[2] = 0.604f; return true; // Brick yellow
	case 9:   out[0] = 0.910f; out[1] = 0.725f; out[2] = 0.545f; return true; // Light orange
	case 11:  out[0] = 0.498f; out[1] = 0.557f; out[2] = 0.392f; return true; // Pastel blue-green
	case 18:  out[0] = 0.800f; out[1] = 0.557f; out[2] = 0.412f; return true; // Nougat
	case 21:  out[0] = 0.769f; out[1] = 0.157f; out[2] = 0.110f; return true; // Bright red
	case 23:  out[0] = 0.051f; out[1] = 0.412f; out[2] = 0.675f; return true; // Bright blue
	case 24:  out[0] = 0.961f; out[1] = 0.804f; out[2] = 0.188f; return true; // Bright yellow
	case 26:  out[0] = 0.106f; out[1] = 0.165f; out[2] = 0.208f; return true; // Black
	case 28:  out[0] = 0.157f; out[1] = 0.498f; out[2] = 0.278f; return true; // Dark green
	case 29:  out[0] = 0.631f; out[1] = 0.769f; out[2] = 0.549f; return true; // Medium green
	case 37:  out[0] = 0.294f; out[1] = 0.592f; out[2] = 0.294f; return true; // Bright green
	case 38:  out[0] = 0.627f; out[1] = 0.373f; out[2] = 0.208f; return true; // Dark orange
	case 45:  out[0] = 0.678f; out[1] = 0.737f; out[2] = 0.835f; return true; // Light blue
	case 100: out[0] = 0.933f; out[1] = 0.573f; out[2] = 0.573f; return true; // Light red
	case 101: out[0] = 0.859f; out[1] = 0.561f; out[2] = 0.608f; return true; // Medium red
	case 102: out[0] = 0.420f; out[1] = 0.518f; out[2] = 0.710f; return true; // Medium blue
	case 104: out[0] = 0.420f; out[1] = 0.294f; out[2] = 0.502f; return true; // Bright violet
	case 105: out[0] = 0.886f; out[1] = 0.608f; out[2] = 0.251f; return true; // Bright orange
	case 106: out[0] = 0.851f; out[1] = 0.522f; out[2] = 0.255f; return true; // Bright orange (alt)
	case 107: out[0] = 0.008f; out[1] = 0.522f; out[2] = 0.522f; return true; // Bright bluish green
	case 119: out[0] = 0.643f; out[1] = 0.741f; out[2] = 0.278f; return true; // Br. yellowish green
	case 125: out[0] = 0.914f; out[1] = 0.722f; out[2] = 0.573f; return true; // Light orange
	case 135: out[0] = 0.455f; out[1] = 0.525f; out[2] = 0.616f; return true; // Sand blue
	case 141: out[0] = 0.106f; out[1] = 0.220f; out[2] = 0.055f; return true; // Earth green
	case 151: out[0] = 0.467f; out[1] = 0.553f; out[2] = 0.522f; return true; // Sand green
	case 153: out[0] = 0.659f; out[1] = 0.467f; out[2] = 0.322f; return true; // Sand red
	case 192: out[0] = 0.412f; out[1] = 0.251f; out[2] = 0.157f; return true; // Reddish brown
	case 194: out[0] = 0.631f; out[1] = 0.647f; out[2] = 0.635f; return true; // Medium stone grey
	case 199: out[0] = 0.388f; out[1] = 0.373f; out[2] = 0.384f; return true; // Dark stone grey
	case 208: out[0] = 0.898f; out[1] = 0.863f; out[2] = 0.737f; return true; // Light stone grey
	case 226: out[0] = 0.992f; out[1] = 0.918f; out[2] = 0.553f; return true; // Cool yellow
	case 1001: out[0] = 0.992f; out[1] = 0.992f; out[2] = 0.992f; return true; // Institutional white
	case 1002: out[0] = 0.016f; out[1] = 0.016f; out[2] = 0.016f; return true; // Really black
	case 1003: out[0] = 1.000f; out[1] = 0.000f; out[2] = 0.000f; return true; // Really red
	case 1004: out[0] = 1.000f; out[1] = 0.690f; out[2] = 0.000f; return true; // Deep orange
	case 1005: out[0] = 0.000f; out[1] = 0.400f; out[2] = 0.800f; return true; // Really blue
	case 1006: out[0] = 0.710f; out[1] = 0.000f; out[2] = 0.000f; return true; // Alder
	case 1007: out[0] = 0.639f; out[1] = 0.294f; out[2] = 0.000f; return true; // Dusty Rose
	case 1008: out[0] = 0.690f; out[1] = 0.580f; out[2] = 0.337f; return true; // Olive
	case 1009: out[0] = 1.000f; out[1] = 1.000f; out[2] = 0.000f; return true; // New Yeller
	case 1010: out[0] = 0.000f; out[1] = 0.000f; out[2] = 1.000f; return true; // Really blue
	case 1011: out[0] = 0.004f; out[1] = 0.004f; out[2] = 0.004f; return true; // Really black (alt)
	case 1012: out[0] = 0.067f; out[1] = 0.067f; out[2] = 1.000f; return true; // Deep blue
	case 1013: out[0] = 0.016f; out[1] = 0.686f; out[2] = 0.925f; return true; // Toothpaste
	case 1014: out[0] = 0.671f; out[1] = 1.000f; out[2] = 0.000f; return true; // Lime green
	case 1015: out[0] = 0.863f; out[1] = 0.086f; out[2] = 0.235f; return true; // Crimson
	case 1016: out[0] = 1.000f; out[1] = 0.400f; out[2] = 0.800f; return true; // Hot pink
	case 1017: out[0] = 1.000f; out[1] = 0.690f; out[2] = 0.000f; return true; // Deep orange (alt)
	case 1018: out[0] = 0.184f; out[1] = 0.820f; out[2] = 0.580f; return true; // Teal
	case 1019: out[0] = 0.000f; out[1] = 1.000f; out[2] = 1.000f; return true; // Cyan
	case 1020: out[0] = 0.518f; out[1] = 0.000f; out[2] = 0.678f; return true; // Royal purple
	case 1021: out[0] = 0.678f; out[1] = 0.000f; out[2] = 1.000f; return true; // Neon orange (actually purple)
	case 1022: out[0] = 0.459f; out[1] = 0.000f; out[2] = 0.459f; return true; // Magenta
	case 1023: out[0] = 0.686f; out[1] = 0.867f; out[2] = 1.000f; return true; // Baby blue
	case 1024: out[0] = 1.000f; out[1] = 0.698f; out[2] = 0.000f; return true; // Carnation pink (actually orange)
	case 1025: out[0] = 1.000f; out[1] = 0.600f; out[2] = 0.000f; return true; // Gold
	case 1026: out[0] = 0.702f; out[1] = 0.533f; out[2] = 1.000f; return true; // Lavender
	case 1027: out[0] = 0.286f; out[1] = 0.592f; out[2] = 0.812f; return true; // Pastel blue
	case 1028: out[0] = 0.671f; out[1] = 0.953f; out[2] = 0.400f; return true; // Pastel green
	case 1029: out[0] = 1.000f; out[1] = 1.000f; out[2] = 0.596f; return true; // Pastel yellow
	case 1030: out[0] = 1.000f; out[1] = 0.596f; out[2] = 0.863f; return true; // Pink
	case 1031: out[0] = 0.749f; out[1] = 0.000f; out[2] = 0.000f; return true; // Maroon
	case 1032: out[0] = 0.471f; out[1] = 0.235f; out[2] = 0.000f; return true; // Brown
	default:  return false;
	}
}

namespace
{
	bool iequals_ascii(const std::string& a, const char* b)
	{
		size_t i = 0;
		for (; i < a.size() && b[i] != '\0'; ++i)
		{
			if (std::tolower(static_cast<unsigned char>(a[i])) !=
				std::tolower(static_cast<unsigned char>(b[i])))
				return false;
		}
		return i == a.size() && b[i] == '\0';
	}

	// Read the game's K.O BoolValue from a character's BodyEffects container.
	bool body_effects_ko_active(const rbx::instance_t& body_effects)
	{
		if (!body_effects.address)
			return false;
		try
		{
			rbx::instance_t ko = body_effects.find_first_child("K.O");
			if (!ko.address)
				return false;
			if (ko.get_class_name() != "BoolValue")
				return false;
			return memory->read<bool>(ko.address + Offsets::Misc::Value);
		}
		catch (...)
		{
			return false;
		}
	}

	bool is_npc_container_name(const std::string& name)
	{
		std::string lower;
		lower.reserve(name.size());
		for (unsigned char c : name)
			lower.push_back(static_cast<char>(std::tolower(c)));

		static const char* const keywords[] = {
			"bot", "npc", "rig", "enemy", "enemies", "mob", "dummy", "dummies",
			"unit", "char", "entity", "entities", "zombie", "soldier", "guard",
			"monster", "creature", "fighter", "combatant"
		};
		for (const char* keyword : keywords)
		{
			if (lower.find(keyword) != std::string::npos)
				return true;
		}
		return false;
	}

	// Containers that hold character models for reasons unrelated to teams
	// (generic character buckets, PVS culling, death/ragdoll pools, ...).
	bool is_generic_character_container_name(const std::string& name)
	{
		std::string lower;
		lower.reserve(name.size());
		for (unsigned char c : name)
			lower.push_back(static_cast<char>(std::tolower(c)));

		static const char* const keywords[] = {
			"character", "player", "pvs", "cull", "dead", "ragdoll", "spectator", "loading"
		};
		for (const char* keyword : keywords)
		{
			if (lower.find(keyword) != std::string::npos)
				return true;
		}
		return false;
	}

	// Returns true when parent_addr looks like a team folder under Workspace
	// (e.g. Workspace.Red / Workspace.Blue) rather than a generic container such
	// as Workspace.Characters or ReplicatedStorage._PVS_CulledCharacters.
	bool is_workspace_team_folder(std::uint64_t parent_addr, std::uint64_t workspace_addr, std::uint64_t players_addr)
	{
		if (parent_addr == 0 || parent_addr == 0xFFFFFFFFFFFFFFFFULL)
			return false;
		if (workspace_addr == 0 || parent_addr == workspace_addr || parent_addr == players_addr)
			return false;

		try
		{
			rbx::instance_t parent{ parent_addr };
			if (is_generic_character_container_name(parent.get_name()))
				return false;

			std::uint64_t current = parent_addr;
			for (int depth = 0; depth < 8; ++depth)
			{
				std::uint64_t up = memory->read<std::uint64_t>(current + Offsets::Instance::Parent);
				if (up == workspace_addr)
					return true;
				if (up == 0 || up == 0xFFFFFFFFFFFFFFFFULL || up == current)
					return false;
				current = up;
			}
		}
		catch (...) {}

		return false;
	}

	// UGC/CS-like rigs may have R15 body parts without a Humanoid child.
	// Infer the rig layout from the parts we actually captured.
	std::uint8_t infer_rig_type_from_parts(const std::unordered_map<std::string, rbx::part_t>& parts)
	{
		if (parts.find("UpperTorso") != parts.end() &&
			parts.find("LowerTorso") != parts.end())
			return 1;
		return 0;
	}

	// ------------------------------------------------------------------
	// Roblox instance attributes (ComponentMap component id 9)
	// ------------------------------------------------------------------
	constexpr std::uint32_t kAttributeComponentId = 9;

	std::uint64_t team_name_to_id(const std::string& name)
	{
		if (iequals_ascii(name, "Terrorists"))
			return 1;
		if (iequals_ascii(name, "Counter-Terrorists") || iequals_ascii(name, "CounterTerrorists"))
			return 2;

		std::uint64_t hash = 1469598103934665603ULL;
		for (unsigned char c : name)
		{
			hash ^= static_cast<std::uint64_t>(c);
			hash *= 1099511628211ULL;
		}
		// Keep generic hashes clear of zero and the small well-known team IDs.
		return hash | 0x8000000000000000ULL;
	}

	std::uint64_t read_u64_le(const std::uint8_t* p, std::size_t offset = 0)
	{
		std::uint64_t v = 0;
		std::memcpy(&v, p + offset, sizeof(v));
		return v;
	}

	std::string read_c_string(std::uint64_t address, std::size_t max_len = 32)
	{
		if (!address)
			return {};
		char buffer[33]{};
		memory->read_buffer(address, buffer, max_len);
		buffer[max_len] = '\0';
		return std::string(buffer);
	}

	enum attribute_slot_id : int
	{
		kAttrTeam = 0,
		kAttrHealth,
		kAttrMaxHealth,
		kAttrDead,
		kAttrSpectating,
		kAttrCharacterType,
		kAttrSlotCount
	};

	struct entity_attribute_data_t
	{
		bool has_team{ false };
		std::string team;
		bool has_health{ false };
		double health{ 0.0 };
		bool has_max_health{ false };
		double max_health{ 0.0 };
		bool has_dead{ false };
		bool dead{ false };
		bool has_spectating{ false };
		bool spectating{ false };
		bool has_character_type{ false };
		std::string character_type;
	};

	struct attribute_slot_t
	{
		int index{ -1 };
		std::uint64_t name_ptr{ 0 };
		std::uint64_t type_ptr{ 0 };
		std::uint8_t kind{ 0 }; // 1=string, 2=double, 3=float, 4=bool
	};

	struct attribute_layout_t
	{
		std::uint64_t container{ 0 };
		std::uint64_t entries_ptr{ 0 };
		std::uint32_t mode{ 0xFFFFFFFFu };
		std::uint32_t count{ 0 };
		attribute_slot_t slots[kAttrSlotCount]{};
	};

	std::unordered_map<std::uint64_t, attribute_layout_t> g_attribute_layouts;
	std::uint64_t g_attribute_cache_datamodel = 0;

	std::uint64_t find_attribute_container(std::uint64_t instance_addr)
	{
		if (!instance_addr)
			return 0;
		const std::uint64_t component_map = memory->read<std::uint64_t>(instance_addr + Offsets::Instance::ComponentMap);
		if (component_map <= 0x10000)
			return 0;
		const std::uint64_t start = memory->read<std::uint64_t>(component_map + Offsets::ComponentMap::SmallStart);
		const std::uint64_t end = memory->read<std::uint64_t>(component_map + Offsets::ComponentMap::SmallEnd);
		const std::uint64_t stride = Offsets::ComponentMap::EntryStride;
		if (!start || end <= start || !stride || ((end - start) % stride) != 0)
			return 0;
		const std::size_t count = static_cast<std::size_t>((end - start) / stride);
		if (count == 0 || count > 512)
			return 0;
		std::vector<std::uint8_t> buffer(count * static_cast<std::size_t>(stride));
		memory->read_buffer(start, buffer.data(), buffer.size());
		for (std::size_t i = 0; i < count; ++i)
		{
			const std::uint8_t* entry = buffer.data() + i * static_cast<std::size_t>(stride);
			const std::uint64_t component = read_u64_le(entry, 0);
			const std::uint32_t id = static_cast<std::uint32_t>(
				read_u64_le(entry, Offsets::ComponentMap::EntryId) & 0xFFFFu);
			if (id == kAttributeComponentId && component > 0x10000)
				return component;
		}
		return 0;
	}

	void read_entity_attributes(std::uint64_t instance_addr, entity_attribute_data_t& out)
	{
		out = entity_attribute_data_t{};
		if (!instance_addr)
			return;

		const std::uint64_t datamodel = game::datamodel.address;
		if (datamodel != g_attribute_cache_datamodel)
		{
			g_attribute_cache_datamodel = datamodel;
			g_attribute_layouts.clear();
		}

		const std::uint64_t container = find_attribute_container(instance_addr);
		if (!container)
			return;

		if (g_attribute_layouts.size() > 4096 && g_attribute_layouts.find(instance_addr) == g_attribute_layouts.end())
			g_attribute_layouts.clear();

		auto& layout = g_attribute_layouts[instance_addr];
		if (layout.container != container)
		{
			layout = attribute_layout_t{};
			layout.container = container;
		}

		const std::uint32_t mode = memory->read<std::uint32_t>(container + Offsets::AttributeContainer::Mode);
		std::uint64_t entries = 0;
		std::uint32_t count = 0;
		if (mode == 0)
		{
			entries = memory->read<std::uint64_t>(container + Offsets::AttributeContainer::FlatEntries);
			count = memory->read<std::uint32_t>(container + Offsets::AttributeContainer::FlatCount);
		}
		else if (mode == 1)
		{
			// Map-mode containers store the entry count at +0x8 and the flat
			// entry array pointer at MapEntries (verified on live BloxStrike).
			entries = memory->read<std::uint64_t>(container + Offsets::AttributeContainer::MapEntries);
			count = memory->read<std::uint32_t>(container + 0x8);
		}
		else
		{
			return;
		}

		const std::size_t entry_size = Offsets::Attribute::Size;
		if (!entry_size || entry_size > 256 || entries <= 0x10000 || count == 0 || count > 512)
			return;

		std::vector<std::uint8_t> buffer(static_cast<std::size_t>(count) * entry_size);
		memory->read_buffer(entries, buffer.data(), buffer.size());

		auto rescan = [&]()
		{
			for (auto& slot : layout.slots)
				slot = attribute_slot_t{};
			for (std::uint32_t i = 0; i < count; ++i)
			{
				const std::uint8_t* entry = buffer.data() + static_cast<std::size_t>(i) * entry_size;
				const std::uint64_t name_ptr = read_u64_le(entry, Offsets::AttributeEntry::Name);
				const std::uint64_t type_ptr = read_u64_le(entry, Offsets::AttributeEntry::Type);
				if (name_ptr <= 0x10000 || type_ptr <= 0x10000)
					continue;
				const std::string attribute_name = memory->read_string(name_ptr);
				if (attribute_name.empty() || attribute_name == "Unknown")
					continue;
				int slot_id = -1;
				if (attribute_name == "Team") slot_id = kAttrTeam;
				else if (attribute_name == "Health") slot_id = kAttrHealth;
				else if (attribute_name == "MaxHealth") slot_id = kAttrMaxHealth;
				else if (attribute_name == "Dead") slot_id = kAttrDead;
				else if (attribute_name == "IsSpectating") slot_id = kAttrSpectating;
				else if (attribute_name == "CharacterType") slot_id = kAttrCharacterType;
				if (slot_id < 0)
					continue;
				const std::uint64_t type_name_ptr = memory->read<std::uint64_t>(type_ptr + 0x8);
				const std::string type_name = read_c_string(type_name_ptr);
				std::uint8_t kind = 0;
				if (type_name == "string") kind = 1;
				else if (type_name == "double") kind = 2;
				else if (type_name == "float") kind = 3;
				else if (type_name == "bool") kind = 4;
				if (!kind)
					continue;
				attribute_slot_t& slot = layout.slots[slot_id];
				slot.index = static_cast<int>(i);
				slot.name_ptr = name_ptr;
				slot.type_ptr = type_ptr;
				slot.kind = kind;
			}
			layout.mode = mode;
			layout.count = count;
			layout.entries_ptr = entries;
		};

		const bool layout_changed = layout.mode != mode || layout.count != count || layout.entries_ptr != entries;
		if (layout_changed)
		{
			rescan();
		}
		else
		{
			bool stale = false;
			for (int i = 0; i < kAttrSlotCount; ++i)
			{
				const attribute_slot_t& slot = layout.slots[i];
				if (slot.index < 0)
				{
					// A required slot may have been absent when the layout was
					// cached (e.g. Team during round transitions). If it gets
					// re-added while another attribute is removed, count/entries
					// can stay identical, so detect the missing slot explicitly.
					if (i == kAttrTeam || i == kAttrHealth ||
						i == kAttrMaxHealth || i == kAttrDead)
					{
						stale = true;
						break;
					}
					continue;
				}
				if (static_cast<std::uint32_t>(slot.index) >= count)
				{
					stale = true;
					break;
				}
				const std::uint8_t* entry = buffer.data() + static_cast<std::size_t>(slot.index) * entry_size;
				if (read_u64_le(entry, Offsets::AttributeEntry::Name) != slot.name_ptr ||
					read_u64_le(entry, Offsets::AttributeEntry::Type) != slot.type_ptr)
				{
					stale = true;
					break;
				}
			}
			if (stale)
				rescan();
		}

		auto slot_value_addr = [&](int slot_id) -> std::uint64_t
		{
			const attribute_slot_t& slot = layout.slots[slot_id];
			if (slot.index < 0)
				return 0;
			return entries + static_cast<std::uint64_t>(slot.index) * entry_size + Offsets::AttributeEntry::ValueStorage;
		};

		auto read_string_slot = [&](int slot_id, std::string& value) -> bool
		{
			const attribute_slot_t& slot = layout.slots[slot_id];
			const std::uint64_t addr = slot_value_addr(slot_id);
			if (slot.kind != 1 || !addr)
				return false;
			std::string s = memory->read_string(addr);
			if (s.empty() || s == "Unknown")
				return false;
			value = std::move(s);
			return true;
		};

		auto read_number_slot = [&](int slot_id, double& value) -> bool
		{
			const attribute_slot_t& slot = layout.slots[slot_id];
			const std::uint64_t addr = slot_value_addr(slot_id);
			if (!addr)
				return false;
			double v = 0.0;
			if (slot.kind == 2)
				v = memory->read<double>(addr);
			else if (slot.kind == 3)
				v = static_cast<double>(memory->read<float>(addr));
			else
				return false;
			if (!std::isfinite(v) || v < 0.0 || v > 10000000.0)
				return false;
			value = v;
			return true;
		};

		auto read_bool_slot = [&](int slot_id, bool& value) -> bool
		{
			const attribute_slot_t& slot = layout.slots[slot_id];
			const std::uint64_t addr = slot_value_addr(slot_id);
			if (slot.kind != 4 || !addr)
				return false;
			value = memory->read<std::uint8_t>(addr) != 0;
			return true;
		};

		out.has_team = read_string_slot(kAttrTeam, out.team);
		out.has_health = read_number_slot(kAttrHealth, out.health);
		out.has_max_health = read_number_slot(kAttrMaxHealth, out.max_health);
		out.has_dead = read_bool_slot(kAttrDead, out.dead);
		out.has_spectating = read_bool_slot(kAttrSpectating, out.spectating);
		out.has_character_type = read_string_slot(kAttrCharacterType, out.character_type);
	}

	void try_add_workspace_npc(
		const rbx::instance_t& model,
		const std::unordered_set<std::uint64_t>& player_models,
		const std::unordered_set<std::string>& player_names,
		std::unordered_set<std::uint64_t>& seen,
		std::vector<cache::entity_t>& out)
	{
		if (!model.address || player_models.count(model.address) || seen.count(model.address))
			return;

		try
		{
			if (model.get_class_name() != "Model")
				return;

			entity_attribute_data_t attributes;
			read_entity_attributes(model.address, attributes);
			const bool has_character_attributes =
				attributes.has_character_type || attributes.has_team || attributes.has_health || attributes.has_dead;

			rbx::instance_t humanoid{};
			rbx::instance_t body_effects{};
			std::unordered_map<std::string, rbx::part_t> parts;
			std::string tool_name;
			bool has_friend_marker = false;

			std::vector<rbx::instance_t> children = model.get_children();
			for (rbx::instance_t& child : children)
			{
				const std::string child_class = child.get_class_name();
				if (child_class == "Humanoid")
				{
					humanoid = child;
				}
				else if (child_class.find("Part") != std::string::npos)
				{
					std::string child_name = child.get_name();
					if (!child_name.empty())
						parts[child_name] = rbx::part_t(child.address);
				}
				else if (child_class == "Tool")
				{
					tool_name = child.get_name();
				}
				else if (child_class == "BillboardGui")
				{
					// Voxel Wars (and similar team games) attach a BillboardGui named
					// FriendMarker directly to bot rigs on the local player's team.
					try
					{
						if (iequals_ascii(child.get_name(), "FriendMarker"))
							has_friend_marker = true;
					}
					catch (...) {}
				}
				else if (child.get_name() == "BodyEffects")
				{
					body_effects = child;
				}
			}

			if (parts.empty())
				return;
			// UGC/CS-like rigs (e.g. BloxStrike) have no Humanoid child. Accept
			// them when the game exposes character attributes (Team/Health/Dead).
			if (humanoid.address == 0 && !has_character_attributes)
				return;
			if (parts.find("HumanoidRootPart") == parts.end() &&
				parts.find("Head") == parts.end() &&
				parts.find("Torso") == parts.end())
				return;

			cache::entity_t entity{};
			entity.instance = { model.address };
			entity.is_npc = true;
			entity.name = model.get_name();
			if (entity.name.empty() || entity.name == "unknown")
				return;
			if (entity.name.rfind("__", 0) == 0)
				return;
			// Skip a player's character model that is not linked through
			// Player.ModelInstance yet (dead/loading) so it is not duplicated.
			if (player_names.count(entity.name))
				return;
			entity.display_name = entity.name;
			entity.humanoid = { humanoid.address };
			if (humanoid.address != 0)
			{
				entity.rig_type = entity.humanoid.get_rig_type();
				entity.health = memory->read<float>(humanoid.address + Offsets::Humanoid::Health);
				entity.max_health = memory->read<float>(humanoid.address + Offsets::Humanoid::MaxHealth);
				entity.health_known = true;
			}
			if (entity.rig_type == 0 && infer_rig_type_from_parts(parts) == 1)
				entity.rig_type = 1;
			if (attributes.has_team)
			{
				entity.team = team_name_to_id(attributes.team);
				entity.team_name = attributes.team;
			}
			if (humanoid.address == 0)
			{
				if (attributes.has_health)
				{
					entity.health = static_cast<float>(attributes.health);
					entity.health_known = true;
				}
				if (attributes.has_max_health)
					entity.max_health = static_cast<float>(attributes.max_health);
			}
			else if (entity.max_health <= 0.0f && attributes.has_max_health)
			{
				entity.max_health = static_cast<float>(attributes.max_health);
			}
			if (attributes.has_dead)
				entity.dead = attributes.dead;
			entity.knocked = body_effects_ko_active(body_effects);
			entity.parts = std::move(parts);
			entity.tool_name = std::move(tool_name);
			entity.teammate_hint = has_friend_marker;

			seen.insert(model.address);
			out.push_back(std::move(entity));
		}
		catch (...)
		{
		}
	}

	void scan_workspace_npcs(
		rbx::instance_t workspace,
		const std::unordered_set<std::uint64_t>& player_models,
		const std::unordered_set<std::string>& player_names,
		std::vector<cache::entity_t>& out)
	{
		if (workspace.address == 0)
			return;

		static std::uint64_t last_datamodel = 0;
		static std::vector<std::uint64_t> npc_models;
		static unsigned frame = 0;

		const std::uint64_t datamodel = game::datamodel.address;
		if (datamodel != last_datamodel)
		{
			last_datamodel = datamodel;
			npc_models.clear();
			frame = 0;
		}
		++frame;

		// Full discovery every ~500ms (cache loop ticks at 100ms). Known NPC model
		// addresses are refreshed every tick so positions/health stay live without
		// walking every map model in Workspace on each update.
		if (frame == 1 || (frame % 5) == 0)
		{
			std::vector<std::uint64_t> discovered;
			std::unordered_set<std::uint64_t> seen;
			seen.reserve(player_models.size() + 64);
			std::vector<cache::entity_t> scratch;

			auto discover_model = [&](const rbx::instance_t& model)
			{
				if (!model.address || player_models.count(model.address) || seen.count(model.address))
					return;
				scratch.clear();
				try_add_workspace_npc(model, player_models, player_names, seen, scratch);
				if (!scratch.empty())
					discovered.push_back(scratch.front().instance.address);
			};

			// NPC/bot rigs either sit directly under Workspace, inside a container
			// folder such as Workspace.BotRigs / Workspace.NPCs, or nested inside
			// team folders under Workspace.Characters (BloxStrike).
			std::vector<rbx::instance_t> children = workspace.get_children();
			for (rbx::instance_t& child : children)
			{
				try
				{
					const std::string cls = child.get_class_name();
					if (cls == "Model")
					{
						discover_model(child);
					}
					else if (cls == "Folder" && is_npc_container_name(child.get_name()))
					{
						std::function<void(const rbx::instance_t&, int)> discover_folder =
							[&](const rbx::instance_t& folder, int depth)
						{
							if (depth > 2)
								return;
							std::vector<rbx::instance_t> folder_children = folder.get_children();
							for (rbx::instance_t& sub : folder_children)
							{
								try
								{
									const std::string sub_cls = sub.get_class_name();
									if (sub_cls == "Model")
										discover_model(sub);
									else if (sub_cls == "Folder")
										discover_folder(sub, depth + 1);
								}
								catch (...) {}
							}
						};
						discover_folder(child, 0);
					}
				}
				catch (...)
				{
				}
			}
			npc_models = std::move(discovered);
		}

		std::unordered_set<std::uint64_t> seen;
		seen.reserve(npc_models.size());
		for (std::uint64_t address : npc_models)
		{
			if (!address || player_models.count(address))
				continue;
			try_add_workspace_npc(rbx::instance_t{ address }, player_models, player_names, seen, out);
		}
	}
}

void cache::run()
{
	while (true)
	{
		std::vector<cache::entity_t> temp_cache;

		rbx::instance_t workspace = game::datamodel.find_first_child_by_class("Workspace");
		if (workspace.address != 0)
		{
			game::workspace = workspace;
			game::camera = memory->read<std::uint64_t>(workspace.address + Offsets::Workspace::CurrentCamera);
		}

		cache::entity_t local_entity{};

		const std::uint64_t game_id = game::datamodel.address ? memory->read<std::uint64_t>(game::datamodel.address + Offsets::DataModel::GameId) : 0ULL;
		const std::uint64_t place_id = game::datamodel.address ? memory->read<std::uint64_t>(game::datamodel.address + Offsets::DataModel::PlaceId) : 0ULL;
		const auto detection = gamesupport::detect(game_id, place_id);

		bool used_custom_cache = false;
		bool was_pf = game::is_phantom_forces;
		game::is_phantom_forces = (detection.key == gamesupport::GameKey::PhantomForces);
		game::is_murder_mystery_2 = (detection.key == gamesupport::GameKey::MurderMystery2);
		game::is_lumber_tycoon_2 = (detection.key == gamesupport::GameKey::LumberTycoon2);

		// Auto-switch to Silent Aim when entering PF
		if (game::is_phantom_forces && !was_pf)
			settings::aimbot::mode = 2;

		if (game::is_phantom_forces)
		{
			if (!game::players.address || !game::workspace.address)
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(100));
				continue;
			}

			rbx::player_t local_player_obj{ memory->read<std::uint64_t>(game::players.address + Offsets::Player::LocalPlayer) };
			std::string local_player_name;
			if (local_player_obj.address != 0)
				local_player_name = local_player_obj.get_name();

			// PF doesn't use Roblox's Team system (Player.Team is always null).
			// Use Player.TeamColor (BrickColor int) to identify teams instead.
			std::unordered_map<std::string, int> player_teamcolor_map;
			int local_team_color = -1;
			{
				std::vector<rbx::player_t> service_players = game::players.get_children<rbx::player_t>();
				for (rbx::player_t& sp : service_players)
				{
					std::string pname = sp.get_name();
					int tc = memory->read<int>(sp.address + Offsets::Player::TeamColor);
					if (!pname.empty())
						player_teamcolor_map[pname] = tc;
				}
				if (local_player_obj.address != 0)
					local_team_color = memory->read<int>(local_player_obj.address + Offsets::Player::TeamColor);
			}

			// PF: Workspace.Players -> 2 team folders -> player models
			rbx::instance_t pf_players_folder = game::workspace.find_first_child("Players");

			if (pf_players_folder.address != 0)
			{
				std::vector<rbx::instance_t> team_folders = pf_players_folder.get_children();

				for (rbx::instance_t& team_folder : team_folders)
				{
					std::vector<rbx::instance_t> player_models = team_folder.get_children();

					for (rbx::instance_t& model : player_models)
					{
						cache::entity_t entity{};
						entity.instance = { model.address };
						entity.is_npc = true;
						entity.health = 100.f;
						entity.max_health = 100.f;

						std::vector<rbx::instance_t> parts = model.get_children();
						int limb_index = 0;

						for (rbx::instance_t& part : parts)
						{
							std::string part_class = part.get_class_name();
							if (part_class.find("Part") == std::string::npos)
								continue;

							rbx::instance_t billboard = part.find_first_child_by_class("BillboardGui");
							if (billboard.address != 0)
							{
								rbx::instance_t text_label = billboard.find_first_child_by_class("TextLabel");
								if (text_label.address != 0)
								{
									entity.name = memory->read_string(text_label.address + Offsets::GuiObject::Text);
									entity.display_name = entity.name;
								}
								entity.parts["Head"] = rbx::part_t(part.address);
								continue;
							}

							rbx::instance_t spotlight = part.find_first_child_by_class("SpotLight");
							if (spotlight.address != 0)
							{
								entity.parts["HumanoidRootPart"] = rbx::part_t(part.address);
								entity.parts["UpperTorso"] = rbx::part_t(part.address);
								continue;
							}

							{
								static const char* limb_names[] = {
									"LeftUpperArm", "RightUpperArm",
									"LeftUpperLeg", "RightUpperLeg",
									"LowerTorso"
								};
								if (limb_index < 5)
									entity.parts[limb_names[limb_index]] = rbx::part_t(part.address);
								limb_index++;
							}
						}

						if (entity.parts.find("Head") == entity.parts.end() ||
							entity.parts.find("HumanoidRootPart") == entity.parts.end())
							continue;

						if (entity.name.empty())
							continue;

						// Look up TeamColor from Players service by name
						auto tc_it = player_teamcolor_map.find(entity.name);
						if (tc_it != player_teamcolor_map.end())
						{
							entity.team = static_cast<std::uint64_t>(tc_it->second);
							entity.has_team_color = brickcolor_to_rgb(tc_it->second, entity.team_color);
						}
						else
						{
							entity.team = team_folder.address; // fallback to folder address
						}

						entity.rig_type = 1;

						// PF has no real Humanoid object - don't set a fake one
						// (setting torso address as humanoid breaks is_jumping/state checks)
						entity.humanoid = { 0 };

						temp_cache.push_back(entity);
					}
				}
			}

			// Set local player team from TeamColor
			if (local_player_obj.address != 0)
			{
				local_entity.name = local_player_name;
				local_entity.instance = { local_player_obj.address };
				local_entity.team = (local_team_color >= 0) ? static_cast<std::uint64_t>(local_team_color) : 0;
			}

			used_custom_cache = true;
		}

		if (!used_custom_cache)
		{
			// Re-resolve players if address is stale (teleport/rejoin)
			if (!game::players.address && game::datamodel.address)
			{
				game::players = game::datamodel.find_first_child_by_class("Players");
				if (game::players.address)
				{
					game::local_player = memory->read<rbx::instance_t>(game::players.address + Offsets::Player::LocalPlayer);
					if (game::local_player.address)
					{
						rbx::player_t lp_obj = { game::local_player.address };
						game::local_character = { lp_obj.get_model_instance().address };
					}
				}
			}

			if (!game::players.address)
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(100));
				continue;
			}

			std::vector<rbx::player_t> players = game::players.get_children<rbx::player_t>();

			// If players list is empty, datamodel might have changed — re-resolve
			if (players.empty() && game::datamodel.address)
			{
				game::players = game::datamodel.find_first_child_by_class("Players");
				if (game::players.address)
					players = game::players.get_children<rbx::player_t>();
			}

			rbx::player_t local_player_obj{ memory->read<std::uint64_t>(game::players.address + Offsets::Player::LocalPlayer) };

			// Some games place characters into non-team containers (Workspace.Characters,
			// ReplicatedStorage._PVS_CulledCharacters, ...). Only trust the parent-folder
			// fallback when players actually have differing TeamColor values.
			std::unordered_set<int> distinct_team_colors;
			for (rbx::player_t& player : players)
			{
				try
				{
					distinct_team_colors.insert(memory->read<int>(player.address + Offsets::Player::TeamColor));
				}
				catch (...) {}
			}
			const bool has_team_color_variety = distinct_team_colors.size() >= 2;

			std::unordered_set<std::uint64_t> player_model_addresses;
			std::unordered_set<std::string> player_names;
			player_names.reserve(players.size());
			bool any_attribute_team = false;

			for (rbx::player_t& player : players)
			{
				cache::entity_t entity{};

				entity.instance = { player.address };
				entity.name = player.get_name();
				entity.display_name = player.get_display_name();
				entity.team = memory->read<std::uint64_t>(player.address + Offsets::Player::Team);
				if (!entity.name.empty())
					player_names.insert(entity.name);

				// Read team color from Team instance's BrickColor
				if (entity.team != 0 && entity.team != 0xFFFFFFFFFFFFFFFF)
				{
					try {
						int brick_color_id = memory->read<int>(entity.team + Offsets::Team::BrickColor);
						entity.has_team_color = brickcolor_to_rgb(brick_color_id, entity.team_color);
					}
					catch (...) {}
				}

				// Games like BloxStrike expose teams through instance attributes
				// (Player attribute "Team" = "Terrorists"/"Counter-Terrorists").
				entity_attribute_data_t player_attributes;
				read_entity_attributes(player.address, player_attributes);
				if (player_attributes.has_team)
				{
					entity.team = team_name_to_id(player_attributes.team);
					entity.team_name = player_attributes.team;
					any_attribute_team = true;
				}
				if (player_attributes.has_health)
				{
					entity.health = static_cast<float>(player_attributes.health);
					entity.health_known = true;
				}
				if (player_attributes.has_max_health)
					entity.max_health = static_cast<float>(player_attributes.max_health);
				if (player_attributes.has_dead)
					entity.dead = player_attributes.dead;
				if (player_attributes.has_spectating)
					entity.spectating = player_attributes.spectating;

				rbx::model_instance_t model_instance = player.get_model_instance();
				if (model_instance.address == 0)
				{
					// No live character model (dead/respawn/loading). Keep the local
					// player identity for self/team checks, but never publish a part-less
					// entity to ESP/aimbot/silentaim/triggerbot target caches.
					if (local_player_obj.address != 0 && player.address == local_player_obj.address)
						local_entity = entity;
					continue;
				}
				player_model_addresses.insert(model_instance.address);

				entity_attribute_data_t model_attributes;
				read_entity_attributes(model_instance.address, model_attributes);
				if (entity.team == 0 && model_attributes.has_team)
				{
					entity.team = team_name_to_id(model_attributes.team);
					entity.team_name = model_attributes.team;
					any_attribute_team = true;
				}
				if (!entity.health_known && model_attributes.has_health)
				{
					entity.health = static_cast<float>(model_attributes.health);
					entity.health_known = true;
				}
				if (entity.max_health <= 0.0f && model_attributes.has_max_health)
					entity.max_health = static_cast<float>(model_attributes.max_health);
				if (!player_attributes.has_dead && model_attributes.has_dead)
					entity.dead = model_attributes.dead;
				if (!player_attributes.has_spectating && model_attributes.has_spectating)
					entity.spectating = model_attributes.spectating;

				// Fallback: if no native Team pointer, use character model's parent address
				// as team identifier. In team-based games characters of the same team share
				// the same team folder under Workspace. Generic containers (Workspace.Characters,
				// PVS culls) are not teams, so restrict this to real team folders inside
				// Workspace and require TeamColor variety.
				if (entity.team == 0 && has_team_color_variety)
				{
					try {
						std::uint64_t parent_addr = memory->read<std::uint64_t>(model_instance.address + Offsets::Instance::Parent);
						const std::uint64_t workspace_addr = workspace.address != 0 ? workspace.address : game::workspace.address;
						if (is_workspace_team_folder(parent_addr, workspace_addr, game::players.address))
							entity.team = parent_addr;
					}
					catch (...) {}
				}

				if (model_instance.address != 0)
				{
					std::vector<rbx::instance_t> children = model_instance.get_children();
					for (rbx::instance_t& child : children)
					{
						std::string child_name = child.get_name();
						std::string child_class = child.get_class_name();

						if (child_class.find("Part") != std::string::npos)
						{
							entity.parts[child_name] = rbx::part_t(child.address);
						}
						else if (child_class == "Humanoid")
						{
							entity.humanoid = { child.address };
						}
						else if (child_class == "Tool")
						{
							entity.tool_name = child_name;
						}
						else if (child_name == "BodyEffects")
						{
							entity.knocked = body_effects_ko_active(child);
							static std::vector<const char*> armor_candidates = { "Armor", "Armour", "Defense", "Defence" };
							for (const char* nm : armor_candidates)
							{
								rbx::instance_t armor_node = child.find_first_child(nm);
								if (armor_node.address == 0)
									continue;

								try {
									entity.armor_value = memory->read<int>(armor_node.address + Offsets::Misc::Value);
								}
								catch (...) {
									try {
										entity.armor_value = static_cast<int>(memory->read<double>(armor_node.address + Offsets::Misc::Value));
									}
									catch (...) {}
								}
								if (entity.armor_value >= 0) {
									entity.armor_percent = std::clamp(entity.armor_value / 100.0f, 0.0f, 1.0f);
									break;
								}
							}
						}
					}
				}

				if (entity.humanoid.address != 0)
				{
					entity.rig_type = entity.humanoid.get_rig_type();
					if (entity.rig_type == 0 && infer_rig_type_from_parts(entity.parts) == 1)
						entity.rig_type = 1;
					entity.health = memory->read<float>(entity.humanoid.address + Offsets::Humanoid::Health);
					entity.max_health = memory->read<float>(entity.humanoid.address + Offsets::Humanoid::MaxHealth);
					entity.health_known = true;
				}
				else
				{
					// Rig without Humanoid (e.g. CS-like UGC characters): derive R15
					// from the captured body parts so ESP uses the R15 layout.
					entity.rig_type = infer_rig_type_from_parts(entity.parts);
				}

				// MM2 role detection: Knife=Murderer, Gun/Revolver=Sheriff, else=Innocent
				if (game::is_murder_mystery_2 && settings::visuals::mm2_esp)
				{
					entity.mm2_role = 1; // default Innocent

					// Check equipped tool (in character model)
					auto detect_role_from_tool = [](const std::string& tool) -> int {
						if (tool.empty()) return 0;
						if (tool == "Knife" || tool == "knife") return 3;
						if (tool == "Gun" || tool == "gun" || tool == "Revolver" || tool == "revolver") return 2;
						return 0;
						};

					int role = detect_role_from_tool(entity.tool_name);

					// Also check Backpack for unequipped tools
					if (role == 0)
					{
						rbx::instance_t backpack = player.find_first_child("Backpack");
						if (backpack.address != 0)
						{
							std::vector<rbx::instance_t> items = backpack.get_children();
							for (rbx::instance_t& item : items)
							{
								std::string item_name = item.get_name();
								role = detect_role_from_tool(item_name);
								if (role != 0) break;
							}
						}
					}

					if (role != 0)
						entity.mm2_role = role;

					// Set team color based on role
					if (entity.mm2_role == 3) // Murderer = Red
					{
						entity.team_color[0] = 1.0f; entity.team_color[1] = 0.15f; entity.team_color[2] = 0.15f;
						entity.has_team_color = true;
					}
					else if (entity.mm2_role == 2) // Sheriff = Blue
					{
						entity.team_color[0] = 0.15f; entity.team_color[1] = 0.4f; entity.team_color[2] = 1.0f;
						entity.has_team_color = true;
					}
					else // Innocent = Gray
					{
						entity.team_color[0] = 0.6f; entity.team_color[1] = 0.6f; entity.team_color[2] = 0.6f;
						entity.has_team_color = true;
					}
				}

				if (local_player_obj.address != 0 && player.address == local_player_obj.address)
				{
					local_entity = entity;
				}

				temp_cache.push_back(entity);
			}

			// Sanity check: if every player has the same non-zero team value, the team
			// detection is unreliable for this game (e.g. all characters share the same
			// workspace parent, or the game doesn't use native Roblox teams).
			// Reset to 0 so team check becomes a no-op instead of skipping everyone.
			// Trust explicit attribute teams even if only one team is currently present.
			if (!any_attribute_team && temp_cache.size() > 1)
			{
				std::unordered_set<std::uint64_t> distinct_teams;
				for (const auto& e : temp_cache)
				{
					if (e.team != 0)
						distinct_teams.insert(e.team);
				}
				if (distinct_teams.size() < 2)
				{
					for (auto& e : temp_cache)
						e.team = 0;
					local_entity.team = 0;
				}
			}

			// Add humanoid/attr-driven NPC/bot rigs under Workspace that are not
			// backed by a Player instance (e.g. Workspace.BotRigs, BloxStrike
			// Workspace.Characters bots). Done after the player team sanity check
			// so neutral NPCs cannot affect player team detection.
			scan_workspace_npcs(workspace.address != 0 ? workspace : game::workspace, player_model_addresses, player_names, temp_cache);

			// Safety net: when native team detection works, mirror the local team
			// onto FriendMarker-classified bots so older .team comparisons also
			// treat them as teammates.
			if (local_entity.team != 0)
			{
				for (auto& e : temp_cache)
				{
					if (e.is_npc && e.teammate_hint && e.team == 0)
						e.team = local_entity.team;
				}
			}
		}

		// Diagnostic snapshot (enabled with NOIR_ENABLE_LOGS=1) to verify team
		// detection and FriendMarker classification in live games.
		{
			static auto last_log = std::chrono::steady_clock::time_point{};
			const auto now = std::chrono::steady_clock::now();
			if (runtime_paths::LogsEnabled() &&
				(last_log.time_since_epoch().count() == 0 || now - last_log >= std::chrono::seconds(5)))
			{
				last_log = now;
				const std::string log_path = runtime_paths::LogFilePath("cache.log");
				if (!log_path.empty())
				{
					std::size_t player_count = 0;
					std::size_t npc_count = 0;
					std::size_t fm_npc_count = 0;
					std::size_t downed_count = 0;
					std::unordered_map<std::uint64_t, std::size_t> team_counts;
					for (const auto& e : temp_cache)
					{
						if (cache::is_dead_or_knocked(e))
							++downed_count;
						if (e.is_npc)
						{
							++npc_count;
							if (e.teammate_hint)
								++fm_npc_count;
						}
						else
						{
							++player_count;
							++team_counts[e.team];
						}
					}

					std::ofstream log(log_path, std::ios::app);
					if (log.is_open())
					{
						log << "[cache] local=" << (local_entity.name.empty() ? "?" : local_entity.name)
							<< " local_team=" << local_entity.team
							<< " local_team_name=" << (local_entity.team_name.empty() ? "-" : local_entity.team_name)
							<< " offset_team=" << Offsets::Player::Team
							<< " players=" << player_count
							<< " npcs=" << npc_count
							<< " fm_npcs=" << fm_npc_count
							<< " downed=" << downed_count
							<< " teamcheck=" << settings::aimbot::teamcheck
							<< "/" << settings::silentaim::teamcheck
							<< "/" << settings::visuals::teamcheck
							<< " teams=";
						bool first_team = true;
						for (const auto& [team, count] : team_counts)
						{
							if (!first_team)
								log << ",";
							first_team = false;
							log << team << ":" << count;
						}
						log << "\n";

						for (const auto& e : temp_cache)
						{
							log << "  " << (e.is_npc ? "npc" : "player")
								<< " name=" << e.name
								<< " hint=" << e.teammate_hint
								<< " team=" << e.team
								<< " team_name=" << (e.team_name.empty() ? "-" : e.team_name)
								<< " same_team=" << cache::is_same_team(e, local_entity)
								<< " health=" << e.health
								<< " health_known=" << e.health_known
								<< " dead=" << e.dead
								<< " knocked=" << e.knocked
								<< "\n";
						}
						log.flush();
					}
				}
			}
		}

		{
			std::lock_guard<std::mutex> lock(mtx);
			cached_players = std::move(temp_cache);
			// For PF: only persist old local player when cache is empty (dead/loading).
			// If cache has entities but local wasn't found, reset — teams may have changed.
			if (local_entity.instance.address != 0)
				cached_local_player = local_entity;
			else if (!used_custom_cache || !cached_players.empty())
				cached_local_player = local_entity;
		}

		std::this_thread::sleep_for(std::chrono::milliseconds(100));
	}
}