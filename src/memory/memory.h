#pragma once
// memory.h — lang: C++17, target: Windows 10/11 x64, MSVC
// luck.asm removed — syscall stubs generated at runtime via syscall_gate.h
// TlHelp32 removed — process enum via NtQuerySystemInformation,
//                     module enum via remote PEB walk (both in memory.cpp)
#include <windows.h>
#include <winternl.h>
#include <vector>
#include <string>
#include <memory>
#include <cstddef>
#include "syscall_gate.h"

class memory_t final
{
public:
    memory_t() = default;
    ~memory_t() = default;

    std::uint32_t find_process_id(const std::string& process_name);
    std::uint64_t find_module_address(const std::string& module_name);

    bool attach_to_process(const std::string& process_name);
    bool attach_to_process_by_pid(std::uint32_t pid);

    std::string read_string(std::uint64_t address);
    void        write_string(std::uint64_t address, const std::string& value);

    void write_buffer(std::uint64_t address, const void* buffer, std::size_t size);
    void read_buffer(std::uint64_t address, void* buffer, std::size_t size);

    template <typename T> T    read(std::uint64_t address);
    template <typename T> void write(std::uint64_t address, T value);

    std::uint32_t get_process_id();
    std::uint64_t get_module_address();
    HANDLE        get_process_handle();

private:
    std::uint32_t process_id{};
    std::uint64_t base_address{};
    HANDLE        process_handle{};
};

// ── templates inline here so every TU gets them ──────────────────────────────

template <typename T>
T memory_t::read(std::uint64_t address)
{
    T buf{};
    if (gate::g_read_vm)
        gate::g_read_vm(process_handle,
            reinterpret_cast<PVOID>(address),
            &buf,
            static_cast<ULONG>(sizeof(T)),
            nullptr);
    return buf;
}

template <typename T>
void memory_t::write(std::uint64_t address, T value)
{
    if (gate::g_write_vm)
        gate::g_write_vm(process_handle,
            reinterpret_cast<PVOID>(address),
            &value,
            static_cast<ULONG>(sizeof(T)),
            nullptr);
}

inline std::unique_ptr<memory_t> memory = std::make_unique<memory_t>();
