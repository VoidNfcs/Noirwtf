// memory.cpp — lang: C++17, target: Windows 10/11 x64, MSVC
// process enum  : NtQuerySystemInformation via hash lookup (no plaintext NT name)
// module enum   : remote PEB walk via gate syscall stubs
// handle open   : NtOpenProcess via SysOpen asm stub (indirect syscall, stack spoof)
// read/write    : SysRead/SysWrite asm stubs — indirect syscall, no private RX
#include "memory.h"
#include <cstring>

// ── globals read by indirect.asm at call time ─────────────────────────────────
// defined here (one TU) — declared extern "C" in syscall_gate.h
extern "C" DWORD  g_ssn_read = 0;
extern "C" DWORD  g_ssn_write = 0;
extern "C" DWORD  g_ssn_open = 0;
extern "C" void* g_syscall_gadget = nullptr;
extern "C" void* g_spoof_ret = nullptr;   // ntdll "ret" gadget, stack spoof
extern "C" void* g_saved_ret = nullptr;   // per-call scratch (single thread)

// ── NT structures for process + module enumeration ────────────────────────────
namespace {

    // NtQuerySystemInformation — SystemProcessInformation (class 5)
    // x64 layout, verified against WinDbg dt nt!_SYSTEM_PROCESS_INFORMATION
    struct sys_process_info_t {
        ULONG          NextEntryOffset;     // +0x000
        ULONG          NumberOfThreads;     // +0x004
        BYTE           _reserved[48];       // +0x008
        UNICODE_STRING ImageName;           // +0x038
        LONG           BasePriority;        // +0x048
        ULONG          _pad;                // +0x04C
        HANDLE         UniqueProcessId;     // +0x050
    };

    using PNtQuerySystemInformation =
        NTSTATUS(NTAPI*)(ULONG, PVOID, ULONG, PULONG);

    // ── remote PEB structures (x64) ───────────────────────────────────────────────
    struct remote_peb_t {
        BYTE  _head[24];
        PVOID Ldr;          // +0x18
    };

    struct remote_ldr_data_t {
        ULONG      Length;
        UCHAR      Initialized;
        UCHAR      _pad[3];
        PVOID      SsHandle;
        LIST_ENTRY InLoadOrderModuleList;
        LIST_ENTRY InMemoryOrderModuleList;   // Flink at +0x20
    };

    struct remote_ldr_entry_t {
        LIST_ENTRY     InLoadOrderLinks;             // +0x000
        LIST_ENTRY     InMemoryOrderLinks;           // +0x010
        LIST_ENTRY     InInitializationOrderLinks;   // +0x020
        PVOID          DllBase;                      // +0x030
        PVOID          EntryPoint;                   // +0x038
        ULONG          SizeOfImage;                  // +0x040
        ULONG          _pad;                         // +0x044
        UNICODE_STRING FullDllName;                  // +0x048
        UNICODE_STRING BaseDllName;                  // +0x058
    };

    using PNtQueryInformationProcess =
        NTSTATUS(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);

    struct process_basic_info_t {
        PVOID  ExitStatus;
        PVOID  PebBaseAddress;
        PVOID  AffinityMask;
        PVOID  BasePriority;
        HANDLE UniqueProcessId;
        HANDLE InheritedFromUniqueProcessId;
    };

    // ── NT call helper structs shared across functions ────────────────────────────
    struct object_attributes_t {
        ULONG  Length;
        HANDLE RootDirectory;
        PVOID  ObjectName;
        ULONG  Attributes;
        PVOID  SecurityDescriptor;
        PVOID  SecurityQualityOfService;
    };
    struct client_id_t {
        HANDLE UniqueProcess;
        HANDLE UniqueThread;
    };

    // ── resolve NT function by compile-time hash — no string in binary ────────────
    // hash is evaluated at compile time by the caller: resolve_h<T>(gate::kHashXxx)
    template <typename Fn>
    inline Fn resolve_h(uint32_t hash) noexcept {
        PVOID base = gate::ntdll_base();
        if (!base) return nullptr;
        return reinterpret_cast<Fn>(gate::get_export_h(base, hash));
    }

} // anonymous namespace

// ── find_process_id — NtQuerySystemInformation, no Toolhelp32 ────────────────
std::uint32_t memory_t::find_process_id(const std::string& process_name)
{
    // hash computed at compile time — "NtQuerySystemInformation" never in binary
    auto nqsi = resolve_h<PNtQuerySystemInformation>(gate::kHashNtQSI);
    if (!nqsi) return 0;

    std::wstring w_name(process_name.begin(), process_name.end());

    ULONG buf_sz = 0x20000;
    std::vector<BYTE> buf;
    NTSTATUS st;

    for (int attempt = 0; attempt < 8; ++attempt) {
        buf.resize(buf_sz);
        ULONG returned = 0;
        st = nqsi(5 /*SystemProcessInformation*/, buf.data(), buf_sz, &returned);
        if (st == static_cast<NTSTATUS>(0xC0000004L)) {
            buf_sz = returned + 0x2000;
            continue;
        }
        break;
    }
    if (st != 0) return 0;

    const BYTE* cursor = buf.data();
    for (;;) {
        const auto* info = reinterpret_cast<const sys_process_info_t*>(cursor);
        if (info->ImageName.Buffer && info->ImageName.Length > 0) {
            const wchar_t* img_ptr =
                reinterpret_cast<const wchar_t*>(info->ImageName.Buffer);
            std::wstring img(img_ptr, info->ImageName.Length / sizeof(wchar_t));
            if (_wcsicmp(img.c_str(), w_name.c_str()) == 0) {
                ULONG pid = static_cast<ULONG>(
                    reinterpret_cast<uintptr_t>(info->UniqueProcessId));
                process_id = pid;
                return pid;
            }
        }
        if (!info->NextEntryOffset) break;
        cursor += info->NextEntryOffset;
    }
    return 0;
}

// ── find_module_address — remote PEB walk ────────────────────────────────────
std::uint64_t memory_t::find_module_address(const std::string& module_name)
{
    if (!process_handle || !gate::g_read_vm) return 0;

    // hash computed at compile time — "NtQueryInformationProcess" never in binary
    auto nqip = resolve_h<PNtQueryInformationProcess>(gate::kHashNtQIP);
    if (!nqip) return 0;

    process_basic_info_t pbi{};
    NTSTATUS st = nqip(process_handle, 0, &pbi, sizeof(pbi), nullptr);
    if (st != 0 || !pbi.PebBaseAddress) return 0;

    remote_peb_t peb{};
    gate::g_read_vm(process_handle, pbi.PebBaseAddress,
        &peb, sizeof(peb), nullptr);
    if (!peb.Ldr) return 0;

    remote_ldr_data_t ldr{};
    gate::g_read_vm(process_handle, peb.Ldr, &ldr, sizeof(ldr), nullptr);

    auto* list_head = reinterpret_cast<BYTE*>(peb.Ldr)
        + offsetof(remote_ldr_data_t, InMemoryOrderModuleList);
    PVOID flink = ldr.InMemoryOrderModuleList.Flink;

    std::wstring w_name(module_name.begin(), module_name.end());

    for (int guard = 0; guard < 512; ++guard) {
        if (!flink || flink == list_head) break;

        auto* entry_addr = reinterpret_cast<BYTE*>(flink)
            - offsetof(remote_ldr_entry_t, InMemoryOrderLinks);

        remote_ldr_entry_t entry{};
        gate::g_read_vm(process_handle, entry_addr, &entry, sizeof(entry), nullptr);

        if (entry.BaseDllName.Length > 0 && entry.BaseDllName.Buffer) {
            USHORT len = entry.BaseDllName.Length;
            std::vector<wchar_t> name_buf(len / sizeof(wchar_t) + 1, L'\0');
            gate::g_read_vm(process_handle,
                entry.BaseDllName.Buffer,
                name_buf.data(),
                static_cast<ULONG>(len),
                nullptr);
            if (_wcsicmp(name_buf.data(), w_name.c_str()) == 0) {
                base_address = reinterpret_cast<uint64_t>(entry.DllBase);
                return base_address;
            }
        }

        PVOID next = nullptr;
        gate::g_read_vm(process_handle, flink, &next, sizeof(next), nullptr);
        flink = next;
    }
    return 0;
}

// ── attach_to_process ─────────────────────────────────────────────────────────
// NtOpenProcess via SysOpen — indirect syscall + stack spoof.
// no Win32 OpenProcess call, no kernel32 IAT dependency.
bool memory_t::attach_to_process(const std::string& process_name)
{
    if (!gate::g_read_vm || !gate::g_write_vm) {
        if (!gate::init()) return false;
    }

    DWORD pid = find_process_id(process_name);
    if (!pid) return false;
    return attach_to_process_by_pid(pid);
}

bool memory_t::attach_to_process_by_pid(std::uint32_t pid)
{
    if (!gate::g_read_vm || !gate::g_write_vm) {
        if (!gate::init()) return false;
    }
    if (!pid) return false;

    constexpr DWORD kAccess =
        PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_QUERY_INFORMATION;

    object_attributes_t oa{};
    oa.Length = sizeof(oa);
    client_id_t cid{};
    cid.UniqueProcess = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(pid));
    cid.UniqueThread = nullptr;

    HANDLE h = nullptr;
    NTSTATUS st = SysOpen(&h, kAccess, &oa, &cid);
    if (st != 0 || !h || h == INVALID_HANDLE_VALUE) return false;

    process_id = pid;
    process_handle = h;
    return true;
}

// ── read_string ───────────────────────────────────────────────────────────────
std::string memory_t::read_string(std::uint64_t address)
{
    std::int32_t  string_length = read<std::int32_t>(address + 0x10);
    std::uint64_t string_address = (string_length >= 16)
        ? read<std::uint64_t>(address)
        : address;

    if (string_length <= 0 || string_length > 255)
        return "Unknown";

    std::vector<char> buf(static_cast<size_t>(string_length) + 1, '\0');
    if (gate::g_read_vm)
        gate::g_read_vm(process_handle,
            reinterpret_cast<PVOID>(string_address),
            buf.data(),
            static_cast<ULONG>(string_length),
            nullptr);
    return std::string(buf.data(), static_cast<size_t>(string_length));
}

// ── write_string ──────────────────────────────────────────────────────────────
void memory_t::write_string(std::uint64_t address, const std::string& value)
{
    if (value.empty()) return;

    std::int32_t current_length = read<std::int32_t>(address + 0x10);
    auto         new_length = static_cast<std::int32_t>(value.length());

    if (new_length >= 16) {
        if (current_length < 16) return;
        std::uint64_t heap_ptr = read<std::uint64_t>(address);
        if (!heap_ptr || heap_ptr > 0x7FFFFFFFFFFF) return;
        std::int32_t capacity = read<std::int32_t>(address + 0x18);
        if (new_length > capacity) return;
        write<std::int32_t>(address + 0x10, new_length);
        write_buffer(heap_ptr, value.c_str(), static_cast<size_t>(new_length));
    }
    else {
        write<std::int32_t>(address + 0x10, new_length);
        write_buffer(address, value.c_str(), static_cast<size_t>(new_length));
    }
}

// ── write_buffer / read_buffer ────────────────────────────────────────────────
void memory_t::write_buffer(std::uint64_t address, const void* buffer, std::size_t size)
{
    if (gate::g_write_vm)
        gate::g_write_vm(process_handle,
            reinterpret_cast<PVOID>(address),
            const_cast<void*>(buffer),
            static_cast<ULONG>(size),
            nullptr);
}

void memory_t::read_buffer(std::uint64_t address, void* buffer, std::size_t size)
{
    if (gate::g_read_vm)
        gate::g_read_vm(process_handle,
            reinterpret_cast<PVOID>(address),
            buffer,
            static_cast<ULONG>(size),
            nullptr);
}

// ── getters ───────────────────────────────────────────────────────────────────
std::uint32_t memory_t::get_process_id() { return process_id; }
std::uint64_t memory_t::get_module_address() { return base_address; }
HANDLE        memory_t::get_process_handle() { return process_handle; }