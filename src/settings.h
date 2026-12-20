#pragma once
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>
#include <deque>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <sdk/sdk.h>
#include <cache/cache.h>

namespace settings
{

	namespace aimbot
	{
		inline bool enabled{ false };
		inline int keybind{ 0 };
		inline int activation_mode{ 0 };

		inline int mode{ 1 };
		// modes: 0=Mouse, 1=Camera, 2=Silent Aim [PF only]

		inline int target_part{ 1 };
		inline bool air_part_enabled{ false };
		inline int air_part{ 1 };

		inline float fov{ 100.f };
		inline bool use_fov{ false };
		inline bool draw_fov{ false };
		inline float fov_circle_colour[4]{ 1.f, 1.f, 1.f, 1.f };
		inline float fov_outline_colour[4]{ 0.f, 0.f, 0.f, 1.f };

		inline bool smoothing{ false };
		inline float smoothingx{ 10.f };
		inline float smoothingy{ 10.f };

		inline bool enable_prediction{ false };
		inline float prediction_x{ 10.f };
		inline float prediction_y{ 10.f };

		inline bool air_prediction_enabled{ false };
		inline float air_prediction_x{ 10.f };
		inline float air_prediction_y{ 10.f };

		inline int smoothing_style{ 0 };

		inline bool teamcheck{ false };
		inline bool knock_check{ false };
		inline bool anti_katana{ false };
		inline bool sticky_aim{ false };
		inline bool visible_check{ false };   // skip targets behind walls

		inline bool health_check_enabled{ false };
		inline float min_health{ 0.0f };

		namespace triggerbot
		{
			inline bool enabled{ false };
			inline int keybind{ 0 };
			inline int activation_mode{ 0 }; // 0=Toggle, 1=Hold, 2=Always
			inline int fire_mode{ 0 }; // 0=Click, 1=Hold
			inline float clicks_per_second{ 10.f };
			inline float hold_duration{ 0.15f };
			inline float reaction_ms{ 80.f };
			inline float max_distance{ 300.f };
			inline bool max_distance_enabled{ false };
			inline bool wallcheck{ false };
			inline bool visible_check{ false };
		}

		inline bool offset_enabled{ false };
		inline float offset_x{ 0.0f };
		inline float offset_y{ 0.0f };

		// PF Silent Aim settings
		inline float ai_silent_y_offset{ 0.5f };   // upward offset in studs (head adjustment)

		inline bool crosshair{ false };
		inline bool  crosshair_dot{ true };
		inline float crosshair_dot_size{ 3.f };
		inline bool  crosshair_bars{ true };
		inline float crosshair_line_length{ 10.f };
		inline float crosshair_color[4]{ 1.f, 1.f, 1.f, 1.f };
		inline bool  crosshair_label{ true };
		inline char  crosshair_label_text[64]{ "noir.wtf" };

	}

	namespace rage
	{
		namespace autokill
		{
			inline bool enabled{ false };
			inline int keybind{ 0 };
			inline int activation_mode{ 0 }; // 0=Toggle, 1=Hold, 2=Always
		}

		namespace infiniteshot
		{
			inline bool enabled{ false };
		}

		inline bool hitsounds{ false };
		inline int hitsound_type{ 0 };
		inline int hitsound_method{ 0 };
		inline bool rapidfire{ false };
		inline bool fling{ false };
		inline int fling_keybind{ 0 };
		inline int fling_activation_mode{ 1 }; // 0=toggle, 1=hold, 2=always
		inline bool noclip{ false };
		inline bool hit_tracers{ false };
		inline float hit_tracers_color[4]{ 1.0f, 1.0f, 1.0f, 1.0f };
		inline float hit_tracers_duration{ 1.0f };
		inline bool snow_mode{ false };

		namespace hipheight
		{
			inline bool enabled{ false };
			inline float height{ 2.0f };
		}

		namespace hitbox_expander
		{
			inline bool enabled{ false };
			inline int target_part{ 1 };
			inline float size_x{ 2.2f };
			inline float size_y{ 2.2f };
			inline float size_z{ 1.2f };
			inline bool knock_check{ false };
		}

		namespace spin360
		{
			inline bool enabled{ false };
			inline float speed{ 5.0f };
			inline int keybind{ 0 };
			inline int activation_mode{ 0 };
		}


		namespace playerlist
		{
			inline bool enabled{ false };
			inline int selected_index{ -1 };
			inline std::uint64_t selected_address{ 0 };
			inline std::string selected_name{};

			inline bool is_spectating{ false };
			inline std::string spectate_target_name{};
			inline std::uint64_t original_camera_subject{ 0 };

			inline math::vector3 saved_position{};
			inline bool has_saved_position{ false };

			inline std::unordered_set<std::string> whitelist{};

			inline std::string target_name{};
			inline std::uint64_t target_address{ 0 };
		}

		inline bool is_whitelisted(const std::string& name)
		{
			return playerlist::whitelist.count(name) > 0;
		}
	}

	namespace desync
	{
		inline bool enabled{ false };
		inline int keybind{ 0 };
		inline int keybind_mode{ 0 }; // 0=Toggle, 1=Hold, 2=Always

		namespace visualizer
		{
			inline bool enabled{ false };
			inline float color[4]{ 0.0f, 0.8f, 1.0f, 1.0f };
			inline float thickness{ 2.0f };
			inline bool pulse{ true };
		}
	}

	namespace magicbullet
	{
		inline bool enabled{ false };
		inline int keybind{ 0 };
		inline int activation_mode{ 0 }; // 0=Toggle, 1=Hold, 2=Always
		inline int target_source{ 2 };    // 0=Silent Aim, 1=Aimbot, 2=Auto (try both)
		inline float offset_distance{ 5.0f }; // studs away from target to teleport
		inline int hold_ms{ 50 };             // ms to stay at target position
		inline int tp_iterations{ 8000 };     // write iterations for stable teleport
	}

	namespace custom_entities
	{
		struct custom_entity_t
		{
			rbx::instance_t instance;
			std::string name;
			std::string container_path;
			float distance = 0.f;
			std::unordered_map<std::string, cache::part_data_t> parts;
			cache::part_data_t root_part;
			cache::part_data_t head;
			bool enabled = true;
		};

		struct custom_container_t
		{
			std::string path;
			std::string name;
			bool enabled = true;
			std::vector<custom_entity_t> entities;
		};

		inline std::vector<custom_container_t> containers;
		inline std::string current_input = "Workspace.Bots";
		inline bool show_custom_entities = false;
		inline bool auto_refresh = false;
		inline float refresh_rate = 0.005f;
	}

	namespace silentaim
	{
		inline bool enabled{ false };
		inline int keybind{ 0 };
		inline int activation_mode{ 0 };

		inline int target_part{ 1 };

		inline float fov{ 100.f };
		inline bool use_fov{ true };
		inline bool draw_fov{ true };
		inline bool attach_fov_to_target{ false };
		inline float fov_circle_colour[4]{ 1.f, 1.f, 1.f, 1.f };
		inline float fov_outline_colour[4]{ 0.f, 0.f, 0.f, 1.f };

		inline bool enable_prediction{ false };
		inline float prediction_x{ 10.f };
		inline float prediction_y{ 10.f };

		inline bool sticky_aim{ false };
		inline bool auto_switch{ false };
		inline bool spoof_mouse{ true };
		inline bool use_aimbot_target{ false };

		inline bool teamcheck{ false };
		inline bool guncheck{ false };
		inline bool knock_check{ false };

		inline int priorities{ 0 };
		inline bool health_check_enabled{ false };
		inline float min_health{ 0.0f };

		inline bool hitchance_enabled{ false };
		inline float hitchance{ 100.0f };

		inline bool draw_target_dot{ false };
		inline float target_dot_color[4]{ 1.f, 0.f, 0.f, 1.f };
		inline float target_dot_size{ 4.0f };

		inline bool draw_snap_line{ false };
		inline float snap_line_color[4]{ 1.f, 1.f, 1.f, 1.f };

		// raycast hook settings
		inline bool wallbang_enabled{ false };
		inline float scale{ 1.15f };

		namespace triggerbot
		{
			inline bool enabled{ false };
			inline int keybind{ 0 };
			inline int activation_mode{ 0 }; // 0=Toggle, 1=Hold, 2=Always
			inline int fire_mode{ 0 }; // 0=Click, 1=Hold
			inline float clicks_per_second{ 10.f };
			inline float hold_duration{ 0.15f };
			inline float reaction_ms{ 80.f };
			inline float max_distance{ 300.f };
			inline bool max_distance_enabled{ false };
			inline bool wallcheck{ false };
			inline bool visible_check{ false };
		}
	}

	namespace visuals
	{
		inline bool radar_enabled{ false };
		inline float radar_size{ 0.f };

		inline bool enable_enemies{ false };
		inline bool enable_client{ false };

		inline bool esp_preview{ false };

		inline bool box{ false };
		inline int box_type{ 0 };
		inline float box_color[4]{ 1.f, 1.f, 1.f, 1.f };
		inline bool box_fill{ false };
		inline float box_fill_color[4]{ 1.0f, 0.55f, 0.80f, 0.3f }; // soft pink
		inline int  box_fill_style{ 0 };  // 0=Full  1=Corner to Corner  2=Bottom to Top

		inline bool name{ false };
		inline int name_type{ 0 };
		inline int name_display_type{ 0 };
		inline float name_color[4]{ 1.f, 1.f, 1.f, 1.f };
		inline float name_color_blend_start[4]{ 1.f, 1.f, 1.f, 1.f };
		inline float name_color_blend_end[4]{ 0.f, 0.f, 1.f, 1.f };
		inline bool blend{ false };
		inline bool avatar{ false };

		inline bool healthbar{ false };
		inline float healthbar_color[4]{ 0.f, 1.f, 0.f, 1.f };
		inline bool health_based_healthbar{ false };
		inline bool gradient_healthbar{ false };
		inline float gradient_healthbar_color_start[4]{ 1.f, 1.f, 1.f, 1.f };
		inline float gradient_healthbar_color_end[4]{ 0.f, 1.f, 0.f, 1.f };
		inline bool health_percent{ false };
		inline float health_percent_color[4]{ 1.f, 1.f, 1.f, 1.f };

		inline bool armorbar{ false };
		inline float armorbar_color[4]{ 0.275f, 0.627f, 1.f, 1.f };

		inline bool distance{ false };
		inline int distance_measurement{ 0 };
		inline float distance_color[4]{ 1.f, 1.f, 1.f, 1.f };

		inline bool tool{ false };
		inline float tool_color[4]{ 1.f, 1.f, 1.f, 1.f };

		inline int esp_font{ 0 };
		inline bool local_player{ false };
		inline bool chams{ false };
		inline int chams_type{ 1 };
		inline float chams_fill_color[4]{ 1.f, 0.6f, 0.85f, 0.5f }; // light pink
		inline float chams_outline_color[4]{ 1.f, 1.f, 1.f, 1.f };
		inline bool chams_fill_enabled{ true };
		inline bool chams_outline_enabled{ true };

		inline bool target_warning_icon{ false };
		inline float target_warning_icon_size{ 24.0f };

		inline bool flags{ false };
		inline float flags_state_colour[4]{ 1.f, 1.f, 1.f, 1.f };

		inline bool client_box{ false };
		inline float client_box_color[4]{ 1.f, 1.f, 1.f, 1.f };
		inline bool client_box_fill{ false };
		inline float client_box_fill_color[4]{ 1.0f, 0.55f, 0.80f, 0.3f }; // soft pink

		inline bool client_name{ false };
		inline float client_name_color[4]{ 1.f, 1.f, 1.f, 1.f };
		inline bool client_avatar{ false };

		inline bool client_healthbar{ false };
		inline float client_healthbar_color[4]{ 0.f, 1.f, 0.f, 1.f };
		inline bool client_health_percent{ false };
		inline float client_health_percent_color[4]{ 1.f, 1.f, 1.f, 1.f };

		inline bool client_armorbar{ false };
		inline float client_armorbar_color[4]{ 0.275f, 0.627f, 1.f, 1.f };

		inline bool client_distance{ false };
		inline float client_distance_color[4]{ 1.f, 1.f, 1.f, 1.f };

		inline bool client_tool{ false };
		inline float client_tool_color[4]{ 1.f, 1.f, 1.f, 1.f };

		inline bool client_chams{ false };
		inline float client_chams_fill_color[4]{ 1.f, 0.6f, 0.85f, 0.5f }; // light pink
		inline float client_chams_outline_color[4]{ 1.f, 1.f, 1.f, 1.f };

		inline bool client_flags{ false };
		inline float client_flags_state_colour[4]{ 1.f, 1.f, 1.f, 1.f };

		// ── Client ESP extended (matching Enemy ESP) ─────────────────────
		inline int   client_box_type{ 0 };
		inline int   client_box_fill_style{ 0 };
		inline int   client_name_type{ 0 };
		inline int   client_name_display_type{ 0 };
		inline bool  client_blend{ false };
		inline float client_name_color_blend_start[4]{ 1.f, 1.f, 1.f, 1.f };
		inline float client_name_color_blend_end[4]{ 1.f, 1.f, 1.f, 1.f };
		inline bool  client_gradient_healthbar{ false };
		inline float client_gradient_healthbar_color_start[4]{ 0.f, 1.f, 0.f, 1.f };
		inline float client_gradient_healthbar_color_end[4]{ 1.f, 0.f, 0.f, 1.f };
		inline int   client_distance_measurement{ 0 };
		inline bool  client_skeleton{ false };
		inline float client_skeleton_color[4]{ 1.f, 1.f, 1.f, 0.9f };
		inline bool  client_skeleton_outline{ false };
		inline float client_skeleton_outline_color[4]{ 0.f, 0.f, 0.f, 0.9f };
		inline bool  client_headdot{ false };
		inline float client_headdot_thickness{ 3.0f };
		inline bool  client_headdot_fill{ true };
		inline float client_headdot_color[4]{ 1.f, 1.f, 1.f, 1.f };
		inline bool  client_headdot_outline{ true };
		inline float client_headdot_outline_color[4]{ 0.f, 0.f, 0.f, 1.f };
		inline bool  client_offscreen_arrows{ false };
		inline float client_offscreen_arrows_color[4]{ 1.f, 1.f, 1.f, 1.f };
		inline bool  client_water_ripple{ false };
		inline float client_water_ripple_color[4]{ 0.3f, 0.8f, 1.f, 1.f };
		inline bool  client_actual_chams{ false };
		inline float client_actual_chams_color[4]{ 1.f, 0.f, 0.f, 1.f };
		inline bool  client_glow{ false };
		inline float client_glow_color[4]{ 1.f, 0.3f, 0.3f, 0.45f };
		inline bool  client_native_chams{ false };
		inline int   client_native_chams_mode{ 0 };
		inline float client_native_chams_color[4]{ 1.f, 0.3f, 0.3f, 0.9f };
		inline float client_native_chams_glow_color[4]{ 1.f, 0.5f, 0.1f, 1.f };
		inline bool  client_native_chams_glow{ false };
		inline float client_native_chams_glow_strength{ 0.5f };
		inline bool  client_highlight_chams_enabled{ false };
		inline float client_highlight_chams_fill_color[4]{ 1.f, 0.f, 0.f, 0.5f };
		inline float client_highlight_chams_outline_color[4]{ 1.f, 1.f, 1.f, 1.f };
		inline bool  client_highlight_chams_outline_enabled{ true };
		inline bool  client_highlight_chams_through_walls{ true };
		inline bool  client_chams_fill_enabled{ true };
		inline bool  client_chams_outline_enabled{ false };
		inline bool  client_radar_enabled{ false };
		inline float client_radar_size{ 150.f };
		inline bool  client_target_warning_icon{ false };
		inline float client_target_warning_icon_size{ 32.f };

		inline bool client_headless{ false };
		inline bool client_korblox{ false };

		inline bool debug_wallcheck{ false };

		inline bool view_hitbox{ false };
		inline float view_hitbox_color[4]{ 1.f, 0.f, 0.f, 1.f };

		inline float fade_in_speed{ 5.0f };
		inline float fade_out_speed{ 5.0f };

		inline bool knock_check{ false };
		inline bool teamcheck{ false };
		inline bool use_team_color{ false };
		inline bool ignore_whitelisted{ false };

		inline bool max_distance_enabled{ false };
		inline float max_distance{ 500.f };

		inline bool mm2_esp{ false };

		inline bool hit_tracers_enabled{ false };
		inline int hit_tracers_method{ 0 };
		inline float hit_tracers_color[4]{ 1.0f, 1.0f, 1.0f, 1.0f };
		inline float hit_tracers_duration{ 1.0f };

		// ESP Tracers
		inline bool tracer{ false };
		inline float tracer_color[4]{ 1.f, 1.f, 1.f, 1.f }; // white
		inline bool tracer_outline{ true };
		inline float tracer_outline_color[4]{ 0.f, 0.f, 0.f, 1.f };
		inline float tracer_thickness{ 1.5f };
		inline int tracer_origin{ 1 }; // 0=bottom 1=top 2=center

		inline bool client_tracer{ false };
		inline float client_tracer_color[4]{ 0.3f, 1.f, 0.3f, 1.f };
		inline bool client_tracer_outline{ true };
		inline float client_tracer_outline_color[4]{ 0.f, 0.f, 0.f, 1.f };
		inline float client_tracer_thickness{ 1.5f };
		inline int client_tracer_origin{ 1 }; // 0=bottom 1=top 2=center

		inline bool skeleton{ false };
		inline float skeleton_color[4]{ 1.f, 1.f, 1.f, 0.9f };
		inline bool skeleton_outline{ false };
		inline float skeleton_outline_color[4]{ 0.f, 0.f, 0.f, 0.9f };

		// ── headdot ──────────────────────────────────────────────────────────
		inline bool headdot{ false };
		inline float headdot_thickness{ 3.0f };
		inline bool headdot_fill{ true };
		inline float headdot_color[4]{ 1.f, 1.f, 1.f, 1.f };
		inline bool headdot_outline{ true };
		inline float headdot_outline_color[4]{ 0.f, 0.f, 0.f, 1.f };

		// ── offscreen arrows ─────────────────────────────────────────────────
		inline bool offscreen_arrows{ false };
		inline float offscreen_arrows_color[4]{ 1.f, 1.f, 1.f, 1.f };

		// ── water ripple esp ─────────────────────────────────────────────────
		inline bool water_ripple{ false };
		inline float water_ripple_color[4]{ 0.3f, 0.8f, 1.f, 1.f }; // cyan-blue

		// actual chams (memory-write Color3 to body parts)
		inline bool actual_chams{ false };
		inline float actual_chams_color[4]{ 1.f, 0.f, 0.f, 1.f }; // default red

		// ── glow esp ─────────────────────────────────────────────────────────
		inline bool  glow{ false };
		inline float glow_color[4]{ 1.f, 0.3f, 0.3f, 0.45f };   // soft red, semi-transparent

		// ── native chams (D3D11 vtable hook) ────────────────────────────────────
		inline bool  native_chams{ false };
		inline int   native_chams_mode{ 0 };                                    // 0–7 shader index
		inline float native_chams_color[4]{ 1.f, 0.3f, 0.3f, 0.9f };          // base tint RGBA
		inline float native_chams_glow_color[4]{ 1.f, 0.5f, 0.1f, 1.f };      // rim/glow tint
		inline bool  native_chams_glow{ false };
		inline float native_chams_glow_strength{ 0.5f };                        // 0–1

		// ── Highlight Chams (Maple-style) ───────────────────────────────
		inline bool  highlight_chams_enabled{ false };
		inline float highlight_chams_fill_color[4]{ 1.f, 0.f, 0.f, 0.5f };     // fill RGBA
		inline float highlight_chams_outline_color[4]{ 1.f, 1.f, 1.f, 1.f };   // outline RGBA
		inline bool  highlight_chams_outline_enabled{ true };
		inline bool  highlight_chams_through_walls{ true };                      // depth=AlwaysOnTop
		inline bool  highlight_chams_teammates{ false };                         // apply to teammates

		namespace lightning
		{
			inline bool  enabled{ false };
			inline float interval{ 10.f }; // seconds between strikes [5, 20]
		}

		inline bool  sky_shader{ false };
		inline int   sky_shader_style{ 0 };        // 0=Liquid 1=Aurora 2=Stars 3=Galaxy 4=Retrowave 5=Sunset 6=Plasma
		inline float sky_shader_tint[4]{ 1.f, 1.f, 1.f, 1.f };
	}

	namespace movement
	{
		namespace speedhack
		{
			inline bool enabled{ false };
			inline int mode{ 0 };
			inline float speed{ 50.0f };
			inline int keybind{ 0 };
			inline int activation_mode{ 0 };
		}

		namespace jumphack
		{
			inline bool enabled{ false };
			inline float value{ 50.0f };
			inline int keybind{ 0 };
			inline int activation_mode{ 0 };
		}

		namespace nojumpcooldown
		{
			inline bool enabled{ false };
		}

		namespace bhop
		{
			inline bool enabled{ false };
			inline int keybind{ 0 };
			inline int activation_mode{ 2 }; // 0=toggle, 1=hold, 2=always
		}

		namespace flyhack
		{
			inline bool enabled{ false };
			inline int mode{ 0 };
			inline float speed{ 50.0f };
			inline int keybind{ 0 };
			inline int activation_mode{ 0 };
		}

		namespace tickrate
		{
			inline bool enabled{ false };
			inline float value{ 240.0f };
		}

		namespace orbit
		{
			inline bool enabled{ false };
			inline int keybind{ 0 };
			inline int activation_mode{ 0 }; // 0=Toggle, 1=Hold, 2=Always
			inline int orbit_type{ 0 };
			inline float speed{ 30.0f };
			inline float radius{ 10.0f };
			inline float height_offset{ 10.0f };
			inline bool spectate_target{ false };
			inline bool randomize{ false };
			inline float randomize_x{ 5.0f };
			inline float randomize_y{ 5.0f };
		}

		namespace gravity
		{
			inline bool enabled{ false };
			inline float value{ 196.2f };
		}

		namespace freecam
		{
			inline bool  enabled{ false };
			inline float speed{ 50.f };
			inline float sensitivity{ 0.003f };
			inline int   key{ 0 };       // VK code, 0 = always on when enabled
			inline int   key_mode{ 0 };  // 0=always 1=toggle 2=hold
		}

	}

	namespace ui
	{
		inline bool watermark{ true };
		inline bool keybinds{ true };
		// Runtime accent colour — synced into T::ACCENT every frame before apply_theme().
		// Default: rose-red (#EB2341)
		inline float accent_color[4]{ 235 / 255.f, 35 / 255.f, 124 / 255.f, 1.f }; // #EB237C
		// Transparent mode: solid black (false) vs semi-transparent black (true)
		inline bool transparent{ false };
	}

	namespace watermark
	{
		// Elements toggle
		inline bool show_cheat_name{ true };
		inline bool show_display_name{ false };
		inline bool show_username{ false };
		inline bool show_fps{ true };
		inline bool show_server_ip{ false };

		// Separator
		inline int separator_type{ 0 }; // 0= " | ", 1= " - ", 2= " / ", 3= " :: ", 4= "  "

		// Color
		inline float text_color[4]{ 1.f, 1.f, 1.f, 1.f };
		inline bool rainbow{ false };
		inline float rainbow_speed{ 1.0f };

		// Drag position (saved)
		inline float pos_x{ 20.0f };
		inline float pos_y{ 100.0f };
		inline bool pos_initialized{ false };
	}

	namespace menu
	{
		inline int menu_keybind{ VK_INSERT };
		inline int panic_key{ VK_F7 };
		inline bool watermark{ false };
		inline bool streamproof{ false };
		inline bool vsync{ false };
		inline bool hide_console{ true };
		inline bool performance_mode{ false };
	}

	namespace lighting
	{
		namespace fog
		{
			inline bool enabled{ false };
			inline float fog_start{ 0.0f };
			inline float fog_end{ 500.0f };
			inline float fog_r{ 0.75f };
			inline float fog_g{ 0.75f };
			inline float fog_b{ 0.75f };
		}

		namespace shadows
		{
			inline bool disable{ false };
		}

		namespace clocktime
		{
			inline bool enabled{ false };
			inline float clock_time{ 12.0f };
		}

		namespace skybox
		{
			inline bool enabled{ false };
			inline int preset_index{ 0 };
		}

		namespace exposure
		{
			inline bool enabled{ false };
			inline float exposure{ 0.f };
		}

		namespace ambient
		{
			inline bool enabled{ false };
			inline float color[3]{ 0.5f, 0.5f, 0.5f };
		}

	}

	namespace exploits
	{
		namespace antiafk
		{
			inline bool enabled{ false };
		}

		namespace freezeplayer
		{
			inline bool enabled{ false };
			inline int keybind{ 0 };
			inline int activation_mode{ 0 };
		}

	}

	namespace cilent
	{
		namespace fpscaps
		{
			inline bool enabled{ false };
		}
	}

	namespace globals
	{
		inline bool is_game_active{ true };
		inline std::string offset_validation_result{};
		inline std::mutex offset_validation_mutex{};
	}

	namespace troll
	{
		// Animation changer
		inline bool  animchanger{ false };
		inline int   anim_idle{ 0 };
		inline int   anim_run{ 0 };
		inline int   anim_walk{ 0 };
		inline int   anim_jump{ 0 };
		inline int   anim_fall{ 0 };
		inline int   anim_climb{ 0 };
		inline int   anim_swim{ 0 };
	}

	namespace npc
	{
		inline bool  esp_enabled{ false };
		inline bool  esp_box{ true };
		inline bool  esp_skeleton{ true };
		inline bool  esp_names{ true };
		inline float esp_color[4]{ 0.55f, 0.85f, 1.0f, 1.0f };     // cyan-ish
		inline float skeleton_color[4]{ 1.0f, 1.0f, 1.0f, 0.9f };      // white

		inline bool  aimbot_enabled{ false };
		inline float aimbot_fov{ 150.f };
		inline int   aimbot_part{ 0 };  // 0=Head, 1=Torso/Root
	}

	namespace misc
	{
		inline bool name_spoofer{ false };
		inline char spoof_display_name[64]{};

		inline bool sensitivity_enabled{ false };
		inline float sensitivity{ 1.f };

		namespace camera_fov
		{
			inline bool enabled{ false };
			inline float fov{ 70.0f };
		}
	}

	namespace skinchanger
	{
		inline bool enabled{ false };
		inline bool auto_reapply{ true };
		inline float reapply_interval{ 1.0f };
		inline int probe_keybind{ VK_F5 };  // F5 to probe held weapon

		// per-weapon skin selection (index into skin list, 0 = stock)
		// 49 weapons total (RivalsWeapon::COUNT)
		inline int skin_selection[49] = {};

		// legacy toggles (kept for config compat)
		inline bool bone_claw_rifle{ false };
		inline bool crystal_scythe{ false };
	}

}