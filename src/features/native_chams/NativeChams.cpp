// lang: C++17, file: NativeChams.cpp, target: Windows 11, MSVC
// D3D11 vtable-hook chams — adapted from original NativeChams for noir.wtf
// Place at: features/native_chams/NativeChams.cpp
//
// Hooks IDXGISwapChain::Present (slot 8) + ID3D11DeviceContext::DrawIndexed (slot 28)
// inside the Roblox process via code-cave vtable clones. No DLL injection.
//
// ALL offsets in Offsets::NativeChams are 0x0 stubs.
// RE them from version-f0ea5da9412f4e35 before this will render anything.

#define NOMINMAX
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "features/native_chams/NativeChams.h"
#include "settings.h"
#include "cache/cache.h"
#include "Offsets/Offsets.hpp"
#include "memory/memory.h"

#include <Windows.h>
#include <Psapi.h>
#include <d3d11.h>
#include <d3dcompiler.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "Psapi.lib")

#ifndef CFG_CALL_TARGET_VALID
#define CFG_CALL_TARGET_VALID 0x00000001
#endif

namespace nc_off = Offsets::NativeChams;

namespace NativeChams {
namespace {

// ── D3D vtable slots ──────────────────────────────────────────────────────────
constexpr int k_slot_create_ps    = 15;
constexpr int k_slot_create_buf   = 3;
constexpr int k_slot_create_dss   = 21;
constexpr int k_slot_create_blend = 20;
constexpr int k_slot_psset        = 9;
constexpr int k_slot_psget        = 74;
constexpr int k_slot_pscb         = 16;
constexpr int k_slot_dssset       = 36;
constexpr int k_slot_dssget       = 92;
constexpr int k_slot_blendset     = 35;
constexpr int k_slot_blendget     = 91;
constexpr int k_slot_update       = 48;
constexpr int k_slot_present      = 8;
constexpr int k_slot_dc_draw      = 28;
constexpr int k_vt_cap            = 510;

constexpr std::uint32_t k_cmd_ps    = 2;
constexpr std::uint32_t k_cmd_buf   = 4;
constexpr std::uint32_t k_cmd_blend = 5;
constexpr std::uint32_t k_cmd_dss   = 7;

constexpr int k_max_targets = 512;
constexpr int k_max_ents    = 256;
constexpr int k_ent_budget  = 2048;

// ── HLSL — 9 modes ───────────────────────────────────────────────────────────
constexpr char k_hlsl[] = R"HLSL(
cbuffer Cham : register(b13)
{
    float4 color;
    float4 glow;
    float time;
    int mode;
    float depth_scale;
    float depth_bias;
};

struct Out
{
    float4 c : SV_TARGET;
    float z : SV_DEPTH;
};

float3 screen_normal(float4 pos)
{
    float2 g = float2(ddx(pos.w), ddy(pos.w)) / max(abs(pos.w), 1e-6) * 480.0;
    return normalize(float3(g, 1.0));
}

float hash21(float2 p)
{
    p = frac(p * float2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return frac(p.x * p.y);
}

float vnoise(float2 p)
{
    float2 i = floor(p);
    float2 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + float2(1.0, 0.0));
    float c = hash21(i + float2(0.0, 1.0));
    float d = hash21(i + float2(1.0, 1.0));
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

float fbm2(float2 p)
{
    float a = 0.0;
    float w = 0.5;
    [unroll] for (int k = 0; k < 4; ++k)
    {
        a += w * vnoise(p);
        p = p * 2.02 + 7.3;
        w *= 0.5;
    }
    return a;
}

float3 hue_rot(float3 c, float h)
{
    float3 k = float3(0.57735, 0.57735, 0.57735);
    return c * cos(h) + cross(k, c) * sin(h) + k * dot(k, c) * (1.0 - cos(h));
}

float3 lit(float3 fill, float3 N, float amb, float kd)
{
    return fill * (amb + saturate(dot(N, normalize(float3(0.45, -0.70, 0.55)))) * kd);
}

float3 spec(float3 fill, float3 N, float amb, float kd, float p)
{
    float3 L = normalize(float3(0.50, -0.80, 0.35));
    float3 H = normalize(L + float3(0.0, 0.0, 1.0));
    return fill * (amb + saturate(dot(N, L)) * kd) + pow(saturate(dot(N, H)), p);
}

void add_glow(inout float3 c, inout float a, float mask)
{
    float w = saturate(mask) * glow.a;
    float t = w / (1.0 + w);
    c = lerp(c, glow.rgb, t);
    c += glow.rgb * t * t * 0.75;
    a = saturate(a + t * (1.0 - a) * 0.9);
}

Out ps_main(float4 pos : SV_POSITION)
{
    float3 fill = color.rgb;
    float a = color.a;
    float3 N = screen_normal(pos);
    float rim  = saturate(1.0 - saturate(N.z));
    float rp   = pow(abs(rim), 2.4);
    float edge = saturate(length(fwidth(N)) * 2.2);
    float3 N5  = normalize(round(N * 5.0) / 5.0);
    float fe5  = saturate(length(fwidth(N5)) * 3.2);
    float2 uv  = pos.xy;
    float3 c   = fill;
    float gmask = rp * 0.55 + edge * 0.75;

    switch (mode)
    {
    case 0: // Flat
        gmask = rp * 0.55 + edge * 0.8;
        break;
    case 1: // Lit
        c = lit(fill, N, 0.32, 0.68);
        gmask = pow(abs(rim), 2.0) * 0.7 + edge * 0.55;
        break;
    case 2: // Clay
        c = fill * (0.38 + saturate(N.y) * 0.35);
        gmask = edge * 0.7;
        break;
    case 3: // Glass
        c = fill * (0.18 + pow(abs(rim), 1.2) * 0.55);
        a *= saturate(0.10 + pow(abs(rim), 1.2) * 0.9);
        gmask = pow(abs(rim), 1.2) * 0.85 + edge * 0.55;
        break;
    case 4: // Crystal
        c = spec(fill, N, 0.16, 0.45, 64.0);
        a *= saturate(0.18 + rim * 0.7);
        gmask = pow(abs(rim), 1.5) * 0.9 + edge * 0.6;
        break;
    case 5: // Ice
        c = fill * (0.22 + saturate(N.y * 0.4 + 0.2));
        a *= saturate(0.30 + rim * 0.55);
        gmask = pow(abs(rim), 1.35) * 0.8 + fe5 * 0.75;
        break;
    case 6: // Prism
        c = hue_rot(fill, rim * 4.0 + edge * 2.0);
        a *= saturate(0.20 + rim * 0.65);
        gmask = pow(abs(rim), 1.4) * 0.8;
        break;
    case 7: // Heat
    {
        float n = fbm2(uv * 0.010 + float2(0.0, -time * 0.40));
        n = fbm2(uv * 0.016 + n * 1.4 + time * 0.12);
        float flame = smoothstep(0.30, 0.75, n);
        c = fill * (0.14 + flame * 0.22);
        gmask = flame * 0.9 + rp * 0.35;
    }
        break;
    default: // Core (8)
        c = fill * (0.12 + pow(abs(rim), 0.8) * 0.2);
        gmask = pow(abs(rim), 0.9) * 0.95 + edge * 0.4;
        break;
    }

    add_glow(c, a, gmask);
    Out o;
    o.c = float4(saturate(c), saturate(a));
    o.z = saturate(pos.z * depth_scale + depth_bias);
    return o;
}
)HLSL";

// ── structs ───────────────────────────────────────────────────────────────────
#pragma pack(push, 8)
struct FrameCB {
    float vp[16];
    float cam[3];
    float time;
    int   mode;
    float pad[3];
};
static_assert(sizeof(FrameCB) == 96);

struct RemoteState {
    std::uint32_t enabled;        // 0x00
    std::uint32_t cmd;            // 0x04
    std::uint32_t ready;          // 0x08
    std::uint32_t ngeom;          // 0x0C
    std::uint64_t device;         // 0x10
    std::uint64_t ctx;            // 0x18
    std::uint64_t orig_present;   // 0x20
    std::uint64_t orig_draw;      // 0x28
    std::uint64_t vs;             // 0x30
    std::uint64_t ps;             // 0x38
    std::uint64_t il;             // 0x40
    std::uint64_t cb;             // 0x48
    std::uint64_t cb1;            // 0x50
    std::uint64_t blend;          // 0x58
    std::uint64_t raster;         // 0x60
    std::uint64_t dss;            // 0x68
    std::uint64_t last_rtv;       // 0x70
    std::uint64_t last_dsv;       // 0x78
    std::uint64_t bytecode;       // 0x80
    std::uint64_t bytecode_len;   // 0x88
    std::uint64_t out_res;        // 0x90
    std::uint64_t init_sys;       // 0x98
    std::uint64_t geoms;          // 0xA0
    std::uint32_t entered;        // 0xA8
    std::uint32_t draws;          // 0xAC
    std::uint32_t creates;        // 0xB0
    std::uint32_t busy;           // 0xB4
    std::uint32_t stage;          // 0xB8
    std::uint32_t il_count;       // 0xBC
    FrameCB        frame;          // 0xC0  (96 bytes → ends at 0x120)
    std::uint64_t fn_create_vs;   // 0x120
    std::uint64_t fn_create_ps;   // 0x128
    std::uint64_t fn_create_il;   // 0x130
    std::uint64_t fn_create_buf;  // 0x138
    std::uint64_t fn_create_blend;// 0x140
    std::uint64_t fn_create_raster;// 0x148
    std::uint64_t fn_create_dss;  // 0x150
    std::uint64_t fn_vsset;       // 0x158
    std::uint64_t fn_psset;       // 0x160
    std::uint64_t fn_ilset;       // 0x168
    std::uint64_t fn_vbset;       // 0x170
    std::uint64_t fn_ibset;       // 0x178
    std::uint64_t fn_topo;        // 0x180
    std::uint64_t fn_omset;       // 0x188
    std::uint64_t fn_omget;       // 0x190
    std::uint64_t fn_blendset;    // 0x198
    std::uint64_t fn_dssset;      // 0x1A0
    std::uint64_t fn_rsset;       // 0x1A8
    std::uint64_t fn_vscb;        // 0x1B0
    std::uint64_t fn_pscb;        // 0x1B8
    std::uint64_t fn_update;      // 0x1C0
    std::uint64_t fn_drawidx;     // 0x1C8
    std::uint64_t dc;             // 0x1D0
    std::uint64_t fn_psget;       // 0x1D8
    std::uint64_t fn_dssget;      // 0x1E0
    std::uint64_t fn_blendget;    // 0x1E8
};
#pragma pack(pop)

static_assert(offsetof(RemoteState, cmd)           == 0x04);
static_assert(offsetof(RemoteState, device)         == 0x10);
static_assert(offsetof(RemoteState, orig_present)   == 0x20);
static_assert(offsetof(RemoteState, orig_draw)      == 0x28);
static_assert(offsetof(RemoteState, vs)             == 0x30);
static_assert(offsetof(RemoteState, last_rtv)       == 0x70);
static_assert(offsetof(RemoteState, bytecode)       == 0x80);
static_assert(offsetof(RemoteState, geoms)          == 0xA0);
static_assert(offsetof(RemoteState, entered)        == 0xA8);
static_assert(offsetof(RemoteState, busy)           == 0xB4);
static_assert(offsetof(RemoteState, frame)          == 0xC0);
static_assert(offsetof(RemoteState, fn_create_vs)   == 0x120);
static_assert(offsetof(RemoteState, fn_omget)       == 0x190);
static_assert(offsetof(RemoteState, fn_vscb)        == 0x1B0);
static_assert(offsetof(RemoteState, fn_pscb)        == 0x1B8);
static_assert(offsetof(RemoteState, fn_update)      == 0x1C0);
static_assert(offsetof(RemoteState, fn_drawidx)     == 0x1C8);
static_assert(offsetof(RemoteState, dc)             == 0x1D0);
static_assert(offsetof(RemoteState, fn_psget)       == 0x1D8);
static_assert(offsetof(RemoteState, fn_dssget)      == 0x1E0);
static_assert(offsetof(RemoteState, fn_blendget)    == 0x1E8);
static_assert(sizeof(RemoteState)                   == 0x1F0);

struct Patch {
    std::uintptr_t at  = 0;
    std::uint64_t  old = 0;
};

struct Target {
    std::uint64_t geom;
    float color[4];
    float glow[4];
    float time;
    int   mode;
    float depth_scale;
    float depth_bias;
};
static_assert(sizeof(Target) == 56);

struct Hook {
    std::uintptr_t state         = 0;
    std::uintptr_t geoms         = 0;
    std::uintptr_t cave          = 0;
    std::size_t    cave_n        = 0;
    std::uintptr_t present_thunk = 0;
    std::uintptr_t create_stub   = 0;
    std::uintptr_t draw_thunk    = 0;
    std::uintptr_t device        = 0;
    std::uintptr_t ctx           = 0;
    std::uintptr_t dc            = 0;
    std::uintptr_t dc_vt         = 0;
    std::uintptr_t swap          = 0;
    std::uintptr_t swap_vt       = 0;
    std::uintptr_t vt_mem        = 0;
    std::uintptr_t orig_present  = 0;
    std::uintptr_t orig_draw     = 0;
    std::uintptr_t module        = 0;
    std::uintptr_t ps_dxbc       = 0;
    std::size_t    ps_len        = 0;
    Patch          patches[16]{};
    int  npatch    = 0;
    int  stage     = 0;
    int  ntarget   = 0;
    int  slot      = 0;
    int  nnode     = 0;
    int  nent      = 0;
    int  ndrop     = 0;
    int  nbind     = 0;
    int  nswvt     = 0;
    int  ndcvt     = 0;
    bool hooked    = false;
    bool depth_rev = false;
    bool cmd_wait  = false;
    bool logged    = false;
    bool occl_off  = false;
    std::uint8_t occl = 0;
};

Hook  g{};
auto  g_fail = std::chrono::steady_clock::time_point{};
int   g_nunk = 0, g_nfc = 0, g_npick = 0;
std::uint64_t g_unk_vt = 0;

// ── noir.wtf memory wrappers ─────────────────────────────────────────────────
static HANDLE nc_handle() { return memory->get_process_handle(); }

template<typename T>
static T nc_read(std::uintptr_t addr) { return memory->read<T>((std::uint64_t)addr); }

template<typename T>
static void nc_write(std::uintptr_t addr, T val) { memory->write<T>((std::uint64_t)addr, val); }

static std::size_t nc_read_raw(std::uintptr_t addr, void* buf, std::size_t n) {
    SIZE_T out = 0;
    ReadProcessMemory(nc_handle(), (LPCVOID)addr, buf, n, &out);
    return (std::size_t)out;
}

static std::size_t nc_write_raw(std::uintptr_t addr, const void* buf, std::size_t n) {
    SIZE_T out = 0;
    WriteProcessMemory(nc_handle(), (LPVOID)addr, buf, n, &out);
    return (std::size_t)out;
}

static std::uintptr_t nc_alloc(std::size_t n, DWORD prot) {
    return (std::uintptr_t)VirtualAllocEx(nc_handle(), nullptr, n,
        MEM_COMMIT | MEM_RESERVE, prot);
}

static void nc_free(std::uintptr_t addr) {
    if (addr) VirtualFreeEx(nc_handle(), (LPVOID)addr, 0, MEM_RELEASE);
}

static bool nc_protect(std::uintptr_t addr, std::size_t n, DWORD newprot, DWORD* old) {
    DWORD tmp = 0;
    return VirtualProtectEx(nc_handle(), (LPVOID)addr, n, newprot,
        old ? old : &tmp) != 0;
}

static bool nc_valid(std::uint64_t addr) {
    return addr >= 0x10000ull && addr < 0x00007FFFFFFFFFFFull;
}

static std::uintptr_t nc_dll_base(const wchar_t* name) {
    HMODULE h = GetModuleHandleW(name);
    return h ? (std::uintptr_t)h : 0;
}

// ── helpers ───────────────────────────────────────────────────────────────────
static bool addr_ok(std::uintptr_t a) { return nc_valid((std::uint64_t)a); }

static void append_u64(std::vector<std::uint8_t>& c, std::uint64_t v) {
    const auto* b = (const std::uint8_t*)&v;
    c.insert(c.end(), b, b + 8);
}

static void append_call_rax(std::vector<std::uint8_t>& c) {
    c.insert(c.end(), { 0xFF, 0xD0 });
}

static std::size_t append_jcc32(std::vector<std::uint8_t>& c, std::uint8_t cc) {
    c.push_back(0x0F);
    c.push_back((std::uint8_t)(0x80 | cc));
    c.insert(c.end(), 4, 0);
    return c.size() - 4;
}

static void patch_rel32(std::vector<std::uint8_t>& c, std::size_t at, std::size_t dest) {
    const std::int32_t rel = (std::int32_t)((std::ptrdiff_t)dest - (std::ptrdiff_t)(at + 4));
    std::memcpy(c.data() + at, &rel, 4);
}

static bool mark_cfg(std::uintptr_t t) {
    static FARPROC proc = nullptr;
    if (!proc) {
        const char* mods[] = {
            "kernelbase.dll", "kernel32.dll",
            "api-ms-win-core-memory-l1-1-3.dll"
        };
        for (auto* m : mods) {
            HMODULE h = GetModuleHandleA(m);
            if (!h) h = LoadLibraryA(m);
            if (!h) continue;
            proc = GetProcAddress(h, "SetProcessValidCallTargets");
            if (proc) break;
        }
    }
    if (!proc || !nc_handle()) return false;
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    const std::size_t page = si.dwPageSize ? (std::size_t)si.dwPageSize : 0x1000u;
    struct Info { ULONG_PTR Offset; ULONG Flags; } info{};
    info.Offset = t & (page - 1);
    info.Flags  = CFG_CALL_TARGET_VALID;
    using Fn = BOOL(WINAPI*)(HANDLE, PVOID, SIZE_T, ULONG, void*);
    return ((Fn)proc)(nc_handle(),
        (void*)(t & ~((std::uintptr_t)page - 1)),
        page, 1, &info) != 0;
}

static bool exec_prot(DWORD p) {
    const DWORD b = p & 0xFF;
    return b == PAGE_EXECUTE || b == PAGE_EXECUTE_READ ||
           b == PAGE_EXECUTE_READWRITE || b == PAGE_EXECUTE_WRITECOPY;
}

static bool write_exec(std::uintptr_t at, const void* data, std::size_t n) {
    if (!addr_ok(at) || !data || !n) return false;
    DWORD old = 0;
    const bool changed = nc_protect(at, n, PAGE_EXECUTE_READWRITE, &old);
    const bool ok = nc_write_raw(at, data, n) == n;
    if (changed) nc_protect(at, n, old, nullptr);
    return ok;
}

static std::uintptr_t find_dll_cave(std::size_t need, std::uintptr_t ignore) {
    static const wchar_t* pref[] = {
        L"winsta.dll", L"win32u.dll", L"uxtheme.dll", L"dwmapi.dll",
        L"msctf.dll", L"TextInputFramework.dll", L"CoreMessaging.dll",
        L"user32.dll", L"imm32.dll", L"gdi32.dll", L"ole32.dll", L"combase.dll",
    };
    for (auto* name : pref) {
        const std::uintptr_t mb = nc_dll_base(name);
        if (!mb) continue;
        IMAGE_DOS_HEADER dos{};
        if (nc_read_raw(mb, &dos, sizeof(dos)) != sizeof(dos) ||
            dos.e_magic != IMAGE_DOS_SIGNATURE) continue;
        IMAGE_NT_HEADERS64 nt{};
        if (nc_read_raw(mb + (std::uintptr_t)dos.e_lfanew, &nt, sizeof(nt)) != sizeof(nt) ||
            nt.Signature != IMAGE_NT_SIGNATURE) continue;
        const std::size_t ms = nt.OptionalHeader.SizeOfImage;
        if (ms < 0x2000) continue;
        std::uintptr_t addr = mb + 0x1000;
        const std::uintptr_t to = mb + ms;
        MEMORY_BASIC_INFORMATION mbi{};
        while (addr < to &&
               VirtualQueryEx(nc_handle(), (void*)addr, &mbi, sizeof(mbi))) {
            const auto rb   = (std::uintptr_t)mbi.BaseAddress;
            const auto rs   = (std::size_t)mbi.RegionSize;
            const std::uintptr_t next = rb + rs;
            if (next <= addr) break;
            const bool usable = mbi.State == MEM_COMMIT &&
                !(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) &&
                exec_prot(mbi.Protect);
            if (usable && rs >= need) {
                std::vector<std::uint8_t> buf(rs);
                if (nc_read_raw(rb, buf.data(), rs) == rs) {
                    std::size_t run = 0;
                    for (std::size_t i = 0; i < rs; ++i) {
                        if (buf[i] == 0x00 || buf[i] == 0xCC) ++run;
                        else run = 0;
                        if (run >= need) {
                            const std::uintptr_t start   = rb + i + 1 - run;
                            const std::uintptr_t aligned = (start + 0x0F) & ~std::uintptr_t(0x0F);
                            if (ignore && aligned == ignore) continue;
                            if (aligned + need > rb + rs) continue;
                            auto hit = [&](std::uintptr_t p, std::size_t n2) {
                                return p && aligned < p + n2 && p < aligned + need;
                            };
                            if (hit(g.cave, g.cave_n)) continue;
                            return aligned;
                        }
                    }
                }
            }
            addr = next;
        }
    }
    return 0;
}

// ── d3d helpers ───────────────────────────────────────────────────────────────
static std::uintptr_t module_base() {
    return (std::uintptr_t)memory->get_module_address();
}

static std::uintptr_t visual_engine() {
    const std::uintptr_t base = module_base();
    if (!base) return 0;
    const std::uint64_t ve = nc_read<std::uint64_t>(base + Offsets::VisualEngine::Pointer);
    return nc_valid(ve) ? (std::uintptr_t)ve : 0;
}

static bool want_reverse() {
    const std::uintptr_t ve = visual_engine();
    if (!ve) return g.depth_rev;
    float m[16]{};
    if (nc_read_raw(ve + Offsets::VisualEngine::ViewMatrix, m, sizeof(m)) != sizeof(m))
        return g.depth_rev;
    const float zl = std::sqrt(m[8]*m[8] + m[9]*m[9] + m[10]*m[10]);
    const float wl = std::sqrt(m[12]*m[12] + m[13]*m[13] + m[14]*m[14]);
    if (wl < 1e-4f) return g.depth_rev;
    return zl < wl * 0.5f;
}

static bool find_d3d() {
    if (g.device && nc_valid(g.device) && g.ctx && nc_valid(g.ctx) &&
        g.swap && nc_valid(g.swap)) return true;
    const std::uintptr_t base = module_base();
    const std::uintptr_t ve   = visual_engine();
    if (!base || !ve) return false;
    const std::uintptr_t rv = (std::uintptr_t)nc_read<std::uint64_t>(
        ve + Offsets::VisualEngine::RenderView);
    if (!nc_valid(rv)) return false;
    const std::uintptr_t wrap = (std::uintptr_t)nc_read<std::uint64_t>(
        rv + Offsets::RenderView::DeviceD3D11);
    if (!nc_valid(wrap)) return false;
    if (nc_read<std::uint64_t>(wrap) != base + nc_off::DeviceD3D11Gfx_VTableRva) return false;
    const std::uintptr_t dev  = (std::uintptr_t)nc_read<std::uint64_t>(wrap + nc_off::DeviceD3D11Gfx_DevicePtr);
    const std::uintptr_t ctx  = (std::uintptr_t)nc_read<std::uint64_t>(wrap + nc_off::DeviceD3D11Gfx_ContextPtr);
    const std::uintptr_t swap = (std::uintptr_t)nc_read<std::uint64_t>(wrap + nc_off::DeviceD3D11Gfx_SwapChainPtr);
    const std::uintptr_t dc   = (std::uintptr_t)nc_read<std::uint64_t>(wrap + nc_off::DeviceD3D11Gfx_ContextObj);
    if (!addr_ok(dev) || !addr_ok(ctx) || !addr_ok(swap) || !addr_ok(dc)) return false;
    if (nc_read<std::uint64_t>(dc + 0x18) != ctx) return false;
    g.device = dev;
    g.ctx    = ctx;
    g.swap   = swap;
    g.dc     = dc;
    return true;
}

static std::uintptr_t vt_fn(std::uintptr_t obj, int slot) {
    const std::uintptr_t vt = (std::uintptr_t)nc_read<std::uint64_t>(obj);
    if (!addr_ok(vt)) return 0;
    const std::uintptr_t fn = (std::uintptr_t)nc_read<std::uint64_t>(
        vt + (std::size_t)slot * 8);
    return addr_ok(fn) ? fn : 0;
}

// ── compile HLSL ─────────────────────────────────────────────────────────────
static bool compile_shader(std::vector<std::uint8_t>& out) {
    ID3DBlob* blob = nullptr;
    ID3DBlob* err  = nullptr;
    const HRESULT hr = D3DCompile(
        k_hlsl, sizeof(k_hlsl) - 1, nullptr, nullptr, nullptr,
        "ps_main", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, &err);
    if (FAILED(hr) || !blob) { if (err) err->Release(); return false; }
    if (err) err->Release();
    const auto* p = (const std::uint8_t*)blob->GetBufferPointer();
    out.assign(p, p + blob->GetBufferSize());
    blob->Release();
    return !out.empty();
}

// ── thunk builders ────────────────────────────────────────────────────────────
static std::vector<std::uint8_t> make_present_thunk(
    std::uintptr_t state, std::uintptr_t create)
{
    std::vector<std::uint8_t> c;
    c.insert(c.end(), { 0x51, 0x52, 0x41, 0x50, 0x41, 0x51 });
    c.insert(c.end(), { 0x48, 0x83, 0xEC, 0x28 });
    c.insert(c.end(), { 0x48, 0xB8 });
    append_u64(c, state);
    c.insert(c.end(), { 0xFF, 0x80, 0xA8, 0x00, 0x00, 0x00 });
    c.insert(c.end(), { 0x83, 0xB8, 0xB4, 0x00, 0x00, 0x00, 0x00 });
    const std::size_t j_busy = append_jcc32(c, 0x05);
    c.insert(c.end(), { 0xC7, 0x80, 0xB4, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00 });
    c.insert(c.end(), { 0x83, 0x78, 0x04, 0x00 });
    const std::size_t j_nocmd = append_jcc32(c, 0x04);
    c.insert(c.end(), { 0x48, 0xB8 });
    append_u64(c, create);
    append_call_rax(c);
    const std::size_t nocmd = c.size();
    c.insert(c.end(), { 0x48, 0xB8 });
    append_u64(c, state);
    c.insert(c.end(), { 0xC7, 0x80, 0xB4, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 });
    const std::size_t out = c.size();
    c.insert(c.end(), { 0x48, 0x83, 0xC4, 0x28 });
    c.insert(c.end(), { 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59 });
    c.insert(c.end(), { 0x49, 0xBA });
    append_u64(c, state);
    c.insert(c.end(), { 0x4D, 0x8B, 0x5A, 0x20 });
    c.insert(c.end(), { 0x41, 0xFF, 0xE3 });
    patch_rel32(c, j_busy,  out);
    patch_rel32(c, j_nocmd, nocmd);
    return c;
}

static std::vector<std::uint8_t> make_create_stub(std::uintptr_t state)
{
    std::vector<std::uint8_t> c;
    c.insert(c.end(), { 0x48, 0x83, 0xEC, 0x48 });
    c.insert(c.end(), { 0x48, 0xB8 });
    append_u64(c, state);
    c.insert(c.end(), { 0x8B, 0x48, 0x04 });
    c.insert(c.end(), { 0x85, 0xC9 });
    const std::size_t j_none = append_jcc32(c, 0x04);
    c.insert(c.end(), { 0x48, 0xC7, 0x80, 0x90, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 });
    c.insert(c.end(), { 0x83, 0xF9, 0x01 });
    const std::size_t j_nvs = append_jcc32(c, 0x05);
    c.insert(c.end(), { 0x48, 0x8B, 0x48, 0x10 });
    c.insert(c.end(), { 0x48, 0x8B, 0x90, 0x80, 0x00, 0x00, 0x00 });
    c.insert(c.end(), { 0x4C, 0x8B, 0x80, 0x88, 0x00, 0x00, 0x00 });
    c.insert(c.end(), { 0x4D, 0x31, 0xC9 });
    c.insert(c.end(), { 0x4C, 0x8D, 0x90, 0x90, 0x00, 0x00, 0x00 });
    c.insert(c.end(), { 0x4C, 0x89, 0x54, 0x24, 0x20 });
    c.insert(c.end(), { 0xFF, 0x90, 0x20, 0x01, 0x00, 0x00 });
    c.insert(c.end(), { 0xE9, 0, 0, 0, 0 });
    const std::size_t j_fin0 = c.size() - 4;
    const std::size_t nvs = c.size();
    c.insert(c.end(), { 0x48, 0xB8 });
    append_u64(c, state);
    c.insert(c.end(), { 0x83, 0xF9, 0x02 });
    const std::size_t j_nps = append_jcc32(c, 0x05);
    c.insert(c.end(), { 0x48, 0x8B, 0x48, 0x10 });
    c.insert(c.end(), { 0x48, 0x8B, 0x90, 0x80, 0x00, 0x00, 0x00 });
    c.insert(c.end(), { 0x4C, 0x8B, 0x80, 0x88, 0x00, 0x00, 0x00 });
    c.insert(c.end(), { 0x4D, 0x31, 0xC9 });
    c.insert(c.end(), { 0x4C, 0x8D, 0x90, 0x90, 0x00, 0x00, 0x00 });
    c.insert(c.end(), { 0x4C, 0x89, 0x54, 0x24, 0x20 });
    c.insert(c.end(), { 0xFF, 0x90, 0x28, 0x01, 0x00, 0x00 });
    c.insert(c.end(), { 0xE9, 0, 0, 0, 0 });
    const std::size_t j_fin1 = c.size() - 4;
    const std::size_t nps = c.size();
    c.insert(c.end(), { 0x48, 0xB8 });
    append_u64(c, state);
    c.insert(c.end(), { 0x83, 0xF9, 0x03 });
    const std::size_t j_nil = append_jcc32(c, 0x05);
    c.insert(c.end(), { 0x48, 0x8B, 0x48, 0x10 });
    c.insert(c.end(), { 0x48, 0x8D, 0x90, 0x10, 0x03, 0x00, 0x00 });
    c.insert(c.end(), { 0x44, 0x8B, 0x80, 0xBC, 0x00, 0x00, 0x00 });
    c.insert(c.end(), { 0x4C, 0x8B, 0x88, 0x80, 0x00, 0x00, 0x00 });
    c.insert(c.end(), { 0x48, 0x8B, 0x80, 0x88, 0x00, 0x00, 0x00 });
    c.insert(c.end(), { 0x48, 0x89, 0x44, 0x24, 0x20 });
    c.insert(c.end(), { 0x48, 0xB8 });
    append_u64(c, state);
    c.insert(c.end(), { 0x4C, 0x8D, 0x90, 0x90, 0x00, 0x00, 0x00 });
    c.insert(c.end(), { 0x4C, 0x89, 0x54, 0x24, 0x28 });
    c.insert(c.end(), { 0xFF, 0x90, 0x30, 0x01, 0x00, 0x00 });
    c.insert(c.end(), { 0xE9, 0, 0, 0, 0 });
    const std::size_t j_fin2 = c.size() - 4;
    const std::size_t nil_ = c.size();
    c.insert(c.end(), { 0x48, 0xB8 });
    append_u64(c, state);
    c.insert(c.end(), { 0x83, 0xF9, 0x04 });
    const std::size_t j_nbuf = append_jcc32(c, 0x05);
    c.insert(c.end(), { 0x48, 0x8B, 0x48, 0x10 });
    c.insert(c.end(), { 0x48, 0x8D, 0x90, 0x00, 0x02, 0x00, 0x00 });
    c.insert(c.end(), { 0x4C, 0x8B, 0x80, 0x98, 0x00, 0x00, 0x00 });
    c.insert(c.end(), { 0x4D, 0x85, 0xC0 });
    c.insert(c.end(), { 0x74, 0x24 });
    c.insert(c.end(), { 0x4C, 0x89, 0x80, 0xD8, 0x03, 0x00, 0x00 });
    c.insert(c.end(), { 0x48, 0xC7, 0x80, 0xE0, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 });
    c.insert(c.end(), { 0x48, 0xC7, 0x80, 0xE8, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 });
    c.insert(c.end(), { 0x4C, 0x8D, 0x80, 0xD8, 0x03, 0x00, 0x00 });
    c.insert(c.end(), { 0x4C, 0x8D, 0x88, 0x90, 0x00, 0x00, 0x00 });
    c.insert(c.end(), { 0xFF, 0x90, 0x38, 0x01, 0x00, 0x00 });
    c.insert(c.end(), { 0xE9, 0, 0, 0, 0 });
    const std::size_t j_fin3 = c.size() - 4;
    const std::size_t nbuf = c.size();
    c.insert(c.end(), { 0x48, 0xB8 });
    append_u64(c, state);
    c.insert(c.end(), { 0x83, 0xF9, 0x05 });
    const std::size_t j_nblend = append_jcc32(c, 0x05);
    c.insert(c.end(), { 0x48, 0x8B, 0x48, 0x10 });
    c.insert(c.end(), { 0x48, 0x8D, 0x90, 0x00, 0x02, 0x00, 0x00 });
    c.insert(c.end(), { 0x4C, 0x8D, 0x80, 0x90, 0x00, 0x00, 0x00 });
    c.insert(c.end(), { 0xFF, 0x90, 0x40, 0x01, 0x00, 0x00 });
    c.insert(c.end(), { 0xE9, 0, 0, 0, 0 });
    const std::size_t j_fin4 = c.size() - 4;
    const std::size_t nblend = c.size();
    c.insert(c.end(), { 0x48, 0xB8 });
    append_u64(c, state);
    c.insert(c.end(), { 0x83, 0xF9, 0x06 });
    const std::size_t j_nrast = append_jcc32(c, 0x05);
    c.insert(c.end(), { 0x48, 0x8B, 0x48, 0x10 });
    c.insert(c.end(), { 0x48, 0x8D, 0x90, 0x00, 0x02, 0x00, 0x00 });
    c.insert(c.end(), { 0x4C, 0x8D, 0x80, 0x90, 0x00, 0x00, 0x00 });
    c.insert(c.end(), { 0xFF, 0x90, 0x48, 0x01, 0x00, 0x00 });
    c.insert(c.end(), { 0xE9, 0, 0, 0, 0 });
    const std::size_t j_fin5 = c.size() - 4;
    const std::size_t nrast = c.size();
    c.insert(c.end(), { 0x48, 0xB8 });
    append_u64(c, state);
    c.insert(c.end(), { 0x83, 0xF9, 0x07 });
    const std::size_t j_ndss = append_jcc32(c, 0x05);
    c.insert(c.end(), { 0x48, 0x8B, 0x48, 0x10 });
    c.insert(c.end(), { 0x48, 0x8D, 0x90, 0x00, 0x02, 0x00, 0x00 });
    c.insert(c.end(), { 0x4C, 0x8D, 0x80, 0x90, 0x00, 0x00, 0x00 });
    c.insert(c.end(), { 0xFF, 0x90, 0x50, 0x01, 0x00, 0x00 });
    const std::size_t fin = c.size();
    c.insert(c.end(), { 0x48, 0xB8 });
    append_u64(c, state);
    c.insert(c.end(), { 0xC7, 0x40, 0x04, 0x00, 0x00, 0x00, 0x00 });
    c.insert(c.end(), { 0xFF, 0x80, 0xB0, 0x00, 0x00, 0x00 });
    const std::size_t none = c.size();
    c.insert(c.end(), { 0x48, 0x83, 0xC4, 0x48 });
    c.push_back(0xC3);
    patch_rel32(c, j_none,   none);
    patch_rel32(c, j_nvs,    nvs);
    patch_rel32(c, j_nps,    nps);
    patch_rel32(c, j_nil,    nil_);
    patch_rel32(c, j_nbuf,   nbuf);
    patch_rel32(c, j_nblend, nblend);
    patch_rel32(c, j_nrast,  nrast);
    patch_rel32(c, j_ndss,   fin);
    patch_rel32(c, j_fin0,   fin);
    patch_rel32(c, j_fin1,   fin);
    patch_rel32(c, j_fin2,   fin);
    patch_rel32(c, j_fin3,   fin);
    patch_rel32(c, j_fin4,   fin);
    patch_rel32(c, j_fin5,   fin);
    return c;
}

static std::vector<std::uint8_t> make_draw_thunk(std::uintptr_t state)
{
    std::vector<std::uint8_t> c;
    auto bytes  = [&](std::initializer_list<std::uint8_t> v) { c.insert(c.end(), v); };
    auto disp32 = [&](std::uint32_t v) {
        const auto* b = (const std::uint8_t*)&v;
        c.insert(c.end(), b, b + 4);
    };
    auto ld_state = [&](std::uint8_t modrm, std::uint32_t off) {
        bytes({ 0x49, 0x8B, modrm }); disp32(off);
    };
    auto ld_rax = [&](std::uint32_t off) { ld_state(0x86, off); };
    auto ctx_reg = [&] { bytes({ 0x49, 0x8B, 0x4E, 0x18 }); };
    auto call_state_fn = [&](std::uint32_t fn) { ld_rax(fn); append_call_rax(c); };
    auto jmp32 = [&] {
        c.push_back(0xE9);
        c.insert(c.end(), 4, 0);
        return c.size() - 4;
    };

    bytes({ 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56 });
    bytes({ 0x48, 0x81, 0xEC, 0x98, 0x00, 0x00, 0x00 });
    bytes({ 0x48, 0x89, 0xCE });
    bytes({ 0x48, 0x89, 0xD3 });
    bytes({ 0x4D, 0x89, 0xC4 });
    bytes({ 0x4D, 0x89, 0xCD });
    bytes({ 0x49, 0xBE });
    append_u64(c, state);
    bytes({ 0x48, 0xC7, 0x44, 0x24, 0x40, 0x00, 0x00, 0x00, 0x00 });
    bytes({ 0x48, 0xC7, 0x44, 0x24, 0x48, 0x00, 0x00, 0x00, 0x00 });
    bytes({ 0xC7, 0x44, 0x24, 0x50, 0x00, 0x00, 0x00, 0x00 });
    bytes({ 0x48, 0xC7, 0x44, 0x24, 0x58, 0x00, 0x00, 0x00, 0x00 });
    bytes({ 0x48, 0xC7, 0x44, 0x24, 0x60, 0x00, 0x00, 0x00, 0x00 });

    std::vector<std::size_t> to_call;
    bytes({ 0x49, 0x83, 0x7E, 0x70, 0x00 });
    to_call.push_back(append_jcc32(c, 0x05));
    bytes({ 0x41, 0x83, 0x3E, 0x00 });
    to_call.push_back(append_jcc32(c, 0x04));
    bytes({ 0x41, 0x83, 0x7E, 0x08, 0x00 });
    to_call.push_back(append_jcc32(c, 0x04));
    bytes({ 0x49, 0x83, 0x7E, 0x38, 0x00 });
    to_call.push_back(append_jcc32(c, 0x04));
    bytes({ 0x41, 0x8B, 0x4E, 0x0C });
    bytes({ 0x85, 0xC9 });
    to_call.push_back(append_jcc32(c, 0x04));
    bytes({ 0x49, 0x8B, 0x96 }); disp32((std::uint32_t)offsetof(RemoteState, geoms));
    bytes({ 0x48, 0x85, 0xD2 });
    to_call.push_back(append_jcc32(c, 0x04));
    bytes({ 0x31, 0xC0 });
    const std::size_t scan = c.size();
    bytes({ 0x48, 0x39, 0x1A });
    const std::size_t j_found = append_jcc32(c, 0x04);
    bytes({ 0x48, 0x83, 0xC2, 0x38 });
    bytes({ 0xFF, 0xC0 });
    bytes({ 0x39, 0xC8 });
    patch_rel32(c, append_jcc32(c, 0x02), scan);
    to_call.push_back(jmp32());

    patch_rel32(c, j_found, c.size());
    bytes({ 0x49, 0xC7, 0x46, 0x70, 0x01, 0x00, 0x00, 0x00 });
    bytes({ 0x48, 0x89, 0x54, 0x24, 0x58 });

    ctx_reg();
    bytes({ 0x48, 0x8D, 0x54, 0x24, 0x40 });
    bytes({ 0x45, 0x31, 0xC0, 0x45, 0x31, 0xC9 });
    call_state_fn(offsetof(RemoteState, fn_psget));

    ctx_reg();
    bytes({ 0x48, 0x8D, 0x54, 0x24, 0x48 });
    bytes({ 0x4C, 0x8D, 0x44, 0x24, 0x50 });
    call_state_fn(offsetof(RemoteState, fn_dssget));

    ctx_reg();
    bytes({ 0x48, 0x8D, 0x54, 0x24, 0x60 });
    bytes({ 0x4C, 0x8D, 0x44, 0x24, 0x68 });
    bytes({ 0x4C, 0x8D, 0x4C, 0x24, 0x78 });
    call_state_fn(offsetof(RemoteState, fn_blendget));

    ctx_reg();
    bytes({ 0x49, 0x8B, 0x56, 0x48 });
    bytes({ 0x45, 0x31, 0xC0, 0x45, 0x31, 0xC9 });
    bytes({ 0x48, 0x8B, 0x44, 0x24, 0x58 });
    bytes({ 0x48, 0x83, 0xC0, 0x08 });
    bytes({ 0x48, 0x89, 0x44, 0x24, 0x20 });
    bytes({ 0x48, 0xC7, 0x44, 0x24, 0x28, 0x00, 0x00, 0x00, 0x00 });
    bytes({ 0x48, 0xC7, 0x44, 0x24, 0x30, 0x00, 0x00, 0x00, 0x00 });
    call_state_fn(offsetof(RemoteState, fn_update));

    ctx_reg();
    bytes({ 0x49, 0x8B, 0x56, 0x38 });
    bytes({ 0x45, 0x31, 0xC0, 0x45, 0x31, 0xC9 });
    call_state_fn(offsetof(RemoteState, fn_psset));

    ctx_reg();
    bytes({ 0xBA, 0x0D, 0x00, 0x00, 0x00 });
    bytes({ 0x41, 0xB8, 0x01, 0x00, 0x00, 0x00 });
    bytes({ 0x4D, 0x8D, 0x4E, 0x48 });
    call_state_fn(offsetof(RemoteState, fn_pscb));

    ctx_reg();
    bytes({ 0x49, 0x8B, 0x56, 0x68 });
    bytes({ 0x45, 0x31, 0xC0 });
    call_state_fn(offsetof(RemoteState, fn_dssset));

    for (std::uint8_t i = 0; i < 4; ++i) {
        bytes({ 0xC7, 0x84, 0x24 });
        disp32(0x80u + i * 4u);
        bytes({ 0x00, 0x00, 0x80, 0x3F });
    }
    ctx_reg();
    bytes({ 0x49, 0x8B, 0x56, 0x58 });
    bytes({ 0x4C, 0x8D, 0x84, 0x24, 0x80, 0x00, 0x00, 0x00 });
    bytes({ 0x41, 0xB9, 0xFF, 0xFF, 0xFF, 0xFF });
    call_state_fn(offsetof(RemoteState, fn_blendset));

    bytes({ 0x41, 0xFF, 0x86 }); disp32(offsetof(RemoteState, draws));

    const std::size_t call_site = c.size();
    for (auto at : to_call) patch_rel32(c, at, call_site);

    for (std::uint8_t i = 0; i < 4; ++i) {
        bytes({ 0x48, 0x8B, 0x84, 0x24 }); disp32(0xF0u + i * 8u);
        bytes({ 0x48, 0x89, 0x44, 0x24, (std::uint8_t)(0x20 + i * 8) });
    }
    bytes({ 0x48, 0x89, 0xF1 });
    bytes({ 0x48, 0x89, 0xDA });
    bytes({ 0x4D, 0x89, 0xE0 });
    bytes({ 0x4D, 0x89, 0xE9 });
    bytes({ 0x49, 0x8B, 0x46, 0x28 });
    append_call_rax(c);
    bytes({ 0x48, 0x89, 0xC7 });

    bytes({ 0x48, 0x83, 0x7C, 0x24, 0x58, 0x00 });
    const std::size_t j_out = append_jcc32(c, 0x04);

    ctx_reg();
    bytes({ 0x48, 0x8B, 0x54, 0x24, 0x40 });
    bytes({ 0x45, 0x31, 0xC0, 0x45, 0x31, 0xC9 });
    call_state_fn(offsetof(RemoteState, fn_psset));

    ctx_reg();
    bytes({ 0x48, 0x8B, 0x54, 0x24, 0x48 });
    bytes({ 0x44, 0x8B, 0x44, 0x24, 0x50 });
    call_state_fn(offsetof(RemoteState, fn_dssset));

    ctx_reg();
    bytes({ 0x48, 0x8B, 0x54, 0x24, 0x60 });
    bytes({ 0x4C, 0x8D, 0x44, 0x24, 0x68 });
    bytes({ 0x44, 0x8B, 0x4C, 0x24, 0x78 });
    call_state_fn(offsetof(RemoteState, fn_blendset));

    for (std::uint8_t off : { (std::uint8_t)0x40, (std::uint8_t)0x48, (std::uint8_t)0x60 }) {
        bytes({ 0x48, 0x8B, 0x4C, 0x24, off });
        bytes({ 0x48, 0x85, 0xC9 });
        bytes({ 0x74, 0x06 });
        bytes({ 0x48, 0x8B, 0x01 });
        bytes({ 0xFF, 0x50, 0x10 });
    }

    bytes({ 0x49, 0xC7, 0x46, 0x70, 0x00, 0x00, 0x00, 0x00 });
    patch_rel32(c, j_out, c.size());
    bytes({ 0x48, 0x89, 0xF8 });
    bytes({ 0x48, 0x81, 0xC4, 0x98, 0x00, 0x00, 0x00 });
    bytes({ 0x41, 0x5E, 0x41, 0x5D, 0x41, 0x5C, 0x5F, 0x5E, 0x5B });
    c.push_back(0xC3);
    return c;
}

// ── vtable patching ───────────────────────────────────────────────────────────
static bool add_patch(std::uintptr_t at, std::uintptr_t thunk, std::uintptr_t* orig) {
    if (!addr_ok(at) || !addr_ok(thunk) || g.npatch >= 16) return false;
    const std::uint64_t old = nc_read<std::uint64_t>(at);
    if (!old || old == thunk) return old == thunk;
    for (int i = 0; i < g.npatch; ++i)
        if (g.patches[i].at == at) return true;
    DWORD prot = 0;
    if (!nc_protect(at, 8, PAGE_READWRITE, &prot)) return false;
    const bool ok = nc_write_raw(at, &thunk, 8) == 8;
    nc_protect(at, 8, prot, nullptr);
    if (!ok) return false;
    g.patches[g.npatch].at  = at;
    g.patches[g.npatch].old = old;
    ++g.npatch;
    if (orig && !*orig) *orig = (std::uintptr_t)old;
    return true;
}

static void unpatch() {
    for (int i = 0; i < g.npatch; ++i) {
        if (!g.patches[i].at) continue;
        DWORD prot = 0;
        if (nc_protect(g.patches[i].at, 8, PAGE_READWRITE, &prot)) {
            nc_write_raw(g.patches[i].at, &g.patches[i].old, 8);
            nc_protect(g.patches[i].at, 8, prot, nullptr);
        }
        g.patches[i] = {};
    }
    g.npatch = 0;
}

static int vt_len(std::uintptr_t vt) {
    std::uint64_t v[k_vt_cap]{};
    if (nc_read_raw(vt, v, sizeof(v)) != sizeof(v)) return 0;
    int n = 0;
    for (; n < k_vt_cap; ++n) {
        const auto fn = (std::uintptr_t)v[n];
        if (!addr_ok(fn)) break;
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQueryEx(nc_handle(), (void*)fn, &mbi, sizeof(mbi)) ||
            mbi.State != MEM_COMMIT || !exec_prot(mbi.Protect)) break;
    }
    return n;
}

static int clone_vt(std::uintptr_t src_obj, std::uintptr_t dst,
                    int slot, std::uintptr_t thunk, std::uintptr_t* orig) {
    const std::uintptr_t src = (std::uintptr_t)nc_read<std::uint64_t>(src_obj);
    if (!addr_ok(src)) return 0;
    const int n = vt_len(src);
    if (n <= slot) return 0;
    const std::size_t bytes2 = (std::size_t)(n + 1) * 8;
    std::vector<std::uint64_t> v((std::size_t)n + 1);
    if (nc_read_raw(src - 8, v.data(), bytes2) != bytes2) return 0;
    *orig = (std::uintptr_t)v[(std::size_t)slot + 1];
    if (!addr_ok(*orig)) return 0;
    v[(std::size_t)slot + 1] = thunk;
    if (nc_write_raw(dst - 8, v.data(), bytes2) != bytes2) return 0;
    return n;
}

static bool patch_vtables() {
    if (!g.present_thunk || !g.draw_thunk || !g.dc || !g.swap || !g.vt_mem)
        return false;
    g.swap_vt = g.vt_mem + 8;
    g.dc_vt   = g.vt_mem + 0x1000 + 8;
    g.nswvt   = clone_vt(g.swap, g.swap_vt, k_slot_present, g.present_thunk, &g.orig_present);
    g.ndcvt   = clone_vt(g.dc,   g.dc_vt,   k_slot_dc_draw,  g.draw_thunk,   &g.orig_draw);
    if (!g.nswvt || !g.ndcvt) return false;
    nc_write<std::uint64_t>(g.state + offsetof(RemoteState, orig_present), g.orig_present);
    nc_write<std::uint64_t>(g.state + offsetof(RemoteState, orig_draw),    g.orig_draw);
    if (!add_patch(g.swap, g.swap_vt, nullptr)) return false;
    return add_patch(g.dc, g.dc_vt, nullptr);
}

// ── GPU resource setup ────────────────────────────────────────────────────────
static bool setup_meta() {
    if (!g.device || !g.state || !g.ctx || !g.dc) return false;
    std::vector<std::uint8_t> ps;
    if (!compile_shader(ps)) return false;
    if (g.ps_dxbc) { nc_free(g.ps_dxbc); g.ps_dxbc = 0; }
    g.ps_dxbc = nc_alloc(ps.size() + 16, PAGE_READWRITE);
    if (!g.ps_dxbc) return false;
    if (nc_write_raw(g.ps_dxbc, ps.data(), ps.size()) != ps.size()) return false;
    g.ps_len = ps.size();

    if (!g.geoms)
        g.geoms = nc_alloc((std::size_t)k_max_targets * sizeof(Target) * 2 + 16, PAGE_READWRITE);
    if (!g.geoms) return false;

    RemoteState st{};
    nc_read_raw(g.state, &st, sizeof(st));
    st.device          = g.device;
    st.ctx             = g.ctx;
    st.dc              = g.dc;
    st.geoms           = 0;
    st.ngeom           = 0;
    st.fn_create_ps    = vt_fn(g.device, k_slot_create_ps);
    st.fn_create_buf   = vt_fn(g.device, k_slot_create_buf);
    st.fn_create_dss   = vt_fn(g.device, k_slot_create_dss);
    st.fn_create_blend = vt_fn(g.device, k_slot_create_blend);
    st.fn_psset        = vt_fn(g.ctx, k_slot_psset);
    st.fn_psget        = vt_fn(g.ctx, k_slot_psget);
    st.fn_pscb         = vt_fn(g.ctx, k_slot_pscb);
    st.fn_dssset       = vt_fn(g.ctx, k_slot_dssset);
    st.fn_dssget       = vt_fn(g.ctx, k_slot_dssget);
    st.fn_blendset     = vt_fn(g.ctx, k_slot_blendset);
    st.fn_blendget     = vt_fn(g.ctx, k_slot_blendget);
    st.fn_update       = vt_fn(g.ctx, k_slot_update);
    if (!addr_ok((std::uintptr_t)st.fn_create_ps)    ||
        !addr_ok((std::uintptr_t)st.fn_create_dss)   ||
        !addr_ok((std::uintptr_t)st.fn_create_buf)   ||
        !addr_ok((std::uintptr_t)st.fn_create_blend) ||
        !addr_ok((std::uintptr_t)st.fn_psset)         ||
        !addr_ok((std::uintptr_t)st.fn_psget)         ||
        !addr_ok((std::uintptr_t)st.fn_pscb)          ||
        !addr_ok((std::uintptr_t)st.fn_dssset)        ||
        !addr_ok((std::uintptr_t)st.fn_dssget)        ||
        !addr_ok((std::uintptr_t)st.fn_blendset)      ||
        !addr_ok((std::uintptr_t)st.fn_blendget)      ||
        !addr_ok((std::uintptr_t)st.fn_update)) return false;
    st.busy  = 0;
    st.cmd   = 0;
    st.ready = 0;
    nc_write_raw(g.state, &st, sizeof(st));
    return true;
}

// ── async command pump ────────────────────────────────────────────────────────
static void issue_cmd(std::uint32_t cmd, std::uintptr_t code, std::size_t len,
                      std::uintptr_t init) {
    nc_write<std::uint64_t>(g.state + offsetof(RemoteState, out_res),     0);
    nc_write<std::uint64_t>(g.state + offsetof(RemoteState, bytecode),    code);
    nc_write<std::uint64_t>(g.state + offsetof(RemoteState, bytecode_len),len);
    nc_write<std::uint64_t>(g.state + offsetof(RemoteState, init_sys),    init);
    nc_write<std::uint32_t>(g.state + offsetof(RemoteState, cmd),         cmd);
    g.cmd_wait = true;
}

static void issue_desc_cmd(std::uint32_t cmd, const void* desc, std::size_t n,
                           std::uintptr_t init) {
    nc_write_raw(g.state + 0x200, desc, n);
    issue_cmd(cmd, 0, 0, init);
}

static std::uint64_t take_out() {
    const std::uint32_t cmd = nc_read<std::uint32_t>(g.state + offsetof(RemoteState, cmd));
    if (cmd) return 0;
    g.cmd_wait = false;
    return nc_read<std::uint64_t>(g.state + offsetof(RemoteState, out_res));
}

static void store_res(std::uint64_t off, std::uint64_t v) {
    nc_write<std::uint64_t>(g.state + off, v);
}

static bool pump_creates() {
    if (!g.state) return false;
    if (g.cmd_wait) {
        const std::uint64_t out = take_out();
        if (g.cmd_wait) return false;
        if (!out) { g.stage = 0; return false; }
        switch (g.stage) {
        case 1: store_res(offsetof(RemoteState, ps),    out); g.stage = 2; break;
        case 2: store_res(offsetof(RemoteState, dss),   out); g.stage = 3; break;
        case 3: store_res(offsetof(RemoteState, cb),    out); g.stage = 4; break;
        case 4:
            store_res(offsetof(RemoteState, blend), out);
            g.stage = 11;
            nc_write<std::uint32_t>(g.state + offsetof(RemoteState, ready), 1);
            break;
        default: break;
        }
    }
    if (g.cmd_wait) return g.stage >= 11;
    if (g.stage == 0) {
        g.stage = 1;
        issue_cmd(k_cmd_ps, g.ps_dxbc, g.ps_len, 0);
        return false;
    }
    if (g.stage == 2) {
        D3D11_DEPTH_STENCIL_DESC d{};
        d.DepthEnable    = TRUE;
        d.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        d.DepthFunc      = g.depth_rev
            ? D3D11_COMPARISON_GREATER_EQUAL
            : D3D11_COMPARISON_LESS_EQUAL;
        d.StencilEnable  = FALSE;
        issue_desc_cmd(k_cmd_dss, &d, sizeof(d), 0);
        return false;
    }
    if (g.stage == 3) {
        D3D11_BUFFER_DESC d{};
        d.ByteWidth  = 48;
        d.Usage      = D3D11_USAGE_DEFAULT;
        d.BindFlags  = D3D11_BIND_CONSTANT_BUFFER;
        issue_desc_cmd(k_cmd_buf, &d, sizeof(d), 0);
        return false;
    }
    if (g.stage == 4) {
        D3D11_BLEND_DESC d{};
        auto& rt = d.RenderTarget[0];
        rt.BlendEnable           = TRUE;
        rt.SrcBlend              = D3D11_BLEND_SRC_ALPHA;
        rt.DestBlend             = D3D11_BLEND_INV_SRC_ALPHA;
        rt.BlendOp               = D3D11_BLEND_OP_ADD;
        rt.SrcBlendAlpha         = D3D11_BLEND_ONE;
        rt.DestBlendAlpha        = D3D11_BLEND_INV_SRC_ALPHA;
        rt.BlendOpAlpha          = D3D11_BLEND_OP_ADD;
        rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        issue_desc_cmd(k_cmd_blend, &d, sizeof(d), 0);
        return false;
    }
    return g.stage >= 11;
}

// ── occlusion culling ─────────────────────────────────────────────────────────
static void apply_occlusion(bool off) {
    if (off == g.occl_off || !g.module) return;
    const std::uintptr_t flag =
        g.module + Offsets::FFlag::RenderFastClusterOcclusionCulling;
    if (off) {
        g.occl = nc_read<std::uint8_t>(flag);
        nc_write<std::uint8_t>(flag, 0);
    } else {
        nc_write<std::uint8_t>(flag, g.occl);
    }
    g.occl_off = off;
}

// ── geometry helpers ──────────────────────────────────────────────────────────
static bool is_vt(std::uint64_t obj, std::uint64_t rva) {
    if (!addr_ok((std::uintptr_t)obj) || (obj & 7) || !g.module) return false;
    return nc_read<std::uint64_t>((std::uintptr_t)obj) == g.module + rva;
}

static void add_geom(std::uint64_t q, std::vector<std::uint64_t>& out) {
    if (!is_vt(q, nc_off::GeometryD3D11_VTableRva)) return;
    if (std::find(out.begin(), out.end(), q) == out.end())
        out.push_back(q);
}

static std::uint64_t resolve_cluster(std::uint64_t node) {
    if (is_vt(node, nc_off::FastClusterBinding_VTableRva)) {
        ++g.nbind;
        node = nc_read<std::uint64_t>((std::uintptr_t)node + nc_off::FastClusterBinding_Owner)
             + nc_off::FastCluster_BindingSubobject;
    }
    if (is_vt(node, nc_off::FastCluster_VTableRva))
        node += nc_off::FastCluster_BindingSubobject;
    return is_vt(node, nc_off::FastCluster_VTableRvaSub) ? node : 0;
}

static void collect_cluster(std::uint64_t cluster, std::vector<std::uint64_t>& out) {
    if (g.nent >= k_ent_budget) return;
    const std::uint64_t base2  = cluster - nc_off::FastCluster_BindingSubobject;
    const std::uint64_t begin  = nc_read<std::uint64_t>((std::uintptr_t)base2 + nc_off::FastCluster_EntityBegin);
    const std::uint64_t end    = nc_read<std::uint64_t>((std::uintptr_t)base2 + nc_off::FastCluster_EntityEnd);
    if (!addr_ok((std::uintptr_t)begin) || end <= begin || ((end - begin) & 7)) return;
    if ((end - begin) > k_max_ents * 8ull) { ++g.ndrop; return; }
    const int n = (int)((end - begin) / 8);
    g.nent += n;
    std::uint64_t ents[k_max_ents]{};
    if (nc_read_raw((std::uintptr_t)begin, ents, (std::size_t)n * 8) != (std::size_t)n * 8) return;
    for (int i = 0; i < n; ++i) {
        if (!addr_ok((std::uintptr_t)ents[i]) || (ents[i] & 7)) continue;
        std::uint64_t hdr[10]{};
        if (nc_read_raw((std::uintptr_t)ents[i], hdr, sizeof(hdr)) != sizeof(hdr)) continue;
        if (hdr[0] != g.module + nc_off::FastClusterEntity_VTableRva) continue;
        add_geom(hdr[nc_off::FastClusterEntity_MaterialPtr / 8], out);
        add_geom(hdr[nc_off::FastClusterEntity_DecalMaterialPtr / 8], out);
    }
}

// ── fill geometry list from noir.wtf player cache ─────────────────────────────
static void fill_geoms() {
    if (!g.state || !g.geoms || g.stage < 11) return;

    auto off_geoms = [&] {
        nc_write<std::uint32_t>(g.state + offsetof(RemoteState, enabled), 0);
        nc_write<std::uint32_t>(g.state + offsetof(RemoteState, ngeom),   0);
        g.ntarget = 0;
    };

    if (!settings::visuals::native_chams) { off_geoms(); return; }

    std::vector<cache::entity_t> snap;
    cache::entity_t local_snapshot{};
    {
        std::lock_guard<std::mutex> lk(cache::mtx);
        snap           = cache::cached_players;
        local_snapshot = cache::cached_local_player;
    }
    const std::uint64_t local_addr = local_snapshot.instance.address;
    if (snap.empty()) { off_geoms(); return; }

    int mode = settings::visuals::native_chams_mode;
    if (mode < 0) mode = 0;
    if (mode >= ShaderNameCount()) mode = ShaderNameCount() - 1;

    const float dscale = 0.052f;
    const float dbias  = g.depth_rev ? 1.f - dscale : 0.f;
    static const auto t0 = std::chrono::steady_clock::now();
    const float now_s = std::chrono::duration<float>(
        std::chrono::steady_clock::now() - t0).count();

    std::vector<Target>        targets;
    std::vector<std::uint64_t> seen, taken;
    targets.reserve(64);
    seen.reserve(32);
    taken.reserve(64);
    g.nnode = g.nent = g.ndrop = g.nbind = 0;
    g_nunk = g_nfc = g_npick = 0;
    g_unk_vt = 0;

    for (const auto& e : snap) {
        if (!e.instance.address || e.instance.address == local_addr) continue;
        if (settings::visuals::teamcheck && cache::is_same_team(e, local_snapshot)) continue;
        if (e.health <= 0.f && e.max_health > 0.f) continue;
        if (e.parts.empty()) continue;
        ++g_npick;

        for (const auto& [part_name, part] : e.parts) {
            if (!part.address) continue;
            const std::uint64_t node = nc_read<std::uint64_t>(
                (std::uintptr_t)part.address + nc_off::BasePart_ClusterNode);
            if (std::find(seen.begin(), seen.end(), node) != seen.end()) continue;
            seen.push_back(node);

            if (is_vt(node, nc_off::FastCluster_VTableRva) ||
                is_vt(node, nc_off::FastCluster_VTableRvaSub))
                ++g_nfc;
            else if (!is_vt(node, nc_off::FastClusterBinding_VTableRva)) {
                ++g_nunk;
                if (!g_unk_vt)
                    g_unk_vt = nc_read<std::uint64_t>((std::uintptr_t)node);
            }

            const std::uint64_t cluster = resolve_cluster(node);
            if (!cluster) continue;
            ++g.nnode;

            std::vector<std::uint64_t> geoms;
            collect_cluster(cluster, geoms);
            for (std::uint64_t q : geoms) {
                if ((int)targets.size() >= k_max_targets) break;
                if (std::find(taken.begin(), taken.end(), q) != taken.end()) continue;
                taken.push_back(q);
                Target t{};
                t.geom = q;
                std::memcpy(t.color, settings::visuals::native_chams_color, sizeof(t.color));
                t.glow[0] = settings::visuals::native_chams_glow_color[0];
                t.glow[1] = settings::visuals::native_chams_glow_color[1];
                t.glow[2] = settings::visuals::native_chams_glow_color[2];
                t.glow[3] = settings::visuals::native_chams_glow
                    ? settings::visuals::native_chams_glow_strength : 0.f;
                t.mode        = mode;
                t.time        = now_s;
                t.depth_scale = dscale;
                t.depth_bias  = dbias;
                targets.push_back(t);
            }
        }
    }

    g.ntarget = (int)targets.size();
    if (targets.empty()) { off_geoms(); return; }

    const std::uintptr_t dst = g.geoms +
        (std::size_t)g.slot * k_max_targets * sizeof(Target);
    nc_write_raw(dst, targets.data(), targets.size() * sizeof(Target));
    nc_write<std::uint64_t>(g.state + offsetof(RemoteState, geoms),   dst);
    nc_write<std::uint32_t>(g.state + offsetof(RemoteState, ngeom),   (std::uint32_t)targets.size());
    nc_write<std::uint32_t>(g.state + offsetof(RemoteState, enabled), 1);
    g.slot ^= 1;
}

// ── install / teardown ────────────────────────────────────────────────────────
static bool install() {
    if (g.hooked) return true;
    const auto now = std::chrono::steady_clock::now();
    if (g_fail.time_since_epoch().count() != 0 &&
        now - g_fail < std::chrono::milliseconds(800))
        return false;
    const std::uintptr_t base = module_base();
    if (!base || !nc_handle()) { g_fail = now; return false; }

    if (!g.state)
        g.state = nc_alloc(0x1000, PAGE_READWRITE);
    if (!g.state) { g_fail = now; return false; }

    if (!find_d3d())  { g_fail = now; return false; }
    if (!setup_meta()) { g_fail = now; return false; }

    auto cr = make_create_stub(g.state);
    auto dr = make_draw_thunk(g.state);
    auto ps = make_present_thunk(g.state, 0x10000); // placeholder, rebuilt after cave alloc

    if (cr.empty() || dr.empty() || ps.empty()) { g_fail = now; return false; }

    const auto align16 = [](std::size_t n) { return (n + 15u) & ~std::size_t(15); };
    const std::size_t nps  = align16(ps.size());
    const std::size_t ncr  = align16(cr.size());
    const std::size_t ndr  = align16(dr.size());
    const std::size_t nall = nps + ncr + ndr;

    const std::uintptr_t cave = find_dll_cave(nall, 0);
    if (!cave) { g_fail = now; return false; }

    g.cave   = cave;
    g.cave_n = nall;
    // cave layout: [present_thunk | create_stub | draw_thunk]
    g.present_thunk = cave;
    g.create_stub   = cave + nps;
    g.draw_thunk    = cave + nps + ncr;

    if (!g.vt_mem)
        g.vt_mem = nc_alloc(0x2000, PAGE_READWRITE);
    if (!g.vt_mem) { g.cave = 0; g_fail = now; return false; }

    // rebuild present thunk with real create_stub address
    ps = make_present_thunk(g.state, g.create_stub);
    if (ps.size() > nps) { g.cave = 0; g_fail = now; return false; }

    if (!write_exec(g.create_stub,   cr.data(), cr.size()) ||
        !write_exec(g.draw_thunk,    dr.data(), dr.size()) ||
        !write_exec(g.present_thunk, ps.data(), ps.size())) {
        g.cave = 0; g_fail = now; return false;
    }

    // REQUIRED: flush after writing executable code into remote process
    FlushInstructionCache(nc_handle(), (void*)g.cave, nall);

    mark_cfg(g.present_thunk);
    mark_cfg(g.create_stub);
    mark_cfg(g.draw_thunk);

    if (!patch_vtables()) {
        unpatch(); g.cave = 0; g_fail = now; return false;
    }

    // set g.module LAST — signals hook is live to fill_geoms / apply_occlusion
    g.module = base;
    g.hooked = true;
    g.stage  = 0;
    g.logged = true;
    return true;
}

static void teardown() {
    if (g.state)
        nc_write<std::uint32_t>(g.state + offsetof(RemoteState, enabled), 0);
    if (!g.hooked) return;
    apply_occlusion(false);
    unpatch();
    g.hooked = false;
}

} // anonymous namespace

// ── public API ────────────────────────────────────────────────────────────────
void Init() {
    g      = Hook{};
    g_fail = {};
}

void Update() {
    if (!nc_handle()) {
        teardown();
        g.device = g.ctx = g.swap = g.dc = 0;
        g.orig_present = g.orig_draw = 0;
        return;
    }

    if (!settings::visuals::native_chams && !g.hooked) return;

    const bool rev = want_reverse();
    if (!g.hooked) {
        g.depth_rev = rev;
        if (!install()) return;
    }
    if (g.stage >= 11 && g.depth_rev != rev) {
        g.depth_rev = rev;
        g.stage     = 2;
        nc_write<std::uint32_t>(g.state + offsetof(RemoteState, ready), 0);
    }

    pump_creates();
    fill_geoms();
    apply_occlusion(settings::visuals::native_chams && g.ntarget > 0);
}

void Shutdown() { teardown(); }

int         ShaderNameCount() { return 9; }
const char* ShaderName(int idx) {
    static const char* k[] = {
        "Flat","Lit","Clay","Glass","Crystal","Ice","Prism","Heat","Core"
    };
    if (idx < 0 || idx >= 9) return "";
    return k[idx];
}
int TargetCount() { return g.ntarget; }
int NodeCount()   { return g.nnode; }

} // namespace NativeChams
