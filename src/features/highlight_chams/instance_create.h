// lang: C++17, file: instance_create.h, target: Windows 11, MSVC
// minimal InstanceCreate for Noir — spawn Highlight instances externally
#pragma once

#include <cstdint>
#include <memory/memory.h>
#include <Offsets/Offsets.hpp>

namespace InstanceCreate
{
    // last NtStatus from NewFromCreator callgate
    inline int g_last_fail = 0;

    // create a new instance via Creator callgate
    // creator = base + Offsets::Highlight::Creator
    // parent  = character address (the instance gets parented here)
    // out     = receives the new instance address
    inline bool NewFromCreator(std::uint64_t creator, std::uint64_t parent, std::uint64_t* out)
    {
        if (!memory || !creator || !parent || !out)
            return false;

        *out = 0;

        // read the creator function table
        // Creator layout: [vtable][allocator_fn][class_descriptor]
        // The actual creation is: call allocator, then set parent
        // Roblox InstanceNew pattern: read creator → get class descriptor → allocate → init

        // Step 1: read the creator struct pointer
        std::uint64_t creator_ptr = memory->read<std::uint64_t>(creator);
        if (!creator_ptr || creator_ptr < 0x10000)
        {
            g_last_fail = -1;
            return false;
        }

        // Step 2: read the allocator function (first qword in creator struct)
        std::uint64_t alloc_fn = memory->read<std::uint64_t>(creator_ptr);
        if (!alloc_fn || alloc_fn < 0x10000)
        {
            g_last_fail = -2;
            return false;
        }

        // Step 3: allocate scratch in target for the output pointer
        // We use a simple approach: write parent to creator+8 temporarily,
        // then invoke the creation via thread hijack or shellcode

        // For external creation we need to call the function inside Roblox's process.
        // This requires either:
        //   a) a callgate (thread hijack / NtCreateThreadEx)
        //   b) APC injection
        //   c) hijacking an existing Roblox thread
        //
        // Minimal approach: NtCreateThreadEx pointing at the allocator stub
        // The stub must:  call creator->allocate(creator) → store result → set parent

        // Allocate RWX page for shellcode
        HANDLE proc = memory->get_process_handle();
        if (!proc || proc == INVALID_HANDLE_VALUE)
        {
            g_last_fail = -3;
            return false;
        }

        // Allocate memory in target for shellcode + data
        constexpr std::size_t page_size = 0x1000;
        void* remote_page = VirtualAllocEx(proc, nullptr, page_size,
            MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        if (!remote_page)
        {
            g_last_fail = -4;
            return false;
        }

        const std::uint64_t page = reinterpret_cast<std::uint64_t>(remote_page);

        // Layout in remote page:
        // +0x000: shellcode
        // +0x800: data area
        //   +0x800: creator_ptr (input)
        //   +0x808: parent addr (input)
        //   +0x810: result addr (output)
        //   +0x818: parent offset = Offsets::Instance::Parent

        // Write data
        memory->write<std::uint64_t>(page + 0x800, creator_ptr);
        memory->write<std::uint64_t>(page + 0x808, parent);
        memory->write<std::uint64_t>(page + 0x810, 0); // result = 0
        memory->write<std::uint64_t>(page + 0x818, Offsets::Instance::Parent);

        // Shellcode (x64):
        // mov rcx, [rip + data_creator]   ; creator_ptr
        // mov rax, [rcx]                   ; vtable / alloc fn
        // sub rsp, 0x28                    ; shadow space
        // call rax                         ; call allocator(creator_ptr) → rax = new instance
        // add rsp, 0x28
        // lea rdx, [rip + data_result]
        // mov [rdx], rax                   ; store result
        // test rax, rax
        // jz done
        // mov rcx, [rip + data_parent]     ; parent address
        // mov rdx, [rip + data_parent_off] ; parent offset
        // mov [rax + rdx], rcx             ; instance->parent = parent
        // done:
        // xor eax, eax
        // ret

        // But we need PIC shellcode referencing the data area at page+0x800
        // Since we know the absolute addresses, use mov reg, imm64

        std::uint8_t sc[128] = {};
        int i = 0;

        // mov rcx, creator_ptr
        sc[i++] = 0x48; sc[i++] = 0xB9;
        memcpy(&sc[i], &creator_ptr, 8); i += 8;

        // mov rax, [rcx]  (alloc fn)
        sc[i++] = 0x48; sc[i++] = 0x8B; sc[i++] = 0x01;

        // sub rsp, 0x28
        sc[i++] = 0x48; sc[i++] = 0x83; sc[i++] = 0xEC; sc[i++] = 0x28;

        // call rax
        sc[i++] = 0xFF; sc[i++] = 0xD0;

        // add rsp, 0x28
        sc[i++] = 0x48; sc[i++] = 0x83; sc[i++] = 0xC4; sc[i++] = 0x28;

        // mov r8, page+0x810 (result addr)
        std::uint64_t result_addr = page + 0x810;
        sc[i++] = 0x49; sc[i++] = 0xB8;
        memcpy(&sc[i], &result_addr, 8); i += 8;

        // mov [r8], rax
        sc[i++] = 0x49; sc[i++] = 0x89; sc[i++] = 0x00;

        // test rax, rax
        sc[i++] = 0x48; sc[i++] = 0x85; sc[i++] = 0xC0;

        // jz +skip (to xor eax,eax; ret)
        sc[i++] = 0x74;
        int jz_patch = i; // patch offset
        sc[i++] = 0x00; // placeholder

        // mov rcx, parent
        sc[i++] = 0x48; sc[i++] = 0xB9;
        memcpy(&sc[i], &parent, 8); i += 8;

        // mov edx, parent_offset
        std::uint32_t par_off = static_cast<std::uint32_t>(Offsets::Instance::Parent);
        sc[i++] = 0xBA;
        memcpy(&sc[i], &par_off, 4); i += 4;

        // mov [rax+rdx], rcx
        sc[i++] = 0x48; sc[i++] = 0x89; sc[i++] = 0x0C; sc[i++] = 0x10;

        // patch jz target
        sc[jz_patch] = static_cast<std::uint8_t>(i - (jz_patch + 1));

        // xor eax, eax
        sc[i++] = 0x31; sc[i++] = 0xC0;

        // ret
        sc[i++] = 0xC3;

        // Write shellcode
        memory->write_buffer(page, sc, i);

        // Execute via NtCreateThreadEx
        HANDLE thread = nullptr;
        typedef NTSTATUS(NTAPI* NtCreateThreadEx_t)(
            PHANDLE, ACCESS_MASK, PVOID, HANDLE, PVOID, PVOID, ULONG, SIZE_T, SIZE_T, SIZE_T, PVOID);

        static auto NtCreateThreadEx = reinterpret_cast<NtCreateThreadEx_t>(
            GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtCreateThreadEx"));

        if (!NtCreateThreadEx)
        {
            VirtualFreeEx(proc, remote_page, 0, MEM_RELEASE);
            g_last_fail = -5;
            return false;
        }

        NTSTATUS status = NtCreateThreadEx(&thread, THREAD_ALL_ACCESS, nullptr, proc,
            remote_page, nullptr, 0, 0, 0, 0, nullptr);

        if (status != 0 || !thread)
        {
            VirtualFreeEx(proc, remote_page, 0, MEM_RELEASE);
            g_last_fail = static_cast<int>(status);
            return false;
        }

        // Wait for thread
        WaitForSingleObject(thread, 5000);
        CloseHandle(thread);

        // Read result
        std::uint64_t result = memory->read<std::uint64_t>(page + 0x810);

        // Cleanup
        VirtualFreeEx(proc, remote_page, 0, MEM_RELEASE);

        if (!result || result < 0x10000)
        {
            g_last_fail = -6;
            return false;
        }

        *out = result;
        g_last_fail = 0;
        return true;
    }

    // set parent of an instance (or unparent with parent=0)
    inline bool SetParent(std::uint64_t inst, std::uint64_t parent)
    {
        if (!memory || !inst || inst < 0x10000)
            return false;

        memory->write<std::uint64_t>(inst + Offsets::Instance::Parent, parent);
        return true;
    }

    inline int LastFail()
    {
        return g_last_fail;
    }
}
