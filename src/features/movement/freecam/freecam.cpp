// lang: C++, file: freecam.cpp, target: Windows 11, MSVC
// External freecam: WASD + mouse look via cursor-clip, anchors HRP, scriptable camera type.
// Mouse delta captured by clipping cursor to Roblox window center each tick.

#include "freecam.h"

#include <game/game.h>
#include <cache/cache.h>
#include <sdk/sdk.h>
#include <sdk/math/math.h>
#include <memory/memory.h>
#include <Offsets/Offsets.hpp>
#include <settings.h>
#include <ui/ui.hpp>

#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <thread>

namespace movement
{
    namespace freecam
    {
        namespace
        {
            static constexpr int kCamTypeScriptable = 6;

            bool     s_active        = false;
            math::vector3 s_pos      = {};
            float    s_yaw           = 0.f;
            float    s_pitch         = 0.f;
            float    s_savedWalkSpeed  = 16.f;
            float    s_savedWalkSpeedCheck = 16.f;
            bool     s_speedLocked   = false;
            bool     s_haveWritten   = false;
            uint64_t s_savedSubject  = 0;
            int      s_savedCamType  = 0;
            bool     s_haveSavedCam  = false;
            uint64_t s_hrpPrimAddr   = 0;
            bool     s_hrpWasAnchored = false;
            std::chrono::steady_clock::time_point s_lastTick{};
            uint64_t s_tickCount     = 0;

            // Mouse tracking
            POINT    s_lastCursor    = {};
            bool     s_cursorCaptured = false;

            // ── helpers ──────────────────────────────────────────────────────

            bool roblox_foreground()
            {
                HWND rw = game::get_roblox_window();
                if (!rw) return false;
                HWND fg = GetForegroundWindow();
                return fg == rw;
            }

            void set_prim_anchored(uint64_t prim, bool anchored)
            {
                if (!prim) return;
                uint8_t flags = memory->read<uint8_t>(prim + Offsets::Primitive::Flags);
                bool has = (flags & Offsets::PrimitiveFlags::Anchored) != 0;
                if (has == anchored) return;
                uint8_t next = anchored
                    ? static_cast<uint8_t>(flags |  static_cast<uint8_t>(Offsets::PrimitiveFlags::Anchored))
                    : static_cast<uint8_t>(flags & ~static_cast<uint8_t>(Offsets::PrimitiveFlags::Anchored));
                memory->write<uint8_t>(prim + Offsets::Primitive::Flags, next);
            }

            void zero_prim_velocity(uint64_t prim)
            {
                if (!prim) return;
                math::vector3 zero{};
                memory->write<math::vector3>(prim + Offsets::Primitive::AssemblyLinearVelocity, zero);
            }

            uint64_t get_hrp_primitive()
            {
                std::lock_guard<std::mutex> lock(cache::mtx);
                auto it = cache::cached_local_player.parts.find("HumanoidRootPart");
                if (it == cache::cached_local_player.parts.end() || it->second.address == 0)
                    return 0;
                rbx::primitive_t prim = it->second.get_primitive();
                return prim.address;
            }

            void read_yaw_pitch_from_cam(float& yaw, float& pitch)
            {
                if (!game::camera) return;
                // Rotation is 9 raw floats at Offsets::Camera::Rotation (NOT a math::cframe —
                // math::cframe has position first, but in memory rotation comes first at 0xc0,
                // position separately at 0xe4).  Read as a flat 9-float row-major matrix.
                struct Rot9Raw { float v[9]; };
                Rot9Raw raw = memory->read<Rot9Raw>(game::camera + Offsets::Camera::Rotation);
                // matrix3 row-major layout: v[row*3+col] = m[row][col]
                // forward() = { -m[0][2], -m[1][2], -m[2][2] } = { -v[2], -v[5], -v[8] }
                float fx = -raw.v[2];
                float fy = -raw.v[5];
                float fz = -raw.v[8];
                float len = sqrtf(fx*fx + fy*fy + fz*fz);
                if (len < 0.000001f) return;
                fx /= len; fy /= len; fz /= len;
                pitch = asinf(std::clamp(fy, -1.f, 1.f));
                yaw   = atan2f(fx, -fz);
            }

            math::vector3 read_cam_pos()
            {
                if (!game::camera) return {};
                return memory->read<math::vector3>(game::camera + Offsets::Camera::Position);
            }

            void write_cam_cframe(const math::vector3& pos, float yaw, float pitch)
            {
                if (!game::camera) return;
                float cp = cosf(pitch);
                math::vector3 look{ sinf(yaw)*cp, sinf(pitch), -cosf(yaw)*cp };
                math::vector3 worldUp{ 0.f, 1.f, 0.f };
                // right = look × worldUp
                math::vector3 right = look.cross(worldUp);
                float rlen = right.length();
                if (rlen < 0.000001f) return;
                right = right * (1.f / rlen);
                // up = right × look  (corrected orthonormal)
                math::vector3 up = right.cross(look);
                float ulen = up.length();
                if (ulen < 0.000001f) return;
                up = up * (1.f / ulen);
                math::vector3 back = look * -1.f;

                // Rotation matrix: 9 floats row-major at Offsets::Camera::Rotation.
                // Roblox matrix3 convention: col0 = -right, col1 = up, col2 = back (-look).
                // Row-major memory layout: m[row][col] → each row is [col0, col1, col2] for that row.
                struct Rot9 { float v[9]; };
                Rot9 rot{{
                    -right.x, up.x, back.x,   // row 0: m[0][0]=-right.x, m[0][1]=up.x, m[0][2]=back.x
                    -right.y, up.y, back.y,   // row 1
                    -right.z, up.z, back.z    // row 2
                }};
                memory->write_buffer(game::camera + Offsets::Camera::Rotation, &rot, sizeof(rot));
                memory->write<math::vector3>(game::camera + Offsets::Camera::Position, pos);
            }

            void consume_mouse_delta(float& dx, float& dy)
            {
                HWND rw = game::get_roblox_window();
                if (!rw) { dx = dy = 0.f; return; }

                RECT rc;
                GetClientRect(rw, &rc);
                POINT center{ (rc.right - rc.left) / 2, (rc.bottom - rc.top) / 2 };
                ClientToScreen(rw, &center);

                POINT cur;
                GetCursorPos(&cur);

                dx = static_cast<float>(cur.x - center.x);
                dy = static_cast<float>(cur.y - center.y);

                SetCursorPos(center.x, center.y);
            }

            // ── tick ─────────────────────────────────────────────────────────

            void tick(bool want)
            {
                if (!want && !s_active) return;
                if (game::datamodel.address == 0 || !game::camera)
                {
                    s_active = false;
                    s_speedLocked = false;
                    return;
                }

                if (!want)
                {
                    // restore walkspeed
                    if (s_speedLocked)
                    {
                        std::lock_guard<std::mutex> lk(cache::mtx);
                        uint64_t humanoid = cache::cached_local_player.humanoid.address;
                        if (humanoid)
                        {
                            memory->write<float>(humanoid + Offsets::Humanoid::Walkspeed,      s_savedWalkSpeed);
                            memory->write<float>(humanoid + Offsets::Humanoid::WalkspeedCheck, s_savedWalkSpeedCheck);
                        }
                        s_speedLocked = false;
                    }
                    // unanchor HRP
                    if (s_hrpPrimAddr)
                    {
                        set_prim_anchored(s_hrpPrimAddr, s_hrpWasAnchored);
                        zero_prim_velocity(s_hrpPrimAddr);
                        s_hrpPrimAddr = 0;
                    }
                    // restore camera subject + type
                    if (s_haveSavedCam && game::camera)
                    {
                        memory->write<int>     (game::camera + Offsets::Camera::CameraType,    s_savedCamType);
                        memory->write<uint64_t>(game::camera + Offsets::Camera::CameraSubject, s_savedSubject);
                        s_haveSavedCam = false;
                    }
                    s_active       = false;
                    s_haveWritten  = false;
                    s_cursorCaptured = false;
                    ShowCursor(TRUE);
                    return;
                }

                auto now = std::chrono::steady_clock::now();

                if (!s_active)
                {
                    // initialise from current camera state
                    s_pos = read_cam_pos();
                    if (s_pos.x == 0.f && s_pos.y == 0.f && s_pos.z == 0.f) return;
                    read_yaw_pitch_from_cam(s_yaw, s_pitch);

                    // save camera subject + type
                    s_savedSubject = memory->read<uint64_t>(game::camera + Offsets::Camera::CameraSubject);
                    s_savedCamType = memory->read<int>(game::camera + Offsets::Camera::CameraType);
                    s_haveSavedCam = true;

                    // save + lock walkspeed
                    {
                        std::lock_guard<std::mutex> lk(cache::mtx);
                        uint64_t humanoid = cache::cached_local_player.humanoid.address;
                        if (humanoid)
                        {
                            float ws  = memory->read<float>(humanoid + Offsets::Humanoid::Walkspeed);
                            float wsc = memory->read<float>(humanoid + Offsets::Humanoid::WalkspeedCheck);
                            s_savedWalkSpeed      = (ws  > 0.f && ws  <= 500.f) ? ws  : 16.f;
                            s_savedWalkSpeedCheck = (wsc > 0.f && wsc <= 500.f) ? wsc : s_savedWalkSpeed;
                        }
                    }

                    // anchor HRP
                    s_hrpPrimAddr = get_hrp_primitive();
                    if (s_hrpPrimAddr)
                    {
                        uint8_t flags = memory->read<uint8_t>(s_hrpPrimAddr + Offsets::Primitive::Flags);
                        s_hrpWasAnchored = (flags & static_cast<uint8_t>(Offsets::PrimitiveFlags::Anchored)) != 0;
                        set_prim_anchored(s_hrpPrimAddr, true);
                        zero_prim_velocity(s_hrpPrimAddr);
                    }

                    s_lastTick = now;
                    s_active   = true;
                    ShowCursor(FALSE);
                }

                float dt = std::chrono::duration<float>(now - s_lastTick).count();
                s_lastTick = now;
                if (dt > 0.05f) dt = 0.05f;
                if (dt <= 0.f)  dt = 0.000001f;
                ++s_tickCount;

                // set scriptable camera type every tick
                memory->write<int>     (game::camera + Offsets::Camera::CameraType,    kCamTypeScriptable);
                memory->write<uint64_t>(game::camera + Offsets::Camera::CameraSubject, 0);

                // keep walkspeed at 0 every 16 ticks
                if ((s_tickCount & 15) == 0 || !s_speedLocked)
                {
                    std::lock_guard<std::mutex> lk(cache::mtx);
                    uint64_t humanoid = cache::cached_local_player.humanoid.address;
                    if (humanoid)
                    {
                        memory->write<float>(humanoid + Offsets::Humanoid::Walkspeed,      0.f);
                        memory->write<float>(humanoid + Offsets::Humanoid::WalkspeedCheck, 0.f);
                        s_speedLocked = true;
                    }
                    // re-resolve HRP and keep it anchored
                    if (!s_hrpPrimAddr) s_hrpPrimAddr = get_hrp_primitive();
                    if (s_hrpPrimAddr)
                    {
                        set_prim_anchored(s_hrpPrimAddr, true);
                        zero_prim_velocity(s_hrpPrimAddr);
                    }
                }

                bool canInput = roblox_foreground() && !ui::g_menu_visible;
                if (canInput)
                {
                    float rdx = 0.f, rdy = 0.f;
                    consume_mouse_delta(rdx, rdy);
                    if (rdx != 0.f || rdy != 0.f)
                    {
                        float sens = std::clamp(settings::movement::freecam::sensitivity, 0.0005f, 0.01f) * 0.25f;
                        s_yaw   += rdx * sens;
                        s_pitch -= rdy * sens;
                        s_pitch = std::clamp(s_pitch, -1.5f, 1.5f);
                    }

                    float fwdIn = 0.f, sideIn = 0.f, upIn = 0.f;
                    if (GetAsyncKeyState('W') & 0x8000) fwdIn  += 1.f;
                    if (GetAsyncKeyState('S') & 0x8000) fwdIn  -= 1.f;
                    if (GetAsyncKeyState('D') & 0x8000) sideIn += 1.f;
                    if (GetAsyncKeyState('A') & 0x8000) sideIn -= 1.f;
                    if (GetAsyncKeyState(VK_SPACE)   & 0x8000) upIn  += 1.f;
                    if (GetAsyncKeyState(VK_LCONTROL) & 0x8000) upIn -= 1.f;

                    if (fwdIn != 0.f || sideIn != 0.f || upIn != 0.f)
                    {
                        float cp = cosf(s_pitch);
                        math::vector3 forward{ sinf(s_yaw)*cp, sinf(s_pitch), -cosf(s_yaw)*cp };
                        math::vector3 right_v{ cosf(s_yaw), 0.f, sinf(s_yaw) };
                        math::vector3 up_v{ 0.f, 1.f, 0.f };
                        math::vector3 move = forward * fwdIn + right_v * sideIn + up_v * upIn;
                        float len = move.length();
                        if (len > 0.000001f)
                        {
                            move = move * (1.f / len);
                            float spd = std::clamp(settings::movement::freecam::speed, 5.f, 500.f);
                            s_pos = s_pos + move * (spd * dt);
                        }
                    }
                }

                write_cam_cframe(s_pos, s_yaw, s_pitch);
            }
        } // anon namespace

        // ── public API ───────────────────────────────────────────────────────

        void run()
        {
            // called from render loop / main game loop each frame
            bool want = settings::movement::freecam::enabled;
            if (want && settings::movement::freecam::key != 0)
            {
                int vk = settings::movement::freecam::key;
                if (settings::movement::freecam::key_mode == 2)
                    want = (GetAsyncKeyState(vk) & 0x8000) != 0;
                else
                    want = (GetAsyncKeyState(vk) & 0x8000) != 0;
            }
            tick(want);
        }

        void thread_main(std::atomic<bool>& stop)
        {
            HANDLE self = GetCurrentThread();
            SetThreadPriority(self, THREAD_PRIORITY_ABOVE_NORMAL);
            while (!stop.load(std::memory_order_relaxed))
            {
                bool want = false;
                if (settings::movement::freecam::enabled)
                {
                    int key  = settings::movement::freecam::key;
                    int mode = settings::movement::freecam::key_mode;
                    if (key == 0 || mode == 0)
                        want = true;
                    else
                        want = (GetAsyncKeyState(key) & 0x8000) != 0;
                }

                if (!want && !s_active)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                    continue;
                }

                tick(want);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            tick(false); // cleanup on stop
            SetThreadPriority(self, THREAD_PRIORITY_NORMAL);
        }
    }
}
