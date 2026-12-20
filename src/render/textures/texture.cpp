#include "texture.h"

#include <climits>

#include "../../../ext/imgui/stb_image.h"

// Self-contained image -> DX11 texture loader (no d3dx11_43.dll dependency).
// Decodes PNG/JPG/etc. via stb_image (already linked in stb_image_impl.cpp).
ID3D11ShaderResourceView* D3D11CreateTextureFromBytes(
    ID3D11Device* pDevice,
    LPCVOID pSrcData,
    SIZE_T SrcDataSize
)
{
    if (!pDevice || !pSrcData || SrcDataSize == 0 || SrcDataSize > static_cast<SIZE_T>(INT_MAX))
        return nullptr;

    int width = 0, height = 0, channels = 0;
    unsigned char* pixels = stbi_load_from_memory(
        static_cast<const unsigned char*>(pSrcData),
        static_cast<int>(SrcDataSize),
        &width, &height, &channels, 4);
    if (!pixels || width <= 0 || height <= 0)
    {
        if (pixels)
            stbi_image_free(pixels);
        return nullptr;
    }

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = static_cast<UINT>(width);
    desc.Height = static_cast<UINT>(height);
    desc.MipLevels = 0;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;

    ID3D11Texture2D* texture = nullptr;
    HRESULT hr = pDevice->CreateTexture2D(&desc, nullptr, &texture);
    if (FAILED(hr) || !texture)
    {
        stbi_image_free(pixels);
        return nullptr;
    }

    ID3D11ShaderResourceView* view = nullptr;
    hr = pDevice->CreateShaderResourceView(texture, nullptr, &view);
    if (SUCCEEDED(hr) && view)
    {
        ID3D11DeviceContext* context = nullptr;
        pDevice->GetImmediateContext(&context);
        if (context)
        {
            context->UpdateSubresource(texture, 0, nullptr, pixels,
                static_cast<UINT>(width * 4), 0);
            context->GenerateMips(view);
            context->Release();
            context = nullptr;
        }
        else
        {
            view->Release();
            view = nullptr;
        }
    }

    stbi_image_free(pixels);
    texture->Release();

    return (SUCCEEDED(hr) && view) ? view : nullptr;
}
