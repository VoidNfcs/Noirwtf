// lang: C++, file: ambient.cpp, target: Windows 11, MSVC
// Ambient color override — writes to 4 Lighting color properties + ColorCorrectionEffect TintColor.
// CCX tint ensures the effect is visible in any environment/lighting tech.
// Respects clocktime: skips GradientTop/Bottom when clocktime is active.

#include "ambient.h"

#include <thread>
#include <chrono>
#include <cstdint>

#include <memory/memory.h>
#include <Offsets/Offsets.hpp>
#include <sdk/math/math.h>
#include <game/game.h>
#include <settings.h>

namespace lighting
{
    namespace ambient
    {
        struct backup_t
        {
            math::vector3 ambient;
            math::vector3 outdoor_ambient;
            math::vector3 color_shift_top;
            math::vector3 color_shift_bottom;
            math::vector3 gradient_top;
            math::vector3 gradient_bottom;
        };

        struct ccx_backup_t
        {
            std::uint8_t  enabled;
            math::vector3 tint_color;
        };

        static bool        s_active = false;
        static backup_t    s_backup = {};
        static ccx_backup_t s_ccx_backup = {};
        static bool        s_ccx_found = false;

        static void ambient_thread()
        {
            while (true)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));

                try
                {
                    if (game::datamodel.address == 0) continue;

                    auto lighting = game::datamodel.find_first_child_by_class("Lighting");
                    if (lighting.address == 0) continue;

                    // look for a ColorCorrectionEffect child every tick —
                    // lightweight, and handles games that add/remove it at runtime
                    auto ccx = lighting.find_first_child_by_class("ColorCorrectionEffect");

                    bool want = settings::lighting::ambient::enabled;

                    if (!want)
                    {
                        if (s_active)
                        {
                            // restore Lighting properties
                            memory->write<math::vector3>(lighting.address + Offsets::Lighting::Ambient, s_backup.ambient);
                            memory->write<math::vector3>(lighting.address + Offsets::Lighting::OutdoorAmbient, s_backup.outdoor_ambient);
                            memory->write<math::vector3>(lighting.address + Offsets::Lighting::ColorShift_Top, s_backup.color_shift_top);
                            memory->write<math::vector3>(lighting.address + Offsets::Lighting::ColorShift_Bottom, s_backup.color_shift_bottom);
                            if (!settings::lighting::clocktime::enabled)
                            {
                                memory->write<math::vector3>(lighting.address + Offsets::Lighting::GradientTop, s_backup.gradient_top);
                                memory->write<math::vector3>(lighting.address + Offsets::Lighting::GradientBottom, s_backup.gradient_bottom);
                            }

                            // restore CCX
                            if (s_ccx_found && ccx.address != 0)
                            {
                                memory->write<std::uint8_t>(ccx.address + Offsets::ColorCorrectionEffect::Enabled, s_ccx_backup.enabled);
                                memory->write<math::vector3>(ccx.address + Offsets::ColorCorrectionEffect::TintColor, s_ccx_backup.tint_color);
                            }

                            s_active = false;
                            s_ccx_found = false;
                        }
                        continue;
                    }

                    // capture backups on first activation
                    if (!s_active)
                    {
                        s_backup.ambient = memory->read<math::vector3>(lighting.address + Offsets::Lighting::Ambient);
                        s_backup.outdoor_ambient = memory->read<math::vector3>(lighting.address + Offsets::Lighting::OutdoorAmbient);
                        s_backup.color_shift_top = memory->read<math::vector3>(lighting.address + Offsets::Lighting::ColorShift_Top);
                        s_backup.color_shift_bottom = memory->read<math::vector3>(lighting.address + Offsets::Lighting::ColorShift_Bottom);
                        s_backup.gradient_top = memory->read<math::vector3>(lighting.address + Offsets::Lighting::GradientTop);
                        s_backup.gradient_bottom = memory->read<math::vector3>(lighting.address + Offsets::Lighting::GradientBottom);

                        if (ccx.address != 0)
                        {
                            s_ccx_backup.enabled = memory->read<std::uint8_t>(ccx.address + Offsets::ColorCorrectionEffect::Enabled);
                            s_ccx_backup.tint_color = memory->read<math::vector3>(ccx.address + Offsets::ColorCorrectionEffect::TintColor);
                            s_ccx_found = true;
                        }
                        else
                        {
                            s_ccx_found = false;
                        }

                        s_active = true;
                    }

                    // build color from settings (RGB, 0–1 range)
                    math::vector3 ac{
                        settings::lighting::ambient::color[0],
                        settings::lighting::ambient::color[1],
                        settings::lighting::ambient::color[2]
                    };

                    // write Lighting properties
                    memory->write<math::vector3>(lighting.address + Offsets::Lighting::Ambient, ac);
                    memory->write<math::vector3>(lighting.address + Offsets::Lighting::OutdoorAmbient, ac);
                    memory->write<math::vector3>(lighting.address + Offsets::Lighting::ColorShift_Top, ac);
                    memory->write<math::vector3>(lighting.address + Offsets::Lighting::ColorShift_Bottom, ac);
                    if (!settings::lighting::clocktime::enabled)
                    {
                        memory->write<math::vector3>(lighting.address + Offsets::Lighting::GradientTop, ac);
                        memory->write<math::vector3>(lighting.address + Offsets::Lighting::GradientBottom, ac);
                    }

                    // write CCX TintColor — post-process pass, always visible regardless of
                    // lighting technology or how well-lit the environment is
                    if (s_ccx_found && ccx.address != 0)
                    {
                        memory->write<std::uint8_t>(ccx.address + Offsets::ColorCorrectionEffect::Enabled, 1);
                        memory->write<math::vector3>(ccx.address + Offsets::ColorCorrectionEffect::TintColor, ac);
                    }
                }
                catch (...) {}
            }
        }

        void run()
        {
            static bool initialized = false;
            if (!initialized)
            {
                std::thread(ambient_thread).detach();
                initialized = true;
            }
        }
    }
}