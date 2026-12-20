// lang: C++, file: autokill.cpp, target: Windows 11, MSVC
// Teleports the local player above the nearest aimbot/rage target's head and
// holds that position until the target's health drops to zero.

#include "autokill.h"

#include <game/game.h>
#include <cache/cache.h>
#include <sdk/sdk.h>
#include <sdk/math/math.h>
#include <memory/memory.h>
#include <Offsets/Offsets.hpp>
#include <settings.h>
#include <features/aimbot/aimbot.h>

#include <thread>
#include <chrono>
#include <mutex>

// Studs above the target's head to lock onto.
static constexpr float AUTO_KILL_HEIGHT_OFFSET = 3.5f;

// Write iterations per tick — same burst pattern used by orbit/hipheight.
static constexpr int AUTO_KILL_WRITE_ITERS = 10000;

void rage::autokill::run()
{
	while (true)
	{
		if (!settings::rage::autokill::enabled || !game::datamodel.address)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
			continue;
		}

		// ── resolve target ────────────────────────────────────────────────────
		// Priority: rage playerlist selection → aimbot sticky → aimbot current
		cache::entity_t target{};
		{
			std::lock_guard<std::mutex> lock(cache::mtx);

			const uint64_t rage_sel = settings::rage::playerlist::selected_address;

			if (rage_sel != 0)
			{
				// rage playerlist has a live selection
				for (const auto& e : cache::cached_players)
				{
					if (e.instance.address == rage_sel)
					{
						target = e;
						break;
					}
				}
			}

			if (target.instance.address == 0 && aimbot::sticky_target.instance.address != 0)
			{
				for (const auto& e : cache::cached_players)
				{
					if (e.instance.address == aimbot::sticky_target.instance.address)
					{
						target = e;
						break;
					}
				}
			}

			if (target.instance.address == 0 && aimbot::player.instance.address != 0)
			{
				for (const auto& e : cache::cached_players)
				{
					if (e.instance.address == aimbot::player.instance.address)
					{
						target = e;
						break;
					}
				}
			}
		}

		// no valid target — idle
		if (target.instance.address == 0)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
			continue;
		}

		// ── dead-check: release once the target is gone ───────────────────────
		if (target.health <= 0.f || target.knocked)
		{
			// target is down — disable feature so the player isn't glued to a corpse
			settings::rage::autokill::enabled = false;
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
			continue;
		}

		// ── get local root primitive ──────────────────────────────────────────
		auto local_root_it = cache::cached_local_player.parts.find("HumanoidRootPart");
		if (local_root_it == cache::cached_local_player.parts.end()
			|| local_root_it->second.address == 0)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
			continue;
		}

		uintptr_t local_prim = memory->read<uintptr_t>(
			local_root_it->second.address + Offsets::BasePart::Primitive);
		if (!local_prim)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
			continue;
		}

		// ── get target head primitive (fall back to UpperTorso) ───────────────
		uintptr_t target_prim = 0;

		auto head_it = target.parts.find("Head");
		if (head_it != target.parts.end() && head_it->second.address != 0)
		{
			target_prim = memory->read<uintptr_t>(
				head_it->second.address + Offsets::BasePart::Primitive);
		}

		if (!target_prim)
		{
			auto torso_it = target.parts.find("UpperTorso");
			if (torso_it != target.parts.end() && torso_it->second.address != 0)
				target_prim = memory->read<uintptr_t>(
					torso_it->second.address + Offsets::BasePart::Primitive);
		}

		if (!target_prim)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
			continue;
		}

		// ── compute lock-on position ──────────────────────────────────────────
		try
		{
			math::vector3 head_pos = memory->read<math::vector3>(
				target_prim + Offsets::Primitive::Position);

			math::vector3 lock_pos{
				head_pos.x,
				head_pos.y + AUTO_KILL_HEIGHT_OFFSET,
				head_pos.z
			};

			math::matrix3 local_rot = memory->read<math::matrix3>(
				local_prim + Offsets::Primitive::Rotation);

			// burst write — same technique as orbit to hold the position against engine correction
			for (int i = 0; i < AUTO_KILL_WRITE_ITERS; ++i)
			{
				memory->write<math::vector3>(local_prim + Offsets::Primitive::Position,     lock_pos);
				memory->write<math::matrix3>(local_prim + Offsets::Primitive::Rotation,     local_rot);
				memory->write<math::vector3>(local_prim + Offsets::Primitive::AssemblyLinearVelocity,
				                             math::vector3(0.f, 0.f, 0.f));
				memory->write<math::vector3>(local_prim + Offsets::Primitive::AssemblyAngularVelocity,
				                             math::vector3(0.f, 0.f, 0.f));
			}
		}
		catch (...)
		{
		}

		std::this_thread::sleep_for(std::chrono::microseconds(500));
	}
}
