#include "esp.h"
#include "parser/meshparser.h"

#include <vector>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>

#include <imgui/imgui.h>
#include <imgui/imgui_internal.h>
#include <clipper2/clipper.h>

#include <settings.h>
#include <game/game.h>
#include <cache/cache.h>
#include <cache/custom_entities/custom_entities.h>
#include <cache/bodyparts/bodyparts.h>
#include <render/render.h>
#include <memory/memory.h>
#include <offsets/offsets.hpp>
#include <wallcheck/wallcheck.h>
#include "../../font/config/font_config.h"
#include <features/avatarmanager/avatarmanager.h>

// ── water ripple esp ──────────────────────────────────────────────────────────
#include <chrono>

namespace water_ripple
{
	struct ripple_t
	{
		math::vector3 world_pos;   // foot position when spawned
		float elapsed;             // seconds since spawn
		static constexpr float lifetime = 1.2f;  // total ripple duration
		static constexpr float max_radius = 40.f; // screen-space max radius (px)
	};

	// per-player: last known world pos + last spawn time
	struct player_state_t
	{
		math::vector3 last_pos{};
		float         last_spawn{ -999.f };
		bool          initialized{ false };
	};

	static std::unordered_map<uint64_t, player_state_t> player_states;
	static std::vector<ripple_t>                        active_ripples;

	// seconds since program start — cheap monotonic timer
	static float now()
	{
		using namespace std::chrono;
		static const auto start = steady_clock::now();
		return duration<float>(steady_clock::now() - start).count();
	}

	void update_and_draw(
		ImDrawList* draw,
		const std::vector<cache::entity_t>& snapshot,
		const math::vector2& dims,
		const math::matrix4& view)
	{
		if (!settings::visuals::water_ripple) return;

		constexpr float MOVE_THRESHOLD = 0.8f; // studs — spawn on movement
		constexpr float SPAWN_COOLDOWN = 0.25f; // seconds between spawns per player
		const float t = now();

		// 1. scan players, spawn ripples at their feet when they move
		for (const cache::entity_t& entity : snapshot)
		{
			if (entity.instance.address == 0) continue;

			auto hrp_it = entity.parts.find("HumanoidRootPart");
			if (hrp_it == entity.parts.end() || !hrp_it->second.address) continue;

			rbx::primitive_t prim = hrp_it->second.get_primitive();
			if (!prim.address) continue;

			math::vector3 pos = prim.get_position();
			if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z)) continue;

			// foot position = center Y minus a fixed half-height offset
			math::vector3 foot{ pos.x, pos.y - 3.0f, pos.z };

			uint64_t key = entity.instance.address;
			auto& ps = player_states[key];

			if (!ps.initialized)
			{
				ps.last_pos = foot;
				ps.initialized = true;
				continue;
			}

			float dx = foot.x - ps.last_pos.x;
			float dz = foot.z - ps.last_pos.z;
			float dist_moved = std::sqrtf(dx * dx + dz * dz);

			if (dist_moved > MOVE_THRESHOLD && (t - ps.last_spawn) > SPAWN_COOLDOWN)
			{
				ripple_t r{};
				r.world_pos = foot;
				r.elapsed = 0.f;
				active_ripples.push_back(r);
				ps.last_spawn = t;
				ps.last_pos = foot;
			}
			else if (dist_moved > MOVE_THRESHOLD)
			{
				ps.last_pos = foot;
			}
		}

		// 2. advance elapsed, cull dead, draw survivors
		const float dt = ImGui::GetIO().DeltaTime;

		ImU32 base_col = IM_COL32(
			static_cast<int>(settings::visuals::water_ripple_color[0] * 255.f),
			static_cast<int>(settings::visuals::water_ripple_color[1] * 255.f),
			static_cast<int>(settings::visuals::water_ripple_color[2] * 255.f),
			255);

		auto it = active_ripples.begin();
		while (it != active_ripples.end())
		{
			it->elapsed += dt;
			if (it->elapsed >= ripple_t::lifetime) { it = active_ripples.erase(it); continue; }

			// project foot position to screen
			math::vector2 screen{};
			if (!game::visengine.world_to_screen(it->world_pos, screen, dims, view)) { ++it; continue; }

			float progress = it->elapsed / ripple_t::lifetime; // 0→1

			// draw 3 concentric rings with staggered phase
			for (int ring = 0; ring < 3; ++ring)
			{
				float phase = progress - ring * 0.18f; // stagger each ring
				if (phase <= 0.f || phase >= 1.f) continue;

				float radius = phase * ripple_t::max_radius;
				float alpha = (1.f - phase) * (1.f - phase); // quadratic fade

				ImU32 col = (base_col & 0x00FFFFFF) | (static_cast<ImU32>(alpha * 255.f) << 24);
				float thickness = 1.5f - phase * 0.8f; // thin out as it expands

				draw->AddCircle(ImVec2(screen.x, screen.y), radius, col,
					32, thickness);
			}

			++it;
		}
	}
} // namespace water_ripple
// ─────────────────────────────────────────────────────────────────────────────


namespace helper
{
	__forceinline float clamp(float value, float min_val, float max_val)
	{
		return value < min_val ? min_val : (value > max_val ? max_val : value);
	}

	__forceinline ImU32 apply_opacity(ImU32 color, float opacity)
	{
		ImU32 r = (color >> 0) & 0xFF;
		ImU32 g = (color >> 8) & 0xFF;
		ImU32 b = (color >> 16) & 0xFF;
		ImU32 a = (color >> 24) & 0xFF;
		a = static_cast<ImU32>(a * opacity);
		return IM_COL32(r, g, b, a);
	}

	__forceinline ImU32 color_with_opacity(float r, float g, float b, float a, float opacity)
	{
		return IM_COL32(
			static_cast<int>(r * 255.f),
			static_cast<int>(g * 255.f),
			static_cast<int>(b * 255.f),
			static_cast<int>(a * opacity * 255.f)
		);
	}

	__forceinline void draw_text_outlined(ImDrawList* draw, ImFont* font, float font_size, ImVec2 pos, ImU32 col, const char* text_begin, const char* text_end = nullptr)
	{
		pos.x = roundf(pos.x);
		pos.y = roundf(pos.y);

		ImU32 outline_col = IM_COL32(0, 0, 0, 255);

		ImDrawListFlags old_flags = draw->Flags;
		draw->Flags &= ~ImDrawListFlags_AntiAliasedLines;

		const char* text_end_ptr = text_end ? text_end : text_begin + std::strlen(text_begin);
		int text_len = static_cast<int>(text_end_ptr - text_begin);

		if (text_len == 0)
			return;

		float current_x = pos.x;
		for (int i = 0; i < text_len; i++)
		{
			const char* char_begin = text_begin + i;
			const char* char_end = text_begin + i + 1;

			for (int x = -1; x <= 1; x++)
			{
				for (int y = -1; y <= 1; y++)
				{
					if (x == 0 && y == 0)
					{
						continue;
					}
					draw->AddText(font, font_size, ImVec2(current_x + x, pos.y + y), outline_col, char_begin, char_end);
				}
			}

			float char_width = font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, char_begin, char_end).x;
			draw->AddText(font, font_size, ImVec2(current_x, pos.y), col, char_begin, char_end);
			current_x += char_width;
		}

		draw->Flags = old_flags;
	}

	__forceinline void draw_text_blended(ImDrawList* draw, ImFont* font, float font_size, ImVec2 pos, ImU32 col_start, ImU32 col_end, const char* text_begin, const char* text_end = nullptr)
	{
		pos.x = roundf(pos.x);
		pos.y = roundf(pos.y);

		ImU32 outline_col = IM_COL32(0, 0, 0, 255);

		ImDrawListFlags old_flags = draw->Flags;
		draw->Flags &= ~ImDrawListFlags_AntiAliasedLines;

		const char* text_end_ptr = text_end ? text_end : text_begin + std::strlen(text_begin);
		int text_len = static_cast<int>(text_end_ptr - text_begin);

		if (text_len == 0)
			return;

		float start_r = static_cast<float>((col_start >> 0) & 0xFF);
		float start_g = static_cast<float>((col_start >> 8) & 0xFF);
		float start_b = static_cast<float>((col_start >> 16) & 0xFF);
		float start_a = static_cast<float>((col_start >> 24) & 0xFF);

		float end_r = static_cast<float>((col_end >> 0) & 0xFF);
		float end_g = static_cast<float>((col_end >> 8) & 0xFF);
		float end_b = static_cast<float>((col_end >> 16) & 0xFF);
		float end_a = static_cast<float>((col_end >> 24) & 0xFF);

		float current_x = pos.x;
		for (int i = 0; i < text_len; i++)
		{
			float t = text_len > 1 ? static_cast<float>(i) / static_cast<float>(text_len - 1) : 0.0f;

			float r = start_r + (end_r - start_r) * t;
			float g = start_g + (end_g - start_g) * t;
			float b = start_b + (end_b - start_b) * t;
			float a = start_a + (end_a - start_a) * t;

			ImU32 char_col = IM_COL32(static_cast<int>(r), static_cast<int>(g), static_cast<int>(b), static_cast<int>(a));

			const char* char_begin = text_begin + i;
			const char* char_end = text_begin + i + 1;

			for (int x = -1; x <= 1; x++)
			{
				for (int y = -1; y <= 1; y++)
				{
					if (x == 0 && y == 0)
					{
						continue;
					}
					draw->AddText(font, font_size, ImVec2(current_x + x, pos.y + y), outline_col, char_begin, char_end);
				}
			}

			float char_width = font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, char_begin, char_end).x;
			draw->AddText(font, font_size, ImVec2(current_x, pos.y), char_col, char_begin, char_end);
			current_x += char_width + 1.0f;
		}

		draw->Flags = old_flags;
	}

	__forceinline void box(ImVec2& c1, ImVec2& c2, ImU32 color)
	{
		c1.x = roundf(c1.x);
		c1.y = roundf(c1.y);
		c2.x = roundf(c2.x);
		c2.y = roundf(c2.y);

		ImDrawList* draw = ImGui::GetBackgroundDrawList();
		draw->Flags &= ImDrawListFlags_AntiAliasedLines;

		ImRect rect(c1.x, c1.y, c1.x + c2.x, c1.y + c2.y);
		ImVec2 shadow = { cosf(0.f) * 2.f, sinf(0.f) * 2.f };

		draw->AddRect(rect.Min, rect.Max, IM_COL32(0, 0, 0, color >> 24));
		draw->AddRect({ rect.Min.x - 1.f, rect.Min.y - 1.f }, { rect.Max.x + 1.f, rect.Max.y + 1.f }, color);
		draw->AddRect({ rect.Min.x - 2.f, rect.Min.y - 2.f }, { rect.Max.x + 2.f, rect.Max.y + 2.f }, IM_COL32(0, 0, 0, color >> 24));
	}

	__forceinline void corner_box(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 col, float thickness = 1.f)
	{
		float x1 = roundf(min.x) - 1;
		float y1 = roundf(min.y) - 1;
		float x2 = roundf(max.x) + 1;
		float y2 = roundf(max.y) + 1;

		ImU32 outline_col = IM_COL32(0, 0, 0, 255);

		float box_width = x2 - x1;
		float box_height = y2 - y1;
		float length = (std::min)(box_width * 0.3f, box_height * 0.3f);
		length = (std::max)(length, 5.f);
		length = (std::min)(length, 15.f);

		float x1_len = roundf(x1 + length);
		float y1_len = roundf(y1 + length);
		float x2_len = roundf(x2 - length);
		float y2_len = roundf(y2 - length);

		draw->AddRectFilled(ImVec2(x1 - 1.f, y1 - 1.f), ImVec2(x1_len + 1.f, y1 + thickness + 1.f), outline_col);
		draw->AddRectFilled(ImVec2(x1 - 1.f, y1 - 1.f), ImVec2(x1 + thickness + 1.f, y1_len + 1.f), outline_col);

		draw->AddRectFilled(ImVec2(x2_len - 1.f, y1 - 1.f), ImVec2(x2 + 1.f, y1 + thickness + 1.f), outline_col);
		draw->AddRectFilled(ImVec2(x2 - thickness - 1.f, y1 - 1.f), ImVec2(x2 + 1.f, y1_len + 1.f), outline_col);

		draw->AddRectFilled(ImVec2(x1 - 1.f, y2 - thickness - 1.f), ImVec2(x1_len + 1.f, y2 + 1.f), outline_col);
		draw->AddRectFilled(ImVec2(x1 - 1.f, y2_len - 1.f), ImVec2(x1 + thickness + 1.f, y2 + 1.f), outline_col);

		draw->AddRectFilled(ImVec2(x2_len - 1.f, y2 - thickness - 1.f), ImVec2(x2 + 1.f, y2 + 1.f), outline_col);
		draw->AddRectFilled(ImVec2(x2 - thickness - 1.f, y2_len - 1.f), ImVec2(x2 + 1.f, y2 + 1.f), outline_col);

		draw->AddRectFilled(ImVec2(x1, y1), ImVec2(x1_len, y1 + thickness), col);
		draw->AddRectFilled(ImVec2(x1, y1), ImVec2(x1 + thickness, y1_len), col);

		draw->AddRectFilled(ImVec2(x2_len, y1), ImVec2(x2, y1 + thickness), col);
		draw->AddRectFilled(ImVec2(x2 - thickness, y1), ImVec2(x2, y1_len), col);

		draw->AddRectFilled(ImVec2(x1, y2 - thickness), ImVec2(x1_len, y2), col);
		draw->AddRectFilled(ImVec2(x1, y2_len), ImVec2(x1 + thickness, y2), col);

		draw->AddRectFilled(ImVec2(x2_len, y2 - thickness), ImVec2(x2, y2), col);
		draw->AddRectFilled(ImVec2(x2 - thickness, y2_len), ImVec2(x2, y2), col);
	}

	inline float cross_product_2d(const ImVec2& O, const ImVec2& A, const ImVec2& B) {
		return (A.x - O.x) * (B.y - O.y) - (A.y - O.y) * (B.x - O.x);
	}

	inline float distance_sq(const ImVec2& A, const ImVec2& B) {
		return (A.x - B.x) * (A.x - B.x) + (A.y - B.y) * (A.y - B.y);
	}

	inline std::vector<ImVec2> convex_hull(const std::vector<ImVec2>& points) {
		if (points.size() <= 3) return points;

		std::vector<ImVec2> working_points = points;

		auto it = std::min_element(working_points.begin(), working_points.end(), [](const ImVec2& a, const ImVec2& b) {
			return (a.y < b.y) || (a.y == b.y && a.x < b.x);
			});

		std::swap(working_points[0], *it);
		ImVec2 p0 = working_points[0];

		std::sort(working_points.begin() + 1, working_points.end(), [&p0](const ImVec2& a, const ImVec2& b) {
			float cross = cross_product_2d(p0, a, b);
			return (cross > 0) || (cross == 0 && distance_sq(p0, a) < distance_sq(p0, b));
			});

		std::vector<ImVec2> hull;
		hull.push_back(working_points[0]);
		hull.push_back(working_points[1]);

		for (size_t i = 2; i < working_points.size(); i++) {
			while (hull.size() > 1 && cross_product_2d(hull[hull.size() - 2], hull.back(), working_points[i]) <= 0) {
				hull.pop_back();
			}
			hull.push_back(working_points[i]);
		}

		return hull;
	}
}

struct render_cache_entry
{
	struct part_entry_t
	{
		math::vector3 last_pos{};
		math::matrix3 last_rot{};
		math::vector3 last_size{};
		math::matrix4 last_view{};
		math::vector2 last_dims{};
		uint64_t frame_updated = 0;
		bool has_cached_projection = false;
		std::vector<ImVec2> cached_projected_points;
		std::vector<ImVec2> hull;
	};

	std::unordered_map<std::string, part_entry_t> parts;
	uint64_t last_mesh_update_frame = 0;
	uint64_t last_union_frame = 0;
	bool has_valid_union = false;
	Clipper2Lib::Paths64 cached_union_result;
};

static std::unordered_map<uint64_t, render_cache_entry> g_render_cache;

struct health_smooth_state_t
{
	float smooth_health = 0.0f;
	float smooth_armor = 0.0f;
};

static std::unordered_map<uint64_t, health_smooth_state_t> g_health_smooth_states;

struct esp_fade_state_t
{
	float box_opacity = 0.0f;
	float box_fill_opacity = 0.0f;
	float name_opacity = 0.0f;
	float healthbar_opacity = 0.0f;
	float health_percent_opacity = 0.0f;
	float armorbar_opacity = 0.0f;
	float distance_opacity = 0.0f;
	float tool_opacity = 0.0f;
	float flags_opacity = 0.0f;
	float chams_opacity = 0.0f;
	float client_box_opacity = 0.0f;
	float client_box_fill_opacity = 0.0f;
	float client_name_opacity = 0.0f;
	float client_healthbar_opacity = 0.0f;
	float client_health_percent_opacity = 0.0f;
	float client_armorbar_opacity = 0.0f;
	float client_distance_opacity = 0.0f;
	float client_tool_opacity = 0.0f;
	float client_flags_opacity = 0.0f;
	float client_chams_opacity = 0.0f;
	// ESP Tracers
	float tracer_opacity = 0.0f;
	float client_tracer_opacity = 0.0f;
	// Glow ESP
	float glow_opacity = 0.0f;
};

static esp_fade_state_t g_esp_fade_state;

static float update_fade_opacity(float current_opacity, bool enabled, float fade_in_speed, float fade_out_speed)
{
	float target_opacity = enabled ? 1.0f : 0.0f;
	float speed = enabled ? fade_in_speed : fade_out_speed;
	float delta_time = ImGui::GetIO().DeltaTime;

	if (current_opacity < target_opacity)
	{
		current_opacity += speed * delta_time;
		if (current_opacity > target_opacity)
			current_opacity = target_opacity;
	}
	else if (current_opacity > target_opacity)
	{
		current_opacity -= speed * delta_time;
		if (current_opacity < target_opacity)
			current_opacity = target_opacity;
	}

	return current_opacity;
}

static math::vector3 visual_corners[8] =
{
	{-1, -1, -1}, {1, -1, -1}, {-1, 1, -1}, {1, 1, -1},
	{-1, -1, 1}, {1, -1, 1}, {-1, 1, 1}, {1, 1, 1}
};

static bool is_valid_r15_body_part(const std::string& part_name)
{
	return part_name == "Head" ||
		part_name == "UpperTorso" ||
		part_name == "LowerTorso" ||
		part_name == "LeftUpperArm" ||
		part_name == "LeftLowerArm" ||
		part_name == "LeftHand" ||
		part_name == "RightUpperArm" ||
		part_name == "RightLowerArm" ||
		part_name == "RightHand" ||
		part_name == "LeftUpperLeg" ||
		part_name == "LeftLowerLeg" ||
		part_name == "LeftFoot" ||
		part_name == "RightUpperLeg" ||
		part_name == "RightLowerLeg" ||
		part_name == "RightFoot";
}

static bool is_valid_r6_body_part(const std::string& part_name)
{
	return part_name == "Head" ||
		part_name == "Torso" ||
		part_name == "Left Arm" ||
		part_name == "Right Arm" ||
		part_name == "Left Leg" ||
		part_name == "Right Leg";
}

static bool is_body_part(const std::string& part_name, bool is_r15)
{
	if (is_r15)
		return is_valid_r15_body_part(part_name);
	return is_valid_r6_body_part(part_name);
}

static bool render_highlight_chams(const cache::entity_t& entity, const math::matrix4& view, const math::vector2& dims,
	ImU32 fill_col, ImU32 outline_col, ImDrawList* draw)
{
	struct projected_part_t
	{
		std::string name;
		std::vector<ImVec2> points;
	};

	std::vector<projected_part_t> projected_parts;
	projected_parts.reserve(entity.parts.size());

	bool is_r15 = bodyparts::is_r15(entity);

	for (const auto& pair : entity.parts)
	{
		const std::string& part_name = pair.first;
		rbx::part_t part = pair.second;

		if (!part.address || part_name == "HumanoidRootPart")
			continue;

		if (is_r15 && !is_valid_r15_body_part(part_name))
			continue;

		rbx::primitive_t prim = part.get_primitive();
		if (!prim.address)
			continue;

		math::vector3 size = prim.get_size();
		if (size.x == 0.f && size.y == 0.f && size.z == 0.f)
			continue;

		math::vector3 pos = prim.get_position();
		math::matrix3 rot = prim.get_rotation();

		std::vector<ImVec2> projected;
		projected.reserve(8);

		for (const math::vector3& lc : visual_corners)
		{
			math::vector3 world = pos + rot * math::vector3{
				lc.x * size.x * 0.5f,
				lc.y * size.y * 0.5f,
				lc.z * size.z * 0.5f
			};

			math::vector2 screen{};
			if (game::visengine.world_to_screen(world, screen, dims, view))
			{
				if (screen.x > 0 && screen.y > 0 && screen.x < dims.x && screen.y < dims.y)
					projected.emplace_back(screen.x, screen.y);
			}
		}

		if (!projected.empty())
		{
			projected_parts.push_back({ part_name, std::move(projected) });
		}
	}

	if (projected_parts.empty())
		return false;

	ImDrawListFlags old_flags = draw->Flags;
	draw->Flags &= ~ImDrawListFlags_AntiAliasedLines;

	for (auto& projected : projected_parts)
	{
		auto hull = helper::convex_hull(projected.points);
		if (hull.empty())
			continue;

		draw->AddConvexPolyFilled(hull.data(), static_cast<int>(hull.size()), fill_col);
		if (settings::visuals::chams_outline_enabled && (outline_col & 0xFF000000) != 0)
			draw->AddPolyline(hull.data(), static_cast<int>(hull.size()), outline_col, ImDrawFlags_Closed, 1.0f);
	}

	draw->Flags = old_flags;
	return true;
}

static bool render_cube_chams(const cache::entity_t& entity, const math::matrix4& view, const math::vector2& dims,
	ImU32 fill_col, ImU32 outline_col, ImDrawList* draw)
{
	struct projected_part_t
	{
		std::string name;
		std::vector<ImVec2> points;
	};

	std::vector<projected_part_t> projected_parts;
	projected_parts.reserve(entity.parts.size());

	bool is_r15 = bodyparts::is_r15(entity);

	for (const auto& pair : entity.parts)
	{
		const std::string& part_name = pair.first;
		rbx::part_t part = pair.second;

		if (!part.address || part_name == "HumanoidRootPart")
			continue;

		if (is_r15 && !is_valid_r15_body_part(part_name))
			continue;

		rbx::primitive_t prim = part.get_primitive();
		if (!prim.address)
			continue;

		math::vector3 size = prim.get_size();
		if (size.x == 0.f && size.y == 0.f && size.z == 0.f)
			continue;

		math::vector3 pos = prim.get_position();
		math::matrix3 rot = prim.get_rotation();

		std::vector<ImVec2> projected;
		projected.reserve(8);

		for (const math::vector3& lc : visual_corners)
		{
			math::vector3 world = pos + rot * math::vector3{
				lc.x * size.x * 0.5f,
				lc.y * size.y * 0.5f,
				lc.z * size.z * 0.5f
			};

			math::vector2 screen{};
			if (game::visengine.world_to_screen(world, screen, dims, view))
			{
				if (screen.x > 0 && screen.y > 0 && screen.x < dims.x && screen.y < dims.y)
					projected.emplace_back(screen.x, screen.y);
			}
		}

		if (!projected.empty())
		{
			projected_parts.push_back({ part_name, std::move(projected) });
		}
	}

	if (projected_parts.empty())
		return false;

	Clipper2Lib::Paths64 all_parts;
	all_parts.reserve(projected_parts.size());

	for (auto& projected : projected_parts)
	{
		auto hull = helper::convex_hull(projected.points);
		if (hull.size() < 3)
			continue;

		Clipper2Lib::Path64 path;
		path.reserve(hull.size());
		for (auto& pt : hull)
			path.push_back({ static_cast<int64_t>(pt.x * 1000.0), static_cast<int64_t>(pt.y * 1000.0) });

		all_parts.push_back(path);
	}

	if (all_parts.empty())
		return false;

	auto unified_solution = Clipper2Lib::Union(all_parts, Clipper2Lib::FillRule::NonZero);

	ImDrawListFlags old_flags = draw->Flags;
	draw->Flags &= ~(ImDrawListFlags_AntiAliasedFill | ImDrawListFlags_AntiAliasedLines);

	for (auto& sp : unified_solution)
	{
		if (sp.size() < 3)
			continue;

		std::vector<ImVec2> poly;
		poly.reserve(sp.size());
		for (auto& pt : sp)
			poly.push_back(ImVec2(pt.x / 1000.0f, pt.y / 1000.0f));

		if (settings::visuals::chams_fill_enabled)
			draw->AddConcavePolyFilled(poly.data(), static_cast<int>(poly.size()), fill_col);
		if (settings::visuals::chams_outline_enabled && (outline_col & 0xFF000000) != 0)
			draw->AddPolyline(poly.data(), static_cast<int>(poly.size()), outline_col, ImDrawFlags_Closed, 1.0f);
	}

	draw->Flags = old_flags;
	return true;
}

static bool render_mesh_chams(const cache::entity_t& entity, const math::matrix4& view, const math::vector2& dims,
	ImU32 fill_col, ImU32 outline_col, ImDrawList* draw, bool fill_enabled = true)
{
	uint64_t character_address = entity.instance.address;
	if (character_address == 0)
		return false;

	static uint64_t g_frame_counter = 0;
	static uint64_t g_last_cleanup_frame = 0;

	g_frame_counter++;

	if (g_frame_counter - g_last_cleanup_frame > 600)
	{
		for (auto it = g_render_cache.begin(); it != g_render_cache.end();)
		{
			if (g_frame_counter - it->second.last_union_frame > 300)
				it = g_render_cache.erase(it);
			else
				++it;
		}
		g_last_cleanup_frame = g_frame_counter;
	}

	auto& char_cache = g_render_cache[character_address];
	if (g_frame_counter - char_cache.last_mesh_update_frame > 120)
	{
		std::unordered_map<std::string, uint64_t> part_addresses;
		for (const auto& pair : entity.parts)
		{
			if (pair.second.address != 0 && pair.first != "HumanoidRootPart")
				part_addresses[pair.first] = pair.second.address;
		}
		meshparser::get_or_create_character_cache(character_address);
		meshparser::update_character_meshes(character_address, part_addresses);
		char_cache.last_mesh_update_frame = g_frame_counter;
	}

	bool any_part_changed = false;
	bool has_any_part = false;

	bool is_r15 = bodyparts::is_r15(entity);

	for (const auto& pair : entity.parts)
	{
		const std::string& part_name = pair.first;
		rbx::part_t part = pair.second;

		if (!part.address || part_name == "HumanoidRootPart")
			continue;

		if (is_r15 && !is_valid_r15_body_part(part_name))
			continue;

		rbx::primitive_t prim(part.get_primitive());
		if (!prim.address)
			continue;

		math::vector3 pos = prim.get_position();
		math::matrix3 rot = prim.get_rotation();
		math::vector3 size = prim.get_size();

		if (size.x == 0.f && size.y == 0.f && size.z == 0.f)
			continue;

		if (size.x > 10.f || size.y > 10.f || size.z > 10.f)
			continue;

		auto& part_entry = char_cache.parts[part_name];

		float pos_delta = fabsf(pos.x - part_entry.last_pos.x) +
			fabsf(pos.y - part_entry.last_pos.y) +
			fabsf(pos.z - part_entry.last_pos.z);

		bool rot_changed = false;
		if (part_entry.has_cached_projection)
		{
			float rot_delta = 0.f;
			for (int i = 0; i < 9; i++)
			{
				rot_delta += fabsf(rot.data()[i] - part_entry.last_rot.data()[i]);
			}
			rot_changed = rot_delta > 0.01f;
		}

		float size_delta = fabsf(size.x - part_entry.last_size.x) +
			fabsf(size.y - part_entry.last_size.y) +
			fabsf(size.z - part_entry.last_size.z);

		bool view_changed = false;
		if (part_entry.has_cached_projection)
		{
			float view_delta = 0.f;
			for (int i = 0; i < 16; i++)
			{
				view_delta += fabsf(view.data()[i] - part_entry.last_view.data()[i]);
			}
			view_changed = view_delta > 0.001f;
		}

		bool dims_changed = false;
		if (part_entry.has_cached_projection)
		{
			dims_changed = (fabsf(dims.x - part_entry.last_dims.x) > 0.1f) ||
				(fabsf(dims.y - part_entry.last_dims.y) > 0.1f);
		}

		bool needs_projection_update = !part_entry.has_cached_projection ||
			pos_delta > 0.02f ||
			rot_changed ||
			size_delta > 0.01f ||
			view_changed ||
			dims_changed ||
			(g_frame_counter - part_entry.frame_updated) > 20;

		std::vector<ImVec2> projected_points;

		if (needs_projection_update)
		{
			any_part_changed = true;
			part_entry.last_pos = pos;
			part_entry.last_rot = rot;
			part_entry.last_size = size;
			part_entry.last_view = view;
			part_entry.last_dims = dims;
			part_entry.frame_updated = g_frame_counter;

			const meshparser::parsed_mesh* mesh = meshparser::get_cached_mesh(character_address, part_name);

			if (mesh && mesh->bounds.valid && !mesh->hull_vertices.empty())
			{
				projected_points.reserve(mesh->hull_vertices.size());

				for (const auto& normalized_pos : mesh->hull_vertices)
				{
					math::vector3 scaled_pos = {
						normalized_pos.x * size.x,
						normalized_pos.y * size.y,
						normalized_pos.z * size.z
					};
					math::vector3 world_pos = pos + rot * scaled_pos;

					math::vector2 screen{};
					if (game::visengine.world_to_screen(world_pos, screen, dims, view))
					{
						if (screen.x > 0 && screen.y > 0 && screen.x < dims.x && screen.y < dims.y)
							projected_points.emplace_back(screen.x, screen.y);
					}
				}
			}
			else
			{
				projected_points.reserve(8);
				for (const math::vector3& lc : visual_corners)
				{
					math::vector3 world = pos + rot * math::vector3{
						lc.x * size.x * 0.5f,
						lc.y * size.y * 0.5f,
						lc.z * size.z * 0.5f
					};

					math::vector2 screen{};
					if (game::visengine.world_to_screen(world, screen, dims, view))
					{
						if (screen.x > 0 && screen.y > 0 && screen.x < dims.x && screen.y < dims.y)
							projected_points.emplace_back(screen.x, screen.y);
					}
				}
			}

			part_entry.cached_projected_points = projected_points;
			part_entry.has_cached_projection = true;
		}
		else
		{
			projected_points = part_entry.cached_projected_points;
		}

		bool needs_hull_update = needs_projection_update || part_entry.hull.empty();

		if (needs_hull_update)
		{
			if (projected_points.size() >= 3)
			{
				part_entry.hull = helper::convex_hull(projected_points);
				has_any_part = true;
			}
			else
			{
				part_entry.hull.clear();
			}
		}
		else if (!part_entry.hull.empty())
		{
			has_any_part = true;
		}
	}

	if (!has_any_part)
		return false;

	if (any_part_changed || !char_cache.has_valid_union || (g_frame_counter - char_cache.last_union_frame) > 20)
	{
		Clipper2Lib::Paths64 all_parts;
		all_parts.reserve(char_cache.parts.size());

		for (const auto& [name, entry] : char_cache.parts)
		{
			if (entry.hull.size() >= 3)
			{
				Clipper2Lib::Path64 path;
				path.reserve(entry.hull.size());
				for (const auto& pt : entry.hull)
					path.push_back({ static_cast<int64_t>(pt.x * 1000.0), static_cast<int64_t>(pt.y * 1000.0) });
				all_parts.push_back(std::move(path));
			}
		}

		if (!all_parts.empty())
		{
			try
			{
				char_cache.cached_union_result = Clipper2Lib::Union(all_parts, Clipper2Lib::FillRule::NonZero);
				char_cache.cached_union_result = Clipper2Lib::SimplifyPaths(char_cache.cached_union_result, 0.1);
				if (!char_cache.cached_union_result.empty())
				{
					char_cache.has_valid_union = true;
					char_cache.last_union_frame = g_frame_counter;
				}
				else
				{
					char_cache.has_valid_union = false;
				}
			}
			catch (...)
			{
				char_cache.has_valid_union = false;
			}
		}
		else
		{
			char_cache.has_valid_union = false;
			return false;
		}
	}

	if (char_cache.has_valid_union && !char_cache.cached_union_result.empty())
	{
		ImDrawListFlags old_flags = draw->Flags;
		draw->Flags &= ~(ImDrawListFlags_AntiAliasedFill | ImDrawListFlags_AntiAliasedLines);

		for (auto& sp : char_cache.cached_union_result)
		{
			if (sp.size() < 3)
				continue;

			std::vector<ImVec2> poly;
			poly.reserve(sp.size());
			for (auto& pt : sp)
				poly.push_back(ImVec2(pt.x / 1000.0f, pt.y / 1000.0f));

			if (fill_enabled)
				draw->AddConcavePolyFilled(poly.data(), static_cast<int>(poly.size()), fill_col);
			if (settings::visuals::chams_outline_enabled && (outline_col & 0xFF000000) != 0)
				draw->AddPolyline(poly.data(), static_cast<int>(poly.size()), outline_col, ImDrawFlags_Closed, 1.0f);
		}

		draw->Flags = old_flags;
		return true;
	}

	return false;
}

static bool is_player_knocked(const cache::entity_t& player)
{
	if (player.instance.address == 0)
		return false;

	rbx::model_instance_t model_instance = player.get_character_model();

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

static void draw_hitbox_3d(const cache::entity_t& entity, const math::matrix4& view, const math::vector2& dims, ImDrawList* draw, std::uint64_t local_player_address)
{
	if (!settings::visuals::view_hitbox)
		return;

	if (entity.instance.address == local_player_address)
		return;

	if (settings::rage::hitbox_expander::knock_check && is_player_knocked(entity))
		return;

	rbx::part_t hitbox_part{};
	math::vector3 hitbox_pos{};
	math::vector3 hitbox_size{};
	math::matrix3 hitbox_rot{};
	bool has_hitbox = false;

	auto part_it = entity.parts.find("HumanoidRootPart");
	if (part_it != entity.parts.end() && part_it->second.address != 0)
	{
		hitbox_part = part_it->second;
		rbx::primitive_t prim = hitbox_part.get_primitive();
		if (prim.address != 0)
		{
			hitbox_pos = prim.get_position();
			hitbox_size = prim.get_size();
			hitbox_rot = prim.get_rotation();
			has_hitbox = (hitbox_size.x > 0 && hitbox_size.y > 0 && hitbox_size.z > 0);
		}
	}

	if (!has_hitbox)
		return;

	math::vector3 expanded_size
	{
		settings::rage::hitbox_expander::size_x,
		settings::rage::hitbox_expander::size_y,
		settings::rage::hitbox_expander::size_z
	};

	static const math::vector3 corners[8] =
	{
		{-1, -1, -1}, {1, -1, -1}, {-1, 1, -1}, {1, 1, -1},
		{-1, -1, 1}, {1, -1, 1}, {-1, 1, 1}, {1, 1, 1}
	};

	std::vector<ImVec2> projected_corners;
	projected_corners.reserve(8);

	for (const auto& corner : corners)
	{
		math::vector3 world = hitbox_pos + hitbox_rot * math::vector3
		{
			corner.x * expanded_size.x * 0.5f,
			corner.y * expanded_size.y * 0.5f,
			corner.z * expanded_size.z * 0.5f
		};

		math::vector2 screen{};
		if (game::visengine.world_to_screen(world, screen, dims, view))
		{
			projected_corners.emplace_back(screen.x, screen.y);
		}
		else
		{
			projected_corners.emplace_back(-1.f, -1.f);
		}
	}

	if (projected_corners.size() != 8)
		return;

	ImU32 box_color = IM_COL32(
		static_cast<int>(settings::visuals::view_hitbox_color[0] * 255.f),
		static_cast<int>(settings::visuals::view_hitbox_color[1] * 255.f),
		static_cast<int>(settings::visuals::view_hitbox_color[2] * 255.f),
		static_cast<int>(settings::visuals::view_hitbox_color[3] * 255.f)
	);

	ImDrawListFlags old_flags = draw->Flags;
	draw->Flags |= ImDrawListFlags_AntiAliasedLines;

	const int edges[12][2] =
	{
		{0, 1}, {1, 3}, {3, 2}, {2, 0},
		{4, 5}, {5, 7}, {7, 6}, {6, 4},
		{0, 4}, {1, 5}, {2, 6}, {3, 7}
	};

	for (int i = 0; i < 12; i++)
	{
		int idx1 = edges[i][0];
		int idx2 = edges[i][1];

		if (projected_corners[idx1].x >= 0 && projected_corners[idx1].y >= 0 &&
			projected_corners[idx2].x >= 0 && projected_corners[idx2].y >= 0)
		{
			draw->AddLine(projected_corners[idx1], projected_corners[idx2], box_color, 1.0f);
		}
	}

	draw->Flags = old_flags;
}

static __forceinline void draw_tracer(ImDrawList* dl,
	float x0, float y0, float x1, float y1,
	ImU32 col, bool outline, ImU32 outline_col,
	float thickness, int sw, int sh, int origin)
{
	if (!dl) return;
	float target_x = (x0 + x1) * 0.5f;
	float target_y = y1;
	float start_x = sw * 0.5f;
	float start_y = static_cast<float>(sh);
	if (origin == 1) start_y = 0.f;
	else if (origin == 2) start_y = sh * 0.5f;
	if (outline)
		dl->AddLine(ImVec2(start_x, start_y), ImVec2(target_x, target_y), outline_col, thickness + 1.5f);
	dl->AddLine(ImVec2(start_x, start_y), ImVec2(target_x, target_y), col, thickness);
}

// ── offscreen arrow ───────────────────────────────────────────────────────────
static void draw_offscreen_arrow(ImDrawList* draw, const math::vector2& point,
	bool behind_camera, const math::vector2& dims)
{
	const float inset = 30.f;
	const float size = 10.f;

	if (!behind_camera &&
		point.x >= 0.f && point.y >= 0.f &&
		point.x <= dims.x && point.y <= dims.y)
		return;

	ImVec2 center(dims.x * 0.5f, dims.y * 0.5f);

	math::vector2 dir;
	if (behind_camera) { dir.x = center.x - point.x; dir.y = center.y - point.y; }
	else { dir.x = point.x - center.x; dir.y = point.y - center.y; }

	float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
	if (len < 0.001f) return;
	dir.x /= len; dir.y /= len;

	const float il = inset, ir = dims.x - inset, it = inset, ib = dims.y - inset;
	if (ir <= il || ib <= it) return;

	float t = FLT_MAX;
	if (dir.x > 0.001f) t = (ir - center.x) / dir.x;
	else if (dir.x < -0.001f) t = (il - center.x) / dir.x;
	if (dir.y > 0.001f) t = (std::min)(t, (ib - center.y) / dir.y);
	else if (dir.y < -0.001f) t = (std::min)(t, (it - center.y) / dir.y);
	if (t < 0.001f) return;

	ImVec2 tip(center.x + dir.x * t, center.y + dir.y * t);
	const float* ac = settings::visuals::offscreen_arrows_color;
	ImU32 col = IM_COL32(static_cast<int>(ac[0] * 255.f), static_cast<int>(ac[1] * 255.f), static_cast<int>(ac[2] * 255.f), static_cast<int>(ac[3] * 220.f));
	ImU32 outline = IM_COL32(0, 0, 0, 200);

	const float angle = std::atan2(dir.y, dir.x);
	const float cos_a = std::cos(angle), sin_a = std::sin(angle);

	ImVec2 base(tip.x - dir.x * size, tip.y - dir.y * size);
	ImVec2 v1(tip.x, tip.y);
	ImVec2 v2(base.x - sin_a * size * 0.5f, base.y + cos_a * size * 0.5f);
	ImVec2 v3(base.x + sin_a * size * 0.5f, base.y - cos_a * size * 0.5f);

	const float os = 1.2f;
	ImVec2 ov2(tip.x + (v2.x - tip.x) * os, tip.y + (v2.y - tip.y) * os);
	ImVec2 ov3(tip.x + (v3.x - tip.x) * os, tip.y + (v3.y - tip.y) * os);

	draw->AddTriangleFilled(v1, ov2, ov3, outline);
	draw->AddTriangleFilled(v1, v2, v3, col);
}

static void draw_offscreen_arrow_for_entity(const cache::entity_t& entity,
	const math::matrix4& view, const math::vector2& dims)
{
	auto it = entity.parts.find("HumanoidRootPart");
	if (it == entity.parts.end() || !it->second.address)
		it = entity.parts.find("Head");
	if (it == entity.parts.end() || !it->second.address)
		return;

	rbx::primitive_t prim = it->second.get_primitive();
	if (!prim.address) return;

	math::vector3 world_pos = prim.get_position();
	math::vector2 screen{};
	bool on_screen = game::visengine.world_to_screen(world_pos, screen, dims, view);

	math::vector2 point = on_screen ? screen : math::vector2{ dims.x * 0.5f - 1.f, dims.y * 0.5f };
	bool behind = !on_screen;

	draw_offscreen_arrow(ImGui::GetBackgroundDrawList(), point, behind, dims);
}

// ── player skeleton draw ─────────────────────────────────────────────────────
static void draw_player_skeleton(const cache::entity_t& entity,
	const math::matrix4& view, const math::vector2& dims,
	ImDrawList* draw, ImU32 col, float LINE_W = 1.5f)
{

	// get world position of a named part; returns false if missing/invalid
	auto get_pos = [&](const char* name, math::vector3& out) -> bool {
		auto it = entity.parts.find(name);
		if (it == entity.parts.end() || !it->second.address) return false;
		rbx::primitive_t prim = it->second.get_primitive();
		if (!prim.address) return false;
		out = prim.get_position();
		return (out.x != 0.f || out.y != 0.f || out.z != 0.f);
		};

	// project world → screen
	auto proj = [&](const math::vector3& wpos, math::vector2& out) -> bool {
		return game::visengine.world_to_screen(wpos, out, dims, view);
		};

	// draw a world-space segment
	auto seg_w = [&](const math::vector3& wa, const math::vector3& wb) {
		math::vector2 sa{}, sb{};
		if (proj(wa, sa) && proj(wb, sb))
			draw->AddLine({ sa.x, sa.y }, { sb.x, sb.y }, col, LINE_W);
		};

	auto lerp3 = [](const math::vector3& a, const math::vector3& b, float t) -> math::vector3 {
		return { a.x + (b.x - a.x) * t,
				 a.y + (b.y - a.y) * t,
				 a.z + (b.z - a.z) * t };
		};

	const bool r15 = bodyparts::is_r15(entity);

	if (!r15) {
		// ── R6 ──────────────────────────────────────────────────────────────
		math::vector3 headPos{}, torsoPos{};
		const bool hasHead = get_pos("Head", headPos);
		const bool hasTorso = get_pos("Torso", torsoPos);
		if (!hasTorso) return;

		// try to get torso orientation for proper shoulder/hip placement
		bool hasTorsoFrame = false;
		math::vector3 right{ 1,0,0 }, up{ 0,1,0 };
		{
			auto it = entity.parts.find("Torso");
			if (it != entity.parts.end() && it->second.address) {
				rbx::primitive_t tp = it->second.get_primitive();
				if (tp.address) {
					math::matrix3 rot = tp.get_rotation();
					// Roblox CFrame: right = rot*{1,0,0}, up = rot*{0,1,0}
					right = rot * math::vector3{ 1.f, 0.f, 0.f };
					up = rot * math::vector3{ 0.f, 1.f, 0.f };
					// normalize
					float rl = sqrtf(right.x * right.x + right.y * right.y + right.z * right.z);
					float ul = sqrtf(up.x * up.x + up.y * up.y + up.z * up.z);
					if (rl > 0.01f) { right.x /= rl; right.y /= rl; right.z /= rl; }
					if (ul > 0.01f) { up.x /= ul; up.y /= ul; up.z /= ul; }
					hasTorsoFrame = true;
				}
			}
		}

		math::vector3 armLPos{}, armRPos{}, legLPos{}, legRPos{};
		const bool hasArmL = get_pos("Left Arm", armLPos);
		const bool hasArmR = get_pos("Right Arm", armRPos);
		const bool hasLegL = get_pos("Left Leg", legLPos);
		const bool hasLegR = get_pos("Right Leg", legRPos);

		if (hasTorsoFrame && hasHead) {
			// oriented skeleton — neck/hip from torso frame, shoulder/hip spread from right axis
			auto scaled = [](const math::vector3& v, float s) -> math::vector3 {
				return { v.x * s, v.y * s, v.z * s };
				};
			math::vector3 neck = { torsoPos.x + up.x * 0.82f, torsoPos.y + up.y * 0.82f, torsoPos.z + up.z * 0.82f };
			math::vector3 hip = { torsoPos.x - up.x * 1.05f, torsoPos.y - up.y * 1.05f, torsoPos.z - up.z * 1.05f };

			math::vector3 lShoulder = { neck.x + right.x * (-1.38f), neck.y + right.y * (-1.38f), neck.z + right.z * (-1.38f) };
			math::vector3 rShoulder = { neck.x + right.x * (1.38f), neck.y + right.y * (1.38f), neck.z + right.z * (1.38f) };
			math::vector3 lHip = { hip.x + right.x * (-0.60f), hip.y + right.y * (-0.60f), hip.z + right.z * (-0.60f) };
			math::vector3 rHip = { hip.x + right.x * (0.60f), hip.y + right.y * (0.60f), hip.z + right.z * (0.60f) };

			seg_w(headPos, neck);
			seg_w(neck, hip);

			if (hasArmL) {
				math::vector3 ext = { armLPos.x + up.x * (-0.55f), armLPos.y + up.y * (-0.55f), armLPos.z + up.z * (-0.55f) };
				seg_w(neck, lShoulder);
				seg_w(lShoulder, ext);
			}
			else {
				seg_w(neck, lShoulder);
			}
			if (hasArmR) {
				math::vector3 ext = { armRPos.x + up.x * (-0.55f), armRPos.y + up.y * (-0.55f), armRPos.z + up.z * (-0.55f) };
				seg_w(neck, rShoulder);
				seg_w(rShoulder, ext);
			}
			else {
				seg_w(neck, rShoulder);
			}
			if (hasLegL) {
				math::vector3 ext = { legLPos.x + up.x * (-0.85f), legLPos.y + up.y * (-0.85f), legLPos.z + up.z * (-0.85f) };
				seg_w(hip, lHip);
				seg_w(lHip, ext);
			}
			else {
				seg_w(hip, lHip);
			}
			if (hasLegR) {
				math::vector3 ext = { legRPos.x + up.x * (-0.85f), legRPos.y + up.y * (-0.85f), legRPos.z + up.z * (-0.85f) };
				seg_w(hip, rHip);
				seg_w(rHip, ext);
			}
			else {
				seg_w(hip, rHip);
			}
		}
		else {
			// fallback — lerp-based neck/hip, direct limb attachment
			math::vector3 neck = torsoPos, hip = torsoPos;
			bool hasNeck = false, hasHip = false;
			if (hasHead) {
				neck = lerp3(torsoPos, headPos, 0.48f);
				hasNeck = true;
				math::vector3 legAvg{ 0,0,0 }; int c = 0;
				if (hasLegL) { legAvg.x += legLPos.x; legAvg.y += legLPos.y; legAvg.z += legLPos.z; ++c; }
				if (hasLegR) { legAvg.x += legRPos.x; legAvg.y += legRPos.y; legAvg.z += legRPos.z; ++c; }
				if (c > 0) {
					float inv = 1.f / c;
					legAvg.x *= inv; legAvg.y *= inv; legAvg.z *= inv;
					hip = lerp3(torsoPos, legAvg, 0.32f);
					hasHip = true;
				}
			}
			if (hasNeck && hasHead) seg_w(headPos, neck);
			else if (hasHead) seg_w(headPos, torsoPos);
			if (hasNeck && hasHip) seg_w(neck, hip);
			else if (hasNeck) seg_w(neck, torsoPos);
			const math::vector3& armSrc = hasNeck ? neck : torsoPos;
			const math::vector3& legSrc = hasHip ? hip : torsoPos;
			if (hasArmL) seg_w(armSrc, armLPos);
			if (hasArmR) seg_w(armSrc, armRPos);
			if (hasLegL) seg_w(legSrc, legLPos);
			if (hasLegR) seg_w(legSrc, legRPos);
		}
	}
	else {
		// ── R15 ─────────────────────────────────────────────────────────────
		math::vector3 headPos{}, upperPos{}, lowerPos{};
		math::vector3 lUpArmPos{}, lLowArmPos{}, lHandPos{};
		math::vector3 rUpArmPos{}, rLowArmPos{}, rHandPos{};
		math::vector3 lUpLegPos{}, lLowLegPos{}, lFootPos{};
		math::vector3 rUpLegPos{}, rLowLegPos{}, rFootPos{};

		const bool hasHead = get_pos("Head", headPos);
		const bool hasUpper = get_pos("UpperTorso", upperPos);
		const bool hasLower = get_pos("LowerTorso", lowerPos);
		const bool hasLUpArm = get_pos("LeftUpperArm", lUpArmPos);
		const bool hasLLowArm = get_pos("LeftLowerArm", lLowArmPos);
		const bool hasLHand = get_pos("LeftHand", lHandPos);
		const bool hasRUpArm = get_pos("RightUpperArm", rUpArmPos);
		const bool hasRLowArm = get_pos("RightLowerArm", rLowArmPos);
		const bool hasRHand = get_pos("RightHand", rHandPos);
		const bool hasLUpLeg = get_pos("LeftUpperLeg", lUpLegPos);
		const bool hasLLowLeg = get_pos("LeftLowerLeg", lLowLegPos);
		const bool hasLFoot = get_pos("LeftFoot", lFootPos);
		const bool hasRUpLeg = get_pos("RightUpperLeg", rUpLegPos);
		const bool hasRLowLeg = get_pos("RightLowerLeg", rLowLegPos);
		const bool hasRFoot = get_pos("RightFoot", rFootPos);

		if (!hasUpper) return;

		// neck = lerp(upper, head, 0.45)
		bool hasNeck = hasHead && hasUpper;
		math::vector3 neck = hasNeck ? lerp3(upperPos, headPos, 0.45f) : upperPos;

		if (hasNeck) {
			seg_w(headPos, neck);
			seg_w(neck, upperPos);
		}
		else if (hasHead) {
			seg_w(headPos, upperPos);
		}
		if (hasLower) seg_w(upperPos, lowerPos);

		const math::vector3& shoulderSrc = hasNeck ? neck : upperPos;
		const math::vector3& hipSrc = hasLower ? lowerPos : upperPos;

		// left arm
		if (hasLUpArm) {
			seg_w(shoulderSrc, lUpArmPos);
			if (hasLLowArm) {
				seg_w(lUpArmPos, lLowArmPos);
				if (hasLHand) seg_w(lLowArmPos, lHandPos);
			}
			else if (hasLHand) {
				seg_w(lUpArmPos, lHandPos);
			}
		}
		else if (hasLHand) {
			seg_w(shoulderSrc, lHandPos);
		}
		// right arm
		if (hasRUpArm) {
			seg_w(shoulderSrc, rUpArmPos);
			if (hasRLowArm) {
				seg_w(rUpArmPos, rLowArmPos);
				if (hasRHand) seg_w(rLowArmPos, rHandPos);
			}
			else if (hasRHand) {
				seg_w(rUpArmPos, rHandPos);
			}
		}
		else if (hasRHand) {
			seg_w(shoulderSrc, rHandPos);
		}
		// left leg
		if (hasLUpLeg) {
			seg_w(hipSrc, lUpLegPos);
			if (hasLLowLeg) {
				seg_w(lUpLegPos, lLowLegPos);
				if (hasLFoot) seg_w(lLowLegPos, lFootPos);
			}
			else if (hasLFoot) {
				seg_w(lUpLegPos, lFootPos);
			}
		}
		else if (hasLFoot) {
			seg_w(hipSrc, lFootPos);
		}
		// right leg
		if (hasRUpLeg) {
			seg_w(hipSrc, rUpLegPos);
			if (hasRLowLeg) {
				seg_w(rUpLegPos, rLowLegPos);
				if (hasRFoot) seg_w(rLowLegPos, rFootPos);
			}
			else if (hasRFoot) {
				seg_w(rUpLegPos, rFootPos);
			}
		}
		else if (hasRFoot) {
			seg_w(hipSrc, rFootPos);
		}
	}
}

void esp::run()
{
	// Early exit if no visuals are enabled
	if (!settings::visuals::enable_enemies && !settings::visuals::enable_client && !settings::visuals::view_hitbox)
	{
		return;
	}

	// Update fade states only when needed (reduce unnecessary calculations)
	static constexpr float FADE_DELTA = 0.01f;
	auto update_fade_if_needed = [](float current, bool enabled, float fade_in, float fade_out) -> float {
		float target = enabled ? 1.0f : 0.0f;
		if (fabsf(current - target) < FADE_DELTA) return target;
		return update_fade_opacity(current, enabled, fade_in, fade_out);
		};

	g_esp_fade_state.box_opacity = update_fade_if_needed(g_esp_fade_state.box_opacity, settings::visuals::box, settings::visuals::fade_in_speed, settings::visuals::fade_out_speed);
	g_esp_fade_state.box_fill_opacity = update_fade_if_needed(g_esp_fade_state.box_fill_opacity, settings::visuals::box_fill, settings::visuals::fade_in_speed, settings::visuals::fade_out_speed);
	g_esp_fade_state.name_opacity = update_fade_if_needed(g_esp_fade_state.name_opacity, settings::visuals::name, settings::visuals::fade_in_speed, settings::visuals::fade_out_speed);
	g_esp_fade_state.healthbar_opacity = update_fade_if_needed(g_esp_fade_state.healthbar_opacity, settings::visuals::healthbar, settings::visuals::fade_in_speed, settings::visuals::fade_out_speed);
	g_esp_fade_state.health_percent_opacity = update_fade_if_needed(g_esp_fade_state.health_percent_opacity, settings::visuals::health_percent, settings::visuals::fade_in_speed, settings::visuals::fade_out_speed);
	g_esp_fade_state.armorbar_opacity = update_fade_if_needed(g_esp_fade_state.armorbar_opacity, settings::visuals::armorbar, settings::visuals::fade_in_speed, settings::visuals::fade_out_speed);
	g_esp_fade_state.distance_opacity = update_fade_if_needed(g_esp_fade_state.distance_opacity, settings::visuals::distance, settings::visuals::fade_in_speed, settings::visuals::fade_out_speed);
	g_esp_fade_state.tool_opacity = update_fade_if_needed(g_esp_fade_state.tool_opacity, settings::visuals::tool, settings::visuals::fade_in_speed, settings::visuals::fade_out_speed);
	g_esp_fade_state.flags_opacity = update_fade_if_needed(g_esp_fade_state.flags_opacity, settings::visuals::flags, settings::visuals::fade_in_speed, settings::visuals::fade_out_speed);
	g_esp_fade_state.chams_opacity = update_fade_if_needed(g_esp_fade_state.chams_opacity, settings::visuals::chams, settings::visuals::fade_in_speed, settings::visuals::fade_out_speed);
	g_esp_fade_state.client_box_opacity = update_fade_if_needed(g_esp_fade_state.client_box_opacity, settings::visuals::client_box, settings::visuals::fade_in_speed, settings::visuals::fade_out_speed);
	g_esp_fade_state.client_box_fill_opacity = update_fade_if_needed(g_esp_fade_state.client_box_fill_opacity, settings::visuals::client_box_fill, settings::visuals::fade_in_speed, settings::visuals::fade_out_speed);
	g_esp_fade_state.client_name_opacity = update_fade_if_needed(g_esp_fade_state.client_name_opacity, settings::visuals::client_name, settings::visuals::fade_in_speed, settings::visuals::fade_out_speed);
	g_esp_fade_state.client_healthbar_opacity = update_fade_if_needed(g_esp_fade_state.client_healthbar_opacity, settings::visuals::client_healthbar, settings::visuals::fade_in_speed, settings::visuals::fade_out_speed);
	g_esp_fade_state.client_health_percent_opacity = update_fade_if_needed(g_esp_fade_state.client_health_percent_opacity, settings::visuals::client_health_percent, settings::visuals::fade_in_speed, settings::visuals::fade_out_speed);
	g_esp_fade_state.client_armorbar_opacity = update_fade_if_needed(g_esp_fade_state.client_armorbar_opacity, settings::visuals::client_armorbar, settings::visuals::fade_in_speed, settings::visuals::fade_out_speed);
	g_esp_fade_state.client_distance_opacity = update_fade_if_needed(g_esp_fade_state.client_distance_opacity, settings::visuals::client_distance, settings::visuals::fade_in_speed, settings::visuals::fade_out_speed);
	g_esp_fade_state.client_tool_opacity = update_fade_if_needed(g_esp_fade_state.client_tool_opacity, settings::visuals::client_tool, settings::visuals::fade_in_speed, settings::visuals::fade_out_speed);
	g_esp_fade_state.client_flags_opacity = update_fade_if_needed(g_esp_fade_state.client_flags_opacity, settings::visuals::client_flags, settings::visuals::fade_in_speed, settings::visuals::fade_out_speed);
	g_esp_fade_state.client_chams_opacity = update_fade_if_needed(g_esp_fade_state.client_chams_opacity, settings::visuals::client_chams, settings::visuals::fade_in_speed, settings::visuals::fade_out_speed);
	g_esp_fade_state.tracer_opacity = update_fade_if_needed(g_esp_fade_state.tracer_opacity, settings::visuals::tracer, settings::visuals::fade_in_speed, settings::visuals::fade_out_speed);
	g_esp_fade_state.client_tracer_opacity = update_fade_if_needed(g_esp_fade_state.client_tracer_opacity, settings::visuals::client_tracer, settings::visuals::fade_in_speed, settings::visuals::fade_out_speed);
	g_esp_fade_state.glow_opacity = update_fade_if_needed(g_esp_fade_state.glow_opacity, settings::visuals::glow, settings::visuals::fade_in_speed, settings::visuals::fade_out_speed);

	if (!settings::visuals::enable_enemies && !settings::visuals::enable_client && !settings::visuals::view_hitbox)
	{
		return;
	}

	// Pre-calculate constants once per frame
	static constexpr math::vector3 corners[8] =
	{
		{-1, -1, -1}, {1, -1, -1}, {-1, 1, -1},{1, 1, -1},
		{-1, -1, 1}, {1, -1, 1}, {-1, 1, 1}, {1, 1, 1}
	};

	game::update_window_offset();

	const math::vector2 dims = game::visengine.get_dimensions();
	const math::matrix4 view = game::visengine.get_viewmatrix();

	// Snapshot with minimal lock time
	std::vector<cache::entity_t> snapshot;
	cache::entity_t local_snapshot{};
	{
		std::lock_guard<std::mutex> lock(cache::mtx);
		snapshot.reserve(cache::cached_players.size());
		snapshot = cache::cached_players;
		local_snapshot = cache::cached_local_player;
	}

	std::uint64_t local_player_address = 0;
	if (game::players.address != 0)
	{
		local_player_address = memory->read<std::uint64_t>(game::players.address + Offsets::Player::LocalPlayer);
	}

	static bool wallcheck_cached = false;
	if (settings::visuals::debug_wallcheck && !wallcheck_cached)
	{
		wallcheck_cached = wallcheck->cache_workspace();
	}

	math::vector3 camera_pos{};
	bool has_camera = false;
	if (settings::visuals::debug_wallcheck && game::camera != 0)
	{
		camera_pos = memory->read<math::vector3>(game::camera + Offsets::Camera::Position);
		has_camera = true;
	}

	// Pre-compute local player position for ESP max distance filter
	math::vector3 esp_local_pos{};
	bool esp_has_local_pos = false;
	if (settings::visuals::max_distance_enabled)
	{
		auto lp_it = cache::cached_local_player.parts.find("HumanoidRootPart");
		if (lp_it == cache::cached_local_player.parts.end() || !lp_it->second.address)
			lp_it = cache::cached_local_player.parts.find("Head");
		if (lp_it != cache::cached_local_player.parts.end() && lp_it->second.address)
		{
			rbx::primitive_t lp_prim = lp_it->second.get_primitive();
			if (lp_prim.address)
			{
				esp_local_pos = lp_prim.get_position();
				esp_has_local_pos = std::isfinite(esp_local_pos.x) && std::isfinite(esp_local_pos.y) && std::isfinite(esp_local_pos.z);
			}
		}
		// Fallback to camera position (needed for PF where local player has no cached parts)
		if (!esp_has_local_pos && game::camera != 0)
		{
			try {
				esp_local_pos = memory->read<math::vector3>(game::camera + Offsets::Camera::Position);
				esp_has_local_pos = std::isfinite(esp_local_pos.x) && std::isfinite(esp_local_pos.y) && std::isfinite(esp_local_pos.z);
			}
			catch (...) {}
		}
	}

	for (cache::entity_t& entity : snapshot)
	{
		bool valid = false;
		float left = FLT_MAX, top = FLT_MAX;
		float right = -FLT_MAX, bottom = -FLT_MAX;

		// Skip invalid entities early
		if (entity.instance.address == 0)
		{
			continue;
		}

		const bool is_local_player = (entity.instance.address == local_player_address) ||
			(cache::cached_local_player.instance.address != 0 && entity.instance.address == cache::cached_local_player.instance.address);

		// Early skip for disabled player types
		if (!settings::visuals::view_hitbox)
		{
			if ((is_local_player && !settings::visuals::enable_client) ||
				(!is_local_player && !settings::visuals::enable_enemies))
			{
				continue;
			}
		}

		// Skip knocked players only for non-local
		if (!is_local_player && settings::visuals::knock_check && entity.humanoid.address != 0 && is_player_knocked(entity))
		{
			continue;
		}

		// Skip teammates
		if (!is_local_player && settings::visuals::teamcheck && cache::is_same_team(entity, local_snapshot))
		{
			continue;
		}

		// Skip whitelisted players if ignore setting is on
		bool is_whitelisted_player = !is_local_player && settings::rage::is_whitelisted(entity.name);
		if (is_whitelisted_player && settings::visuals::ignore_whitelisted)
		{
			continue;
		}

		// Skip players beyond max distance
		if (!is_local_player && settings::visuals::max_distance_enabled && esp_has_local_pos)
		{
			auto tgt_it = entity.parts.find("HumanoidRootPart");
			if (tgt_it == entity.parts.end() || !tgt_it->second.address)
				tgt_it = entity.parts.find("Head");
			if (tgt_it != entity.parts.end() && tgt_it->second.address)
			{
				rbx::primitive_t tgt_prim = tgt_it->second.get_primitive();
				if (tgt_prim.address)
				{
					math::vector3 tgt_pos = tgt_prim.get_position();
					math::vector3 diff = { tgt_pos.x - esp_local_pos.x, tgt_pos.y - esp_local_pos.y, tgt_pos.z - esp_local_pos.z };
					float dist = std::sqrtf(diff.x * diff.x + diff.y * diff.y + diff.z * diff.z);
					if (dist > settings::visuals::max_distance)
						continue;
				}
			}
		}

		// Optimized part iteration - cache method calls and reduce redundant operations
		bool has_any_valid_part = false;
		const bool is_r15 = bodyparts::is_r15(entity);

		for (const auto& parts : entity.parts)
		{
			const std::string& part_name = parts.first;

			// Only include standard body parts in the bounding box calculation
			// This prevents accessories (hats, hair) and expanded hitboxes from breaking the box
			if (!is_body_part(part_name, is_r15))
			{
				continue;
			}

			const rbx::part_t& part = parts.second;
			rbx::primitive_t prim = part.get_primitive();
			const math::vector3 size = prim.get_size();

			// Early rejection for zero-sized parts
			if (size.x == 0.f || size.y == 0.f || size.z == 0.f)
			{
				continue;
			}

			has_any_valid_part = true;
			const math::vector3 pos = prim.get_position();
			const math::matrix3 rot = prim.get_rotation();

			// Pre-calculate half sizes
			const float half_x = size.x * 0.5f;
			const float half_y = size.y * 0.5f;
			const float half_z = size.z * 0.5f;

			// Unrolled corner projection for better performance
			for (int i = 0; i < 8; ++i)
			{
				const math::vector3& corner = corners[i];
				math::vector3 world = pos + rot * math::vector3{
					corner.x * half_x,
					corner.y * half_y,
					corner.z * half_z
				};

				math::vector2 screen{};
				if (game::visengine.world_to_screen(world, screen, dims, view))
				{
					valid = true;
					if (screen.x < left) left = screen.x;
					if (screen.y < top) top = screen.y;
					if (screen.x > right) right = screen.x;
					if (screen.y > bottom) bottom = screen.y;
				}
			}
		}

		// Early exit if no valid parts found
		if (!has_any_valid_part)
		{
			continue;
		}

		ImDrawList* draw = ImGui::GetBackgroundDrawList();

		if (!valid || left >= right || top >= bottom)
		{
			if (settings::visuals::view_hitbox)
			{
				draw_hitbox_3d(entity, view, dims, draw, local_player_address);
			}
			continue;
		}

		ImVec2 c1(left, top);
		ImVec2 c2(right - left, bottom - top);

		float opacity_multiplier = 1.0f;
		bool is_behind_wall = false;
		if (settings::visuals::debug_wallcheck && has_camera && wallcheck_cached)
		{
			math::vector3 target_pos{};
			bool has_target = false;

			auto head_it = entity.parts.find("Head");
			if (head_it != entity.parts.end() && head_it->second.address != 0)
			{
				rbx::primitive_t head_prim = head_it->second.get_primitive();
				target_pos = head_prim.get_position();
				has_target = true;
			}
			else
			{
				auto hrp_it = entity.parts.find("HumanoidRootPart");
				if (hrp_it != entity.parts.end() && hrp_it->second.address != 0)
				{
					rbx::primitive_t hrp_prim = hrp_it->second.get_primitive();
					target_pos = hrp_prim.get_position();
					has_target = true;
				}
			}

			if (has_target)
			{
				bool is_visible = wallcheck->is_visible(camera_pos, target_pos);
				if (!is_visible)
				{
					is_behind_wall = true;
					opacity_multiplier = 0.3f;
				}
			}
		}

		bool want_box = is_local_player ? settings::visuals::client_box : settings::visuals::box;
		float actual_box_left = roundf(left);
		float actual_box_right = roundf(left) + roundf(right - left);

		// ── Glow ESP ──────────────────────────────────────────────────────────
		if (!is_local_player && settings::visuals::glow && g_esp_fade_state.glow_opacity > 0.f)
		{
			constexpr int   kLayers = 4;
			constexpr float kStep = 1.5f;   // px expansion per layer
			constexpr float kDecay = 0.40f;  // alpha multiplier per outer layer

			const float gr = settings::visuals::glow_color[0];
			const float gg = settings::visuals::glow_color[1];
			const float gb = settings::visuals::glow_color[2];
			const float ga = settings::visuals::glow_color[3];
			const float base_a = ga * opacity_multiplier * g_esp_fade_state.glow_opacity;

			for (int i = kLayers; i >= 1; --i)
			{
				float expand = static_cast<float>(i) * kStep;
				float layer_a = base_a * std::powf(kDecay, static_cast<float>(kLayers - i));
				ImVec2 gmin(c1.x - expand, c1.y - expand);
				ImVec2 gmax(c1.x + c2.x + expand, c1.y + c2.y + expand);
				ImU32  gcol = IM_COL32(
					static_cast<int>(gr * 255.f),
					static_cast<int>(gg * 255.f),
					static_cast<int>(gb * 255.f),
					static_cast<int>((layer_a < 1.f ? layer_a : 1.f) * 255.f)
				);
				draw->AddRectFilled(gmin, gmax, gcol, 3.f);
			}
		}

		bool want_box_fill = is_local_player ? settings::visuals::client_box_fill : settings::visuals::box_fill;
		float box_fill_fade = is_local_player ? g_esp_fade_state.client_box_fill_opacity : g_esp_fade_state.box_fill_opacity;
		if (want_box_fill)
		{
			ImU32 fill_col;
			if (is_local_player)
			{
				fill_col = helper::color_with_opacity(
					settings::visuals::client_box_fill_color[0],
					settings::visuals::client_box_fill_color[1],
					settings::visuals::client_box_fill_color[2],
					settings::visuals::client_box_fill_color[3],
					opacity_multiplier * box_fill_fade
				);
			}
			else
			{
				fill_col = helper::color_with_opacity(
					settings::visuals::box_fill_color[0],
					settings::visuals::box_fill_color[1],
					settings::visuals::box_fill_color[2],
					settings::visuals::box_fill_color[3],
					opacity_multiplier * box_fill_fade
				);
			}

			ImRect fill_rect(c1.x, c1.y, c1.x + c2.x, c1.y + c2.y);
			int fill_style = is_local_player ? 0 : settings::visuals::box_fill_style;
			if (fill_style == 1)
			{
				// Corner to Corner: top opaque → bottom transparent
				float r = settings::visuals::box_fill_color[0];
				float g = settings::visuals::box_fill_color[1];
				float b = settings::visuals::box_fill_color[2];
				float a = settings::visuals::box_fill_color[3] * opacity_multiplier * box_fill_fade;
				ImU32 c_full = IM_COL32((int)(r * 255), (int)(g * 255), (int)(b * 255), (int)(a * 255));
				ImU32 c_none = IM_COL32((int)(r * 255), (int)(g * 255), (int)(b * 255), 0);
				draw->AddRectFilledMultiColor(fill_rect.Min, fill_rect.Max,
					c_full, c_full, c_none, c_none);
			}
			else if (fill_style == 2)
			{
				// Bottom to Top: bottom opaque → top transparent
				float r = settings::visuals::box_fill_color[0];
				float g = settings::visuals::box_fill_color[1];
				float b = settings::visuals::box_fill_color[2];
				float a = settings::visuals::box_fill_color[3] * opacity_multiplier * box_fill_fade;
				ImU32 c_full = IM_COL32((int)(r * 255), (int)(g * 255), (int)(b * 255), (int)(a * 255));
				ImU32 c_none = IM_COL32((int)(r * 255), (int)(g * 255), (int)(b * 255), 0);
				// upper_left, upper_right, lower_right, lower_left
				draw->AddRectFilledMultiColor(fill_rect.Min, fill_rect.Max,
					c_none, c_none, c_full, c_full);
			}
			else
			{
				draw->AddRectFilled(fill_rect.Min, fill_rect.Max, fill_col);
			}
		}

		if (want_box)
		{
			float box_fade = is_local_player ? g_esp_fade_state.client_box_opacity : g_esp_fade_state.box_opacity;
			ImU32 box_col;
			if (is_local_player)
			{
				box_col = helper::color_with_opacity(
					settings::visuals::client_box_color[0],
					settings::visuals::client_box_color[1],
					settings::visuals::client_box_color[2],
					settings::visuals::client_box_color[3],
					opacity_multiplier * box_fade
				);
			}
			else if ((settings::visuals::use_team_color || settings::visuals::mm2_esp) && entity.has_team_color)
			{
				box_col = helper::color_with_opacity(
					entity.team_color[0],
					entity.team_color[1],
					entity.team_color[2],
					1.0f,
					opacity_multiplier * box_fade
				);
			}
			else
			{
				box_col = helper::color_with_opacity(
					settings::visuals::box_color[0],
					settings::visuals::box_color[1],
					settings::visuals::box_color[2],
					settings::visuals::box_color[3],
					opacity_multiplier * box_fade
				);
			}

			if (is_whitelisted_player) box_col = helper::apply_opacity(IM_COL32(77, 255, 77, 255), opacity_multiplier * box_fade);

			// Target override — red box for targeted player
			if (!is_local_player && !settings::rage::playerlist::target_name.empty() && entity.name == settings::rage::playerlist::target_name)
				box_col = helper::apply_opacity(IM_COL32(255, 50, 50, 255), opacity_multiplier * box_fade);

			if (settings::visuals::box_type == 0)
			{
				helper::box(c1, c2, box_col);
				actual_box_left = c1.x;
				actual_box_right = c1.x + c2.x;
			}
			else
			{
				ImRect rect_bb(c1.x, c1.y, c1.x + c2.x, c1.y + c2.y);
				helper::corner_box(draw, rect_bb.Min, rect_bb.Max, box_col, 1.f);
				actual_box_left = roundf(rect_bb.Min.x);
				actual_box_right = roundf(rect_bb.Max.x);
			}
		}
		float box_center_x = left + (right - left) * 0.5f;
		float box_top = roundf(top);
		float box_bottom = roundf(bottom);
		float box_left = roundf(left);
		float box_right = roundf(right);
		float box_width = box_right - box_left;
		float box_height = box_bottom - box_top;

		// -- ESP Tracers --
		{
			bool want_tracer = is_local_player ? settings::visuals::client_tracer : settings::visuals::tracer;
			float tracer_fade = is_local_player ? g_esp_fade_state.client_tracer_opacity : g_esp_fade_state.tracer_opacity;
			if (want_tracer && tracer_fade > 0.f)
			{
				const float* tc = is_local_player ? settings::visuals::client_tracer_color : settings::visuals::tracer_color;
				const float* oc = is_local_player ? settings::visuals::client_tracer_outline_color : settings::visuals::tracer_outline_color;
				bool  want_out = is_local_player ? settings::visuals::client_tracer_outline : settings::visuals::tracer_outline;
				float thick = is_local_player ? settings::visuals::client_tracer_thickness : settings::visuals::tracer_thickness;
				int   origin = is_local_player ? settings::visuals::client_tracer_origin : settings::visuals::tracer_origin;

				ImU32 col = helper::color_with_opacity(tc[0], tc[1], tc[2], tc[3], opacity_multiplier * tracer_fade);
				ImU32 out_col = helper::color_with_opacity(oc[0], oc[1], oc[2], oc[3], opacity_multiplier * tracer_fade);

				draw_tracer(draw,
					box_left, box_top, box_right, box_bottom,
					col, want_out, out_col, thick,
					static_cast<int>(dims.x), static_cast<int>(dims.y),
					origin);
			}
		}

		ImFont* const font = esp_font ?
			(settings::visuals::esp_font == 0 ? esp_font_tahoma :
				settings::visuals::esp_font == 1 ? esp_font_sp7 : esp_font_arial) :
			ImGui::GetFont();
		const float font_size = esp_font ?
			(settings::visuals::esp_font == 0 ? font_config::tahoma::font_size :
				settings::visuals::esp_font == 1 ? font_config::sp7::font_size : font_config::arial::font_size) :
			ImGui::GetFontSize();

		bool want_healthbar = is_local_player ? settings::visuals::client_healthbar : settings::visuals::healthbar;
		float healthbar_fade = is_local_player ? g_esp_fade_state.client_healthbar_opacity : g_esp_fade_state.healthbar_opacity;
		const std::uint64_t health_state_key = entity.humanoid.address != 0 ? entity.humanoid.address : entity.instance.address;
		if (want_healthbar && entity.health_known && entity.max_health > 0.f)
		{
			const float raw_health = entity.health;
			const float max_health = entity.max_health;

			health_smooth_state_t& state = g_health_smooth_states[health_state_key];
			state.smooth_health += (raw_health - state.smooth_health) * 0.15f;
			state.smooth_health = helper::clamp(state.smooth_health, 0.0f, max_health);

			const float health_percent = state.smooth_health / max_health;
			const float health_percent_actual = health_percent * 100.f;
			const bool use_health_based = settings::visuals::health_based_healthbar;

			// Smooth health-based color: green (100%) -> orange (50%) -> red (0%)
			float color_r, color_g, color_b;
			if (use_health_based)
			{
				if (health_percent >= 0.5f)
				{
					// green (0,1,0) -> orange (1, 0.647, 0)
					float t = (health_percent - 0.5f) / 0.5f; // 1.0 at full, 0.0 at 50%
					color_r = 1.f - t;           // 0 at full, 1 at 50%
					color_g = 0.647f + t * 0.353f; // 0.647 at 50%, 1.0 at full
					color_b = 0.f;
				}
				else
				{
					// orange (1, 0.647, 0) -> red (1, 0, 0)
					float t = health_percent / 0.5f; // 1.0 at 50%, 0.0 at 0%
					color_r = 1.f;
					color_g = 0.647f * t;
					color_b = 0.f;
				}
			}
			else
			{
				const float* color = is_local_player ? settings::visuals::client_healthbar_color : settings::visuals::healthbar_color;
				color_r = color[0];
				color_g = color[1];
				color_b = color[2];
			}

			const float transparency = 255.f * opacity_multiplier * healthbar_fade;
			const float health_bar_height = box_height + 2.f;
			const int bg_alpha = static_cast<int>(255 * opacity_multiplier * healthbar_fade);
			draw->AddRectFilled(ImVec2(box_left - 7.f, box_top - 2.f), ImVec2(box_left - 3.f, box_bottom + 2.f), IM_COL32(0, 0, 0, bg_alpha));
			if (health_percent > 0.f)
			{
				const float health_fill_height = health_bar_height * health_percent;
				const ImVec2 fill_min(box_left - 6.f, box_bottom + 1.f - health_fill_height);
				const ImVec2 fill_max(box_left - 4.f, box_bottom + 1.f);
				if (settings::visuals::gradient_healthbar)
				{
					const float* start = settings::visuals::gradient_healthbar_color_start;
					const float* end = settings::visuals::gradient_healthbar_color_end;
					const ImU32 top = IM_COL32(static_cast<int>(start[0] * 255.f), static_cast<int>(start[1] * 255.f), static_cast<int>(start[2] * 255.f), static_cast<int>(transparency));
					const ImU32 bottom = IM_COL32(static_cast<int>(end[0] * 255.f), static_cast<int>(end[1] * 255.f), static_cast<int>(end[2] * 255.f), static_cast<int>(transparency));
					draw->AddRectFilledMultiColor(fill_min, fill_max, top, top, bottom, bottom);
				}
				else if (use_health_based)
				{
					// 3-stop gradient: green (top) -> orange (mid) -> red (bottom), always visible
					const int alpha_i = static_cast<int>(transparency);
					const ImU32 col_green = IM_COL32(0, 200, 50, alpha_i);
					const ImU32 col_orange = IM_COL32(255, 140, 0, alpha_i);
					const ImU32 col_red = IM_COL32(220, 30, 30, alpha_i);
					const float mid_y = fill_min.y + (fill_max.y - fill_min.y) * 0.5f;
					draw->AddRectFilledMultiColor(fill_min, ImVec2(fill_max.x, mid_y), col_green, col_green, col_orange, col_orange);
					draw->AddRectFilledMultiColor(ImVec2(fill_min.x, mid_y), fill_max, col_orange, col_orange, col_red, col_red);
				}
				else
				{
					draw->AddRectFilled(fill_min, fill_max, IM_COL32(static_cast<int>(color_r * 255.f), static_cast<int>(color_g * 255.f), static_cast<int>(color_b * 255.f), static_cast<int>(transparency)));
				}
			}
		}

		bool want_health_percent = is_local_player ? settings::visuals::client_health_percent : settings::visuals::health_percent;
		float health_percent_fade = is_local_player ? g_esp_fade_state.client_health_percent_opacity : g_esp_fade_state.health_percent_opacity;
		if (want_health_percent && entity.health_known && entity.max_health > 0.f)
		{
			float raw_health = entity.health;
			float max_health = entity.max_health;

			health_smooth_state_t& state = g_health_smooth_states[health_state_key];
			state.smooth_health += (raw_health - state.smooth_health) * 0.15f;
			state.smooth_health = max(0.0f, min(state.smooth_health, max_health));

			float health_percent = state.smooth_health / max_health;
			if (health_percent < 0.f) health_percent = 0.f;
			if (health_percent > 1.f) health_percent = 1.f;

			float health_percent_actual = health_percent * 100.f;
			int health_ceil = static_cast<int>(std::ceilf(health_percent_actual));

			if (health_ceil != static_cast<int>(max_health))
			{
				std::string health_text = std::to_string(health_ceil);
				ImVec2 text_size = font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, health_text.c_str());

				float health_bar_height = box_height + 2.f;
				float health_fill_height = health_bar_height * health_percent;
				float health_bar_top = roundf(box_bottom) + 1.f - health_fill_height;

				float health_bar_left = roundf(box_left) - 7.f;
				float health_bar_right = roundf(box_left) - 3.f;
				float health_bar_center_x = (health_bar_left + health_bar_right) * 0.5f;

				ImVec2 health_text_pos = ImVec2(roundf(health_bar_center_x - text_size.x * 0.5f), roundf(health_bar_top));

				ImU32 health_text_color;
				if (is_local_player)
				{
					health_text_color = helper::color_with_opacity(
						settings::visuals::client_health_percent_color[0],
						settings::visuals::client_health_percent_color[1],
						settings::visuals::client_health_percent_color[2],
						settings::visuals::client_health_percent_color[3],
						opacity_multiplier * health_percent_fade
					);
				}
				else
				{
					health_text_color = helper::color_with_opacity(
						settings::visuals::health_percent_color[0],
						settings::visuals::health_percent_color[1],
						settings::visuals::health_percent_color[2],
						settings::visuals::health_percent_color[3],
						opacity_multiplier * health_percent_fade
					);
				}

				helper::draw_text_outlined(draw, font, font_size, health_text_pos, health_text_color, health_text.c_str());
			}
		}

		bool want_armorbar = is_local_player ? settings::visuals::client_armorbar : settings::visuals::armorbar;
		float armorbar_fade = is_local_player ? g_esp_fade_state.client_armorbar_opacity : g_esp_fade_state.armorbar_opacity;
		bool armor_bar_rendered = false;

		if (want_armorbar && entity.humanoid.address != 0)
		{
			const float raw_armor_percent = entity.armor_percent;
			const int armor_value = entity.armor_value;

			health_smooth_state_t& state = g_health_smooth_states[entity.humanoid.address];
			state.smooth_armor += (raw_armor_percent - state.smooth_armor) * 0.15f;
			state.smooth_armor = helper::clamp(state.smooth_armor, 0.0f, 1.0f);

			float armor_percent = state.smooth_armor;

			if (armor_value > 0 && armor_percent > 0.001f)
			{
				armor_bar_rendered = true;
				float bar_height = 2.0f;
				float bar_y = box_bottom + 4.0f;
				float bar_left = box_left - 1.0f;
				float bar_right = box_right + 1.0f;
				float bar_width = bar_right - bar_left;
				float fill_width = bar_width * armor_percent;

				ImDrawListFlags old_flags = draw->Flags;
				draw->Flags &= ~ImDrawListFlags_AntiAliasedFill;
				draw->Flags |= ImDrawListFlags_AntiAliasedLines;

				draw->AddRectFilled(ImVec2(bar_left - 1.0f, bar_y - 1.0f), ImVec2(bar_right + 1.0f, bar_y + bar_height + 1.0f), IM_COL32(0, 0, 0, 255));
				draw->AddRectFilled(ImVec2(bar_left, bar_y), ImVec2(bar_right, bar_y + bar_height), IM_COL32(45, 45, 45, 220));

				ImU32 armor_col;
				if (is_local_player)
				{
					armor_col = helper::color_with_opacity(
						settings::visuals::client_armorbar_color[0],
						settings::visuals::client_armorbar_color[1],
						settings::visuals::client_armorbar_color[2],
						settings::visuals::client_armorbar_color[3],
						opacity_multiplier * armorbar_fade
					);
				}
				else
				{
					armor_col = helper::color_with_opacity(
						settings::visuals::armorbar_color[0],
						settings::visuals::armorbar_color[1],
						settings::visuals::armorbar_color[2],
						settings::visuals::armorbar_color[3],
						opacity_multiplier * armorbar_fade
					);
				}

				if (fill_width > 0.0f)
				{
					draw->AddRectFilled(ImVec2(bar_left, bar_y), ImVec2(bar_left + fill_width, bar_y + bar_height), armor_col);
				}

				draw->Flags = old_flags;
			}
		}

		bool want_name = is_local_player ? settings::visuals::client_name : settings::visuals::name;
		float name_fade = is_local_player ? g_esp_fade_state.client_name_opacity : g_esp_fade_state.name_opacity;
		if (want_name)
		{
			std::string name_to_display = (settings::visuals::name_display_type == 0) ? entity.display_name : entity.name;
			if (is_local_player && settings::misc::name_spoofer && settings::misc::spoof_display_name[0] != '\0')
				name_to_display = settings::misc::spoof_display_name;
			if (is_whitelisted_player) name_to_display = "[WL] " + name_to_display;
			float text_width = font->CalcTextSizeA(font_size, FLT_MAX, 0.f, name_to_display.c_str()).x;
			int text_len = static_cast<int>(name_to_display.length());
			float actual_width = text_width + (text_len > 0 ? (text_len - 1) * 1.0f : 0.0f);
			float name_x = box_center_x - actual_width * 0.5f;
			float name_y = roundf(box_top) - font_size - 5.f;

			float avatar_size = font_size * 1.5f;
			float avatar_spacing = 5.0f;

			bool want_avatar = is_local_player ? settings::visuals::client_avatar : settings::visuals::avatar;
			if (want_avatar && g_avatar_manager && entity.instance.address != 0 && !entity.is_npc)
			{
				std::uint64_t user_id = 0;
				try
				{
					user_id = memory->read<std::uint64_t>(entity.instance.address + Offsets::Player::UserId);
				}
				catch (...)
				{
				}

				if (user_id != 0 && user_id != 0xFFFFFFFFFFFFFFFF)
				{
					g_avatar_manager->requestAvatar(user_id);

					ImTextureID avatar_texture = g_avatar_manager->getAvatarTexture(user_id);
					if (avatar_texture)
					{
						float avatar_x = name_x - avatar_size - avatar_spacing;
						float avatar_y = name_y + (font_size - avatar_size) * 0.5f;

						ImVec2 avatar_pos(avatar_x, avatar_y);

						draw->AddImage(avatar_texture, avatar_pos, ImVec2(avatar_pos.x + avatar_size, avatar_pos.y + avatar_size), ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, static_cast<int>(255 * opacity_multiplier * name_fade)));
					}
				}
			}

			if (settings::visuals::blend)
			{
				ImU32 name_col_start = ImGui::ColorConvertFloat4ToU32(
					{
						settings::visuals::name_color_blend_start[0],
						settings::visuals::name_color_blend_start[1],
						settings::visuals::name_color_blend_start[2],
						settings::visuals::name_color_blend_start[3]
					}
				);
				ImU32 name_col_end = ImGui::ColorConvertFloat4ToU32(
					{
						settings::visuals::name_color_blend_end[0],
						settings::visuals::name_color_blend_end[1],
						settings::visuals::name_color_blend_end[2],
						settings::visuals::name_color_blend_end[3]
					}
				);
				name_col_start = helper::apply_opacity(name_col_start, opacity_multiplier * name_fade);
				name_col_end = helper::apply_opacity(name_col_end, opacity_multiplier * name_fade);

				if (is_whitelisted_player)
				{
					ImU32 wl_green = helper::apply_opacity(IM_COL32(77, 255, 77, 255), opacity_multiplier * name_fade);
					name_col_start = wl_green;
					name_col_end = wl_green;
				}
				helper::draw_text_blended(draw, font, font_size,
					ImVec2(name_x, name_y),
					name_col_start, name_col_end, name_to_display.c_str());
			}
			else
			{
				ImU32 name_col;
				if (is_local_player)
				{
					name_col = ImGui::ColorConvertFloat4ToU32(
						{
							settings::visuals::client_name_color[0],
							settings::visuals::client_name_color[1],
							settings::visuals::client_name_color[2],
							settings::visuals::client_name_color[3]
						}
					);
				}
				else if ((settings::visuals::use_team_color || settings::visuals::mm2_esp) && entity.has_team_color)
				{
					name_col = ImGui::ColorConvertFloat4ToU32(
						{
							entity.team_color[0],
							entity.team_color[1],
							entity.team_color[2],
							1.0f
						}
					);
				}
				else
				{
					name_col = ImGui::ColorConvertFloat4ToU32(
						{
							settings::visuals::name_color[0],
							settings::visuals::name_color[1],
							settings::visuals::name_color[2],
							settings::visuals::name_color[3]
						}
					);
				}
				name_col = helper::apply_opacity(name_col, opacity_multiplier * name_fade);
				if (is_whitelisted_player) name_col = helper::apply_opacity(IM_COL32(77, 255, 77, 255), opacity_multiplier * name_fade);

				helper::draw_text_outlined(draw, font, font_size,
					ImVec2(name_x, name_y),
					name_col, name_to_display.c_str());
			}
		}

		math::vector3 local_root_pos{};
		bool has_local_root_pos = false;
		if (local_player_address != 0)
		{
			rbx::player_t local_player(local_player_address);
			rbx::model_instance_t local_model = local_player.get_model_instance();
			if (local_model.address != 0)
			{
				rbx::instance_t hrp_instance = local_model.find_first_child("HumanoidRootPart");
				if (hrp_instance.address != 0)
				{
					rbx::part_t hrp_part(hrp_instance.address);
					rbx::primitive_t local_prim = hrp_part.get_primitive();
					if (local_prim.address != 0)
					{
						local_root_pos = local_prim.get_position();
						has_local_root_pos = std::isfinite(local_root_pos.x) && std::isfinite(local_root_pos.y) && std::isfinite(local_root_pos.z);
					}
				}
			}
		}

		math::vector3 target_hrp_pos{};
		bool has_target_hrp = false;
		auto target_hrp_it = entity.parts.find("HumanoidRootPart");
		if (target_hrp_it != entity.parts.end() && target_hrp_it->second.address != 0)
		{
			rbx::primitive_t target_prim = target_hrp_it->second.get_primitive();
			if (target_prim.address != 0)
			{
				target_hrp_pos = target_prim.get_position();
				has_target_hrp = std::isfinite(target_hrp_pos.x) && std::isfinite(target_hrp_pos.y) && std::isfinite(target_hrp_pos.z);
			}
		}

		bool want_distance = is_local_player ? settings::visuals::client_distance : settings::visuals::distance;
		float distance_fade = is_local_player ? g_esp_fade_state.client_distance_opacity : g_esp_fade_state.distance_opacity;
		if (want_distance && has_local_root_pos && has_target_hrp)
		{
			char distance_str[32];
			math::vector3 diff = { target_hrp_pos.x - local_root_pos.x, target_hrp_pos.y - local_root_pos.y, target_hrp_pos.z - local_root_pos.z };
			float distance = std::sqrtf(diff.x * diff.x + diff.y * diff.y + diff.z * diff.z);

			if (settings::visuals::distance_measurement == 1)
			{
				distance *= 0.28f;
				std::snprintf(distance_str, sizeof(distance_str), "%.1fm", distance);
			}
			else
			{
				std::snprintf(distance_str, sizeof(distance_str), "%.1f", distance);
			}

			float text_width = font->CalcTextSizeA(font_size, FLT_MAX, 0.f, distance_str).x;
			int text_len = static_cast<int>(std::strlen(distance_str));
			float actual_width = text_width + (text_len > 0 ? (text_len - 1) * 1.0f : 0.0f);

			ImU32 distance_col;
			if (is_local_player)
			{
				distance_col = ImGui::ColorConvertFloat4ToU32(
					{
						settings::visuals::client_distance_color[0],
						settings::visuals::client_distance_color[1],
						settings::visuals::client_distance_color[2],
						settings::visuals::client_distance_color[3]
					}
				);
			}
			else
			{
				distance_col = ImGui::ColorConvertFloat4ToU32(
					{
						settings::visuals::distance_color[0],
						settings::visuals::distance_color[1],
						settings::visuals::distance_color[2],
						settings::visuals::distance_color[3]
					}
				);
			}
			distance_col = helper::apply_opacity(distance_col, opacity_multiplier * distance_fade);

			float distance_y = roundf(box_bottom) + 5.f;
			if (armor_bar_rendered)
			{
				distance_y = roundf(box_bottom) + 5.0f + 2.0f + 3.0f;
			}

			if (settings::visuals::blend)
			{
				ImU32 distance_col_start = ImGui::ColorConvertFloat4ToU32(
					{
						settings::visuals::name_color_blend_start[0],
						settings::visuals::name_color_blend_start[1],
						settings::visuals::name_color_blend_start[2],
						settings::visuals::name_color_blend_start[3]
					}
				);
				ImU32 distance_col_end = ImGui::ColorConvertFloat4ToU32(
					{
						settings::visuals::name_color_blend_end[0],
						settings::visuals::name_color_blend_end[1],
						settings::visuals::name_color_blend_end[2],
						settings::visuals::name_color_blend_end[3]
					}
				);
				distance_col_start = helper::apply_opacity(distance_col_start, opacity_multiplier * distance_fade);
				distance_col_end = helper::apply_opacity(distance_col_end, opacity_multiplier * distance_fade);

				helper::draw_text_blended(draw, font, font_size,
					ImVec2(box_center_x - actual_width * 0.5f, distance_y),
					distance_col_start, distance_col_end, distance_str);
			}
			else
			{
				helper::draw_text_outlined(draw, font, font_size,
					ImVec2(box_center_x - actual_width * 0.5f, distance_y),
					distance_col, distance_str);
			}
		}

		bool want_tool = is_local_player ? settings::visuals::client_tool : settings::visuals::tool;
		float tool_fade = is_local_player ? g_esp_fade_state.client_tool_opacity : g_esp_fade_state.tool_opacity;
		if (want_tool)
		{
			std::string tool_name;
			if (entity.is_npc)
			{
				tool_name = entity.tool_name;
			}
			else if (entity.instance.address != 0)
			{
				rbx::model_instance_t model = entity.get_character_model();
				if (model.address != 0)
				{
					rbx::instance_t tool_instance = model.find_first_child_by_class("Tool");
					if (tool_instance.address != 0)
					{
						tool_name = tool_instance.get_name();
					}
				}
			}

			if (!tool_name.empty())
			{
				float text_width = font->CalcTextSizeA(font_size, FLT_MAX, 0.f, tool_name.c_str()).x;
				int text_len = static_cast<int>(tool_name.length());
				float actual_width = text_width + (text_len > 0 ? (text_len - 1) * 1.0f : 0.0f);
				float tool_y = roundf(box_bottom) + 5.f;

				if (armor_bar_rendered)
				{
					tool_y = roundf(box_bottom) + 5.0f + 2.0f + 3.0f;
				}

				if (want_distance)
				{
					tool_y += font_size + 2.f;
				}

				if (settings::visuals::blend)
				{
					ImU32 tool_col_start = ImGui::ColorConvertFloat4ToU32(
						{
							settings::visuals::name_color_blend_start[0],
							settings::visuals::name_color_blend_start[1],
							settings::visuals::name_color_blend_start[2],
							settings::visuals::name_color_blend_start[3]
						}
					);
					ImU32 tool_col_end = ImGui::ColorConvertFloat4ToU32(
						{
							settings::visuals::name_color_blend_end[0],
							settings::visuals::name_color_blend_end[1],
							settings::visuals::name_color_blend_end[2],
							settings::visuals::name_color_blend_end[3]
						}
					);
					tool_col_start = helper::apply_opacity(tool_col_start, opacity_multiplier * tool_fade);
					tool_col_end = helper::apply_opacity(tool_col_end, opacity_multiplier * tool_fade);

					helper::draw_text_blended(draw, font, font_size,
						ImVec2(box_center_x - actual_width * 0.5f, tool_y),
						tool_col_start, tool_col_end, tool_name.c_str());
				}
				else
				{
					ImU32 tool_col;
					if (is_local_player)
					{
						tool_col = helper::color_with_opacity(
							settings::visuals::client_tool_color[0],
							settings::visuals::client_tool_color[1],
							settings::visuals::client_tool_color[2],
							settings::visuals::client_tool_color[3],
							opacity_multiplier * tool_fade
						);
					}
					else
					{
						tool_col = helper::color_with_opacity(
							settings::visuals::tool_color[0],
							settings::visuals::tool_color[1],
							settings::visuals::tool_color[2],
							settings::visuals::tool_color[3],
							opacity_multiplier * tool_fade
						);
					}

					helper::draw_text_outlined(draw, font, font_size,
						ImVec2(box_center_x - actual_width * 0.5f, tool_y),
						tool_col, tool_name.c_str());
				}
			}
		}

		// Target indicator below ESP box
		if (!is_local_player && !settings::rage::playerlist::target_name.empty() && entity.name == settings::rage::playerlist::target_name)
		{
			const char* tag_text = "[TARGET]";
			ImU32 tag_col = helper::apply_opacity(IM_COL32(255, 50, 50, 255), opacity_multiplier);
			float tag_width = font->CalcTextSizeA(font_size, FLT_MAX, 0.f, tag_text).x;
			float tag_y = box_bottom + 2.0f;
			helper::draw_text_outlined(draw, font, font_size,
				ImVec2(box_center_x - tag_width * 0.5f, tag_y),
				tag_col, tag_text);
		}

		// MM2 role indicator — only show role label for Sheriff/Murderer, not Innocent
		if (!is_local_player && settings::visuals::mm2_esp && entity.mm2_role > 1)
		{
			const char* role_text = nullptr;
			ImU32 role_col = 0;
			switch (entity.mm2_role)
			{
			case 3: role_text = "[MURDERER]"; role_col = IM_COL32(255, 38, 38, 255); break;
			case 2: role_text = "[SHERIFF]";  role_col = IM_COL32(38, 102, 255, 255); break;
			}
			if (role_text)
			{
				role_col = helper::apply_opacity(role_col, opacity_multiplier);
				float role_width = font->CalcTextSizeA(font_size, FLT_MAX, 0.f, role_text).x;
				float role_y = box_bottom + 2.0f;
				helper::draw_text_outlined(draw, font, font_size,
					ImVec2(box_center_x - role_width * 0.5f, role_y),
					role_col, role_text);
			}
		}

		bool want_flags = is_local_player ? settings::visuals::client_flags : settings::visuals::flags;
		float flags_fade = is_local_player ? g_esp_fade_state.client_flags_opacity : g_esp_fade_state.flags_opacity;
		if (want_flags)
		{
			float current_y = roundf(box_top);

			if (entity.humanoid.address != 0)
			{
				rbx::humanoid_t humanoid(entity.humanoid.address);
				int humanoid_state = static_cast<int>(humanoid.get_state());
				const char* state = "Unknown";

				if (humanoid_state == 8)
				{
					auto head_it = entity.parts.find("Head");
					if (head_it != entity.parts.end() && head_it->second.address != 0)
					{
						rbx::primitive_t head_prim = head_it->second.get_primitive();
						if (head_prim.address != 0)
						{
							math::vector3 head_velocity = memory->read<math::vector3>(head_prim.address + Offsets::Primitive::AssemblyLinearVelocity);
							if (head_velocity.length() < 0.1f)
							{
								state = "Idle";
							}
						}
					}
				}

				if (std::strcmp(state, "Unknown") == 0)
				{
					static const char* states[] = { "FallingDown", "Ragdoll", "GettingUp", "Jumping", "Swimming", "Freefall", "Flying", "Landed", "Running", "Unknown", "RunningNoPhysics", "StrafingNoPhysics", "Climbing", "Seated", "PlatformStanding", "Dead", "Physics", "Unknown", "None" };
					if (humanoid_state >= 0 && humanoid_state < 19)
					{
						state = states[humanoid_state];
					}
				}

				char state_buffer[64];
				std::snprintf(state_buffer, sizeof(state_buffer), "[%s]", state);

				float text_width = font->CalcTextSizeA(font_size, FLT_MAX, 0.f, state_buffer).x;
				float text_len = static_cast<float>(std::strlen(state_buffer));
				float actual_width = text_width + (text_len > 0 ? (text_len - 1) * 1.0f : 0.0f);
				float flag_x = box_right + 5.f;

				if (settings::visuals::blend)
				{
					ImU32 state_col_start = ImGui::ColorConvertFloat4ToU32(
						{
							settings::visuals::name_color_blend_start[0],
							settings::visuals::name_color_blend_start[1],
							settings::visuals::name_color_blend_start[2],
							settings::visuals::name_color_blend_start[3]
						}
					);
					ImU32 state_col_end = ImGui::ColorConvertFloat4ToU32(
						{
							settings::visuals::name_color_blend_end[0],
							settings::visuals::name_color_blend_end[1],
							settings::visuals::name_color_blend_end[2],
							settings::visuals::name_color_blend_end[3]
						}
					);
					state_col_start = helper::apply_opacity(state_col_start, opacity_multiplier * flags_fade);
					state_col_end = helper::apply_opacity(state_col_end, opacity_multiplier * flags_fade);

					helper::draw_text_blended(draw, font, font_size,
						ImVec2(flag_x, current_y),
						state_col_start, state_col_end, state_buffer);
				}
				else
				{
					ImU32 state_col;
					if (is_local_player)
					{
						state_col = helper::color_with_opacity(
							settings::visuals::client_flags_state_colour[0],
							settings::visuals::client_flags_state_colour[1],
							settings::visuals::client_flags_state_colour[2],
							settings::visuals::client_flags_state_colour[3],
							opacity_multiplier * flags_fade
						);
					}
					else
					{
						state_col = helper::color_with_opacity(
							settings::visuals::flags_state_colour[0],
							settings::visuals::flags_state_colour[1],
							settings::visuals::flags_state_colour[2],
							settings::visuals::flags_state_colour[3],
							opacity_multiplier * flags_fade
						);
					}

					helper::draw_text_outlined(draw, font, font_size, ImVec2(flag_x, current_y), state_col, state_buffer);
				}
			}
		}



		// ── offscreen arrows (self + enemies) ────────────────────────────────
		if (settings::visuals::offscreen_arrows)
		{
			draw_offscreen_arrow_for_entity(entity, view, dims);
		}

		// ── player skeleton ──────────────────────────────────────────────────
		if (!is_local_player && settings::visuals::skeleton)
		{
			if (settings::visuals::skeleton_outline)
			{
				ImU32 sk_outline_col = helper::color_with_opacity(
					settings::visuals::skeleton_outline_color[0],
					settings::visuals::skeleton_outline_color[1],
					settings::visuals::skeleton_outline_color[2],
					settings::visuals::skeleton_outline_color[3],
					opacity_multiplier);
				draw_player_skeleton(entity, view, dims, draw, sk_outline_col, 3.5f);
			}
			ImU32 sk_col = helper::color_with_opacity(
				settings::visuals::skeleton_color[0],
				settings::visuals::skeleton_color[1],
				settings::visuals::skeleton_color[2],
				settings::visuals::skeleton_color[3],
				opacity_multiplier);
			draw_player_skeleton(entity, view, dims, draw, sk_col);
		}

		// ── headdot ──────────────────────────────────────────────────────────
		if (!is_local_player && settings::visuals::headdot)
		{
			auto hd_it = entity.parts.find("Head");
			if (hd_it != entity.parts.end() && hd_it->second.address != 0)
			{
				rbx::primitive_t hd_prim = hd_it->second.get_primitive();
				math::vector3 hd_pos = hd_prim.get_position();

				math::vector2 hd_screen;
				if (game::visengine.world_to_screen(hd_pos, hd_screen, dims, view))
				{
					// distScale: larger dot when close, smaller when far
					math::vector3 cam_pos = memory->read<math::vector3>(game::camera + Offsets::Camera::Position);
					math::vector3 hd_diff = hd_pos - cam_pos;
					float hd_dist = std::sqrtf(hd_diff.x * hd_diff.x + hd_diff.y * hd_diff.y + hd_diff.z * hd_diff.z);
					float distScale = (hd_dist > 0.1f) ? (100.0f / hd_dist) : 1.0f;
					if (distScale > 2.0f) distScale = 2.0f;
					if (distScale < 0.2f) distScale = 0.2f;

					const float hd_r = settings::visuals::headdot_thickness * distScale;
					const ImVec2 hd_center(hd_screen.x, hd_screen.y);

					ImU32 hd_col = helper::color_with_opacity(
						settings::visuals::headdot_color[0],
						settings::visuals::headdot_color[1],
						settings::visuals::headdot_color[2],
						settings::visuals::headdot_color[3],
						opacity_multiplier);
					ImU32 hd_out_col = helper::color_with_opacity(
						settings::visuals::headdot_outline_color[0],
						settings::visuals::headdot_outline_color[1],
						settings::visuals::headdot_outline_color[2],
						settings::visuals::headdot_outline_color[3],
						opacity_multiplier);

					if (settings::visuals::headdot_fill)
					{
						if (settings::visuals::headdot_outline)
							draw->AddCircleFilled(hd_center, hd_r + 1.0f * distScale, hd_out_col);
						draw->AddCircleFilled(hd_center, hd_r, hd_col);
					}
					else if (settings::visuals::headdot_outline)
					{
						draw->AddCircle(hd_center, hd_r, hd_out_col, 0, 1.5f * distScale);
					}
				}
			}
		}

		bool want_chams = is_local_player ? settings::visuals::client_chams : settings::visuals::chams;
		float chams_fade = is_local_player ? g_esp_fade_state.client_chams_opacity : g_esp_fade_state.chams_opacity;
		if (want_chams)
		{
			ImU32 fill_col;
			ImU32 outline_col;
			if (is_local_player)
			{
				fill_col = helper::color_with_opacity(
					settings::visuals::client_chams_fill_color[0],
					settings::visuals::client_chams_fill_color[1],
					settings::visuals::client_chams_fill_color[2],
					settings::visuals::client_chams_fill_color[3],
					opacity_multiplier * chams_fade
				);
				outline_col = helper::color_with_opacity(
					settings::visuals::client_chams_outline_color[0],
					settings::visuals::client_chams_outline_color[1],
					settings::visuals::client_chams_outline_color[2],
					settings::visuals::client_chams_outline_color[3],
					opacity_multiplier * chams_fade
				);
			}
			else
			{
				fill_col = helper::color_with_opacity(
					settings::visuals::chams_fill_color[0],
					settings::visuals::chams_fill_color[1],
					settings::visuals::chams_fill_color[2],
					settings::visuals::chams_fill_color[3],
					opacity_multiplier * chams_fade
				);
				outline_col = helper::color_with_opacity(
					settings::visuals::chams_outline_color[0],
					settings::visuals::chams_outline_color[1],
					settings::visuals::chams_outline_color[2],
					settings::visuals::chams_outline_color[3],
					opacity_multiplier * chams_fade
				);
			}

			if (settings::visuals::chams_type == 2)
			{
				render_mesh_chams(entity, view, dims, fill_col, outline_col, draw, settings::visuals::chams_fill_enabled);
			}
			else if (settings::visuals::chams_type == 0)
			{
				render_highlight_chams(entity, view, dims, fill_col, outline_col, draw);
			}
			else if (settings::visuals::chams_type == 1)
			{
				render_cube_chams(entity, view, dims, fill_col, outline_col, draw);
			}
		}

		if (settings::visuals::actual_chams && !is_local_player)
		{
			const float* c = settings::visuals::actual_chams_color;
			ImU32 ac_fill = helper::color_with_opacity(c[0], c[1], c[2], c[3], opacity_multiplier);
			render_cube_chams(entity, view, dims, ac_fill, IM_COL32(0, 0, 0, 0), draw);
		}

		draw_hitbox_3d(entity, view, dims, draw, local_player_address);
	}

	if (settings::custom_entities::show_custom_entities)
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

				cache::entity_t entity;
				entity.instance = custom_entity.instance;
				entity.name = custom_entity.name;
				entity.display_name = custom_entity.name;

				for (const auto& part_pair : custom_entity.parts)
				{
					entity.parts[part_pair.first] = part_pair.second.part;
				}

				bool valid = false;
				float left = FLT_MAX, top = FLT_MAX;
				float right = -FLT_MAX, bottom = -FLT_MAX;

				static const math::vector3 corners[8] = {
					{ -1, -1, -1 },
					{ 1, -1, -1 },
					{ -1, 1, -1 },
					{ 1, 1, -1 },
					{ -1, -1, 1 },
					{ 1, -1, 1 },
					{ -1, 1, 1 },
					{ 1, 1, 1 }
				};

				for (const auto& part_pair : custom_entity.parts)
				{
					if (!part_pair.second.part.address) continue;

					try
					{
						rbx::part_t part_copy = part_pair.second.part;
						rbx::primitive_t primitive = part_copy.get_primitive();
						if (!primitive.address) continue;

						math::vector3 pos = primitive.get_position();
						math::vector3 size = primitive.get_size();
						math::matrix3 rot = primitive.get_rotation();

						if (size.x == 0 || size.y == 0 || size.z == 0)
							continue;

						for (const auto& corner : corners)
						{
							math::vector3 world = pos + rot * math::vector3
							{
								corner.x * size.x * 0.5f,
								corner.y * size.y * 0.5f,
								corner.z * size.z * 0.5f
							};

							math::vector2 out{};
							if (game::visengine.world_to_screen(world, out, dims, view))
							{
								valid = true;
								left = min(left, out.x);
								top = min(top, out.y);
								right = max(right, out.x);
								bottom = max(bottom, out.y);
							}
						}
					}
					catch (...)
					{
						continue;
					}
				}

				if (!valid || left >= right || top >= bottom) continue;

				ImDrawList* draw = ImGui::GetBackgroundDrawList();

				if (settings::visuals::box)
				{
					ImVec2 c1 = { left, top };
					ImVec2 c2 = { right - left, bottom - top };
					ImU32 box_col = IM_COL32(
						static_cast<int>(settings::visuals::box_color[0] * 255.f),
						static_cast<int>(settings::visuals::box_color[1] * 255.f),
						static_cast<int>(settings::visuals::box_color[2] * 255.f),
						static_cast<int>(settings::visuals::box_color[3] * 255.f)
					);
					helper::box(c1, c2, box_col);
				}

				if (settings::visuals::name)
				{
					std::string name_to_display = entity.name;
					ImVec2 text_pos = { left, top - 20.f };
					ImU32 name_col = IM_COL32(
						static_cast<int>(settings::visuals::name_color[0] * 255.f),
						static_cast<int>(settings::visuals::name_color[1] * 255.f),
						static_cast<int>(settings::visuals::name_color[2] * 255.f),
						static_cast<int>(settings::visuals::name_color[3] * 255.f)
					);
					helper::draw_text_outlined(draw, nullptr, 13.f, text_pos, name_col, name_to_display.c_str());
				}

				if (settings::visuals::distance)
				{
					char distance_str[32];
					snprintf(distance_str, sizeof(distance_str), "%.0f studs", custom_entity.distance);
					ImVec2 text_pos = { left, bottom + 5.f };
					ImU32 dist_col = IM_COL32(
						static_cast<int>(settings::visuals::distance_color[0] * 255.f),
						static_cast<int>(settings::visuals::distance_color[1] * 255.f),
						static_cast<int>(settings::visuals::distance_color[2] * 255.f),
						static_cast<int>(settings::visuals::distance_color[3] * 255.f)
					);
					helper::draw_text_outlined(draw, nullptr, 13.f, text_pos, dist_col, distance_str);
				}
			}
		}
	}


	// ── water ripple esp ─────────────────────────────────────────────────────
	if (settings::visuals::water_ripple)
	{
		ImDrawList* draw = ImGui::GetBackgroundDrawList();
		water_ripple::update_and_draw(draw, snapshot, dims, view);
	}
}