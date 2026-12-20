// lang: C++17  file: NaziBridge.h  target: Windows 11, MSVC
// Shim — maps NaziBridge API used by skyshader.cpp onto noir's memory_t + raw WinAPI.
// Place at: src/features/lighting/skyshader/NaziBridge.h

#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#include <memory/memory.h>   // memory->get_process_handle(), read<T>, write<T>, read_buffer, write_buffer
#pragma comment(lib, "psapi.lib")

class NaziBridgeShim
{
public:
    // ── process state ────────────────────────────────────────────────────────
    HANDLE GetHandle() const
    {
        return memory->get_process_handle();
    }

    bool IsAttached() const
    {
        HANDLE h = memory->get_process_handle();
        return h && h != INVALID_HANDLE_VALUE;
    }

    bool IsAlive() const
    {
        DWORD ec = 0;
        HANDLE h = memory->get_process_handle();
        return h && h != INVALID_HANDLE_VALUE &&
            GetExitCodeProcess(h, &ec) && ec == STILL_ACTIVE;
    }

    bool IsValid(std::uintptr_t addr) const
    {
        return addr != 0;
    }

    // ── typed read/write (via noir syscall gate) ──────────────────────────────
    template <typename T>
    T Read(std::uintptr_t addr) const
    {
        return memory->read<T>(static_cast<std::uint64_t>(addr));
    }

    template <typename T>
    bool Write(std::uintptr_t addr, T val) const
    {
        memory->write<T>(static_cast<std::uint64_t>(addr), val);
        return true;
    }

    // ── raw read/write — returns bytes transferred ────────────────────────────
    std::size_t ReadRaw(std::uintptr_t addr, void* buf, std::size_t size) const
    {
        SIZE_T out = 0;
        ReadProcessMemory(GetHandle(),
            reinterpret_cast<LPCVOID>(addr),
            buf, size, &out);
        return static_cast<std::size_t>(out);
    }

    std::size_t WriteRaw(std::uintptr_t addr, const void* buf, std::size_t size) const
    {
        SIZE_T out = 0;
        WriteProcessMemory(GetHandle(),
            reinterpret_cast<LPVOID>(addr),
            buf, size, &out);
        return static_cast<std::size_t>(out);
    }

    // ── remote memory management ──────────────────────────────────────────────
    std::uintptr_t Alloc(std::size_t size, DWORD protect) const
    {
        return reinterpret_cast<std::uintptr_t>(
            VirtualAllocEx(GetHandle(), nullptr, size,
                MEM_COMMIT | MEM_RESERVE, protect));
    }

    void Free(std::uintptr_t addr) const
    {
        if (addr)
            VirtualFreeEx(GetHandle(),
                reinterpret_cast<LPVOID>(addr),
                0, MEM_RELEASE);
    }

    bool Protect(std::uintptr_t addr, std::size_t size,
        DWORD prot, DWORD* old_prot) const
    {
        DWORD dummy = 0;
        return VirtualProtectEx(GetHandle(),
            reinterpret_cast<LPVOID>(addr),
            size, prot,
            old_prot ? old_prot : &dummy) != 0;
    }

    // ── module base by name (wide) ────────────────────────────────────────────
    std::uintptr_t GetModuleBase(const wchar_t* mod_name) const
    {
        HANDLE h = GetHandle();
        if (!h || h == INVALID_HANDLE_VALUE)
            return 0;

        HMODULE mods[1024];
        DWORD   needed = 0;
        if (!EnumProcessModules(h, mods, sizeof(mods), &needed))
            return 0;

        const DWORD count = needed / sizeof(HMODULE);
        for (DWORD i = 0; i < count; ++i)
        {
            wchar_t name[MAX_PATH]{};
            if (GetModuleBaseNameW(h, mods[i], name, MAX_PATH) &&
                _wcsicmp(name, mod_name) == 0)
            {
                return reinterpret_cast<std::uintptr_t>(mods[i]);
            }
        }
        return 0;
    }
};

// global instance — referenced as g_Memory throughout skyshader.cpp
inline NaziBridgeShim g_Memory;