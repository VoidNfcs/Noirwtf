#include "aimbot.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <random>
#include <thread>
#include <game/game.h>
#include <settings.h>
#include <sdk/math/math.h>
#include <sdk/sdk.h>
#include <memory/memory.h>
#include <Offsets/Offsets.hpp>
#include <features/keybind/keybind.h>
#include <cache/bodyparts/bodyparts.h>
#include <cache/cache.h>
#include <cache/custom_entities/custom_entities.h>
#include <mutex>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <runtime_paths.hpp>
#include <wallcheck/wallcheck.h>

static void aimbot_log(const char* message)
{
	const std::string path = runtime_paths::LogFilePath("aimbot.log");
	if (path.empty())
		return;

	FILE* file = nullptr;
	if (fopen_s(&file, path.c_str(), "a") != 0 || file == nullptr)
		return;

	fprintf(file, "%s\n", message);
	fclose(file);
}

struct aimbot_scan_diag_t
{
	int candidates{ 0 };
	int skip_empty_parts{ 0 };
	int skip_self{ 0 };
	int skip_team{ 0 };
	int skip_whitelist{ 0 };
	int skip_katana{ 0 };
	int skip_playerlist{ 0 };
	int skip_dead{ 0 };
	int skip_health{ 0 };
	int skip_maxdist{ 0 };
	int skip_worlddist{ 0 };
	int skip_visible{ 0 };
	int skip_target_part{ 0 };
	int skip_fov{ 0 };
	int skip_w2s{ 0 };
	int accepted{ 0 };
};

static aimbot_scan_diag_t g_scan_diag;

// Camera aimbot smooth-state reset: set to true when keybind releases or target dies
// so the thread_local state reseeds from the real camera angle on next frame.
static std::atomic<bool> g_cam_reset{ false };
// Camera mode: save/restore CameraType so Roblox's CameraModule doesn't snap the
// camera angle when the keybind is released — while Scriptable, Roblox won't touch it.
static bool s_cam_scriptable_set = false;
static int  s_cam_orig_type = -1;

static float get_world_distance_to_entity(const cache::entity_t& entity, cache::entity_t& local_player);

static bool is_teammate(const cache::entity_t& entity, const cache::entity_t& local_player)
{
	return settings::aimbot::teamcheck && cache::is_same_team(entity, local_player);
}

static bool is_custom_entity_knocked(const settings::custom_entities::custom_entity_t& custom_entity)
{
	if (custom_entity.instance.address == 0)
		return false;

	rbx::instance_t instance(custom_entity.instance.address);
	std::string instance_class = instance.get_class_name();

	rbx::model_instance_t model_instance{ 0 };

	if (instance_class == "Model")
	{
		model_instance = rbx::model_instance_t(custom_entity.instance.address);
	}
	else
	{
		rbx::instance_t model_child = instance.find_first_child_by_class("Model");
		if (model_child.address == 0)
			return false;

		model_instance = rbx::model_instance_t(model_child.address);
	}

	if (model_instance.address == 0)
		return false;

	rbx::instance_t body_effects = model_instance.find_first_child("BodyEffects");
	if (body_effects.address == 0)
	{
		std::vector<rbx::instance_t> children = model_instance.get_children();
		for (const auto& child : children)
		{
			if (child.get_name() == "BodyEffects")
			{
				body_effects = child;
				break;
			}
		}

		if (body_effects.address == 0)
			return false;
	}

	rbx::instance_t ko = body_effects.find_first_child("K.O");
	if (ko.address == 0)
		return false;

	std::string ko_class = ko.get_class_name();
	if (ko_class != "BoolValue")
		return false;

	bool value = false;

	try {
		value = memory->read<bool>(ko.address + Offsets::Misc::Value);
	}
	catch (...) {
		value = false;
	}

	return value;
}

static bool is_jumping(const cache::entity_t& entity)
{
	if (entity.humanoid.address == 0)
		return false;

	rbx::humanoid_t humanoid(entity.humanoid.address);
	int humanoid_state = static_cast<int>(humanoid.get_state());

	if (humanoid_state == 3 || humanoid_state == 5)
		return true;

	auto root_it = entity.parts.find("HumanoidRootPart");
	if (root_it == entity.parts.end() || !root_it->second.address)
		return false;

	try
	{
		std::uint64_t prim_address = memory->read<std::uint64_t>(root_it->second.address + Offsets::BasePart::Primitive);
		if (!prim_address)
			return false;

		math::vector3 velocity = memory->read<math::vector3>(prim_address + Offsets::Primitive::AssemblyLinearVelocity);
		return velocity.y > 5.0f;
	}
	catch (...)
	{
		return false;
	}
}

static math::vector3 get_velocity(cache::entity_t& entity)
{
	auto root_it = entity.parts.find("HumanoidRootPart");
	if (root_it == entity.parts.end() || !root_it->second.address)
		root_it = entity.parts.find("Torso");
	if (root_it == entity.parts.end() || !root_it->second.address)
		root_it = entity.parts.find("Head");

	if (root_it == entity.parts.end() || !root_it->second.address)
	{
		return math::vector3(0.0f, 0.0f, 0.0f);
	}

	rbx::part_t part_copy = root_it->second;
	rbx::primitive_t prim = part_copy.get_primitive();

	if (!prim.address)
	{
		auto head_it = entity.parts.find("Head");
		if (head_it != entity.parts.end() && head_it->second.address)
		{
			part_copy = head_it->second;
			prim = part_copy.get_primitive();
		}

		if (!prim.address)
			return math::vector3(0.0f, 0.0f, 0.0f);
	}

	try
	{
		return memory->read<math::vector3>(prim.address + Offsets::Primitive::AssemblyLinearVelocity);
	}
	catch (...)
	{
		return math::vector3(0.0f, 0.0f, 0.0f);
	}
}

static math::vector3 apply_prediction(cache::entity_t& entity, const math::vector3& position)
{
	math::vector3 velocity = get_velocity(entity);

	float prediction_factor_x;
	float prediction_factor_y;

	if (settings::aimbot::air_prediction_enabled && is_jumping(entity))
	{
		prediction_factor_x = (20.0f - settings::aimbot::air_prediction_x) * 0.02f;
		prediction_factor_y = (20.0f - settings::aimbot::air_prediction_y) * 0.02f;
	}
	else
	{
		prediction_factor_x = (20.0f - settings::aimbot::prediction_x) * 0.02f;
		prediction_factor_y = (20.0f - settings::aimbot::prediction_y) * 0.02f;
	}

	math::vector3 predicted_offset;
	predicted_offset.x = velocity.x * prediction_factor_x;
	predicted_offset.y = velocity.y * prediction_factor_y;
	predicted_offset.z = 0.0f;

	return position + predicted_offset;
}

namespace easing {
	float linear(float t) {
		return t;
	}

	float ease_in_quad(float t) {
		return t * t;
	}

	float ease_out_quad(float t) {
		return t * (2 - t);
	}

	float ease_in_out_quad(float t) {
		return t < 0.5 ? 2 * t * t : -1 + (4 - 2 * t) * t;
	}

	float ease_in_cubic(float t) {
		return t * t * t;
	}

	float ease_out_cubic(float t) {
		return (--t) * t * t + 1;
	}

	float ease_in_out_cubic(float t) {
		return t < 0.5 ? 4 * t * t * t : (t - 1) * (2 * t - 2) * (2 * t - 2) + 1;
	}

	float ease_in_sine(float t) {
		return 1.0f - std::cosf((t * 3.14159265f) / 2.0f);
	}

	float ease_out_sine(float t) {
		return std::sinf((t * 3.14159265f) / 2.0f);
	}

	float ease_in_out_sine(float t) {
		return -(std::cosf(3.14159265f * t) - 1.0f) / 2.0f;
	}
}

static float get_distance_from_center(const math::vector2& point, const math::vector2& position)
{
	float dx{ position.x - point.x };
	float dy{ position.y - point.y };
	return std::sqrtf(dx * dx + dy * dy);
}

static bool get_part_world_position(const cache::entity_t& entity, const char* part_name, math::vector3& out_pos)
{
	auto it = entity.parts.find(part_name);
	if (it == entity.parts.end() || !it->second.address)
		return false;

	try
	{
		rbx::part_t part{ it->second };
		rbx::primitive_t prim = part.get_primitive();
		if (!prim.address)
			return false;

		math::vector3 pos = prim.get_position();
		if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z))
			return false;
		if (pos.x == 0.0f && pos.y == 0.0f && pos.z == 0.0f)
			return false;

		out_pos = pos;
		return true;
	}
	catch (...)
	{
		return false;
	}
}

static bool get_head_with_fallback_position(const cache::entity_t& entity, math::vector3& out_pos)
{
	if (get_part_world_position(entity, "Head", out_pos))
		return true;

	static const char* fallback_parts[] = { "HumanoidRootPart", "UpperTorso", "LowerTorso", "Torso" };
	for (const char* name : fallback_parts)
	{
		if (get_part_world_position(entity, name, out_pos))
			return true;
	}

	return false;
}

static bool get_target_point_for_entity
(
	const cache::entity_t& entity,
	const math::matrix4& view,
	const math::vector2& dims,
	float fov,
	float& out_distance,
	math::vector2& out_screen,
	bool fov_from_center = false,  // true for silent aim: FOV measured from screen center, not cursor
	int* fail_reason = nullptr
)
{
	if (fail_reason)
		*fail_reason = 0;

	math::vector2 cursor_pos;
	if (fov_from_center)
	{
		// Silent aim: FOV circle is drawn at screen center, so check against screen center.
		// GetCursorPos() can't be used — cursor drifts off-center since silent aim
		// never moves it, causing targets inside the drawn circle to be rejected and
		// targets outside it to be selected.
		cursor_pos = { dims.x * 0.5f, dims.y * 0.5f };
	}
	else
	{
		POINT cursor{};
		if (!GetCursorPos(&cursor))
			return false;
		cursor_pos = { static_cast<float>(cursor.x), static_cast<float>(cursor.y) };
	}

	float best_distance = FLT_MAX;
	bool found = false;
	// 1 = missing part/position, 2 = world_to_screen failed, 3 = outside FOV
	int last_fail = 1;

	auto try_part = [&](const char* name)
		{
			auto it = entity.parts.find(name);
			if (it == entity.parts.end())
			{
				return;
			}

			rbx::part_t part{ it->second };
			if (!part.address)
			{
				return;
			}

			rbx::primitive_t primitive = part.get_primitive();
			if (!primitive.address)
			{
				return;
			}

			math::vector3 pos_3d;
			try
			{
				pos_3d = primitive.get_position();
				if (std::isnan(pos_3d.x) || std::isnan(pos_3d.y) || std::isnan(pos_3d.z))
					return;
				if (pos_3d.x == 0.0f && pos_3d.y == 0.0f && pos_3d.z == 0.0f)
					return;
			}
			catch (...)
			{
				return;
			}

			if (settings::aimbot::enable_prediction)
			{
				try
				{
					pos_3d = apply_prediction(const_cast<cache::entity_t&>(entity), pos_3d);
				}
				catch (...)
				{
				}
			}

			math::vector2 pos_2d{};

			if (!game::visengine.world_to_screen(pos_3d, pos_2d, dims, view))
			{
				last_fail = 2;
				return;
			}

			const float distance = get_distance_from_center(cursor_pos, pos_2d);

			if (settings::aimbot::use_fov && distance > fov)
			{
				last_fail = 3;
				return;
			}

			if (distance < best_distance)
			{
				best_distance = distance;
				out_screen = pos_2d;
				found = true;
				last_fail = 0;
			}
		};

	int target_part_to_use = settings::aimbot::target_part;
	if (settings::aimbot::air_part_enabled && entity.humanoid.address != 0 && is_jumping(entity))
	{
		target_part_to_use = settings::aimbot::air_part;
	}

	switch (target_part_to_use)
	{
	case 1:
		try_part("Head");
		if (!found) try_part("head");
		// BloxStrike's custom R15 rigs/ragdolls can be missing the Head part.
		// Only when no usable Head projected (last_fail == 1: missing/invalid
		// part, not w2s/FOV rejection) fall back to the torso chain.
		if (!found && last_fail == 1)
		{
			static const char* head_fallback_parts[] = {
				"HumanoidRootPart", "UpperTorso", "LowerTorso", "Torso"
			};
			for (const char* name : head_fallback_parts)
			{
				try_part(name);
				if (found) break;
			}
		}
		break;
	case 2:
		try_part("HumanoidRootPart");
		if (!found) try_part("Torso");
		if (!found) try_part("UpperTorso");
		if (!found) try_part("LowerTorso");
		break;
	case 3:
	{
		auto part_names = bodyparts::get_part_names(entity, "LeftArm");
		for (const auto& name : part_names)
		{
			try_part(name.c_str());
		}
		break;
	}
	case 4:
	{
		auto part_names = bodyparts::get_part_names(entity, "RightArm");
		for (const auto& name : part_names)
		{
			try_part(name.c_str());
		}
		break;
	}
	case 5:
	{
		auto part_names = bodyparts::get_part_names(entity, "LeftLeg");
		for (const auto& name : part_names)
		{
			try_part(name.c_str());
		}
		break;
	}
	case 6:
	{
		auto part_names = bodyparts::get_part_names(entity, "RightLeg");
		for (const auto& name : part_names)
		{
			try_part(name.c_str());
		}
		break;
	}
	default:
	{

		const char* common_parts[] = { "Head", "HumanoidRootPart" };
		for (const char* name : common_parts)
		{
			try_part(name);
		}

		std::vector<std::string> part_types = { "LeftArm", "RightArm", "LeftLeg", "RightLeg" };
		for (const auto& part_type : part_types)
		{
			auto part_names = bodyparts::get_part_names(entity, part_type);
			for (const auto& name : part_names)
			{
				try_part(name.c_str());
			}
		}
		break;
	}
	}

	if (!found)
	{
		if (fail_reason)
			*fail_reason = last_fail;
		return false;
	}

	out_distance = best_distance;
	return true;
}

static void mouse_aim(const math::vector2& target)
{
	POINT cursor{};
	if (!GetCursorPos(&cursor))
		return;

	float delta_x = target.x - static_cast<float>(cursor.x);
	float delta_y = target.y - static_cast<float>(cursor.y);

	if (settings::misc::sensitivity_enabled)
	{
		delta_x *= settings::misc::sensitivity;
		delta_y *= settings::misc::sensitivity;
	}

	if (std::sqrtf(delta_x * delta_x + delta_y * delta_y) < 3.f)
		return;

	// Apply easing/smoothing before the rate-limiter so accumulated remainder is post-smooth.
	if (settings::aimbot::smoothing)
	{
		float tx = max(0.01f, min(1.0f, 1.0f / settings::aimbot::smoothingx));
		float ty = max(0.01f, min(1.0f, 1.0f / settings::aimbot::smoothingy));

		float sfx, sfy;
		switch (settings::aimbot::smoothing_style) {
		case 1:  sfx = easing::linear(tx);            sfy = easing::linear(ty);            break;
		case 2:  sfx = easing::ease_in_quad(tx);      sfy = easing::ease_in_quad(ty);      break;
		case 3:  sfx = easing::ease_out_quad(tx);     sfy = easing::ease_out_quad(ty);     break;
		case 4:  sfx = easing::ease_in_out_quad(tx);  sfy = easing::ease_in_out_quad(ty);  break;
		case 5:  sfx = easing::ease_in_cubic(tx);     sfy = easing::ease_in_cubic(ty);     break;
		case 6:  sfx = easing::ease_out_cubic(tx);    sfy = easing::ease_out_cubic(ty);    break;
		case 7:  sfx = easing::ease_in_out_cubic(tx); sfy = easing::ease_in_out_cubic(ty); break;
		case 8:  sfx = easing::ease_in_sine(tx);      sfy = easing::ease_in_sine(ty);      break;
		case 9:  sfx = easing::ease_out_sine(tx);     sfy = easing::ease_out_sine(ty);     break;
		case 10: sfx = easing::ease_in_out_sine(tx);  sfy = easing::ease_in_out_sine(ty);  break;
		default: sfx = tx;                             sfy = ty;                             break;
		}

		delta_x *= sfx;
		delta_y *= sfy;
	}

	// Rate-limit to 8 ms: coalesce sub-frame calls into one SendInput.
	// Prevents flooding the Windows input queue; accumulator drains cleanly on each send.
	static thread_local std::chrono::steady_clock::time_point s_last_send{};
	static thread_local float s_rem_x = 0.f;
	static thread_local float s_rem_y = 0.f;

	const auto now = std::chrono::steady_clock::now();
	const bool throttled = (s_last_send != std::chrono::steady_clock::time_point{}) &&
		(std::chrono::duration_cast<std::chrono::milliseconds>(now - s_last_send).count() < 8);

	if (throttled)
	{
		s_rem_x += delta_x;
		s_rem_y += delta_y;
		// Clamp runaway remainder (target died mid-flight, FOV jump, etc.)
		if (fabsf(s_rem_x) > 32.f) s_rem_x = 0.f;
		if (fabsf(s_rem_y) > 32.f) s_rem_y = 0.f;
		return;
	}

	s_last_send = now;
	delta_x += s_rem_x;
	delta_y += s_rem_y;

	const int move_x = static_cast<int>(std::round(delta_x));
	const int move_y = static_cast<int>(std::round(delta_y));

	// Subpixel remainder — carry fractional part to the next send.
	s_rem_x = delta_x - static_cast<float>(move_x);
	s_rem_y = delta_y - static_cast<float>(move_y);
	if (fabsf(s_rem_x) > 8.f) s_rem_x = 0.f;
	if (fabsf(s_rem_y) > 8.f) s_rem_y = 0.f;

	if (move_x == 0 && move_y == 0)
		return;

	INPUT input{};
	input.type = INPUT_MOUSE;
	input.mi.dx = move_x;
	input.mi.dy = move_y;
	input.mi.dwFlags = MOUSEEVENTF_MOVE;
	SendInput(1, &input, sizeof(INPUT));
}

static void mouse_aimbot()
{
	if (aimbot::player.instance.address == 0)
	{
		return;
	}

	math::matrix4 view = game::visengine.get_viewmatrix();
	math::vector2 dims = game::visengine.get_dimensions();

	cache::entity_t local_player_snapshot;
	{
		std::lock_guard<std::mutex> lock(cache::mtx);
		local_player_snapshot = cache::cached_local_player;
	}

	float world_distance = get_world_distance_to_entity(aimbot::player, local_player_snapshot);
	if (world_distance == FLT_MAX)
	{
		return;
	}

	float distance{};
	math::vector2 target_screen{};
	if (get_target_point_for_entity(aimbot::player, view, dims, settings::aimbot::fov, distance, target_screen))
	{
		if (settings::aimbot::offset_enabled)
		{
			target_screen.x += settings::aimbot::offset_x;
			target_screen.y += settings::aimbot::offset_y;
		}
		mouse_aim(target_screen);
	}
}

static math::matrix3 look_at(const math::vector3& from, const math::vector3& to)
{
	math::vector3 forward = (to - from);
	float length = forward.length();
	if (length < 0.0001f)
	{
		return math::matrix3::identity();
	}
	forward = forward * (1.0f / length);

	math::vector3 world_up(0.0f, 1.0f, 0.0f);
	math::vector3 right = world_up.cross(forward);
	length = right.length();
	if (length < 0.0001f)
	{
		world_up = math::vector3(0.0f, 0.0f, 1.0f);
		right = world_up.cross(forward);
		length = right.length();
		if (length < 0.0001f)
		{
			return math::matrix3::identity();
		}
	}
	right = right * (1.0f / length);

	math::vector3 up = forward.cross(right);

	math::matrix3 result{};
	result.m[0][0] = -right.x;
	result.m[0][1] = up.x;
	result.m[0][2] = -forward.x;
	result.m[1][0] = -right.y;
	result.m[1][1] = up.y;
	result.m[1][2] = -forward.y;
	result.m[2][0] = -right.z;
	result.m[2][1] = up.z;
	result.m[2][2] = -forward.z;

	return result;
}

static math::matrix3 lerp_rotation(const math::matrix3& from, const math::matrix3& to, float t)
{
	math::vector3 from_forward = from.forward();
	math::vector3 to_forward = to.forward();

	math::vector3 from_right = from.right();
	math::vector3 to_right = to.right();

	math::vector3 from_up = from.up();
	math::vector3 to_up = to.up();

	math::vector3 lerped_forward = (from_forward + (to_forward - from_forward) * t).normalized();
	math::vector3 lerped_right = (from_right + (to_right - from_right) * t).normalized();
	math::vector3 lerped_up = lerped_forward.cross(lerped_right).normalized();
	lerped_right = lerped_up.cross(lerped_forward).normalized();

	math::matrix3 result{};
	result.m[0][0] = -lerped_right.x;
	result.m[0][1] = lerped_up.x;
	result.m[0][2] = -lerped_forward.x;
	result.m[1][0] = -lerped_right.y;
	result.m[1][1] = lerped_up.y;
	result.m[1][2] = -lerped_forward.y;
	result.m[2][0] = -lerped_right.z;
	result.m[2][1] = lerped_up.z;
	result.m[2][2] = -lerped_forward.z;

	return result;
}

static void camera_aimbot()
{
	if (aimbot::player.instance.address == 0 || game::datamodel.address == 0)
	{
		// No target — reset Rivals viewport offset so the camera doesn't stay
		// locked at the last aim angle and snap 180° when the target dies.
		if (game::datamodel.address != 0)
		{
			try {
				std::uint64_t ws = memory->read<std::uint64_t>(game::datamodel.address + Offsets::DataModel::Workspace);
				if (ws) {
					std::uint64_t cam = memory->read<std::uint64_t>(ws + Offsets::Workspace::CurrentCamera);
					if (cam) {
						rbx::camera_t rivals_cam{ cam };
						rivals_cam.set_viewport(rbx::vector2int16{ 0, 0 });
					}
				}
			}
			catch (...) {}
		}
		return;
	}

	std::uint64_t workspace = memory->read<std::uint64_t>(game::datamodel.address + Offsets::DataModel::Workspace);
	if (workspace == 0)
	{
		return;
	}

	std::uint64_t camera = memory->read<std::uint64_t>(workspace + Offsets::Workspace::CurrentCamera);
	if (camera == 0)
	{
		return;
	}

	math::vector3 target_pos;
	bool found_part = false;

	int target_part_to_use = settings::aimbot::target_part;
	if (settings::aimbot::air_part_enabled && aimbot::player.humanoid.address != 0 && is_jumping(aimbot::player))
	{
		target_part_to_use = settings::aimbot::air_part;
	}

	switch (target_part_to_use)
	{
	case 1:
	{
		found_part = bodyparts::get_part_position(aimbot::player, "Head", target_pos);
		if (!found_part)
		{
			static const char* head_fallback_parts[] = {
				"HumanoidRootPart", "UpperTorso", "LowerTorso", "Torso"
			};
			for (const char* name : head_fallback_parts)
			{
				if (bodyparts::get_part_position(aimbot::player, name, target_pos))
				{
					found_part = true;
					break;
				}
			}
		}
		break;
	}
	case 2:
		found_part = bodyparts::get_part_position(aimbot::player, "HumanoidRootPart", target_pos);
		break;
	case 3:
		found_part = bodyparts::get_part_position(aimbot::player, "LeftArm", target_pos);
		break;
	case 4:
		found_part = bodyparts::get_part_position(aimbot::player, "RightArm", target_pos);
		break;
	case 5:
		found_part = bodyparts::get_part_position(aimbot::player, "LeftLeg", target_pos);
		break;
	case 6:
		found_part = bodyparts::get_part_position(aimbot::player, "RightLeg", target_pos);
		break;
	default:
	{
		std::vector<std::string> part_types = { "Head", "HumanoidRootPart", "LeftArm", "RightArm", "LeftLeg", "RightLeg" };
		float best_distance = FLT_MAX;
		math::vector3 best_pos;
		math::vector3 camera_pos = memory->read<math::vector3>(camera + Offsets::Camera::Position);

		for (const auto& part_type : part_types)
		{
			math::vector3 pos;
			if (bodyparts::get_part_position(aimbot::player, part_type, pos))
			{
				float distance = (pos - camera_pos).length();
				if (distance < best_distance)
				{
					best_distance = distance;
					best_pos = pos;
					found_part = true;
				}
			}
		}

		if (found_part)
		{
			if (std::isnan(best_pos.x) || std::isnan(best_pos.y) || std::isnan(best_pos.z) ||
				(best_pos.x == 0.0f && best_pos.y == 0.0f && best_pos.z == 0.0f))
			{
				found_part = false;
			}
			else
			{
				target_pos = best_pos;
			}
		}
		break;
	}
	}

	if (!found_part)
	{
		return;
	}

	if (std::isnan(target_pos.x) || std::isnan(target_pos.y) || std::isnan(target_pos.z) ||
		(target_pos.x == 0.0f && target_pos.y == 0.0f && target_pos.z == 0.0f))
	{
		return;
	}

	math::vector3 camera_pos = memory->read<math::vector3>(camera + Offsets::Camera::Position);

	// Only true custom-entity wrappers need target-position stabilization.
	// UGC/CS-like player rigs also have no Humanoid, but they come from the
	// player cache and must track live positions without extra lag.
	bool is_custom_entity = (aimbot::player.humanoid.address == 0);
	if (is_custom_entity)
	{
		std::lock_guard<std::mutex> lock(cache::mtx);
		for (const auto& cached : cache::cached_players)
		{
			if (cached.instance.address == aimbot::player.instance.address)
			{
				is_custom_entity = false;
				break;
			}
		}
	}
	if (is_custom_entity)
	{
		std::uint64_t entity_key = aimbot::player.instance.address;
		auto prev_pos_it = aimbot::previous_positions.find(entity_key);
		if (prev_pos_it != aimbot::previous_positions.end())
		{
			math::vector3 prev_pos = prev_pos_it->second;
			math::vector3 pos_diff = target_pos - prev_pos;
			float pos_change = std::sqrtf(pos_diff.x * pos_diff.x + pos_diff.y * pos_diff.y + pos_diff.z * pos_diff.z);
			if (pos_change < 0.1f)
			{
				target_pos = prev_pos + pos_diff * 0.3f;
			}
			aimbot::previous_positions[entity_key] = target_pos;
		}
		else
		{
			aimbot::previous_positions[entity_key] = target_pos;
		}
	}

	if (settings::aimbot::enable_prediction)
	{
		target_pos = apply_prediction(aimbot::player, target_pos);
	}

	math::vector3 direction = target_pos - camera_pos;
	float distance = direction.length();
	if (distance < 0.1f)
	{
		return;
	}

	if (settings::aimbot::offset_enabled)
	{
		math::matrix3 current_rot = memory->read<math::matrix3>(camera + Offsets::Camera::Rotation);
		math::vector3 right = current_rot.right();
		math::vector3 up = current_rot.up();

		math::matrix4 view = game::visengine.get_viewmatrix();
		math::vector2 dims = game::visengine.get_dimensions();

		float fov_rad = 1.0472f;
		float scale_x = distance * std::tanf(fov_rad * 0.5f) * 2.0f / dims.x;
		float scale_y = distance * std::tanf(fov_rad * 0.5f) * 2.0f / dims.y;

		target_pos = target_pos + right * (settings::aimbot::offset_x * scale_x) + up * (-settings::aimbot::offset_y * scale_y);
	}

	math::matrix3 target_rot = look_at(camera_pos, target_pos);
	math::matrix3 current_rot = memory->read<math::matrix3>(camera + Offsets::Camera::Rotation);

	math::vector3 current_forward = current_rot.forward();
	math::vector3 target_forward = target_rot.forward();

	float current_yaw = std::atan2f(-current_forward.x, -current_forward.z);
	float current_pitch = std::asinf(max(-1.0f, min(1.0f, current_forward.y)));

	float target_yaw = std::atan2f(-target_forward.x, -target_forward.z);
	float target_pitch = std::asinf(max(-1.0f, min(1.0f, target_forward.y)));

	float yaw_diff = target_yaw - current_yaw;
	if (yaw_diff > 3.14159f)
	{
		yaw_diff -= 6.28318f;
	}
	else if (yaw_diff < -3.14159f)
	{
		yaw_diff += 6.28318f;
	}

	float pitch_diff = target_pitch - current_pitch;

	if (settings::misc::sensitivity_enabled)
	{
		yaw_diff *= settings::misc::sensitivity;
		pitch_diff *= settings::misc::sensitivity;
	}

	float total_angle_diff = std::sqrtf(yaw_diff * yaw_diff + pitch_diff * pitch_diff);
	if (total_angle_diff < 0.001f)
	{
		return;
	}

	if (settings::aimbot::smoothing) {
		float tx = 1.0f / settings::aimbot::smoothingx;
		float ty = 1.0f / settings::aimbot::smoothingy;

		tx = max(0.01f, min(1.0f, tx));
		ty = max(0.01f, min(1.0f, ty));

		float smooth_factor_x, smooth_factor_y;

		switch (settings::aimbot::smoothing_style) {
		case 1: smooth_factor_x = easing::linear(tx); smooth_factor_y = easing::linear(ty); break;
		case 2: smooth_factor_x = easing::ease_in_quad(tx); smooth_factor_y = easing::ease_in_quad(ty); break;
		case 3: smooth_factor_x = easing::ease_out_quad(tx); smooth_factor_y = easing::ease_out_quad(ty); break;
		case 4: smooth_factor_x = easing::ease_in_out_quad(tx); smooth_factor_y = easing::ease_in_out_quad(ty); break;
		case 5: smooth_factor_x = easing::ease_in_cubic(tx); smooth_factor_y = easing::ease_in_cubic(ty); break;
		case 6: smooth_factor_x = easing::ease_out_cubic(tx); smooth_factor_y = easing::ease_out_cubic(ty); break;
		case 7: smooth_factor_x = easing::ease_in_out_cubic(tx); smooth_factor_y = easing::ease_in_out_cubic(ty); break;
		case 8: smooth_factor_x = easing::ease_in_sine(tx); smooth_factor_y = easing::ease_in_sine(ty); break;
		case 9: smooth_factor_x = easing::ease_out_sine(tx); smooth_factor_y = easing::ease_out_sine(ty); break;
		case 10: smooth_factor_x = easing::ease_in_out_sine(tx); smooth_factor_y = easing::ease_in_out_sine(ty); break;
		default: smooth_factor_x = tx; smooth_factor_y = ty; break;
		}

		// Track our own smooth state — do NOT use current_rot from memory as
		// "current position" each frame. Roblox's CameraModule overwrites the
		// camera address at 60 Hz, so reading it back gives Roblox's value, not
		// ours: lerp resets every 16 ms → oscillation / shake.
		// Instead we own the state in thread_local and step it ourselves.
		static thread_local float tracked_yaw = 0.0f;
		static thread_local float tracked_pitch = 0.0f;
		static thread_local std::uint64_t last_target = 0;

		// If reset flag fired (keybind released or target died), force reseed
		// so the state re-anchors to the real camera angle — no jump on restart.
		if (g_cam_reset.exchange(false)) {
			tracked_yaw = current_yaw;
			tracked_pitch = current_pitch;
			last_target = 0;
		}

		// Re-seed from the actual camera whenever the target changes so we don't
		// snap from a stale angle.
		std::uint64_t cur_target = aimbot::player.instance.address;
		if (cur_target != last_target) {
			tracked_yaw = current_yaw;
			tracked_pitch = current_pitch;
			last_target = cur_target;
		}

		// Diff from our tracked position, not from memory.
		float tr_yaw_diff = target_yaw - tracked_yaw;
		if (tr_yaw_diff > 3.14159f) tr_yaw_diff -= 6.28318f;
		if (tr_yaw_diff < -3.14159f) tr_yaw_diff += 6.28318f;
		float tr_pitch_diff = target_pitch - tracked_pitch;

		tracked_yaw += tr_yaw_diff * smooth_factor_x;
		tracked_pitch += tr_pitch_diff * smooth_factor_y;
		tracked_pitch = max(-1.5533f, min(1.5533f, tracked_pitch));

		math::vector3 lerped_forward;
		lerped_forward.x = -std::sinf(tracked_yaw) * std::cosf(tracked_pitch);
		lerped_forward.y = std::sinf(tracked_pitch);
		lerped_forward.z = -std::cosf(tracked_yaw) * std::cosf(tracked_pitch);

		if (std::isnan(lerped_forward.x) || std::isnan(lerped_forward.y) || std::isnan(lerped_forward.z))
			return;

		// For Rivals (6035872082): CameraModule fights any rotation write and corrupts
		// visengine ViewMatrix every frame → shake + ESP position drift.
		// Use viewport spoofing instead: redirect aim without touching camera rotation.
		std::uint64_t game_id = memory->read<std::uint64_t>(game::datamodel.address + Offsets::DataModel::GameId);
		if (game_id == 6035872082)
		{
			math::vector3 aim_world = camera_pos + lerped_forward * distance;
			math::vector2 aim_dims = game::visengine.get_dimensions();
			math::matrix4 aim_vm = game::visengine.get_viewmatrix();
			math::vector2 aim_screen;
			if (game::visengine.world_to_screen(aim_world, aim_screen, aim_dims, aim_vm))
			{
				// mirror silentaim's make_viewport_from_target:
				// vp = 2*(dims - screen) shifts camera so aim_world is centered
				rbx::camera_t rivals_cam{ camera };
				rbx::vector2int16 vp;
				vp.x = static_cast<int16_t>(std::clamp(
					(int)(2.0f * (aim_dims.x - aim_screen.x)), (int)INT16_MIN, (int)INT16_MAX));
				vp.y = static_cast<int16_t>(std::clamp(
					(int)(2.0f * (aim_dims.y - aim_screen.y)), (int)INT16_MIN, (int)INT16_MAX));
				rivals_cam.set_viewport(vp);
			}
		}
		else
		{
			math::matrix3 smoothed_rotation = look_at(camera_pos, camera_pos + lerped_forward * distance);
			memory->write<math::matrix3>(camera + Offsets::Camera::Rotation, smoothed_rotation);
		}
	}
	else {
		memory->write<math::matrix3>(camera + Offsets::Camera::Rotation, target_rot);
	}
}

// ============================================================================
// Silent Aim (PF only) - Camera Part rotation method
// Writes a look-at rotation matrix to Camera's child "Part" primitive.
// PF reads bullet direction from this Part, so it redirects shots without
// visibly moving the camera. The m[1][1]=0.01f trick prevents visual snap.
// ============================================================================
static void pf_claudeai_aimbot()
{
	if (!game::is_phantom_forces)
		return;

	if (aimbot::player.instance.address == 0 || game::datamodel.address == 0)
		return;

	std::uint64_t workspace = memory->read<std::uint64_t>(game::datamodel.address + Offsets::DataModel::Workspace);
	if (workspace == 0)
		return;

	std::uint64_t camera = memory->read<std::uint64_t>(workspace + Offsets::Workspace::CurrentCamera);
	if (camera == 0)
		return;

	rbx::instance_t camera_instance(camera);
	rbx::instance_t camera_part_inst = camera_instance.find_first_child("Part");
	if (camera_part_inst.address == 0)
		return;

	rbx::part_t camera_part(camera_part_inst.address);
	rbx::primitive_t cam_prim = camera_part.get_primitive();
	if (cam_prim.address == 0)
		return;

	math::vector3 camera_pos = memory->read<math::vector3>(camera + Offsets::Camera::Position);

	// Get target position using selected target part
	int target_part_to_use = settings::aimbot::target_part;
	if (settings::aimbot::air_part_enabled && aimbot::player.humanoid.address != 0 && is_jumping(aimbot::player))
		target_part_to_use = settings::aimbot::air_part;

	math::vector3 target_pos;
	bool found_part = false;

	switch (target_part_to_use)
	{
	case 1: found_part = bodyparts::get_part_position(aimbot::player, "Head", target_pos); break;
	case 2: found_part = bodyparts::get_part_position(aimbot::player, "HumanoidRootPart", target_pos); break;
	case 3: found_part = bodyparts::get_part_position(aimbot::player, "LeftArm", target_pos); break;
	case 4: found_part = bodyparts::get_part_position(aimbot::player, "RightArm", target_pos); break;
	case 5: found_part = bodyparts::get_part_position(aimbot::player, "LeftLeg", target_pos); break;
	case 6: found_part = bodyparts::get_part_position(aimbot::player, "RightLeg", target_pos); break;
	default:
	{
		std::vector<std::string> part_types = { "Head", "HumanoidRootPart", "LeftArm", "RightArm", "LeftLeg", "RightLeg" };
		float best_distance = FLT_MAX;
		for (const auto& pt : part_types)
		{
			math::vector3 pos;
			if (bodyparts::get_part_position(aimbot::player, pt, pos))
			{
				float dist = (pos - camera_pos).length();
				if (dist < best_distance)
				{
					best_distance = dist;
					target_pos = pos;
					found_part = true;
				}
			}
		}
		break;
	}
	}

	if (!found_part)
		return;

	if (std::isnan(target_pos.x) || std::isnan(target_pos.y) || std::isnan(target_pos.z) ||
		(target_pos.x == 0.0f && target_pos.y == 0.0f && target_pos.z == 0.0f))
		return;

	if (settings::aimbot::enable_prediction)
		target_pos = apply_prediction(aimbot::player, target_pos);

	// Head offset
	target_pos.y += settings::aimbot::ai_silent_y_offset;

	auto claudeai_look_at = [](const math::vector3& from, const math::vector3& to) -> math::matrix3
		{
			math::vector3 dir = to - from;
			float len = dir.length();
			if (len < 0.0001f) return math::matrix3::identity();
			math::vector3 forward = dir * (1.0f / len);

			math::vector3 world_up(0.0f, 1.0f, 0.0f);
			math::vector3 right = world_up.cross(forward);
			len = right.length();
			if (len < 0.0001f) return math::matrix3::identity();
			right = right * (1.0f / len);

			math::vector3 up = forward.cross(right);

			math::matrix3 r{};
			r.m[0][0] = -right.x;  r.m[0][1] = up.x;  r.m[0][2] = -forward.x;
			r.m[1][0] = right.y;  r.m[1][1] = up.y;  r.m[1][2] = -forward.y;
			r.m[2][0] = -right.z;  r.m[2][1] = up.z;  r.m[2][2] = -forward.z;
			return r;
		};

	math::matrix3 target_matrix = claudeai_look_at(camera_pos, target_pos);
	target_matrix.m[1][1] = 0.01f;

	memory->write<math::matrix3>(cam_prim.address + Offsets::Primitive::Rotation, target_matrix);

	std::this_thread::sleep_for(std::chrono::milliseconds(2));
}

static float get_world_distance_to_entity(const cache::entity_t& entity, cache::entity_t& local_player)
{
	auto target_it = entity.parts.find("HumanoidRootPart");
	if (target_it == entity.parts.end() || !target_it->second.address)
		target_it = entity.parts.find("Torso");
	if (target_it == entity.parts.end() || !target_it->second.address)
		target_it = entity.parts.find("Head");

	if (target_it == entity.parts.end() || !target_it->second.address)
	{
		return FLT_MAX;
	}

	rbx::part_t target_part_copy = target_it->second;
	rbx::primitive_t target_primitive = target_part_copy.get_primitive();

	if (!target_primitive.address)
	{
		// Try falling back to Head if primitive failed on root part
		auto head_it = entity.parts.find("Head");
		if (head_it != entity.parts.end() && head_it->second.address)
		{
			target_part_copy = head_it->second;
			target_primitive = target_part_copy.get_primitive();
		}

		if (!target_primitive.address)
			return FLT_MAX;
	}

	math::vector3 target_pos;
	try
	{
		target_pos = target_primitive.get_position();
	}
	catch (...)
	{
		return FLT_MAX;
	}

	math::vector3 local_pos{};
	bool local_valid = false;

	auto local_it = local_player.parts.find("HumanoidRootPart");
	if (local_it != local_player.parts.end() && local_it->second.address)
	{
		rbx::part_t local_part_copy = local_it->second;
		rbx::primitive_t local_primitive = local_part_copy.get_primitive();
		if (local_primitive.address)
		{
			try
			{
				local_pos = local_primitive.get_position();
				local_valid = true;
			}
			catch (...) {}
		}
	}

	if (!local_valid && game::datamodel.address != 0)
	{
		std::uint64_t workspace = memory->read<std::uint64_t>(game::datamodel.address + Offsets::DataModel::Workspace);
		if (workspace != 0)
		{
			std::uint64_t camera = memory->read<std::uint64_t>(workspace + Offsets::Workspace::CurrentCamera);
			if (camera != 0)
			{
				try
				{
					local_pos = memory->read<math::vector3>(camera + Offsets::Camera::Position);
					local_valid = true;
				}
				catch (...) {}
			}
		}
	}

	if (!local_valid)
	{
		return FLT_MAX;
	}

	if (std::isnan(local_pos.x) || std::isnan(local_pos.y) || std::isnan(local_pos.z) ||
		std::isnan(target_pos.x) || std::isnan(target_pos.y) || std::isnan(target_pos.z))
		return FLT_MAX;

	if ((local_pos.x == 0.0f && local_pos.y == 0.0f && local_pos.z == 0.0f) ||
		(target_pos.x == 0.0f && target_pos.y == 0.0f && target_pos.z == 0.0f))
		return FLT_MAX;

	return local_pos.distance(target_pos);
}

static bool entity_holds_katana(const cache::entity_t& entity)
{
	if (entity.tool_name.empty())
		return false;
	std::string lower = entity.tool_name;
	for (char& ch : lower)
		ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
	return lower.find("katana") != std::string::npos;
}

static bool is_entity_visible_to_camera(const cache::entity_t& entity, const math::vector3& camera_pos)
{
	if (camera_pos.x == 0.0f && camera_pos.y == 0.0f && camera_pos.z == 0.0f)
		return false;

	static const char* visibility_parts[] = { "Head", "HumanoidRootPart", "UpperTorso", "LowerTorso", "Torso" };

	for (const char* part_name : visibility_parts)
	{
		auto it = entity.parts.find(part_name);
		if (it == entity.parts.end() || !it->second.address)
			continue;

		try
		{
			rbx::part_t part{ it->second };
			rbx::primitive_t prim = part.get_primitive();
			if (!prim.address)
				continue;

			const math::vector3 pos = prim.get_position();
			if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z))
				continue;
			if (pos.x == 0.0f && pos.y == 0.0f && pos.z == 0.0f)
				continue;

			if (wallcheck->is_visible(camera_pos, pos))
				return true;
		}
		catch (...) {}
	}

	return false;
}

static cache::entity_t get_closest_player(const math::matrix4& view, const math::vector2& dims)
{
	cache::entity_t best_player{};
	float closest = FLT_MAX;
	g_scan_diag = aimbot_scan_diag_t{};

	std::vector<cache::entity_t> entities_snapshot;
	cache::entity_t local_player_snapshot;
	{
		std::lock_guard<std::mutex> lock(cache::mtx);
		entities_snapshot = cache::cached_players;
		local_player_snapshot = cache::cached_local_player;
	}

	// Do not scan/target anything while the local player is dead, knocked or
	// in the post-death spectate camera.
	if (cache::is_unavailable(local_player_snapshot))
		return best_player;

	// camera world position — read directly from Camera instance (same source as rest of aimbot)
	// NOTE: game::visengine view matrix is a projection matrix, NOT a pure view matrix;
	// decomposing camera world pos from it produces garbage. Read the position directly.
	math::vector3 wc_cam_pos{};
	if (game::camera != 0)
		wc_cam_pos = memory->read<math::vector3>(game::camera + Offsets::Camera::Position);

	// Throw away cached targets while the local player is dead or stuck in
	// spectate mode: aimbot must not scan or lock onto anyone in that state.
	if (cache::is_unavailable(local_player_snapshot))
	{
		g_scan_diag.skip_dead++;
		return best_player;
	}

	for (cache::entity_t& entity : entities_snapshot)
	{
		if (!entity.instance.address)
		{
			continue;
		}

		g_scan_diag.candidates++;

		if (entity.parts.empty())
		{
			g_scan_diag.skip_empty_parts++;
			continue;
		}

		if (entity.instance.address == local_player_snapshot.instance.address)
		{
			g_scan_diag.skip_self++;
			continue;
		}

		if (is_teammate(entity, local_player_snapshot))
		{
			g_scan_diag.skip_team++;
			continue;
		}

		if (settings::rage::is_whitelisted(entity.name))
		{
			g_scan_diag.skip_whitelist++;
			continue;
		}

		// Anti Katana: skip players holding the Katana so shots aren't fed into Deflect
		if (settings::aimbot::anti_katana && entity_holds_katana(entity))
		{
			g_scan_diag.skip_katana++;
			continue;
		}

		// Target filter: if a player is targeted, skip everyone else
		if (settings::rage::playerlist::enabled && !settings::rage::playerlist::target_name.empty() && entity.name != settings::rage::playerlist::target_name)
		{
			g_scan_diag.skip_playerlist++;
			continue;
		}

		// Always skip knocked/dead/downed players and bots, regardless of the
		// optional Knock Check / Health Check filters.
		if (cache::is_dead_or_knocked(entity))
		{
			g_scan_diag.skip_dead++;
			continue;
		}

		if (settings::aimbot::health_check_enabled && entity.health_known && entity.health < settings::aimbot::min_health)
		{
			g_scan_diag.skip_health++;
			continue;
		}

		if (settings::visuals::max_distance_enabled && local_player_snapshot.instance.address != 0)
		{
			float dist = get_world_distance_to_entity(entity, local_player_snapshot);
			if (dist > settings::visuals::max_distance)
			{
				g_scan_diag.skip_maxdist++;
				continue;
			}
		}

		if (local_player_snapshot.instance.address != 0)
		{
			float world_distance = get_world_distance_to_entity(entity, local_player_snapshot);
			if (world_distance == FLT_MAX)
			{
				g_scan_diag.skip_worlddist++;
				continue;
			}
		}

		// visible check gate: skip enemies fully obscured by map geometry
		// (wallbang overrides when silent aim is active). Check every common
		// body part so a visible head/torso is not rejected because the root
		// part happens to be occluded (e.g. behind low cover).
		// (local dead/spectating is handled before scanning)
		if (settings::aimbot::visible_check && !settings::silentaim::wallbang_enabled)
		{
			if (!is_entity_visible_to_camera(entity, wc_cam_pos))
			{
				g_scan_diag.skip_visible++;
				continue;
			}
		}

		float distance{};
		math::vector2 target_screen{};
		const bool sa_mode = (settings::aimbot::mode == 2);
		int fail_reason = 0;
		if (!get_target_point_for_entity(entity, view, dims, settings::aimbot::fov, distance, target_screen, sa_mode, &fail_reason))
		{
			if (fail_reason == 3)
				g_scan_diag.skip_fov++;
			else if (fail_reason == 2)
				g_scan_diag.skip_w2s++;
			else
				g_scan_diag.skip_target_part++;
			continue;
		}

		g_scan_diag.accepted++;
		if (distance < closest)
		{
			closest = distance;
			best_player = entity;
		}
	}

	std::vector<settings::custom_entities::custom_container_t> containers_snapshot;
	{
		std::lock_guard<std::mutex> lock(custom_entities::containers_mtx);
		containers_snapshot = settings::custom_entities::containers;
	}

	for (const auto& container : containers_snapshot)
	{
		if (!container.enabled) continue;

		for (const auto& custom_entity : container.entities)
		{
			if (!custom_entity.enabled) continue;
			if (!custom_entity.instance.address) continue;

			if (is_custom_entity_knocked(custom_entity))
				continue;

			if (custom_entity.root_part.position.x == 0 && custom_entity.root_part.position.y == 0 && custom_entity.root_part.position.z == 0)
				continue;

			std::vector<math::vector3> target_parts;

			if (custom_entity.head.part.address)
			{
				math::vector3 pos = custom_entity.head.position;
				if (pos.x != 0 || pos.y != 0 || pos.z != 0)
					target_parts.push_back(pos);
			}

			if (custom_entity.root_part.part.address)
			{
				math::vector3 pos = custom_entity.root_part.position;
				if (pos.x != 0 || pos.y != 0 || pos.z != 0)
					target_parts.push_back(pos);
			}

			if (target_parts.empty())
				continue;

			int hitbox_index = settings::aimbot::target_part - 1;
			if (hitbox_index >= static_cast<int>(target_parts.size()))
				hitbox_index = 0;

			math::vector3 target_pos = target_parts[hitbox_index];

			if (isnan(target_pos.x) || isnan(target_pos.y) || isnan(target_pos.z) ||
				(target_pos.x == 0 && target_pos.y == 0 && target_pos.z == 0))
				continue;

			std::uint64_t entity_key = custom_entity.instance.address;
			auto prev_pos_it = aimbot::previous_positions.find(entity_key);
			if (prev_pos_it != aimbot::previous_positions.end())
			{
				math::vector3 prev_pos = prev_pos_it->second;
				math::vector3 pos_diff = target_pos - prev_pos;
				float pos_change = std::sqrtf(pos_diff.x * pos_diff.x + pos_diff.y * pos_diff.y + pos_diff.z * pos_diff.z);
				if (pos_change < 0.01f)
				{
					target_pos = prev_pos;
				}
				else
				{
					aimbot::previous_positions[entity_key] = target_pos;
				}
			}
			else
			{
				aimbot::previous_positions[entity_key] = target_pos;
			}

			math::vector2 dimensions = game::visengine.get_dimensions();
			math::matrix4 view_matrix = game::visengine.get_viewmatrix();
			math::vector2 screen_pos;
			if (!game::visengine.world_to_screen(target_pos, screen_pos, dimensions, view_matrix))
				continue;

			if (screen_pos.x < 0 || screen_pos.y < 0 || screen_pos.x > dimensions.x || screen_pos.y > dimensions.y)
				continue;

			math::vector2 cursor_pos = { dimensions.x * 0.5f, dimensions.y * 0.5f };
			float distance_2d = sqrtf((screen_pos.x - cursor_pos.x) * (screen_pos.x - cursor_pos.x) +
				(screen_pos.y - cursor_pos.y) * (screen_pos.y - cursor_pos.y));

			if (settings::aimbot::use_fov && distance_2d > settings::aimbot::fov)
				continue;

			if (distance_2d < closest)
			{
				closest = distance_2d;
				best_player = cache::entity_t{};
				best_player.instance = custom_entity.instance;
				best_player.name = custom_entity.name;
				best_player.display_name = custom_entity.name;
				best_player.humanoid = rbx::humanoid_t{ 0 };
				best_player.rig_type = 0;
				best_player.team = 0;
				best_player.health = 0.0f;
				best_player.max_health = 0.0f;
				best_player.knocked = false;

				best_player.parts.clear();
				for (const auto& part_pair : custom_entity.parts)
				{
					if (part_pair.second.part.address != 0)
					{
						try
						{
							rbx::part_t part_copy = part_pair.second.part;
							rbx::primitive_t test_prim = part_copy.get_primitive();
							if (test_prim.address != 0)
							{
								best_player.parts[part_pair.first] = part_pair.second.part;
							}
						}
						catch (...)
						{
							continue;
						}
					}
				}
			}
		}
	}

	// Target hysteresis: prefer the current target if it's still in FOV
	// to prevent flickering between players every frame
	if (aimbot::last_target.instance.address != 0 &&
		best_player.instance.address != aimbot::last_target.instance.address)
	{
		float last_distance{};
		math::vector2 last_screen{};
		bool last_still_valid = false;

		// Check if last target is still in the entity list and within FOV
		for (cache::entity_t& entity : entities_snapshot)
		{
			if (entity.instance.address == aimbot::last_target.instance.address)
			{
				const bool filtered_by_playerlist =
					settings::rage::playerlist::enabled &&
					!settings::rage::playerlist::target_name.empty() &&
					entity.name != settings::rage::playerlist::target_name;
				if (!is_teammate(entity, local_player_snapshot) &&
					!settings::rage::is_whitelisted(entity.name) &&
					!filtered_by_playerlist &&
					!cache::is_dead_or_knocked(entity) &&
					!(settings::aimbot::health_check_enabled && entity.health_known && entity.health < settings::aimbot::min_health) &&
					!(settings::aimbot::anti_katana && entity_holds_katana(entity)) &&
					get_target_point_for_entity(entity, view, dims, settings::aimbot::fov, last_distance, last_screen, settings::aimbot::mode == 2))
				{
					last_still_valid = true;
					// Keep last target unless new one is significantly closer (30% threshold)
					if (best_player.instance.address == 0 || last_distance < closest * 1.3f)
					{
						best_player = entity;
					}
				}
				break;
			}
		}

		if (!last_still_valid)
		{
			// Also check custom entities
			for (const auto& container : containers_snapshot)
			{
				if (!container.enabled) continue;
				for (const auto& custom_entity : container.entities)
				{
					if (!custom_entity.enabled || !custom_entity.instance.address) continue;
					if (is_custom_entity_knocked(custom_entity)) continue;
					if (custom_entity.instance.address == aimbot::last_target.instance.address)
					{
						last_still_valid = true;
						break;
					}
				}
				if (last_still_valid) break;
			}
		}
	}

	return best_player;
}

static bool is_target_valid(const cache::entity_t& entity)
{
	if (cache::is_unavailable(cache::cached_local_player))
		return false;

	if (entity.instance.address == 0)
	{
		return false;
	}

	if (entity.instance.address == cache::cached_local_player.instance.address)
	{
		return false;
	}

	if (entity.parts.empty())
	{
		return false;
	}

	if (is_teammate(entity, cache::cached_local_player))
	{
		return false;
	}

	if (settings::rage::is_whitelisted(entity.name))
	{
		return false;
	}

	if (settings::aimbot::anti_katana && entity_holds_katana(entity))
	{
		return false;
	}

	if (cache::is_dead_or_knocked(entity))
	{
		return false;
	}

	if (settings::aimbot::health_check_enabled && entity.health_known && entity.health < settings::aimbot::min_health)
	{
		return false;
	}

	if (settings::visuals::max_distance_enabled && cache::cached_local_player.instance.address != 0)
	{
		float dist = get_world_distance_to_entity(entity, cache::cached_local_player);
		if (dist > settings::visuals::max_distance)
			return false;
	}

	return true;
}

void aimbot::run()
{
	using namespace std::chrono_literals;

	keybind::keybind_t aimbot_kb{};
	aimbot_kb.key = settings::aimbot::keybind;
	aimbot_kb.mode = static_cast<keybind::activation_mode>(settings::aimbot::activation_mode);

	static auto last_log = std::chrono::steady_clock::time_point{};
	char log_buffer[768];

	for (;;)
	{
		const auto now = std::chrono::steady_clock::now();
		const bool should_log = runtime_paths::LogsEnabled() &&
			(last_log.time_since_epoch().count() == 0 || now - last_log >= std::chrono::milliseconds(1000));
		if (should_log)
			last_log = now;

		if (!settings::aimbot::enabled)
		{
			aimbot::sticky_target = cache::entity_t{};
			aimbot::last_target = cache::entity_t{};
			if (s_cam_scriptable_set && game::camera != 0) {
				try {
					memory->write<int>(game::camera + Offsets::Camera::CameraType,
						s_cam_orig_type != -1 ? s_cam_orig_type : 0);
				}
				catch (...) {}
				s_cam_scriptable_set = false;
				s_cam_orig_type = -1;
			}
			if (should_log)
			{
				snprintf(log_buffer, sizeof(log_buffer), "enabled=0 active=0 key=%d mode=%d teamcheck=%d",
					settings::aimbot::keybind, settings::aimbot::mode, settings::aimbot::teamcheck ? 1 : 0);
				aimbot_log(log_buffer);
			}
			Sleep(1);
			continue;
		}

		aimbot_kb.key = settings::aimbot::keybind;
		aimbot_kb.mode = static_cast<keybind::activation_mode>(settings::aimbot::activation_mode);

		if (aimbot_kb.key != 0 && !keybind::is_active(aimbot_kb))
		{
			// Signal camera_aimbot to reseed its smooth state — prevents the
			// unnatural angle jump when the keybind is pressed again.
			if (settings::aimbot::mode == 1)
				g_cam_reset = true;

			aimbot::sticky_target = cache::entity_t{};
			aimbot::player = cache::entity_t{};
			aimbot::last_target = cache::entity_t{};

			// Restore Rivals viewport when camera+smooth aim is released
			if (settings::aimbot::mode == 1 && settings::aimbot::smoothing &&
				game::datamodel.address && game::camera != 0)
			{
				std::uint64_t game_id_r = memory->read<std::uint64_t>(
					game::datamodel.address + Offsets::DataModel::GameId);
				if (game_id_r == 6035872082)
				{
					math::vector2 restore_dims = game::visengine.get_dimensions();
					rbx::camera_t restore_cam{ game::camera };
					rbx::vector2int16 vp_reset;
					vp_reset.x = static_cast<int16_t>(restore_dims.x);
					vp_reset.y = static_cast<int16_t>(restore_dims.y);
					restore_cam.set_viewport(vp_reset);
				}
			}

			if (settings::aimbot::mode == 1 && s_cam_scriptable_set && game::camera != 0) {
				try {
					memory->write<int>(game::camera + Offsets::Camera::CameraType,
						s_cam_orig_type != -1 ? s_cam_orig_type : 0);
				}
				catch (...) {}
				s_cam_scriptable_set = false;
				s_cam_orig_type = -1;
			}

			if (should_log)
			{
				snprintf(log_buffer, sizeof(log_buffer),
					"enabled=1 active=0 key=%d mode=%d teamcheck=%d target=-",
					settings::aimbot::keybind, settings::aimbot::mode, settings::aimbot::teamcheck ? 1 : 0);
				aimbot_log(log_buffer);
			}

			Sleep(1);
			continue;
		}

		// Local player dead/spectating: do not set Scriptable camera, scan
		// targets, or keep a stale sticky target while waiting to respawn.
		{
			cache::entity_t local_state{};
			{
				std::lock_guard<std::mutex> lock(cache::mtx);
				local_state = cache::cached_local_player;
			}
			if (cache::is_unavailable(local_state))
			{
				if (settings::aimbot::mode == 1)
					g_cam_reset = true;
				aimbot::sticky_target = cache::entity_t{};
				aimbot::player = cache::entity_t{};
				aimbot::last_target = cache::entity_t{};
				if (settings::aimbot::mode == 1 && s_cam_scriptable_set && game::camera != 0) {
					try {
						memory->write<int>(game::camera + Offsets::Camera::CameraType,
							s_cam_orig_type != -1 ? s_cam_orig_type : 0);
					}
					catch (...) {}
					s_cam_scriptable_set = false;
					s_cam_orig_type = -1;
				}
				if (should_log)
				{
					snprintf(log_buffer, sizeof(log_buffer),
						"enabled=1 active=1 key=%d mode=%d teamcheck=%d target=- local_dead=%d local_spectating=%d",
						settings::aimbot::keybind, settings::aimbot::mode, settings::aimbot::teamcheck ? 1 : 0,
						cache::is_dead_or_knocked(local_state) ? 1 : 0, local_state.spectating ? 1 : 0);
					aimbot_log(log_buffer);
				}
				std::this_thread::sleep_for(std::chrono::milliseconds(2));
				continue;
			}
		}

		// Camera mode: set CameraType=Scriptable once on activation so Roblox's
		// CameraModule doesn't fight our writes — and stays frozen on deactivation.
		if (settings::aimbot::mode == 1 && !s_cam_scriptable_set && game::camera != 0) {
			try {
				s_cam_orig_type = memory->read<int>(game::camera + Offsets::Camera::CameraType);
				memory->write<int>(game::camera + Offsets::Camera::CameraType, 6); // Scriptable
				s_cam_scriptable_set = true;
			}
			catch (...) {}
		}

		math::matrix4 view = game::visengine.get_viewmatrix();
		math::vector2 dims = game::visengine.get_dimensions();

		cache::entity_t player{};

		if (settings::aimbot::sticky_aim && aimbot::sticky_target.instance.address != 0)
		{
			cache::entity_t refreshed_target{};
			bool target_found = false;
			{
				std::lock_guard<std::mutex> lock(cache::mtx);
				for (const auto& entity : cache::cached_players)
				{
					if (entity.instance.address == aimbot::sticky_target.instance.address)
					{
						refreshed_target = entity;
						target_found = true;
						break;
					}
				}
			}

			if (!target_found)
			{
				std::vector<settings::custom_entities::custom_container_t> containers_snapshot;
				{
					std::lock_guard<std::mutex> lock(custom_entities::containers_mtx);
					containers_snapshot = settings::custom_entities::containers;
				}

				for (const auto& container : containers_snapshot)
				{
					if (!container.enabled) continue;

					for (const auto& custom_entity : container.entities)
					{
						if (!custom_entity.enabled) continue;
						if (custom_entity.instance.address != aimbot::sticky_target.instance.address) continue;

						if (is_custom_entity_knocked(custom_entity))
							continue;

						if (custom_entity.root_part.position.x == 0 && custom_entity.root_part.position.y == 0 && custom_entity.root_part.position.z == 0)
							continue;

						refreshed_target = cache::entity_t{};
						refreshed_target.instance = custom_entity.instance;
						refreshed_target.name = custom_entity.name;
						refreshed_target.display_name = custom_entity.name;
						refreshed_target.humanoid = rbx::humanoid_t{ 0 };
						refreshed_target.rig_type = 0;
						refreshed_target.team = 0;
						refreshed_target.health = 0.0f;
						refreshed_target.max_health = 0.0f;
						refreshed_target.knocked = false;

						for (const auto& part_pair : custom_entity.parts)
						{
							if (part_pair.second.part.address != 0)
							{
								try
								{
									rbx::part_t part_copy = part_pair.second.part;
									rbx::primitive_t test_prim = part_copy.get_primitive();
									if (test_prim.address != 0)
									{
										refreshed_target.parts[part_pair.first] = part_pair.second.part;
									}
								}
								catch (...)
								{
									continue;
								}
							}
						}

						target_found = true;
						break;
					}

					if (target_found)
						break;
				}
			}

			bool sticky_valid = false;
			if (target_found)
			{
				if (is_target_valid(refreshed_target))
				{
					player = refreshed_target;
					aimbot::sticky_target = refreshed_target;
					sticky_valid = true;
				}
			}

			if (!sticky_valid)
			{
				// Drop invalid, knocked/dead, or removed sticky targets and immediately
				// reacquire the closest valid target in this same tick.
				aimbot::sticky_target = cache::entity_t{};
				aimbot::player = cache::entity_t{};
			}
		}

		if (player.instance.address == 0)
		{
			player = get_closest_player(view, dims);
			if (settings::aimbot::sticky_aim && player.instance.address != 0)
			{
				aimbot::sticky_target = player;
			}
		}
		if (player.instance.address == 0)
		{
			aimbot::player = cache::entity_t{};
			aimbot::sticky_target = cache::entity_t{};
			aimbot::last_target = cache::entity_t{};
			if (should_log)
			{
				POINT cursor{};
				GetCursorPos(&cursor);
				snprintf(log_buffer, sizeof(log_buffer),
					"enabled=1 active=1 key=%d mode=%d teamcheck=%d target=- use_fov=%d fov=%.0f vis_chk=%d cursor=%ld,%ld center=%.0f,%.0f cand=%d empty=%d self=%d team=%d dead=%d health=%d dist=%d world=%d vis=%d tp=%d fov_skip=%d w2s=%d acc=%d",
					settings::aimbot::keybind, settings::aimbot::mode, settings::aimbot::teamcheck ? 1 : 0,
					settings::aimbot::use_fov ? 1 : 0, settings::aimbot::fov,
					settings::aimbot::visible_check ? 1 : 0,
					cursor.x, cursor.y,
					game::window_offset_x + dims.x * 0.5f, game::window_offset_y + dims.y * 0.5f,
					g_scan_diag.candidates, g_scan_diag.skip_empty_parts, g_scan_diag.skip_self,
					g_scan_diag.skip_team, g_scan_diag.skip_dead, g_scan_diag.skip_health,
					g_scan_diag.skip_maxdist, g_scan_diag.skip_worlddist, g_scan_diag.skip_visible,
					g_scan_diag.skip_target_part, g_scan_diag.skip_fov, g_scan_diag.skip_w2s,
					g_scan_diag.accepted);
				aimbot_log(log_buffer);
			}
			Sleep(1);
			continue;
		}

		aimbot::player = player;
		aimbot::last_target = player;

		if (should_log)
		{
			cache::entity_t local_snapshot;
			{
				std::lock_guard<std::mutex> lock(cache::mtx);
				local_snapshot = cache::cached_local_player;
			}
			snprintf(log_buffer, sizeof(log_buffer),
				"enabled=1 active=1 key=%d mode=%d teamcheck=%d target=%s target_team=%llu target_team_name=%s local_team=%llu same_team=%d target_health=%.0f use_fov=%d fov=%.0f visible_check=%d",
				settings::aimbot::keybind, settings::aimbot::mode, settings::aimbot::teamcheck ? 1 : 0,
				player.name.empty() ? "-" : player.name.c_str(),
				static_cast<unsigned long long>(player.team),
				player.team_name.empty() ? "-" : player.team_name.c_str(),
				static_cast<unsigned long long>(local_snapshot.team),
				cache::is_same_team(player, local_snapshot) ? 1 : 0,
				player.health,
				settings::aimbot::use_fov ? 1 : 0, static_cast<double>(settings::aimbot::fov),
				settings::aimbot::visible_check ? 1 : 0);
			aimbot_log(log_buffer);
		}

		// Safety net: never keep aiming at a knocked/dead/downed target in any mode.
		// Cached fields are stable (no rapid toggle that would thrash g_cam_reset).
		if (cache::is_dead_or_knocked(player))
		{
			aimbot::player = cache::entity_t{};
			aimbot::sticky_target = cache::entity_t{};
			aimbot::last_target = cache::entity_t{};
			Sleep(1);
			continue;
		}

		std::vector<std::uint64_t> entities_to_keep;
		entities_to_keep.push_back(player.instance.address);
		if (aimbot::sticky_target.instance.address != 0)
		{
			entities_to_keep.push_back(aimbot::sticky_target.instance.address);
		}

		{
			std::lock_guard<std::mutex> lock(cache::mtx);
			for (const auto& entity : cache::cached_players)
			{
				if (entity.instance.address != 0)
				{
					entities_to_keep.push_back(entity.instance.address);
				}
			}
		}

		{
			std::lock_guard<std::mutex> lock(custom_entities::containers_mtx);
			for (const auto& container : settings::custom_entities::containers)
			{
				for (const auto& custom_entity : container.entities)
				{
					if (custom_entity.instance.address != 0)
					{
						entities_to_keep.push_back(custom_entity.instance.address);
					}
				}
			}
		}

		auto it = aimbot::previous_positions.begin();
		while (it != aimbot::previous_positions.end())
		{
			bool found = false;
			for (std::uint64_t addr : entities_to_keep)
			{
				if (it->first == addr)
				{
					found = true;
					break;
				}
			}
			if (!found)
			{
				it = aimbot::previous_positions.erase(it);
			}
			else
			{
				++it;
			}
		}

		if (settings::aimbot::mode == 0)
		{
			mouse_aimbot();
		}
		else if (settings::aimbot::mode == 1)
		{
			camera_aimbot();
		}
		else if (settings::aimbot::mode == 2)
		{
			pf_claudeai_aimbot();
		}

		if (settings::aimbot::mode == 0 || settings::aimbot::smoothing || settings::menu::performance_mode)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	}
}