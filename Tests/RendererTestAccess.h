#pragma once

#include "Engine/Renderer/D3D11Renderer.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <vector>
#include <span>

namespace hollow {

struct CapturedFrame {
    UINT width;
    UINT height;
    std::vector<std::uint8_t> rgba;
};

// Test-only readback of the renderer's actual GPU render target.
struct RendererTestAccess {
    static CapturedFrame Capture(D3D11Renderer& renderer,
            const std::array<float, 4>& clearColor,
            std::span<const RenderItem> items = {}, const FrameMatrices& matrices = {},
            const FrameLighting& lighting = {}) {
        // The same validation and draw path as RenderFrame, stopping before Present can discard
        // the flip-buffer contents.
        renderer.ValidateItems(items);
        const FrameConstants frameConstants = D3D11Renderer::PrepareFrameConstants(matrices, lighting);
        renderer.DrawFrame(clearColor, items, matrices, frameConstants);
        Microsoft::WRL::ComPtr<ID3D11Resource> resource;
        renderer.renderTarget_->GetResource(resource.GetAddressOf());
        Microsoft::WRL::ComPtr<ID3D11Texture2D> source;
        renderer.Check(resource.As(&source), "Test render target texture query");

        D3D11_TEXTURE2D_DESC description{};
        source->GetDesc(&description);
        if (description.Format != DXGI_FORMAT_R8G8B8A8_UNORM
                || description.SampleDesc.Count != 1
                || description.MipLevels != 1 || description.ArraySize != 1) {
            throw std::runtime_error("Unexpected render target format for GPU readback.");
        }
        description.Usage = D3D11_USAGE_STAGING;
        description.BindFlags = 0;
        description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        description.MiscFlags = 0;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
        renderer.Check(renderer.device_->CreateTexture2D(&description, nullptr,
            staging.GetAddressOf()), "Test readback staging texture creation");
        renderer.context_->CopyResource(staging.Get(), source.Get());

        D3D11_MAPPED_SUBRESOURCE mapped{};
        renderer.Check(renderer.context_->Map(staging.Get(), 0, D3D11_MAP_READ,
            0, &mapped), "Test GPU readback map");
        struct UnmapGuard {
            ID3D11DeviceContext* context;
            ID3D11Resource* resource;
            ~UnmapGuard() { context->Unmap(resource, 0); }
        } guard{renderer.context_.Get(), staging.Get()};

        const auto rowBytes = static_cast<std::size_t>(description.Width) * 4;
        CapturedFrame captured{description.Width, description.Height,
            std::vector<std::uint8_t>(rowBytes * description.Height)};
        const auto* pixels = static_cast<const std::uint8_t*>(mapped.pData);
        for (UINT y = 0; y < description.Height; ++y) {
            std::memcpy(captured.rgba.data() + rowBytes * y,
                pixels + static_cast<std::size_t>(mapped.RowPitch) * y, rowBytes);
        }
        return captured;
    }
};

} // namespace hollow
