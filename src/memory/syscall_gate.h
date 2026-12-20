#pragma once
// syscall_gate.h — dynamic SSN + indirect syscall via ntdll gadget
// lang: C++17, target: Windows 10/11 x64, MSVC
// NO VirtualAlloc, NO private RX page, NO plaintext NT function names
#include <windows.h>
#include <winternl.h>
#include <cstring>
#include <cstdint>

// ── forward-declare asm stubs (defined in indirect.asm) ──────────────────────
extern "C" NTSTATUS SysRead(HANDLE, PVOID, PVOID, ULONG, PULONG);
extern "C" NTSTATUS SysWrite(HANDLE, PVOID, PVOID, ULONG, PULONG);
extern "C" NTSTATUS SysOpen(PVOID*, ULONG, PVOID, PVOID);  // NtOpenProcess

// globals the asm stubs read — defined in memory.cpp, written by gate::init()
extern "C" DWORD  g_ssn_read;
extern "C" DWORD  g_ssn_write;
extern "C" DWORD  g_ssn_open;
extern "C" void* g_syscall_gadget;   // "syscall; ret" inside ntdll
extern "C" void* g_spoof_ret;        // "ret" gadget inside ntdll (stack spoof)
extern "C" void* g_saved_ret;        // scratch for stashed return address

namespace gate {

    // ── LDR entry (winternl.h only exposes a stub) ───────────────────────────────
    struct ldr_entry_t {
        LIST_ENTRY InLoadOrderLinks;
        LIST_ENTRY InMemoryOrderLinks;
        LIST_ENTRY InInitializationOrderLinks;
        PVOID      DllBase;
        PVOID      EntryPoint;
        ULONG      SizeOfImage;
        UNICODE_STRING FullDllName;
        UNICODE_STRING BaseDllName;
    };

    // ── compile-time FNV-1a hash — no plaintext NT names in binary ───────────────
    constexpr uint32_t fnv1a(const char* s) noexcept {
        uint32_t h = 2166136261u;
        while (*s) h = (h ^ static_cast<uint8_t>(*s++)) * 16777619u;
        return h;
    }
    // precomputed at compile time — the strings never appear in the .exe
    static constexpr uint32_t kHashNtRead = fnv1a("NtReadVirtualMemory");
    static constexpr uint32_t kHashNtWrite = fnv1a("NtWriteVirtualMemory");
    static constexpr uint32_t kHashNtQSI = fnv1a("NtQuerySystemInformation");
    static constexpr uint32_t kHashNtQIP = fnv1a("NtQueryInformationProcess");
    static constexpr uint32_t kHashNtOpen = fnv1a("NtOpenProcess");
    static constexpr uint32_t kHashNtDupObj = fnv1a("NtDuplicateObject");

    // ── PEB walk — ntdll base without any API call ───────────────────────────────
    inline PVOID ntdll_base() noexcept {
        auto peb = reinterpret_cast<PPEB>(__readgsqword(0x60));
        auto head = &peb->Ldr->InMemoryOrderModuleList;
        for (auto e = head->Flink; e != head; e = e->Flink) {
            auto entry = CONTAINING_RECORD(e, ldr_entry_t, InMemoryOrderLinks);
            if (!entry->FullDllName.Buffer || entry->FullDllName.Length < 18)
                continue;
            auto tail = entry->FullDllName.Buffer
                + (entry->FullDllName.Length / 2) - 9;
            if (_wcsicmp(tail, L"ntdll.dll") == 0)
                return entry->DllBase;
        }
        return nullptr;
    }

    // ── export table walk by FNV-1a hash — no string literals ────────────────────
    inline PVOID get_export_h(PVOID base, uint32_t target_h) noexcept {
        auto dos = reinterpret_cast<PIMAGE_DOS_HEADER>(base);
        auto nt = reinterpret_cast<PIMAGE_NT_HEADERS>(
            reinterpret_cast<BYTE*>(base) + dos->e_lfanew);
        auto rva = nt->OptionalHeader
            .DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress;
        if (!rva) return nullptr;
        auto exp = reinterpret_cast<PIMAGE_EXPORT_DIRECTORY>(
            reinterpret_cast<BYTE*>(base) + rva);
        auto names = reinterpret_cast<DWORD*>(
            reinterpret_cast<BYTE*>(base) + exp->AddressOfNames);
        auto ords = reinterpret_cast<WORD*>(
            reinterpret_cast<BYTE*>(base) + exp->AddressOfNameOrdinals);
        auto funcs = reinterpret_cast<DWORD*>(
            reinterpret_cast<BYTE*>(base) + exp->AddressOfFunctions);
        for (DWORD i = 0; i < exp->NumberOfNames; ++i) {
            auto n = reinterpret_cast<const char*>(
                reinterpret_cast<BYTE*>(base) + names[i]);
            if (fnv1a(n) == target_h)
                return reinterpret_cast<BYTE*>(base) + funcs[ords[i]];
        }
        return nullptr;
    }

    // keep get_export by-name for callers in memory.cpp that still need it
    inline PVOID get_export(PVOID base, const char* name) noexcept {
        return get_export_h(base, fnv1a(name));
    }

    // ── Hell's Gate + Halo's Gate SSN resolution ─────────────────────────────────
    inline DWORD resolve_ssn(PVOID fn_addr) noexcept {
        auto fn = reinterpret_cast<BYTE*>(fn_addr);
        if (fn[0] == 0x4C && fn[1] == 0x8B && fn[2] == 0xD1 && fn[3] == 0xB8)
            return *reinterpret_cast<DWORD*>(fn + 4);
        constexpr int kStride = 32;
        for (int d = 1; d <= 32; ++d) {
            BYTE* up = fn - d * kStride;
            if (up[0] == 0x4C && up[1] == 0x8B && up[2] == 0xD1 && up[3] == 0xB8)
                return *reinterpret_cast<DWORD*>(up + 4) + static_cast<DWORD>(d);
            BYTE* dn = fn + d * kStride;
            if (dn[0] == 0x4C && dn[1] == 0x8B && dn[2] == 0xD1 && dn[3] == 0xB8)
                return *reinterpret_cast<DWORD*>(dn + 4) - static_cast<DWORD>(d);
        }
        return static_cast<DWORD>(-1);
    }

    // ── find "syscall; ret" gadget inside ntdll — used by indirect.asm ───────────
    // executing the syscall instruction FROM ntdll's address space means the
    // kernel sees the return address inside ntdll, not in our private memory
    inline PVOID find_gadget(PVOID fn_addr) noexcept {
        auto p = reinterpret_cast<BYTE*>(fn_addr);
        for (int i = 0; i < 64; ++i) {
            if (p[i] == 0x0F && p[i + 1] == 0x05 && p[i + 2] == 0xC3)
                return p + i;
        }
        return nullptr;
    }

    // ── find a standalone "ret" (C3) gadget inside ntdll .text ───────────────────
    // used as g_spoof_ret: stack spoof plants this address as the fake return addr
    // so a stack walker sees "ntdll → our stub" instead of "cheat.exe → ntdll"
    // scans the NT headers to bound the search to the actual .text section
    inline PVOID find_spoof_ret(PVOID ntdll_base) noexcept {
        auto dos = reinterpret_cast<PIMAGE_DOS_HEADER>(ntdll_base);
        auto nt = reinterpret_cast<PIMAGE_NT_HEADERS>(
            reinterpret_cast<BYTE*>(ntdll_base) + dos->e_lfanew);
        auto sec = IMAGE_FIRST_SECTION(nt);
        for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
            if (memcmp(sec->Name, ".text", 5) != 0) continue;
            auto  start = reinterpret_cast<BYTE*>(ntdll_base) + sec->VirtualAddress;
            // VirtualSize can be 0 in some linker outputs — fall back to raw size
            DWORD sz = sec->Misc.VirtualSize ? sec->Misc.VirtualSize
                : sec->SizeOfRawData;
            if (sz < 4) continue;
            for (DWORD j = 2; j < sz - 1; ++j) {
                // C3 not preceded by 0x05 (second byte of "syscall" = 0F 05)
                if (start[j] == 0xC3 && start[j - 1] != 0x05)
                    return start + j;
            }
        }
        return nullptr;
    }

    // ── function pointer types (same signature as NT functions) ──────────────────
    using stub_fn = NTSTATUS(NTAPI*)(HANDLE, PVOID, PVOID, ULONG, PULONG);

    // these are SET by init() and called by memory_t templates
    inline stub_fn g_read_vm = nullptr;
    inline stub_fn g_write_vm = nullptr;

    // ── init — call once before any read/write operation ─────────────────────────
    inline bool init() noexcept {
        PVOID ntdll = ntdll_base();
        if (!ntdll) return false;

        // resolve all three NT function addresses via compile-time hashes
        PVOID fn_r = get_export_h(ntdll, kHashNtRead);
        PVOID fn_w = get_export_h(ntdll, kHashNtWrite);
        PVOID fn_o = get_export_h(ntdll, kHashNtOpen);
        if (!fn_r || !fn_w || !fn_o) return false;

        // SSN resolution: Hell's Gate direct match, Halo's Gate neighbour walk
        DWORD ssn_r = resolve_ssn(fn_r);
        DWORD ssn_w = resolve_ssn(fn_w);
        DWORD ssn_o = resolve_ssn(fn_o);
        if (ssn_r == static_cast<DWORD>(-1) ||
            ssn_w == static_cast<DWORD>(-1) ||
            ssn_o == static_cast<DWORD>(-1))
            return false;

        // "syscall; ret" gadget — indirect.asm jumps here so the kernel sees
        // the call as originating from ntdll, not from our private memory
        PVOID gadget = find_gadget(fn_r);
        if (!gadget) return false;

        // standalone "ret" gadget for stack spoof — swapped onto [rsp] before
        // the indirect syscall so a stack walker sees ntdll above us, not cheat.exe.
        // fallback: use the C3 byte at gadget+2 (the ret tail of our syscall;ret).
        // it's still inside ntdll — spoof still works, just a touch less clean.
        PVOID spoof = find_spoof_ret(ntdll);
        if (!spoof) spoof = reinterpret_cast<BYTE*>(gadget) + 2;

        // write everything the asm stubs read at call time
        g_ssn_read = ssn_r;
        g_ssn_write = ssn_w;
        g_ssn_open = ssn_o;
        g_syscall_gadget = gadget;
        g_spoof_ret = spoof;
        g_saved_ret = nullptr;   // scratch slot — written per-call by _spoof_setup

        // point the C++ function pointers at the asm stubs
        // SysRead/SysWrite live in .text (signed PE) — no private RX allocation
        g_read_vm = reinterpret_cast<stub_fn>(SysRead);
        g_write_vm = reinterpret_cast<stub_fn>(SysWrite);
        return true;
    }

} // namespace gate