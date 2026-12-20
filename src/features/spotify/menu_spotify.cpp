// glue/menu_spotify.cpp
// Extracted from menu.cpp: window-title poller, icon loading, and the
// Spotify island (album art, seek bar, prev/play/next).
//
// This is a reference extract, not a drop-in .cpp. Host helpers you must
// provide (or already have):
//   - D3D11CreateTextureScaled(device, ctx, png, len, w, h)
//   - D3D11CreateTextureWithMips(device, ctx, bytes, size)
//   - ImAdd::ImageRounded(...)
//   - MenuTheme::kWindowRounding / ColBorder() / GetWindowW() / GetWindowH()
//   - a D3D11 device via your renderer (here: render->detail->device)
//
// Includes used in the original:
//   "g_spotify_logo.h"  "g_sp_play.h"  "g_sp_pause.h"  "g_sp_next.h"  "g_sp_prev.h"
//   <features/esp/spotify.h>

#include <windows.h>
#include <d3d11.h>
#include <string>
#include <mutex>
#include <thread>
#include <vector>
#include <cctype>
#include <cstdio>
#include <imgui.h>
#include <imgui_internal.h>

#include "spotify.h"
#include "g_spotify_logo.h"
#include "g_sp_play.h"
#include "g_sp_pause.h"
#include "g_sp_next.h"
#include "g_sp_prev.h"

// ---------------------------------------------------------------------------
// Spotify now-playing (window title + local cover-art cache)
//   Track info : Spotify.exe window title ("Artist - Song")
//   Cover art  : newest large JPEG in %LOCALAPPDATA%\Spotify\Browser\Cache\Cache_Data
// The island prefers WinRT album art via sp_get_album_art_srv() and uses
// this poller for title/artist.
// ---------------------------------------------------------------------------
namespace spotify_now
{
    struct Track
    {
        std::string artist;
        std::string title;
        bool        playing = false;
        std::string art_path;
    };
    static Track      s_track;
    static std::mutex s_mtx;
    static bool       s_started = false;

    static ID3D11ShaderResourceView* s_art_srv = nullptr;
    static std::string               s_art_loaded;

    struct EnumCtx { std::string title; };

    static BOOL CALLBACK EnumProc(HWND hwnd, LPARAM lp)
    {
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (!pid) return TRUE;

        HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!hp) return TRUE;
        char exe[MAX_PATH] = {};
        DWORD len = MAX_PATH;
        bool is_spotify = false;
        if (QueryFullProcessImageNameA(hp, 0, exe, &len))
        {
            std::string p(exe);
            auto slash = p.find_last_of("\\/");
            std::string name = (slash != std::string::npos) ? p.substr(slash + 1) : p;
            for (auto& c : name) c = (char)tolower((unsigned char)c);
            is_spotify = (name == "spotify.exe");
        }
        CloseHandle(hp);
        if (!is_spotify) return TRUE;

        char buf[512] = {};
        int n = GetWindowTextA(hwnd, buf, (int)sizeof(buf));
        if (n <= 0) return TRUE;
        std::string t(buf, n);
        if (t.find(" - ") != std::string::npos)
        {
            reinterpret_cast<EnumCtx*>(lp)->title = t;
            return FALSE;
        }
        return TRUE;
    }

    static std::string find_latest_cover_art()
    {
        char local[MAX_PATH] = {};
        if (!GetEnvironmentVariableA("LOCALAPPDATA", local, MAX_PATH)) return {};
        std::string dir = std::string(local) + "\\Spotify\\Browser\\Cache\\Cache_Data";

        WIN32_FIND_DATAA fd;
        HANDLE hf = FindFirstFileA((dir + "\\f_*").c_str(), &fd);
        if (hf == INVALID_HANDLE_VALUE) return {};

        FILETIME now_ft;
        GetSystemTimeAsFileTime(&now_ft);
        ULONGLONG now_ull = ((ULONGLONG)now_ft.dwHighDateTime << 32) | now_ft.dwLowDateTime;
        constexpr ULONGLONG kWindow = 90ULL * 10000000ULL;
        constexpr ULONGLONG kMinSz = 81920ULL; // 80 KB — filters ads/UI

        ULONGLONG best_recent_sz = 0;
        std::string best_recent_path;
        ULONGLONG best_any_sz = 0;
        std::string best_any_path;

        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            ULONGLONG sz = ((ULONGLONG)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
            if (sz < kMinSz) continue;

            std::string fp = dir + "\\" + fd.cFileName;
            HANDLE hc = CreateFileA(fp.c_str(), GENERIC_READ, FILE_SHARE_READ,
                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (hc == INVALID_HANDLE_VALUE) continue;
            unsigned char hdr[2] = {};
            DWORD rd = 0;
            ReadFile(hc, hdr, 2, &rd, nullptr);
            CloseHandle(hc);
            if (rd < 2 || hdr[0] != 0xFF || hdr[1] != 0xD8) continue;

            ULONGLONG file_ull = ((ULONGLONG)fd.ftLastWriteTime.dwHighDateTime << 32)
                | fd.ftLastWriteTime.dwLowDateTime;
            if (now_ull >= file_ull && (now_ull - file_ull) <= kWindow)
            {
                if (sz > best_recent_sz) { best_recent_sz = sz; best_recent_path = fp; }
            }
            if (sz > best_any_sz) { best_any_sz = sz; best_any_path = fp; }

        } while (FindNextFileA(hf, &fd));
        FindClose(hf);

        return !best_recent_path.empty() ? best_recent_path : best_any_path;
    }

    static void poll_thread()
    {
        while (true) {
            EnumCtx ctx;
            EnumWindows(EnumProc, reinterpret_cast<LPARAM>(&ctx));
            Track t;
            if (!ctx.title.empty())
            {
                t.playing = true;
                auto sep = ctx.title.find(" - ");
                if (sep != std::string::npos)
                {
                    t.artist = ctx.title.substr(0, sep);
                    t.title = ctx.title.substr(sep + 3);
                }
                else
                {
                    t.title = ctx.title;
                }
                t.art_path = find_latest_cover_art();
            }
            { std::lock_guard<std::mutex> lk(s_mtx); s_track = t; }
            Sleep(500);
        }
    }

    static void ensure_started()
    {
        if (s_started) return;
        s_started = true;
        std::thread(poll_thread).detach();
    }

    static Track get() { std::lock_guard<std::mutex> lk(s_mtx); return s_track; }

    // Call from the render thread. Replace D3D11CreateTextureWithMips with
    // your own PNG/JPEG -> SRV loader if you do not have that helper.
    static ID3D11ShaderResourceView* get_art_srv(ID3D11Device* device, ID3D11DeviceContext* ctx, const std::string& path)
    {
        if (path.empty()) return nullptr;
        if (path == s_art_loaded) return s_art_srv;
        HANDLE hf = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hf == INVALID_HANDLE_VALUE) return nullptr;
        DWORD sz = GetFileSize(hf, nullptr);
        if (sz == 0 || sz > 8 * 1024 * 1024) { CloseHandle(hf); return nullptr; }
        std::vector<unsigned char> buf(sz);
        DWORD rd = 0;
        ReadFile(hf, buf.data(), sz, &rd, nullptr);
        CloseHandle(hf);
        if (rd != sz) return nullptr;
        if (!device || !ctx) return nullptr;

        if (s_art_srv) { s_art_srv->Release(); s_art_srv = nullptr; }
        // s_art_srv = D3D11CreateTextureWithMips(device, ctx, buf.data(), (size_t)sz);
        s_art_loaded = s_art_srv ? path : "";
        return s_art_srv;
    }
}

ID3D11ShaderResourceView* g_sp_logo_srv = nullptr;
static bool               g_sp_logo_loaded = false;

static void EnsureSpLogoLoaded(ID3D11Device* device, ID3D11DeviceContext* ctx)
{
    if (g_sp_logo_loaded || !device || !ctx) return;
    // g_sp_logo_srv = D3D11CreateTextureScaled(device, ctx, g_spotify_logo_png, g_spotify_logo_png_len, 64, 64);
    g_sp_logo_loaded = true;
}

ID3D11ShaderResourceView* g_sp_icon_play = nullptr;
ID3D11ShaderResourceView* g_sp_icon_pause = nullptr;
ID3D11ShaderResourceView* g_sp_icon_next = nullptr;
ID3D11ShaderResourceView* g_sp_icon_prev = nullptr;
static bool               g_sp_icons_loaded = false;

static void EnsureSpIconsLoaded(ID3D11Device* device, ID3D11DeviceContext* ctx)
{
    if (g_sp_icons_loaded || !device || !ctx) return;
    // g_sp_icon_play  = D3D11CreateTextureScaled(device, ctx, g_sp_play_png,  g_sp_play_png_len,  30, 30);
    // g_sp_icon_pause = D3D11CreateTextureScaled(device, ctx, g_sp_pause_png, g_sp_pause_png_len, 30, 30);
    // g_sp_icon_next  = D3D11CreateTextureScaled(device, ctx, g_sp_next_png,  g_sp_next_png_len,  30, 30);
    // g_sp_icon_prev  = D3D11CreateTextureScaled(device, ctx, g_sp_prev_png,  g_sp_prev_png_len,  30, 30);
    g_sp_icons_loaded = true;
}

static ImFont* g_sp_font_title = nullptr;
static ImFont* g_sp_font_artist = nullptr;

// Call from font setup (Menu::Initialize equivalent):
//   ImFontConfig sp_cfg;
//   sp_cfg.FontDataOwnedByAtlas = false;
//   g_sp_font_title  = io.Fonts->AddFontFromMemoryTTF(font_bytes, font_size, 16.f, &sp_cfg);
//   g_sp_font_artist = io.Fonts->AddFontFromMemoryTTF(font_bytes, font_size, 13.f, &sp_cfg);

// ---------------------------------------------------------------------------
// Spotify island — draw next to your main menu window.
// Replace "##noir" / MenuTheme sizes with your own menu window.
// ---------------------------------------------------------------------------
void DrawSpotifyIsland()
{
    spotify_now::ensure_started();
    // EnsureSpIconsLoaded(device, ctx);

    ImGuiIO& io = ImGui::GetIO();
    ImGuiWindow* mw2 = ImGui::FindWindowByName("##noir");
    const float gap2 = 6.f;
    const float pw2 = 240.f;
    const float pad = 10.f;
    const float inner = 8.f;

    const float art_w = pw2 - inner * 2.f;
    const float art_off = inner;
    const float art_h = art_w * 0.82f;
    const float img_h = art_w * 0.60f;
    const float below_h = 130.f;
    const float ph2 = inner + art_h + below_h;

    const ImVec2 mpos2 = mw2 ? mw2->Pos : ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f);
    const float menu_w = mw2 ? mw2->Size.x : 0.f;
    const float px2 = mpos2.x + menu_w + gap2;
    const float py2 = mpos2.y;

    ImGui::SetNextWindowPos(ImVec2(px2, py2), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(pw2, ph2), ImGuiCond_FirstUseEver);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    bool sp_win = ImGui::Begin("##SpotifyIsland", nullptr,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleVar(2);

    if (sp_win)
    {
        ImRect      sp_bb = ImGui::GetCurrentWindow()->Rect();
        ImDrawList* sp_dl = ImGui::GetWindowDrawList();
        ImFont* fnt = ImGui::GetFont();
        const float fsz = ImGui::GetFontSize();
        const ImVec2 wt = sp_bb.Min;
        const float  R = 8.f;

        sp_dl->AddRectFilled(wt, sp_bb.Max, IM_COL32(0, 0, 0, 210), R);

        spotify_now::Track sp_tr = spotify_now::get();

        // fallback strings so text ALWAYS renders
        const std::string display_title = sp_tr.title.empty() ? "Not Playing" : sp_tr.title;
        const std::string display_artist = sp_tr.artist.empty() ? "—" : sp_tr.artist;

        const float  img_y_off = (art_h - img_h) * 0.5f;
        const ImVec2 at(wt.x + art_off, wt.y + inner + img_y_off);
        const ImVec2 ab(wt.x + art_off + art_w, wt.y + inner + img_y_off + img_h);
        const float  art_round = 12.f;
        ID3D11ShaderResourceView* art_srv = sp_get_album_art_srv();
        if (art_srv)
        {
            sp_dl->AddImage((ImTextureID)art_srv, at, ab,
                ImVec2(0.f, 0.f), ImVec2(1.f, 0.82f), IM_COL32(255, 255, 255, 255));
        }
        else
        {
            sp_dl->AddRectFilled(at, ab, IM_COL32(16, 16, 20, 255), art_round, ImDrawFlags_RoundCornersAll);
            float isz = art_h * 0.18f;
            ImVec2 cc(at.x + art_w * 0.5f, at.y + art_h * 0.5f);
            sp_dl->AddTriangleFilled(
                ImVec2(cc.x - isz * 0.35f, cc.y - isz),
                ImVec2(cc.x + isz * 0.65f, cc.y),
                ImVec2(cc.x - isz * 0.35f, cc.y + isz),
                IM_COL32(29, 185, 84, 128));
        }
        // art area = clickable play/pause
        ImGui::SetCursorScreenPos(at);
        ImGui::InvisibleButton("##sp_art_pp", ImVec2(art_w, img_h));
        if (ImGui::IsItemClicked()) sp_cmd_playpause();

        sp_dl->AddRect(wt, sp_bb.Max, IM_COL32(40, 40, 44, 255), R, 0, 1.f);

        const float tx = inner + pad * 0.5f;
        float       cur_y = ab.y + pad * 0.5f;

        {
            auto clamp_str = [&](const std::string& s, float sz_f, float max_w) -> std::string {
                if (fnt->CalcTextSizeA(sz_f, FLT_MAX, 0.f, s.c_str()).x <= max_w) return s;
                std::string r = s;
                while (!r.empty() &&
                    fnt->CalcTextSizeA(sz_f, FLT_MAX, 0.f, (r + "..").c_str()).x > max_w)
                    r.pop_back();
                return r + "..";
                };
            const float text_w = pw2 - tx * 2.f;

            ImFont* tf = g_sp_font_title ? g_sp_font_title : fnt;
            const float tsz = g_sp_font_title ? 16.f : fsz * 0.95f;
            std::string title_d = clamp_str(display_title, tsz, text_w);
            float title_w = tf->CalcTextSizeA(tsz, FLT_MAX, 0.f, title_d.c_str()).x;
            sp_dl->AddText(tf, tsz,
                ImVec2(wt.x + (pw2 - title_w) * 0.5f, cur_y),
                IM_COL32(235, 235, 242, 255), title_d.c_str());
            cur_y += tsz + 4.f;

            ImFont* af = g_sp_font_artist ? g_sp_font_artist : fnt;
            const float asz = g_sp_font_artist ? 13.f : fsz * 0.82f;
            std::string artist_d = clamp_str(display_artist, asz, text_w);
            float artist_w = af->CalcTextSizeA(asz, FLT_MAX, 0.f, artist_d.c_str()).x;
            sp_dl->AddText(af, asz,
                ImVec2(wt.x + (pw2 - artist_w) * 0.5f, cur_y),
                IM_COL32(133, 141, 149, 210), artist_d.c_str());
            cur_y += asz + 16.f;

            const float pb_x = wt.x + tx;
            const float pb_w = pw2 - tx * 2.f;
            const float pb_h = 3.f;
            const float pb_hit = 12.f;
            const float pb_hit_y = cur_y - (pb_hit - pb_h) * 0.5f;

            ImGui::SetCursorScreenPos(ImVec2(pb_x, pb_hit_y));
            ImGui::InvisibleButton("##sp_seek", ImVec2(pb_w, pb_hit));
            const bool pb_hov = ImGui::IsItemHovered();
            const bool pb_held = ImGui::IsItemActive();

            static bool  s_seeking = false;
            static float s_seek_prog = 0.f;
            if (pb_held) {
                s_seeking = true;
                s_seek_prog = ImClamp((ImGui::GetIO().MousePos.x - pb_x) / pb_w, 0.f, 1.f);
            }
            else if (s_seeking) {
                sp_cmd_seek((int64_t)(s_seek_prog * (float)sp_duration_ms));
                s_seeking = false;
            }

            const float prog = s_seeking ? s_seek_prog
                : (sp_duration_ms > 0 ? ImClamp(sp_smooth_ms / (float)sp_duration_ms, 0.f, 1.f) : 0.f);

            const float pb_h_draw = (pb_hov || pb_held) ? pb_h * 1.6f : pb_h;
            const float pb_y_draw = cur_y + (pb_h - pb_h_draw) * 0.5f;

            sp_dl->AddRectFilled(
                ImVec2(pb_x, pb_y_draw), ImVec2(pb_x + pb_w, pb_y_draw + pb_h_draw),
                IM_COL32(32, 32, 36, 153), pb_h_draw * 0.5f);
            if (prog > 0.005f)
            {
                float fw = pb_w * prog;
                sp_dl->AddRectFilled(
                    ImVec2(pb_x, pb_y_draw), ImVec2(pb_x + fw, pb_y_draw + pb_h_draw),
                    IM_COL32(255, 255, 255, 255), pb_h_draw * 0.5f);
                if (fw > pb_h * 3)
                {
                    float dx = pb_x + fw, dy = pb_y_draw + pb_h_draw * 0.5f;
                    float dr = (pb_hov || pb_held) ? pb_h_draw * 1.8f : pb_h_draw * 1.4f;
                    sp_dl->AddCircleFilled(ImVec2(dx, dy), dr, IM_COL32(255, 255, 255, 255));
                }
            }
            cur_y += pb_h + 4.f;

            {
                int pm = (int)(sp_smooth_ms / 1000.f);
                char tbuf[16]; snprintf(tbuf, sizeof(tbuf), "%d:%02d", pm / 60, pm % 60);
                sp_dl->AddText(fnt, fsz * 0.78f, ImVec2(pb_x, cur_y),
                    IM_COL32(102, 110, 115, 153), tbuf);
                int dm = (int)(sp_duration_ms / 1000);
                char dbuf[16]; snprintf(dbuf, sizeof(dbuf), "%d:%02d", dm / 60, dm % 60);
                float dw = fnt->CalcTextSizeA(fsz * 0.78f, FLT_MAX, 0.f, dbuf).x;
                sp_dl->AddText(fnt, fsz * 0.78f, ImVec2(pb_x + pb_w - dw, cur_y),
                    IM_COL32(102, 110, 115, 153), dbuf);
            }
            cur_y += fsz * 0.78f + 6.f;

            // EnsureSpLogoLoaded(device, ctx);
            // EnsureSpIconsLoaded(device, ctx);

            const float btn_s = 22.f;
            const float btn_gap = pad;
            const float btns_w = btn_s * 3.f + btn_gap * 2.f;
            const float btn_start_x = wt.x + (pw2 - btns_w) * 0.5f;

            auto draw_icon_btn = [&](const char* id, ImVec2 pos, ID3D11ShaderResourceView* srv,
                bool is_play = false, bool is_prev = false, bool is_next = false) -> bool {
                    ImGui::SetCursorScreenPos(pos);
                    ImGui::InvisibleButton(id, ImVec2(btn_s, btn_s));
                    bool hov = ImGui::IsItemHovered();
                    bool clicked = ImGui::IsItemClicked();
                    ImVec2 ctr(pos.x + btn_s * 0.5f, pos.y + btn_s * 0.5f);
                    float  alpha = hov ? 255.f : 160.f;
                    if (srv) {
                        ImU32 tint = hov ? IM_COL32(255, 255, 255, 255) : IM_COL32(255, 255, 255, 140);
                        sp_dl->AddImage((ImTextureID)srv, pos, ImVec2(pos.x + btn_s, pos.y + btn_s),
                            ImVec2(0, 0), ImVec2(1, 1), tint);
                    }
                    else if (is_play) {
                        float r = btn_s * 0.46f;
                        sp_dl->AddCircleFilled(ctr, r, IM_COL32(29, 185, 84, (int)alpha));
                        if (sp_playing) {
                            float bw = btn_s * 0.09f, bh = btn_s * 0.30f;
                            float bx = ctr.x - bw * 1.5f, by = ctr.y - bh * 0.5f;
                            sp_dl->AddRectFilled({ bx,        by }, { bx + bw,      by + bh }, IM_COL32(0, 0, 0, 230));
                            sp_dl->AddRectFilled({ bx + bw * 2.f, by }, { bx + bw * 3.f,  by + bh }, IM_COL32(0, 0, 0, 230));
                        }
                        else {
                            float ts = btn_s * 0.26f;
                            sp_dl->AddTriangleFilled(
                                { ctr.x - ts * 0.3f, ctr.y - ts },
                                { ctr.x + ts * 0.7f, ctr.y },
                                { ctr.x - ts * 0.3f, ctr.y + ts },
                                IM_COL32(0, 0, 0, 230));
                        }
                    }
                    else if (is_prev || is_next) {
                        float s = btn_s * 0.22f;
                        float d = is_next ? 1.f : -1.f;
                        // two small triangles pointing left or right
                        sp_dl->AddTriangleFilled(
                            { ctr.x + d * s * 0.1f, ctr.y - s }, { ctr.x + d * s * 1.1f, ctr.y }, { ctr.x + d * s * 0.1f, ctr.y + s },
                            IM_COL32(255, 255, 255, (int)alpha));
                        sp_dl->AddTriangleFilled(
                            { ctr.x - d * s * 0.9f, ctr.y - s }, { ctr.x + d * s * 0.1f, ctr.y }, { ctr.x - d * s * 0.9f, ctr.y + s },
                            IM_COL32(255, 255, 255, (int)alpha));
                    }
                    return clicked;
                };

            if (draw_icon_btn("##sp_prev", ImVec2(btn_start_x, cur_y), g_sp_icon_prev, false, true, false))
                sp_cmd_prev();

            auto* play_pause_srv = sp_playing ? g_sp_icon_pause : g_sp_icon_play;
            if (draw_icon_btn("##sp_play", ImVec2(btn_start_x + btn_s + btn_gap, cur_y), play_pause_srv, true, false, false))
                sp_cmd_playpause();

            if (draw_icon_btn("##sp_next", ImVec2(btn_start_x + btn_s * 2.f + btn_gap * 2.f, cur_y), g_sp_icon_next, false, false, true))
                sp_cmd_next();
        }

        // drag to move — manual rect check, bypasses IsWindowHovered (fails on NoBackground windows)
        {
            ImVec2 wpos = ImGui::GetWindowPos();
            ImVec2 wsz = ImGui::GetWindowSize();
            bool in_window = io.MousePos.x >= wpos.x && io.MousePos.x <= wpos.x + wsz.x &&
                io.MousePos.y >= wpos.y && io.MousePos.y <= wpos.y + wsz.y;
            if (in_window && ImGui::IsMouseDragging(ImGuiMouseButton_Left) && !ImGui::IsAnyItemActive())
                ImGui::SetWindowPos(ImVec2(wpos.x + io.MouseDelta.x, wpos.y + io.MouseDelta.y));
        }
    }
    ImGui::End();
}