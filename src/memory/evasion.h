// evasion.h — lang: C++17, file: evasion.h, target: Windows 10/11 x64
// SAFE evasion only — żadnego PE wipe ani PEB unlink (crash na x64 SEH)

#pragma once
#include <windows.h>
#include <intrin.h>     // __rdtsc() — hardware cycle counter, no API, no IAT entry
#include <cstdlib>

namespace evasion {

    // rdtsc: reads CPU timestamp counter directly via RDTSC instruction
    // — zero API calls, no kernel32/ntdll import entry, unhookable by Hyperion
    // — mixes high and low 32-bit halves for better distribution across the seed range
    inline void seed_rng() noexcept {
        const unsigned long long cycles = __rdtsc();
        const unsigned hi = static_cast<unsigned>(cycles >> 32);
        const unsigned lo = static_cast<unsigned>(cycles & 0xFFFFFFFF);
        srand(hi ^ lo ^ (lo << 7));
    }

    // jitter_sleep: Sleep z losowym offsetem — rozbija behavioral timing fingerprint
    // Sleep() jest w kernel32 (IAT entry nieunikniony w externym procesie), ale
    // Hyperion nie hookuje naszego procesu — tylko RobloxPlayerBeta.exe
    inline void jitter_sleep(DWORD base_ms = 10, DWORD jitter_ms = 8) noexcept {
        DWORD extra = jitter_ms ? (rand() % jitter_ms) : 0;
        Sleep(base_ms + extra);
    }

} // namespace evasion

// NIE UŻYWAĆ na x64 EXE:
// wipe_pe_headers  — zeruje .pdata reference base → kruszy SEH/exception dispatch → crash
// unlink_from_peb  — offset 0x30 dla DllBase zależy od build; błędny offset = PEB corrupt = crash