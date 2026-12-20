// lang: C++17, file: highlight_chams.h, target: Windows 11, MSVC
// highlight-based chams — ported from Maple's highlight engine for Noir
#pragma once

#include <cstddef>
#include <cstdint>

namespace highlight_chams
{
    enum class Status
    {
        Disabled,
        WaitingForGame,
        WaitingForCharacters,
        NoAvailableIds,
        MemoryUnavailable,
        Active
    };

    void Tick();
    void Run();
    void Stop();
    bool Active();
    Status GetStatus();
    std::size_t GetEntityCount();
    std::size_t GetPlayerCount();
    const char* StatusString();
}
