#pragma once
// NativeChams.h — lang: C++17, file: NativeChams.h, target: Windows 11, MSVC
// D3D11 vtable-hook per-character pixel-shader chams, adapted for noir.wtf
// Requires Offsets::NativeChams::* to be filled per build (re-derive via IDA/Ghidra).

namespace NativeChams
{
    // Call once after memory::attach_to_process succeeds.
    // Safe to call repeatedly — ignores if already installed.
    void Init();

    // Call every frame from your main render/update loop.
    // Handles: hook installation retry, D3D resource creation pumping, geometry updates.
    void Update();

    // Remove vtable patches and free all remote allocations.
    void Shutdown();

    // 8 shader modes from the HLSL — for UI combo box
    int         ShaderNameCount();
    const char* ShaderName(int idx);

    // Debug / status
    int TargetCount();   // geometry targets sent this frame
    int NodeCount();     // cluster nodes walked this frame
}
