// lang: C++17   file: esp_preview.cpp   target: Windows 11, MSVC/D3D11
// 3D ESP Preview implementation.
// Parses the embedded GLB model (tung_tung_sahur) at first use, uploads it
// to a D3D11 vertex/index buffer, renders it to an offscreen RGBA texture
// each frame, and exposes the texture as an ImGui image with an ESP color tint.

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#pragma comment(lib, "d3dcompiler.lib")

#include "esp_preview.h"
#include "tung_tung_sahur_model.h"

#include <d3d11.h>
#include <d3dcompiler.h>
#include <imgui.h>
#include <settings.h>
#include <render/render.h>  // for T:: theme colors (pulled in transitively via ui.hpp)

#include <json.hpp>         // nlohmann/json (ext/json in include path)

#include <cmath>
#include <cstring>
#include <cstdint>
#include <vector>
#include <string>
#include <algorithm>
#include <chrono>

// ─── theme helper (duplicated from ui.cpp to avoid cross-dep) ────────────────
// We only need the accent color here; pull it from ImGui's style rather than
// re-including the full T:: namespace.
static ImU32 EspCol() {
    const float* c = settings::visuals::box_color;
    return IM_COL32(
        static_cast<int>(c[0] * 255.f),
        static_cast<int>(c[1] * 255.f),
        static_cast<int>(c[2] * 255.f),
        static_cast<int>(c[3] * 255.f));
}

// ─── HLSL sources ────────────────────────────────────────────────────────────
static constexpr char k_vs_src[] = R"hlsl(
cbuffer PerFrame : register(b0)
{
    row_major float4x4 g_MVP;
    row_major float4x4 g_Model;
    float4 g_EspColor;
    float4 g_BaseColor;
    float3 g_LightDir;
    float  g_Pad;
};

struct VSIn  { float3 pos : POSITION; float3 nrm : NORMAL; };
struct PSIn  { float4 sv  : SV_POSITION; float3 nrm : TEXCOORD0; };

PSIn main(VSIn v)
{
    PSIn o;
    o.sv  = mul(float4(v.pos, 1.f), g_MVP);
    o.nrm = mul(float4(v.nrm, 0.f), g_Model).xyz;
    return o;
}
)hlsl";

static constexpr char k_ps_src[] = R"hlsl(
cbuffer PerFrame : register(b0)
{
    row_major float4x4 g_MVP;
    row_major float4x4 g_Model;
    float4 g_EspColor;
    float4 g_BaseColor;
    float3 g_LightDir;
    float  g_Pad;
};

struct PSIn { float4 sv : SV_POSITION; float3 nrm : TEXCOORD0; };

float4 main(PSIn i) : SV_Target
{
    float3 n   = normalize(i.nrm);
    float3 l   = normalize(g_LightDir);
    float  d   = saturate(dot(n, l)) * 0.60f + 0.40f;
    // natural model color lit by directional light
    float3 col = g_BaseColor.rgb * d;
    // ESP color multiplies in as a tint (keeps model readable AND tinted)
    col *= lerp(float3(1.f, 1.f, 1.f), g_EspColor.rgb * 1.6f, 0.45f);
    // rim highlight in ESP color
    float rim = pow(1.f - saturate(dot(n, float3(0.f, 0.f, -1.f))), 2.f) * 0.30f;
    col += g_EspColor.rgb * rim;
    return float4(saturate(col), 1.f);
}
)hlsl";

// ─── constant buffer CPU mirror ──────────────────────────────────────────────
struct alignas(16) CB_PerFrame {
    float mvp[16];       // 64
    float model[16];     // 64
    float esp_col[4];    // 16
    float base_col[4];   // 16  ← model natural color
    float light_dir[3];  // 12
    float pad;           //  4
};
static_assert(sizeof(CB_PerFrame) == 176, "CB size mismatch");

// ─── minimal mat4 (row-major, row-vectors, LH) ───────────────────────────────
namespace {

    static void m4_identity(float m[16]) {
        memset(m, 0, 64);
        m[0] = m[5] = m[10] = m[15] = 1.f;
    }

    // out = a * b  (row-major)
    static void m4_mul(float out[16], const float a[16], const float b[16]) {
        float t[16];
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c) {
                t[r * 4 + c] = 0.f;
                for (int k = 0; k < 4; ++k)
                    t[r * 4 + c] += a[r * 4 + k] * b[k * 4 + c];
            }
        memcpy(out, t, 64);
    }

    static void m4_translate(float m[16], float tx, float ty, float tz) {
        m4_identity(m);
        m[12] = tx; m[13] = ty; m[14] = tz;
    }

    static void m4_scale(float m[16], float s) {
        m4_identity(m);
        m[0] = m[5] = m[10] = s;
    }

    static void m4_rot_x(float m[16], float a) {
        m4_identity(m);
        float c = cosf(a), s = sinf(a);
        m[5] = c; m[6] = s;
        m[9] = -s; m[10] = c;
    }

    static void m4_rot_y(float m[16], float a) {
        m4_identity(m);
        float c = cosf(a), s = sinf(a);
        m[0] = c; m[2] = s;
        m[8] = -s; m[10] = c;
    }

    // LH perspective (row-major row-vectors)
    static void m4_perspective(float m[16], float fovY, float aspect, float zn, float zf) {
        memset(m, 0, 64);
        float f = 1.f / tanf(fovY * 0.5f);
        m[0] = f / aspect;
        m[5] = f;
        m[10] = zf / (zf - zn);
        m[11] = 1.f;
        m[14] = -zn * zf / (zf - zn);
    }

} // anonymous namespace

// ─── GLB / glTF parse ────────────────────────────────────────────────────────
namespace {

    struct Vertex { float px, py, pz, nx, ny, nz; };

    static int gltf_type_components(const std::string& t) {
        if (t == "SCALAR") return 1;
        if (t == "VEC2")   return 2;
        if (t == "VEC3")   return 3;
        if (t == "VEC4")   return 4;
        if (t == "MAT2")   return 4;
        if (t == "MAT3")   return 9;
        if (t == "MAT4")   return 16;
        return 1;
    }

    static int gltf_component_size(int compType) {
        switch (compType) {
        case 5120: case 5121: return 1;
        case 5122: case 5123: return 2;
        case 5125: case 5126: return 4;
        default: return 4;
        }
    }

    // Extract raw bytes for an accessor into dst (count * stride bytes from BIN).
    static bool extract_accessor(const nlohmann::json& j,
        const uint8_t* bin, size_t bin_len,
        int acc_idx,
        std::vector<uint8_t>& dst,
        int& out_count, int& out_comp_type, int& out_num_comps)
    {
        const auto& acc = j["accessors"][acc_idx];
        out_count = acc.value("count", 0);
        out_comp_type = acc.value("componentType", 5126);
        out_num_comps = gltf_type_components(acc.value("type", std::string("SCALAR")));

        int bv_idx = acc.value("bufferView", -1);
        if (bv_idx < 0 || out_count == 0) return false;

        const auto& bv = j["bufferViews"][bv_idx];
        int bv_offset = bv.value("byteOffset", 0);
        int bv_len = bv.value("byteLength", 0);
        int acc_offset = acc.value("byteOffset", 0);
        int bv_stride = bv.value("byteStride", 0);

        int elem_size = gltf_component_size(out_comp_type) * out_num_comps;
        int stride = bv_stride > 0 ? bv_stride : elem_size;

        size_t start = static_cast<size_t>(bv_offset + acc_offset);
        if (start + static_cast<size_t>(stride) * out_count > bin_len) return false;

        dst.resize(static_cast<size_t>(elem_size) * out_count);
        for (int i = 0; i < out_count; ++i)
            memcpy(dst.data() + i * elem_size,
                bin + start + i * stride,
                elem_size);
        return true;
    }

    static bool parse_glb(std::vector<Vertex>& verts_out, std::vector<uint32_t>& idx_out)
    {
        const uint8_t* data = ModelViewer::g_tung_tung_tung_sahur_bytes;
        size_t total = ModelViewer::g_tung_tung_tung_sahur_bytes_size;

        if (total < 12) return false;

        // header
        uint32_t magic, ver, len;
        memcpy(&magic, data, 4);
        memcpy(&ver, data + 4, 4);
        memcpy(&len, data + 8, 4);
        if (magic != 0x46546C67u) return false;  // "glTF"

        // chunk 0 (JSON)
        if (total < 20) return false;
        uint32_t c0_len, c0_type;
        memcpy(&c0_len, data + 12, 4);
        memcpy(&c0_type, data + 16, 4);
        if (c0_type != 0x4E4F534Au) return false;
        const char* json_start = reinterpret_cast<const char*>(data + 20);
        if (20 + c0_len > total) return false;

        nlohmann::json j;
        try { j = nlohmann::json::parse(json_start, json_start + c0_len); }
        catch (...) { return false; }

        // chunk 1 (BIN)
        size_t c1_start = 20 + c0_len;
        if (c1_start + 8 > total) return false;
        uint32_t c1_len, c1_type;
        memcpy(&c1_len, data + c1_start, 4);
        memcpy(&c1_type, data + c1_start + 4, 4);
        if (c1_type != 0x004E4942u) return false;
        const uint8_t* bin = data + c1_start + 8;
        size_t bin_len = c1_len;
        if (c1_start + 8 + c1_len > total) return false;

        if (!j.contains("meshes")) return false;

        uint32_t idx_base = 0;

        for (const auto& mesh : j["meshes"]) {
            for (const auto& prim : mesh["primitives"]) {
                const auto& attrs = prim["attributes"];
                if (!attrs.contains("POSITION")) continue;

                int pos_acc = attrs["POSITION"].get<int>();

                // --- positions ---
                std::vector<uint8_t> pos_raw;
                int pos_count, pos_ctype, pos_ncomp;
                if (!extract_accessor(j, bin, bin_len, pos_acc, pos_raw, pos_count, pos_ctype, pos_ncomp))
                    continue;
                if (pos_ctype != 5126 || pos_ncomp < 3) continue;  // must be float3

                // --- normals (optional) ---
                std::vector<float> normals; // flat: N*3 floats
                if (attrs.contains("NORMAL")) {
                    std::vector<uint8_t> nrm_raw;
                    int nc, nct, ncn;
                    if (extract_accessor(j, bin, bin_len, attrs["NORMAL"].get<int>(),
                        nrm_raw, nc, nct, ncn) && nct == 5126 && ncn >= 3) {
                        normals.resize(nc * 3);
                        memcpy(normals.data(), nrm_raw.data(), nc * 3 * sizeof(float));
                    }
                }

                // --- indices ---
                std::vector<uint32_t> local_idx;
                if (prim.contains("indices")) {
                    std::vector<uint8_t> idx_raw;
                    int ic, ict, icn;
                    if (extract_accessor(j, bin, bin_len, prim["indices"].get<int>(),
                        idx_raw, ic, ict, icn)) {
                        local_idx.resize(ic);
                        if (ict == 5123) {  // uint16
                            for (int i = 0; i < ic; ++i) {
                                uint16_t v;
                                memcpy(&v, idx_raw.data() + i * 2, 2);
                                local_idx[i] = v;
                            }
                        }
                        else if (ict == 5125) {  // uint32
                            memcpy(local_idx.data(), idx_raw.data(), ic * 4);
                        }
                    }
                }
                else {
                    // non-indexed — generate sequential indices
                    local_idx.resize(pos_count);
                    for (int i = 0; i < pos_count; ++i) local_idx[i] = i;
                }

                // append vertices — negate Z to convert glTF RH → D3D LH
                const float* pos_f = reinterpret_cast<const float*>(pos_raw.data());
                uint32_t v_start = static_cast<uint32_t>(verts_out.size());
                for (int i = 0; i < pos_count; ++i) {
                    Vertex v;
                    v.px = pos_f[i * 3 + 0];
                    v.py = pos_f[i * 3 + 1];
                    v.pz = -pos_f[i * 3 + 2];  // RH → LH
                    if (i * 3 + 2 < static_cast<int>(normals.size())) {
                        v.nx = normals[i * 3 + 0];
                        v.ny = normals[i * 3 + 1];
                        v.nz = -normals[i * 3 + 2];  // RH → LH
                    }
                    else {
                        v.nx = 0.f; v.ny = 1.f; v.nz = 0.f;
                    }
                    verts_out.push_back(v);
                }

                // append indices (offset by v_start)
                for (uint32_t idx : local_idx)
                    idx_out.push_back(idx + v_start);
            }
        }

        return !verts_out.empty() && !idx_out.empty();
    }

} // anonymous namespace

// ─── D3D11 state ─────────────────────────────────────────────────────────────
namespace {

    static const int kRT_SIZE = 256;  // offscreen render texture dimension

    static ID3D11Device* s_dev = nullptr;
    static ID3D11DeviceContext* s_ctx = nullptr;

    static ID3D11Texture2D* s_rt_tex = nullptr;
    static ID3D11RenderTargetView* s_rt_view = nullptr;
    static ID3D11ShaderResourceView* s_rt_srv = nullptr;

    static ID3D11Texture2D* s_ds_tex = nullptr;
    static ID3D11DepthStencilView* s_ds_view = nullptr;

    static ID3D11Buffer* s_vb = nullptr;
    static ID3D11Buffer* s_ib = nullptr;
    static ID3D11Buffer* s_cb = nullptr;
    static UINT                      s_idx_count = 0;

    static ID3D11VertexShader* s_vs = nullptr;
    static ID3D11PixelShader* s_ps = nullptr;
    static ID3D11InputLayout* s_layout = nullptr;

    static ID3D11RasterizerState* s_rs = nullptr;
    static ID3D11DepthStencilState* s_dss = nullptr;
    static ID3D11BlendState* s_blend = nullptr;

    static bool s_ready = false;

    // tung tung sahur natural skin/body color — warm tan/brown
    static float s_base_color[4] = { 0.76f, 0.60f, 0.42f, 1.f };

    static float s_angle = 0.f;
    static std::chrono::steady_clock::time_point s_last_tick;

    // MVP captured each frame — used by Draw() to project 3D joints → 2D overlay
    static float s_mvp[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };

} // anonymous namespace

// ─── Init ────────────────────────────────────────────────────────────────────
void EspPreview3D::Init(ID3D11Device* dev, ID3D11DeviceContext* ctx)
{
    if (s_ready) return;
    s_dev = dev;
    s_ctx = ctx;
    s_last_tick = std::chrono::steady_clock::now();

    // ── 1. parse GLB ─────────────────────────────────────────────────────────
    std::vector<Vertex>   verts;
    std::vector<uint32_t> indices;
    if (!parse_glb(verts, indices)) return;

    // normalize model to fit in a ~2-unit cube centered at origin
    float xmin = 1e9f, xmax = -1e9f, ymin = 1e9f, ymax = -1e9f,
        zmin = 1e9f, zmax = -1e9f;
    for (const auto& v : verts) {
        xmin = std::min(xmin, v.px); xmax = std::max(xmax, v.px);
        ymin = std::min(ymin, v.py); ymax = std::max(ymax, v.py);
        zmin = std::min(zmin, v.pz); zmax = std::max(zmax, v.pz);
    }
    float cx = (xmin + xmax) * 0.5f;
    float cy = (ymin + ymax) * 0.5f;
    float cz = (zmin + zmax) * 0.5f;
    float extent = std::max({ xmax - xmin, ymax - ymin, zmax - zmin }) * 0.5f;
    if (extent < 1e-6f) extent = 1.f;
    float inv_e = 1.f / extent;

    for (auto& v : verts) {
        v.px = (v.px - cx) * inv_e;
        v.py = (v.py - cy) * inv_e;
        v.pz = (v.pz - cz) * inv_e;
    }

    s_idx_count = static_cast<UINT>(indices.size());

    // ── 2. compile shaders ───────────────────────────────────────────────────
    ID3DBlob* vs_blob = nullptr;
    ID3DBlob* ps_blob = nullptr;
    ID3DBlob* err = nullptr;

    if (FAILED(D3DCompile(k_vs_src, strlen(k_vs_src), nullptr, nullptr, nullptr,
        "main", "vs_4_0", D3DCOMPILE_OPTIMIZATION_LEVEL1, 0,
        &vs_blob, &err))) {
        if (err) err->Release();
        return;
    }
    if (err) { err->Release(); err = nullptr; }

    if (FAILED(D3DCompile(k_ps_src, strlen(k_ps_src), nullptr, nullptr, nullptr,
        "main", "ps_4_0", D3DCOMPILE_OPTIMIZATION_LEVEL1, 0,
        &ps_blob, &err))) {
        vs_blob->Release();
        if (err) err->Release();
        return;
    }
    if (err) { err->Release(); err = nullptr; }

    dev->CreateVertexShader(vs_blob->GetBufferPointer(), vs_blob->GetBufferSize(),
        nullptr, &s_vs);
    dev->CreatePixelShader(ps_blob->GetBufferPointer(), ps_blob->GetBufferSize(),
        nullptr, &s_ps);

    // ── 3. input layout ──────────────────────────────────────────────────────
    D3D11_INPUT_ELEMENT_DESC ied[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    dev->CreateInputLayout(ied, 2, vs_blob->GetBufferPointer(),
        vs_blob->GetBufferSize(), &s_layout);
    vs_blob->Release();
    ps_blob->Release();

    // ── 4. vertex + index buffers ────────────────────────────────────────────
    {
        D3D11_BUFFER_DESC bd = {};
        bd.Usage = D3D11_USAGE_IMMUTABLE;
        bd.ByteWidth = static_cast<UINT>(verts.size() * sizeof(Vertex));
        bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA sd = { verts.data(), 0, 0 };
        dev->CreateBuffer(&bd, &sd, &s_vb);
    }
    {
        D3D11_BUFFER_DESC bd = {};
        bd.Usage = D3D11_USAGE_IMMUTABLE;
        bd.ByteWidth = static_cast<UINT>(indices.size() * sizeof(uint32_t));
        bd.BindFlags = D3D11_BIND_INDEX_BUFFER;
        D3D11_SUBRESOURCE_DATA sd = { indices.data(), 0, 0 };
        dev->CreateBuffer(&bd, &sd, &s_ib);
    }

    // ── 5. constant buffer ───────────────────────────────────────────────────
    {
        D3D11_BUFFER_DESC bd = {};
        bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.ByteWidth = sizeof(CB_PerFrame);
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        dev->CreateBuffer(&bd, nullptr, &s_cb);
    }

    // ── 6. render-target texture + SRV ──────────────────────────────────────
    {
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = kRT_SIZE;
        td.Height = kRT_SIZE;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        dev->CreateTexture2D(&td, nullptr, &s_rt_tex);
        dev->CreateRenderTargetView(s_rt_tex, nullptr, &s_rt_view);
        dev->CreateShaderResourceView(s_rt_tex, nullptr, &s_rt_srv);
    }

    // ── 7. depth stencil ─────────────────────────────────────────────────────
    {
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = kRT_SIZE;
        td.Height = kRT_SIZE;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_D16_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        dev->CreateTexture2D(&td, nullptr, &s_ds_tex);
        dev->CreateDepthStencilView(s_ds_tex, nullptr, &s_ds_view);
    }

    // ── 8. rasterizer state ──────────────────────────────────────────────────
    {
        D3D11_RASTERIZER_DESC rd = {};
        rd.FillMode = D3D11_FILL_SOLID;
        rd.CullMode = D3D11_CULL_NONE;  // safe after RH→LH Z-flip
        rd.FrontCounterClockwise = FALSE;
        rd.DepthClipEnable = TRUE;
        dev->CreateRasterizerState(&rd, &s_rs);
    }

    // ── 9. depth-stencil state ───────────────────────────────────────────────
    {
        D3D11_DEPTH_STENCIL_DESC dd = {};
        dd.DepthEnable = TRUE;
        dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        dd.DepthFunc = D3D11_COMPARISON_LESS;
        dev->CreateDepthStencilState(&dd, &s_dss);
    }

    // ── 10. blend state (opaque) ─────────────────────────────────────────────
    {
        D3D11_BLEND_DESC bd = {};
        bd.RenderTarget[0].BlendEnable = FALSE;
        bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        dev->CreateBlendState(&bd, &s_blend);
    }

    s_ready = true;
}

// ─── internal render-to-texture ──────────────────────────────────────────────
static void DoRender()
{
    // advance rotation angle
    auto now = std::chrono::steady_clock::now();
    float dt = std::chrono::duration<float>(now - s_last_tick).count();
    s_last_tick = now;
    if (dt > 0.1f) dt = 0.1f;
    s_angle += dt * 1.1f;  // ~1.1 rad/s spin

    // ── build matrices ───────────────────────────────────────────────────────
    // base_x: -90° around X — stands glTF Z-up Blender exports upright in D3D Y-up
    float m_base[16], m_spin[16], m_rot[16], m_trans[16], m_model[16];
    float m_persp[16], mvp[16];

    m4_rot_x(m_base, +1.5708f);        // +90° base pose: Z-up Blender → Y-up D3D stand upright
    m4_rot_y(m_spin, s_angle);
    m4_mul(m_rot, m_base, m_spin);     // orient first, then spin Y
    m4_translate(m_trans, 0.f, 0.f, 3.5f);
    m4_mul(m_model, m_rot, m_trans);
    m4_perspective(m_persp, 0.95f, 1.f, 0.5f, 50.f);
    m4_mul(mvp, m_model, m_persp);
    memcpy(s_mvp, mvp, 64);  // expose to Draw() for joint projection

    // ── update constant buffer ───────────────────────────────────────────────
    const float* ec = settings::visuals::box_color;
    CB_PerFrame cb;
    memcpy(cb.mvp, mvp, 64);
    memcpy(cb.model, m_rot, 64);  // normals only need the rotation part
    cb.esp_col[0] = ec[0];
    cb.esp_col[1] = ec[1];
    cb.esp_col[2] = ec[2];
    cb.esp_col[3] = ec[3];
    cb.base_col[0] = s_base_color[0];
    cb.base_col[1] = s_base_color[1];
    cb.base_col[2] = s_base_color[2];
    cb.base_col[3] = s_base_color[3];
    cb.light_dir[0] = 0.5f;
    cb.light_dir[1] = 0.8f;
    cb.light_dir[2] = -0.6f;
    cb.pad = 0.f;

    D3D11_MAPPED_SUBRESOURCE ms;
    if (FAILED(s_ctx->Map(s_cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &ms))) return;
    memcpy(ms.pData, &cb, sizeof(cb));
    s_ctx->Unmap(s_cb, 0);

    // ── save D3D11 state ImGui is using ──────────────────────────────────────
    ID3D11RenderTargetView* old_rtv = nullptr;
    ID3D11DepthStencilView* old_dsv = nullptr;
    s_ctx->OMGetRenderTargets(1, &old_rtv, &old_dsv);

    ID3D11RasterizerState* old_rs = nullptr;
    ID3D11DepthStencilState* old_dss = nullptr;
    UINT                     old_stref = 0;
    ID3D11BlendState* old_bs = nullptr;
    FLOAT                    old_bf[4] = {};
    UINT                     old_sm = 0;
    s_ctx->RSGetState(&old_rs);
    s_ctx->OMGetDepthStencilState(&old_dss, &old_stref);
    s_ctx->OMGetBlendState(&old_bs, old_bf, &old_sm);

    D3D11_VIEWPORT old_vp = {}; UINT nvp = 1;
    s_ctx->RSGetViewports(&nvp, &old_vp);

    // ── set up offscreen target ───────────────────────────────────────────────
    const float clear[4] = { 0.05f, 0.05f, 0.07f, 1.f };
    s_ctx->OMSetRenderTargets(1, &s_rt_view, s_ds_view);
    s_ctx->ClearRenderTargetView(s_rt_view, clear);
    s_ctx->ClearDepthStencilView(s_ds_view, D3D11_CLEAR_DEPTH, 1.f, 0);

    D3D11_VIEWPORT vp = { 0.f, 0.f, (float)kRT_SIZE, (float)kRT_SIZE, 0.f, 1.f };
    s_ctx->RSSetViewports(1, &vp);

    // ── draw mesh ────────────────────────────────────────────────────────────
    UINT stride = sizeof(Vertex), offset = 0;
    s_ctx->IASetVertexBuffers(0, 1, &s_vb, &stride, &offset);
    s_ctx->IASetIndexBuffer(s_ib, DXGI_FORMAT_R32_UINT, 0);
    s_ctx->IASetInputLayout(s_layout);
    s_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    s_ctx->VSSetShader(s_vs, nullptr, 0);
    s_ctx->PSSetShader(s_ps, nullptr, 0);
    s_ctx->VSSetConstantBuffers(0, 1, &s_cb);
    s_ctx->PSSetConstantBuffers(0, 1, &s_cb);

    s_ctx->RSSetState(s_rs);
    s_ctx->OMSetDepthStencilState(s_dss, 0);
    s_ctx->OMSetBlendState(s_blend, nullptr, 0xFFFFFFFF);

    s_ctx->DrawIndexed(s_idx_count, 0, 0);

    // ── restore ImGui state ──────────────────────────────────────────────────
    s_ctx->OMSetRenderTargets(1, &old_rtv, old_dsv);
    s_ctx->RSSetViewports(1, &old_vp);
    s_ctx->RSSetState(old_rs);
    s_ctx->OMSetDepthStencilState(old_dss, old_stref);
    s_ctx->OMSetBlendState(old_bs, old_bf, old_sm);

    if (old_rtv) old_rtv->Release();
    if (old_dsv) old_dsv->Release();
    if (old_rs)  old_rs->Release();
    if (old_dss) old_dss->Release();
    if (old_bs)  old_bs->Release();
}

// ─── helpers ─────────────────────────────────────────────────────────────────
static inline ImU32 Col4(const float c[4], int a = 230) {
    return IM_COL32((int)(c[0] * 255), (int)(c[1] * 255), (int)(c[2] * 255), a);
}

// ─── Draw (free-floating, no title bar, fully conditional ESP overlay) ───────
void EspPreview3D::Draw()
{
    // lazy init
    if (!s_ready && render && render->detail && render->detail->device)
        Init(render->detail->device, render->detail->device_context);

    namespace V = settings::visuals;

    constexpr float kIMG = 230.f;
    constexpr float kPAD = 8.f;
    const float     kW = kIMG + kPAD * 2.f;
    const float     kH = kIMG + kPAD * 2.f;

    ImGui::SetNextWindowPos({ 870.f, 190.f }, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize({ kW, kH }, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints({ 160.f, 160.f }, { 600.f, 600.f });
    ImGui::SetNextWindowBgAlpha(0.95f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(kPAD, kPAD));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);

    constexpr ImGuiWindowFlags kFlags =
        ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse |
        ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoTitleBar;

    if (ImGui::Begin("##esp_prev_win", nullptr, kFlags))
    {
        // custom drag — title bar gone so we drive it ourselves
        if (ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows) &&
            ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
            !ImGui::IsAnyItemActive())
        {
            ImVec2 d = ImGui::GetIO().MouseDelta;
            ImGui::SetWindowPos({ ImGui::GetWindowPos().x + d.x,
                                  ImGui::GetWindowPos().y + d.y });
        }

        if (s_ready)
        {
            // ── pick base color: actual_chams > chams fill > natural brown ──
            if (V::actual_chams) {
                memcpy(s_base_color, V::actual_chams_color, 16);
            }
            else if (V::chams && V::chams_fill_enabled) {
                memcpy(s_base_color, V::chams_fill_color, 16);
            }
            else {
                s_base_color[0] = 0.76f; s_base_color[1] = 0.60f;
                s_base_color[2] = 0.42f; s_base_color[3] = 1.f;
            }

            DoRender();

            // center the image in available space
            ImVec2 avail = ImGui::GetContentRegionAvail();
            float  sz = std::min(avail.x, avail.y);
            float  px = (avail.x - sz) * 0.5f;
            float  py = (avail.y - sz) * 0.5f;
            ImGui::SetCursorPos({ ImGui::GetCursorPosX() + px,
                                  ImGui::GetCursorPosY() + py });

            ImGui::Image(reinterpret_cast<ImTextureID>(s_rt_srv),
                { sz, sz },
                ImVec2(0, 0), ImVec2(1, 1),
                ImVec4(1, 1, 1, 1), ImVec4(0, 0, 0, 0)); // no border on image itself

            ImDrawList* dl = ImGui::GetWindowDrawList();
            ImVec2 imin = ImGui::GetItemRectMin();
            ImVec2 imax = ImGui::GetItemRectMax();
            float  iw = imax.x - imin.x;
            float  ih = imax.y - imin.y;

            // ── Project 3D model-space point → 2D image pixel ────────────────
            // Model is normalized to ~2-unit cube at origin.
            // s_mvp is row-major with row-vectors (same as HLSL mul(v, M)).
            // clip = [x,y,z,1] * MVP  →  perspective divide  →  NDC  →  pixels.
            auto Project3D = [&](float x, float y, float z) -> ImVec2 {
                const float* M = s_mvp;
                float cx = x * M[0] + y * M[4] + z * M[8] + M[12];
                float cy = x * M[1] + y * M[5] + z * M[9] + M[13];
                float cw = x * M[3] + y * M[7] + z * M[11] + M[15];
                if (cw < 1e-4f) cw = 1e-4f;
                float nx = cx / cw;   // NDC x: -1 (left) .. +1 (right)
                float ny = -cy / cw;   // NDC y: flipped — NDC +1 = screen top
                return {
                    imin.x + (nx + 1.f) * 0.5f * iw,
                    imin.y + (ny + 1.f) * 0.5f * ih
                };
                };

            // ── joint positions — normalized model space ──────────────────────
            // The model is exported Z-up (Blender default). After normalization
            // the height axis is Z (not Y). rot_x(+90°) in the MVP makes it
            // stand upright on screen, so: screen_up = -Z_model, screen_X = X_model.
            // All joints sit at Y=0 (front of model in depth).
            //   Z: -1.0 = head top, +1.0 = foot bottom
            //   X: negative = left,  positive = right
            ImVec2 jHead = Project3D(0.00f, 0.f, -0.82f);
            ImVec2 jNeck = Project3D(0.00f, 0.f, -0.62f);
            ImVec2 jLShoulder = Project3D(-0.33f, 0.f, -0.57f);
            ImVec2 jRShoulder = Project3D(0.33f, 0.f, -0.57f);
            ImVec2 jLElbow = Project3D(-0.42f, 0.f, -0.18f);
            ImVec2 jRElbow = Project3D(0.42f, 0.f, -0.18f);
            ImVec2 jLWrist = Project3D(-0.40f, 0.f, 0.17f);
            ImVec2 jRWrist = Project3D(0.40f, 0.f, 0.17f);
            ImVec2 jHip = Project3D(0.00f, 0.f, -0.03f);
            ImVec2 jLHip = Project3D(-0.19f, 0.f, 0.00f);
            ImVec2 jRHip = Project3D(0.19f, 0.f, 0.00f);
            ImVec2 jLKnee = Project3D(-0.19f, 0.f, 0.44f);
            ImVec2 jRKnee = Project3D(0.19f, 0.f, 0.44f);
            ImVec2 jLFoot = Project3D(-0.17f, 0.f, 0.90f);
            ImVec2 jRFoot = Project3D(0.17f, 0.f, 0.90f);

            // derive bbox from actual projected extremes (head top / foot bottom)
            ImVec2 jHeadTop = Project3D(0.00f, 0.f, -1.00f);
            ImVec2 jLFootBot = Project3D(-0.17f, 0.f, 1.00f);
            ImVec2 jRFootBot = Project3D(0.17f, 0.f, 1.00f);
            ImVec2 bmin = {
                std::min({ jLShoulder.x, jLElbow.x, jLWrist.x }) - 2.f,
                jHeadTop.y
            };
            ImVec2 bmax = {
                std::max({ jRShoulder.x, jRElbow.x, jRWrist.x }) + 2.f,
                std::max(jLFootBot.y, jRFootBot.y)
            };
            float  bh = bmax.y - bmin.y;
            float  bw = bmax.x - bmin.x;
            float  bcx = (bmin.x + bmax.x) * 0.5f;

            // helper: draw skeleton bone (with optional outline)
            auto DrawBone = [&](ImVec2 a, ImVec2 b, float thick) {
                if (V::skeleton_outline)
                    dl->AddLine(a, b, IM_COL32(0, 0, 0, 180), thick + 2.f);
                dl->AddLine(a, b, Col4(V::skeleton_color, 220), thick);
                };

            // ── tracer ───────────────────────────────────────────────────────
            if (V::tracer) {
                ImVec2 origin = { bcx, imax.y };
                ImVec2 target = { bcx, bmax.y };
                if (V::tracer_outline)
                    dl->AddLine(origin, target, IM_COL32(0, 0, 0, 160), V::tracer_thickness + 2.f);
                dl->AddLine(origin, target, Col4(V::tracer_color), V::tracer_thickness);
            }

            // ── offscreen arrow indicator ─────────────────────────────────────
            if (V::offscreen_arrows) {
                // draw a small triangular arrow on the left edge of the image
                // to represent how offscreen arrows look
                float ay = imin.y + ih * 0.5f;
                float ax = imin.x + 6.f;
                dl->AddTriangleFilled({ ax,    ay - 6.f }, { ax,    ay + 6.f },
                    { ax + 8.f, ay },
                    Col4(V::offscreen_arrows_color, 230));
            }

            // ── water ripple — static ground-plane ellipses at feet ──────────
            if (V::water_ripple) {
                float wx = bcx;
                float wy = bmax.y + bh * 0.025f;   // just below the feet
                float rw_base = bw * 0.28f;
                float rh_base = bh * 0.045f;
                constexpr int kSeg = 24;
                for (int ri = 0; ri < 3; ++ri) {
                    float scale = 1.f + ri * 0.55f;
                    int   alpha = 180 - ri * 50;
                    float rw = rw_base * scale;
                    float rh = rh_base * scale;
                    ImU32 wrc = Col4(V::water_ripple_color, alpha);
                    dl->PathClear();
                    for (int s = 0; s <= kSeg; ++s) {
                        float a = static_cast<float>(s) / kSeg * 6.28318f;
                        dl->PathLineTo({ wx + cosf(a) * rw, wy + sinf(a) * rh });
                    }
                    dl->PathStroke(wrc, ImDrawFlags_Closed, 1.2f);
                }
            }

            // ── box fill ─────────────────────────────────────────────────────
            if (V::box && V::box_fill) {
                const float* fc = V::box_fill_color;
                int fs = V::box_fill_style;
                if (fs == 1) {
                    // Corner to Corner: top opaque → bottom transparent
                    ImU32 cf = IM_COL32((int)(fc[0] * 255), (int)(fc[1] * 255), (int)(fc[2] * 255), (int)(fc[3] * 255));
                    ImU32 cn = IM_COL32((int)(fc[0] * 255), (int)(fc[1] * 255), (int)(fc[2] * 255), 0);
                    dl->AddRectFilledMultiColor(bmin, bmax, cf, cf, cn, cn);
                }
                else if (fs == 2) {
                    // Bottom to Top: bottom opaque → top transparent
                    ImU32 cf = IM_COL32((int)(fc[0] * 255), (int)(fc[1] * 255), (int)(fc[2] * 255), (int)(fc[3] * 255));
                    ImU32 cn = IM_COL32((int)(fc[0] * 255), (int)(fc[1] * 255), (int)(fc[2] * 255), 0);
                    dl->AddRectFilledMultiColor(bmin, bmax, cn, cn, cf, cf);
                }
                else {
                    dl->AddRectFilled(bmin, bmax,
                        IM_COL32((int)(fc[0] * 255), (int)(fc[1] * 255),
                            (int)(fc[2] * 255), (int)(fc[3] * 255 * 0.5f)));
                }
            }

            // ── box outline ───────────────────────────────────────────────────
            if (V::box) {
                dl->AddRect(bmin, bmax, Col4(V::box_color), 0.f, 0, 1.5f);
            }

            // ── skeleton ─────────────────────────────────────────────────────
            if (V::skeleton) {
                float t = 1.3f;
                // spine
                DrawBone(jNeck, jHip, t);
                // arms
                DrawBone(jLShoulder, jNeck, t);
                DrawBone(jRShoulder, jNeck, t);
                DrawBone(jLShoulder, jLElbow, t);
                DrawBone(jRShoulder, jRElbow, t);
                DrawBone(jLElbow, jLWrist, t);
                DrawBone(jRElbow, jRWrist, t);
                // legs
                DrawBone(jLHip, jLKnee, t);
                DrawBone(jRHip, jRKnee, t);
                DrawBone(jLKnee, jLFoot, t);
                DrawBone(jRKnee, jRFoot, t);
            }

            // ── head dot ─────────────────────────────────────────────────────
            if (V::headdot) {
                // radius = half the projected head height (Z-up: neck is below head)
                ImVec2 jHeadBot = Project3D(0.f, 0.f, -0.63f);
                float r = std::max(4.f, (jHeadBot.y - jHeadTop.y) * 0.5f);
                if (V::headdot_fill)
                    dl->AddCircleFilled(jHead, r, Col4(V::headdot_color, 220));
                if (V::headdot_outline)
                    dl->AddCircle(jHead, r + 1.5f, Col4(V::headdot_outline_color, 230), 20, 2.f);
                dl->AddCircle(jHead, r, Col4(V::headdot_color, 230), 20,
                    V::headdot_thickness);
            }

            // ── health bar (left of box) ──────────────────────────────────────
            if (V::healthbar) {
                float bar_x = bmin.x - 5.f;
                float bar_w = 3.5f;
                float hp_frac = 0.75f;  // 75% for preview
                float hp_top = bmin.y + bh * (1.f - hp_frac);
                dl->AddRectFilled({ bar_x - bar_w, bmin.y }, { bar_x, bmax.y },
                    IM_COL32(20, 20, 20, 180));
                if (V::gradient_healthbar) {
                    ImU32 cs = Col4(V::gradient_healthbar_color_start, 220);
                    ImU32 ce = Col4(V::gradient_healthbar_color_end, 220);
                    dl->AddRectFilledMultiColor(
                        { bar_x - bar_w, hp_top }, { bar_x, bmax.y },
                        cs, cs, ce, ce);  // top=start color, bottom=end color
                }
                else {
                    dl->AddRectFilled({ bar_x - bar_w, hp_top }, { bar_x, bmax.y },
                        Col4(V::healthbar_color, 220));
                }
            }

            // ── armor bar (right of box) ──────────────────────────────────────
            if (V::armorbar) {
                float bar_x = bmax.x + 2.f;
                float bar_w = 3.5f;
                float ar_frac = 0.50f;
                float ar_top = bmin.y + bh * (1.f - ar_frac);
                dl->AddRectFilled({ bar_x, bmin.y }, { bar_x + bar_w, bmax.y },
                    IM_COL32(20, 20, 20, 180));
                dl->AddRectFilled({ bar_x, ar_top }, { bar_x + bar_w, bmax.y },
                    Col4(V::armorbar_color, 220));
            }

            // ── chams outline ─────────────────────────────────────────────────
            if (V::chams && V::chams_outline_enabled) {
                dl->AddRect({ bmin.x - 2.f, bmin.y - 2.f },
                    { bmax.x + 2.f, bmax.y + 2.f },
                    Col4(V::chams_outline_color), 0.f, 0, 2.f);
            }

            // ── name tag (above box) ──────────────────────────────────────────
            if (V::name) {
                const char* label = "Tung Tung";
                ImU32 nc = V::blend
                    ? Col4(V::name_color_blend_start, 230)
                    : Col4(V::name_color, 230);
                ImVec2 ts = ImGui::CalcTextSize(label);
                float  tx = bcx - ts.x * 0.5f;
                float  ty = bmin.y - ts.y - 2.f;
                dl->AddText({ tx, ty }, nc, label);
            }

            // ── tool ─────────────────────────────────────────────────────────
            if (V::tool) {
                const char* tool_str = "[Sword]";
                ImVec2 ts = ImGui::CalcTextSize(tool_str);
                float  ty = bmin.y - ts.y * (V::name ? 2.3f : 1.2f) - 2.f;
                dl->AddText({ bcx - ts.x * 0.5f, ty }, Col4(V::tool_color, 220), tool_str);
            }

            // ── health % ─────────────────────────────────────────────────────
            if (V::health_percent) {
                dl->AddText({ bmin.x, bmax.y + 2.f },
                    Col4(V::health_percent_color), "75%");
            }

            // ── distance ─────────────────────────────────────────────────────
            if (V::distance) {
                const char* dist_str = "10 studs";
                ImVec2 ts = ImGui::CalcTextSize(dist_str);
                float  ty = bmax.y + (V::health_percent ? 14.f : 2.f);
                dl->AddText({ bcx - ts.x * 0.5f, ty },
                    Col4(V::distance_color), dist_str);
            }

            // ── flags ─────────────────────────────────────────────────────────
            if (V::flags) {
                const char* flag_lines[] = { "CROUCHING", "RUNNING", "JUMPING" };
                float fy = bmin.y;
                for (const char* fl : flag_lines) {
                    dl->AddText({ bmax.x + 4.f, fy },
                        Col4(V::flags_state_colour, 210), fl);
                    fy += 13.f;
                }
            }

        }
        else {
            ImVec2 avail = ImGui::GetContentRegionAvail();
            ImVec2 ts = ImGui::CalcTextSize("unavailable");
            ImGui::SetCursorPos({ (avail.x - ts.x) * 0.5f,
                                  (avail.y - ts.y) * 0.5f });
            ImGui::TextDisabled("unavailable");
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

// ─── Cleanup ─────────────────────────────────────────────────────────────────
void EspPreview3D::Cleanup()
{
    if (!s_ready) return;
    s_ready = false;

    auto rel = [](auto*& p) { if (p) { p->Release(); p = nullptr; } };
    rel(s_blend);
    rel(s_dss);
    rel(s_rs);
    rel(s_layout);
    rel(s_ps);
    rel(s_vs);
    rel(s_cb);
    rel(s_ib);
    rel(s_vb);
    rel(s_ds_view);
    rel(s_ds_tex);
    rel(s_rt_srv);
    rel(s_rt_view);
    rel(s_rt_tex);
}