// spotify.cpp — Gelato-style Spotify widget for Forsaken
// Ported from gelato/src/core/cheat/features/spotify/spotifyviewer.cpp

// Win32 guards must come first — before any windows header pulled in transitively
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#define VC_EXTRA_LEAN

// WinRT headers must be included before any windows.h / wrl / shcore pulls
// in the full Win32 namespace — otherwise the coroutine machinery conflicts.
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>

// WRL + WIC (safe after winrt/base.h)
#include <wrl/client.h>
#include <shcore.h>
#include <wincodec.h>

// Project headers (these pull windows.h transitively — must come after winrt)
#include "spotify.h"
#include "Lyrics.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <settings.h>
#include <render/render.h>

// ── MenuTheme stub ──────────────────────────────────────────────────────────
// spotify.cpp references MenuTheme::Fonts::SemiBold for an optional bold font.
// Stubbed to nullptr — the existing fallback uses the default ImGui font.
namespace MenuTheme { struct Fonts { static inline ImFont* SemiBold = nullptr; }; }

#include <string>
#include <chrono>
#include <thread>
#include <sstream>
#include <iomanip>
#include <cwctype>
#include <algorithm>
#include <map>

#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "shcore.lib")
#pragma comment(lib, "windowscodecs.lib")

using namespace winrt::Windows::Media::Control;
using namespace winrt::Windows::Storage::Streams;
using Microsoft::WRL::ComPtr;

// forward declaration for Lyrics fetch helper defined in Lyrics.cpp
bool Lyrics_fetch(Lyrics& lyr, const std::wstring& artist, const std::wstring& title, int duration_ms);

// Global state vars written each frame by spotify::render(), read by menu.cpp
extern int64_t sp_position_ms;
extern int64_t sp_duration_ms;
extern bool    sp_playing;
extern float   sp_smooth_ms;

// Transport icon SRVs — defined at file scope in menu.cpp (no namespace).
// Declared here at file scope so they are resolved correctly by the linker.
extern ID3D11ShaderResourceView* g_sp_icon_play;
extern ID3D11ShaderResourceView* g_sp_icon_pause;
extern ID3D11ShaderResourceView* g_sp_icon_next;
extern ID3D11ShaderResourceView* g_sp_icon_prev;
extern ID3D11ShaderResourceView* g_sp_logo_srv;

namespace spotify {

	bool enabled = true; // on by default
	static float s_ao = 0.f;   // overlay fade-in alpha, reset by reset_fade()

	static ID3D11Device* g_device = nullptr;
	static ID3D11DeviceContext* g_context = nullptr;
	ComPtr<ID3D11ShaderResourceView> g_album_art_srv;

	static GlobalSystemMediaTransportControlsSessionManager g_manager = nullptr;
	GlobalSystemMediaTransportControlsSession        g_session = nullptr;

	static std::wstring g_title;
	static std::wstring g_artist;
	static std::wstring g_album;
	static int64_t      g_position = 0;
	static int64_t      g_duration = 0;
	bool                g_playing = false;
	static bool         g_thumbnail_dirty = false;
	static bool         g_initialized = false;

	static Lyrics g_lyrics;
	static std::chrono::steady_clock::time_point g_last_lyrics_fetch{};
	static bool g_lyrics_requested = false;

	// ── helpers ────────────────────────────────────────────────────────────────
	static auto lerp_speed() -> float {
		return ImGui::GetIO().DeltaTime * (1.0f / 0.05f);
	}

	template <typename T>
	static auto lerp(T a, T b, float t) -> T { return a + (b - a) * t; }

	static auto col_u32(unsigned int hex, float a = 1.0f) -> ImU32 {
		return IM_COL32(
			(int)((hex >> 16) & 0xFF),
			(int)((hex >> 8) & 0xFF),
			(int)(hex & 0xFF),
			(int)(a * 255));
	}

	// ── WIC thumbnail loader ──────────────────────────────────────────────────
	static auto load_thumbnail_from_stream(IRandomAccessStream stream) -> void {
		if (!g_device) return;
		g_album_art_srv = nullptr;
		try {
			ComPtr<IStream> wic_stream;
			{
				winrt::com_ptr<::IStream> temp;
				temp.attach(nullptr);
				HRESULT hr = CreateStreamOverRandomAccessStream(
					reinterpret_cast<IUnknown*>(winrt::get_abi(stream)),
					IID_PPV_ARGS(temp.put()));
				if (FAILED(hr)) return;
				wic_stream = temp.detach();
			}

			ComPtr<IWICImagingFactory> wic_factory;
			if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr,
				CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic_factory)))) return;

			ComPtr<IWICBitmapDecoder> decoder;
			if (FAILED(wic_factory->CreateDecoderFromStream(wic_stream.Get(), nullptr,
				WICDecodeMetadataCacheOnLoad, &decoder))) return;

			ComPtr<IWICBitmapFrameDecode> frame;
			if (FAILED(decoder->GetFrame(0, &frame))) return;

			UINT width = 0, height = 0;
			frame->GetSize(&width, &height);
			if (!width || !height) return;

			ComPtr<IWICFormatConverter> conv;
			if (FAILED(wic_factory->CreateFormatConverter(&conv))) return;
			if (FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA,
				WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) return;

			UINT stride = width * 4;
			UINT image_size = stride * height;
			std::vector<uint8_t> pixels(image_size);
			WICRect rect{ 0, 0, (INT)width, (INT)height };
			if (FAILED(conv->CopyPixels(&rect, stride, image_size, pixels.data()))) return;

			D3D11_TEXTURE2D_DESC desc{};
			desc.Width = width; desc.Height = height;
			desc.MipLevels = 1; desc.ArraySize = 1;
			desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
			desc.SampleDesc.Count = 1;
			desc.Usage = D3D11_USAGE_DEFAULT;
			desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

			D3D11_SUBRESOURCE_DATA sd{}; sd.pSysMem = pixels.data(); sd.SysMemPitch = stride;

			ComPtr<ID3D11Texture2D> tex;
			if (FAILED(g_device->CreateTexture2D(&desc, &sd, &tex))) return;

			D3D11_SHADER_RESOURCE_VIEW_DESC svd{};
			svd.Format = desc.Format;
			svd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
			svd.Texture2D.MipLevels = 1;

			ComPtr<ID3D11ShaderResourceView> srv;
			if (SUCCEEDED(g_device->CreateShaderResourceView(tex.Get(), &svd, &srv)))
				g_album_art_srv = srv;
		}
		catch (...) {}
	}

	static auto load_thumbnail() -> void {
		if (!g_session) return;
		try {
			auto mp = g_session.TryGetMediaPropertiesAsync().get();
			if (!mp) return;
			auto ref = mp.Thumbnail();
			if (!ref) return;
			auto stream = ref.OpenReadAsync().get();
			if (stream) load_thumbnail_from_stream(stream);
		}
		catch (...) {}
	}

	static auto update_session_info() -> void {
		if (!g_session) return;
		try {
			auto mp = g_session.TryGetMediaPropertiesAsync().get();
			if (mp) {
				auto nt = mp.Title();
				auto na = mp.Artist();
				auto nb = mp.AlbumTitle();
				bool changed = (nt != g_title) || (na != g_artist) || (nb != g_album);
				g_title = nt.c_str(); g_artist = na.c_str(); g_album = nb.c_str();
				if (changed) {
					g_thumbnail_dirty = true;
					g_lyrics_requested = false;
					g_lyrics = Lyrics{};
				}
			}
			auto tl = g_session.GetTimelineProperties();
			if (tl) {
				g_position = std::chrono::duration_cast<std::chrono::milliseconds>(tl.Position()).count();
				g_duration = std::chrono::duration_cast<std::chrono::milliseconds>(tl.EndTime()).count();
			}
			auto pb = g_session.GetPlaybackInfo();
			if (pb)
				g_playing = pb.PlaybackStatus() ==
				GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
		}
		catch (...) {}
	}

	static auto fetch_lyrics() -> void {
		if (g_lyrics_requested) return;
		if (g_title.empty() && g_artist.empty()) return;
		auto now = std::chrono::steady_clock::now();
		if (now - g_last_lyrics_fetch < std::chrono::seconds(5)) return;
		g_last_lyrics_fetch = now;
		try {
			if (Lyrics_fetch(g_lyrics, g_artist, g_title, (int)g_duration))
				g_lyrics_requested = true;
		}
		catch (...) {}
	}

	// ── public API ─────────────────────────────────────────────────────────────

	// tick() runs every frame regardless of menu state — keeps WinRT data fresh
	// so the menu island always shows the current track/art/position.
	auto tick() -> void {
		if (!g_initialized) return;
		if (!g_session) {
			if (g_manager) g_session = g_manager.GetCurrentSession();
			if (!g_session) return;
		}
		update_session_info();
		::sp_position_ms = g_position;
		::sp_duration_ms = g_duration;
		::sp_playing = g_playing;
		if (g_thumbnail_dirty) {
			g_thumbnail_dirty = false;
			load_thumbnail();
		}

		// Advance smooth playback position every frame so the menu progress
		// bar stays live even when the overlay is hidden (menu open).
		auto& io2 = ImGui::GetIO();
		static float   s_smooth_ms = 0.f;
		static int64_t s_last_gpos = 0;
		if (g_playing && g_duration > 0) {
			s_smooth_ms += io2.DeltaTime * 1000.f;
			if (g_position != s_last_gpos) {
				float diff = (float)g_position - s_smooth_ms;
				if (fabsf(diff) > 3000.f)
					s_smooth_ms = (float)g_position;
				else
					s_smooth_ms = lerp(s_smooth_ms, (float)g_position, io2.DeltaTime * (1.f / 0.05f) * 0.15f);
				s_last_gpos = g_position;
			}
		}
		else {
			s_smooth_ms = lerp(s_smooth_ms, (float)g_position, io2.DeltaTime * (1.f / 0.05f) * 3.f);
			if (!g_playing && g_position != s_last_gpos) {
				s_smooth_ms = (float)g_position;
				s_last_gpos = g_position;
			}
		}
		::sp_smooth_ms = s_smooth_ms;
	}

	auto init(ID3D11Device* device, ID3D11DeviceContext* device_context) -> void {
		g_device = device;
		g_context = device_context;
		try {
			winrt::init_apartment(winrt::apartment_type::multi_threaded);
			g_manager = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
			if (g_manager) {
				g_session = g_manager.GetCurrentSession();
				g_initialized = true;
			}
		}
		catch (...) { g_initialized = false; }
	}

	auto render() -> void {
		if (!enabled || !g_initialized) return;
		if (!g_session) return;  // tick() already tried to get session

		if (!g_lyrics_requested && !g_title.empty() && g_duration > 0)
			fetch_lyrics();
		else if (!g_lyrics_requested && !g_title.empty() && g_duration <= 0) {
			static int lf = 0;
			if (++lf > 60) { lf = 0; fetch_lyrics(); }
		}

		auto& io = ImGui::GetIO();
		float sc = std::clamp(std::min(io.DisplaySize.x / 1920.f, io.DisplaySize.y / 1080.f), 0.5f, 2.f);
		constexpr unsigned int AC = 0x1DB954;
		float R = 10.f * sc;

		// ── compact pill dimensions ───────────────────────────────────────────
		const float art_sz = 48.f * sc;  // smaller thumbnail
		const float logo_sz = 30.f * sc;  // smaller logo
		const float pad_x = 8.f * sc;
		const float pad_y = 7.f * sc;
		const float pb_h = 2.f * sc;

		const float W = 240.f * sc; // narrower pill
		const float text_col_x = pad_x + art_sz + pad_x;
		const float text_col_w = W - text_col_x - pad_x - logo_sz - pad_x;

		ImFont* fnt = ImGui::GetFont();
		float   fsz = ImGui::GetFontSize();
		ImFont* font_sb = MenuTheme::Fonts::SemiBold ? MenuTheme::Fonts::SemiBold : fnt;

		const float title_h = fsz * 1.0f;
		const float artist_h = fsz * 0.82f;
		const float pb_row_h = pb_h + 2.f * sc;
		// no controls — content is title + artist + gap + progressbar
		const float text_content_h = title_h + 3.f * sc + artist_h + 14.f * sc + pb_row_h;
		const float pill_h = std::max(art_sz + pad_y * 2.f, text_content_h + pad_y * 2.f);

		// fade-in (s_ao is at namespace scope so reset_fade() can zero it)
		s_ao = lerp(s_ao, 1.f, lerp_speed());
		if (s_ao < 0.01f) return;
		const float ao = s_ao;

		// smooth_ms is maintained by tick() every frame — just read it here
		const float smooth_ms = ::sp_smooth_ms;

		// ── main pill window ──────────────────────────────────────────────────
		ImGui::SetNextWindowSize(ImVec2(W, pill_h), ImGuiCond_FirstUseEver);
		ImVec2 wp(io.DisplaySize.x - W - 12.f * sc, 12.f * sc);
		ImGui::SetNextWindowPos(wp, ImGuiCond_FirstUseEver);

		ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.f, 0.f, 0.f, 0.f));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, R);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);

		// Movable + resizable: user can drag title bar area or resize from corner.
		// NoTitleBar kept so the pill looks clean; drag works on the pill body instead.
		ImGui::Begin("##spotify_widget", nullptr,
			ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar |
			ImGuiWindowFlags_NoScrollbar);

		auto* dl = ImGui::GetWindowDrawList();
		ImVec2 wt = ImGui::GetWindowPos();
		ImVec2 wb(wt.x + ImGui::GetWindowSize().x, wt.y + ImGui::GetWindowSize().y);

		// pill background + border
		dl->AddRectFilled(wt, wb, col_u32(0x0a0a0a, 0.82f * ao), R);
		dl->AddRect(wt, wb, col_u32(0x2a2a2e, 0.5f * ao), R, ImDrawFlags_RoundCornersAll, 1.f * sc);

		// ── album art thumbnail (left side) ──────────────────────────────────
		// UV crop: source image is square; bottom ~18% contains the Spotify
		// watermark. To keep the displayed box square we crop the same 18%
		// from the sides too, centering a 0.82×0.82 square region.
		// uv0=(0.09,0) → uv1=(0.91,0.82) gives a 1:1 aspect crop, watermark gone.
		float art_top = wt.y + (pill_h - art_sz) * 0.5f;
		ImVec2 at(wt.x + pad_x, art_top);
		ImVec2 ab(at.x + art_sz, art_top + art_sz);

		if (g_album_art_srv) {
			dl->AddImage(
				reinterpret_cast<ImTextureID>(g_album_art_srv.Get()),
				at, ab, ImVec2(0.09f, 0.f), ImVec2(0.91f, 0.82f),
				IM_COL32(255, 255, 255, (int)(255 * ao)));
		}
		else {
			dl->AddRectFilled(at, ab, col_u32(0x1a1a1e, ao), 6.f * sc, ImDrawFlags_RoundCornersAll);
			float isz = art_sz * 0.22f;
			ImVec2 cc(at.x + art_sz * 0.5f, art_top + art_sz * 0.5f);
			dl->AddTriangleFilled(
				ImVec2(cc.x - isz * 0.35f, cc.y - isz),
				ImVec2(cc.x + isz * 0.65f, cc.y),
				ImVec2(cc.x - isz * 0.35f, cc.y + isz),
				col_u32(AC, 0.45f * ao));
		}

		// ── text + controls column (right of art) ────────────────────────────
		std::string title_str(g_title.begin(), g_title.end());
		std::string artist_str(g_artist.begin(), g_artist.end());

		// centre the content block vertically in the pill
		const float col_x = wt.x + text_col_x;
		const float col_cx = col_x + text_col_w * 0.5f;
		float cur_y = wt.y + (pill_h - text_content_h) * 0.5f;

		// title (truncated, centred in text column)
		if (!title_str.empty()) {
			float tw = font_sb->CalcTextSizeA(fsz * 1.0f, FLT_MAX, 0.f, title_str.c_str()).x;
			if (tw > text_col_w) {
				while (!title_str.empty() &&
					font_sb->CalcTextSizeA(fsz * 1.0f, FLT_MAX, 0.f, (title_str + "..").c_str()).x > text_col_w)
					title_str.pop_back();
				title_str += "..";
				tw = font_sb->CalcTextSizeA(fsz * 1.0f, FLT_MAX, 0.f, title_str.c_str()).x;
			}
			dl->AddText(font_sb, fsz * 1.0f, ImVec2(col_cx - tw * 0.5f, cur_y),
				IM_COL32(235, 235, 242, (int)(255 * ao)), title_str.c_str());
			cur_y += title_h + 3.f * sc;
		}

		// artist (truncated, centred)
		if (!artist_str.empty()) {
			float aw2 = font_sb->CalcTextSizeA(fsz * 0.82f, FLT_MAX, 0.f, artist_str.c_str()).x;
			if (aw2 > text_col_w) {
				while (!artist_str.empty() &&
					font_sb->CalcTextSizeA(fsz * 0.82f, FLT_MAX, 0.f, (artist_str + "..").c_str()).x > text_col_w)
					artist_str.pop_back();
				artist_str += "..";
				aw2 = font_sb->CalcTextSizeA(fsz * 0.82f, FLT_MAX, 0.f, artist_str.c_str()).x;
			}
			dl->AddText(font_sb, fsz * 0.82f, ImVec2(col_cx - aw2 * 0.5f, cur_y),
				IM_COL32(130, 138, 146, (int)(200 * ao)), artist_str.c_str());
			cur_y += artist_h + 14.f * sc;
		}

		// ── progress bar (centred, display only) ─────────────────────────────
		{
			const float pb_x = col_cx - text_col_w * 0.5f;
			const float pb_w = text_col_w;
			const float disp_prog = g_duration > 0
				? std::clamp(smooth_ms / (float)g_duration, 0.f, 1.f) : 0.f;
			const float pb_y = cur_y + (pb_h - pb_h) * 0.5f;  // baseline

			dl->AddRectFilled(ImVec2(pb_x, pb_y), ImVec2(pb_x + pb_w, pb_y + pb_h),
				col_u32(0x303034, 0.7f * ao), pb_h * 0.5f);
			if (disp_prog > 0.005f) {
				float fw = pb_w * disp_prog;
				dl->AddRectFilled(ImVec2(pb_x, pb_y), ImVec2(pb_x + fw, pb_y + pb_h),
					IM_COL32(255, 255, 255, (int)(230 * ao)), pb_h * 0.5f);
				// white dot at playhead
				dl->AddCircleFilled(ImVec2(pb_x + fw, pb_y + pb_h * 0.5f),
					pb_h * 1.8f, IM_COL32(255, 255, 255, (int)(230 * ao)));
			}
		}

		// ── Spotify logo (top-right corner of pill) ───────────────────────────
		{
			float lx = wb.x - pad_x - logo_sz;
			float ly = wt.y + (pill_h - logo_sz) * 0.5f;
			ImVec2 logo_min(lx, ly), logo_max(lx + logo_sz, ly + logo_sz);
			ImVec2 logo_c(lx + logo_sz * 0.5f, ly + logo_sz * 0.5f);

			// play/pause button — always a green dot, no logo
			ImGui::SetCursorScreenPos(logo_min);
			ImGui::InvisibleButton("##sp_playpause", ImVec2(logo_sz, logo_sz));
			bool logo_hov = ImGui::IsItemHovered();
			if (ImGui::IsItemClicked()) sp_cmd_playpause();

			float r = logo_sz * (logo_hov ? 0.52f : 0.46f);
			dl->AddCircleFilled(logo_c, r, col_u32(AC, logo_hov ? ao : 0.75f * ao));
			if (sp_playing) {
				float bw = logo_sz * 0.09f, bh = logo_sz * 0.30f;
				float bx = logo_c.x - bw * 1.5f, by = logo_c.y - bh * 0.5f;
				dl->AddRectFilled({ bx,        by }, { bx + bw,     by + bh }, IM_COL32(0, 0, 0, 230));
				dl->AddRectFilled({ bx + bw * 2.f, by }, { bx + bw * 3.f, by + bh }, IM_COL32(0, 0, 0, 230));
			}
			else {
				float ts = logo_sz * 0.26f;
				dl->AddTriangleFilled(
					{ logo_c.x - ts * 0.3f,  logo_c.y - ts },
					{ logo_c.x + ts * 0.7f,  logo_c.y },
					{ logo_c.x - ts * 0.3f,  logo_c.y + ts },
					IM_COL32(0, 0, 0, 230));
			}
		}

		ImGui::Dummy(ImVec2(0.f, 0.f));

		// Drag to move — placed AFTER all InvisibleButtons so IsAnyItemActive() is correct.
		// On a click frame IsAnyItemActive()==true → drag skipped, click fires cleanly.
		{
			ImVec2 wpos = ImGui::GetWindowPos();
			ImVec2 wsz = ImGui::GetWindowSize();
			bool in_pill = io.MousePos.x >= wpos.x && io.MousePos.x <= wpos.x + wsz.x &&
				io.MousePos.y >= wpos.y && io.MousePos.y <= wpos.y + wsz.y;
			if (in_pill && ImGui::IsMouseDragging(ImGuiMouseButton_Left) && !ImGui::IsAnyItemActive())
				ImGui::SetWindowPos(ImVec2(wpos.x + io.MouseDelta.x, wpos.y + io.MouseDelta.y));
		}

		ImGui::End();
		ImGui::PopStyleVar(3);
		ImGui::PopStyleColor();

		// ── lyrics (no box, drawn directly onto the background draw list) ─────
		if (g_lyrics.has_lyrics()) {
			std::string lyr_cur = g_lyrics.get_current_line((int)smooth_ms);
			int         cl = g_lyrics.current_line;

			int nxt_idx = cl + 1;

			const float line_h = fsz * 1.4f;
			const float lyr_gap = 6.f * sc;
			const float lyr_x = wt.x;
			const float lyr_y = wt.y + pill_h + 8.f * sc;
			const float lyr_w = W;

			auto* bdl = ImGui::GetBackgroundDrawList();

			// helper: draw text with a 1px black outline then the coloured text on top
			auto draw_outlined = [&](ImDrawList* dl2, ImFont* font, float sz,
				ImVec2 pos, ImU32 col, const char* txt)
				{
					ImU32 shadow = IM_COL32(0, 0, 0, (col >> 24));
					dl2->AddText(font, sz, ImVec2(pos.x - 1, pos.y - 1), shadow, txt);
					dl2->AddText(font, sz, ImVec2(pos.x + 1, pos.y - 1), shadow, txt);
					dl2->AddText(font, sz, ImVec2(pos.x - 1, pos.y + 1), shadow, txt);
					dl2->AddText(font, sz, ImVec2(pos.x + 1, pos.y + 1), shadow, txt);
					dl2->AddText(font, sz, pos, col, txt);
				};

			// current line — full white, bold, centred
			{
				std::string cur_str = lyr_cur;
				float tw = font_sb->CalcTextSizeA(fsz, FLT_MAX, 0.f, cur_str.c_str()).x;
				if (tw > lyr_w) {
					while (!cur_str.empty() &&
						font_sb->CalcTextSizeA(fsz, FLT_MAX, 0.f, (cur_str + "..").c_str()).x > lyr_w)
						cur_str.pop_back();
					cur_str += "..";
					tw = font_sb->CalcTextSizeA(fsz, FLT_MAX, 0.f, cur_str.c_str()).x;
				}
				draw_outlined(bdl, font_sb, fsz,
					ImVec2(lyr_x + (lyr_w - tw) * 0.5f, lyr_y),
					IM_COL32(255, 255, 255, (int)(255 * ao)), cur_str.c_str());
			}

			// next line — light grey, smaller, centred
			if (nxt_idx < (int)g_lyrics.lines.size()) {
				std::string nxt_str = g_lyrics.lines[nxt_idx].text;
				float tw = fnt->CalcTextSizeA(fsz * 0.88f, FLT_MAX, 0.f, nxt_str.c_str()).x;
				if (tw > lyr_w) {
					while (!nxt_str.empty() &&
						fnt->CalcTextSizeA(fsz * 0.88f, FLT_MAX, 0.f, (nxt_str + "..").c_str()).x > lyr_w)
						nxt_str.pop_back();
					nxt_str += "..";
					tw = fnt->CalcTextSizeA(fsz * 0.88f, FLT_MAX, 0.f, nxt_str.c_str()).x;
				}
				draw_outlined(bdl, fnt, fsz * 0.88f,
					ImVec2(lyr_x + (lyr_w - tw) * 0.5f, lyr_y + line_h + lyr_gap),
					IM_COL32(200, 200, 205, (int)(185 * ao)), nxt_str.c_str());
			}
		}
	}

	auto shutdown() -> void {
		g_album_art_srv = nullptr;
		g_session = nullptr;
		g_manager = nullptr;
		g_initialized = false;
	}

	auto reset_fade() -> void {
		s_ao = 0.f;
	}

} // namespace spotify

// ── Extern symbols consumed by menu.cpp ──────────────────────────────────────
// These bridge WinRT playback state into the menu's spotify island without
// requiring menu.cpp to include any WinRT headers.

int64_t sp_position_ms = 0;
int64_t sp_duration_ms = 0;
bool    sp_playing = false;
float   sp_smooth_ms = 0.f;

// Returns the WinRT-decoded album art SRV (or nullptr if not yet loaded).
// Called from menu.cpp on the render thread — no COM/WinRT headers needed there.
ID3D11ShaderResourceView* sp_get_album_art_srv() {
	return spotify::g_album_art_srv.Get();
}

void sp_cmd_prev() {
	try { if (spotify::g_session) spotify::g_session.TrySkipPreviousAsync().get(); }
	catch (...) {}
}
void sp_cmd_playpause() {
	try {
		if (spotify::g_session) {
			if (spotify::g_playing) spotify::g_session.TryPauseAsync().get();
			else                    spotify::g_session.TryPlayAsync().get();
		}
	}
	catch (...) {}
}
void sp_cmd_next() {
	try { if (spotify::g_session) spotify::g_session.TrySkipNextAsync().get(); }
	catch (...) {}
}
void sp_cmd_seek(int64_t ms) {
	try {
		if (spotify::g_session)
			spotify::g_session.TryChangePlaybackPositionAsync(ms * 10000LL).get();
	}
	catch (...) {}
}
// DrawSpotifyIsland lives in glue/menu_spotify.cpp