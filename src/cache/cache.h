#pragma once
#include <string>
#include <mutex>
#include <unordered_map>

#include <sdk/sdk.h>
#include <sdk/math/math.h>

namespace cache
{
	inline std::mutex mtx;

	struct part_data_t
	{
		rbx::part_t part;
		std::string name;
		math::vector3 position;
		math::vector3 size;
		math::matrix3 rotation;
	};

	struct entity_t final
	{
		rbx::instance_t instance;
		bool is_npc{ false };
		std::string name;
		std::string display_name;

		// Resolve the character model. Player entities store the Player instance,
		// while NPC entities and PF custom-cache entries store the model directly.
		rbx::model_instance_t get_character_model() const
		{
			if (is_npc)
				return rbx::model_instance_t{ instance.address };
			rbx::player_t player{ instance.address };
			return player.get_model_instance();
		}

		std::uint8_t rig_type;

		rbx::humanoid_t humanoid;
		std::unordered_map<std::string, rbx::part_t> parts;

		std::uint64_t team{ 0 };
		// Human-readable team value from the game's attribute system
		// (e.g. BloxStrike Player/Model attribute "Team").
		std::string team_name;
		// Explicit teammate signal for entities that have no native Player.Team
		// (for example, NPC/bot rigs carrying the game's FriendMarker BillboardGui).
		bool teammate_hint{ false };
		float team_color[3]{ 0.f, 0.f, 0.f };
		bool has_team_color{ false };
		float health{ 0.0f };
		float max_health{ 0.0f };
		// True when health came from a real source (Humanoid or game attribute).
		bool health_known{ false };
		// Explicit dead flag (e.g. BloxStrike "Dead" attribute).
		bool dead{ false };
		// True while the player is in spectate mode (e.g. BloxStrike
		// "IsSpectating" attribute after dying). No aim/fire while spectating.
		bool spectating{ false };
		// BodyEffects.K.O BoolValue (e.g. Rivals) or equivalent knock-out flag.
		bool knocked{ false };

		std::string tool_name;
		float armor_percent{ 0.0f };
		int armor_value{ -1 };

		// MM2 role: 0=Unknown, 1=Innocent, 2=Sheriff, 3=Murderer
		int mm2_role{ 0 };
	};

	inline cache::entity_t cached_local_player;
	inline std::vector<cache::entity_t> cached_players;

	// True when an entity is dead/downed (humanoid health <= 0) or knocked.
	// Entities without a humanoid (PF/custom-entity wrappers) are only
	// considered dead/knocked when their explicit knocked flag is set.
	inline bool is_dead_or_knocked(const entity_t& entity)
	{
		if (entity.dead || entity.knocked)
			return true;
		if (entity.humanoid.address != 0 && entity.health <= 0.0f)
			return true;
		if (entity.health_known && entity.health <= 0.0f)
			return true;
		return false;
	}

	// True when the entity cannot fight: dead/knocked or stuck in the
	// post-death spectate camera. Used to stop aimbot/silentaim/triggerbot
	// from scanning or aiming while the local player is down.
	inline bool is_unavailable(const entity_t& entity)
	{
		return entity.spectating || is_dead_or_knocked(entity);
	}

	// True when the entity is on the same team as local_player. Covers native
	// Player.Team pointers, game attribute teams (e.g. BloxStrike "Team"), and
	// explicit teammate hints (e.g. bot rigs marked with FriendMarker).
	inline bool is_same_team(const entity_t& entity, const entity_t& local_player)
	{
		if (entity.team != 0 && local_player.team != 0)
			return entity.team == local_player.team;
		if (entity.teammate_hint)
			return true;
		return false;
	}

	void run();
}