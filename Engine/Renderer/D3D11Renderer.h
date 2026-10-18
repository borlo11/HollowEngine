#pragma once

#include "Engine/Assets/ImageData.h"
#include "Engine/Renderer/ColoredVertex.h"
#include "Engine/Renderer/FrameMatrices.h"
#include "Engine/Renderer/IndexBuffer.h"
#include "Engine/Renderer/Material.h"
#include "Engine/Renderer/Mesh.h"
#include "Engine/Renderer/RenderHandles.h"
#include "Engine/Renderer/RenderItem.h"
#include "Engine/Renderer/RenderTransform.h"
#include "Engine/Renderer/Texture.h"
#include "Engine/Renderer/TextureTypes.h"
#include "Engine/Renderer/VertexBuffer.h"

#include <SDL3/SDL_video.h>

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <array>
#include <span>
#include <string_view>
#include <cstdint>

namespace hollow {

class Logger;

class D3D11Renderer final {
public:
    // The SDL window and logger must outlive the renderer; use on the main thread.
    D3D11Renderer(Logger& logger, SDL_Window* window);
    ~D3D11Renderer() noexcept;

    D3D11Renderer(const D3D11Renderer&) = delete;
    D3D11Renderer& operator=(const D3D11Renderer&) = delete;
    D3D11Renderer(D3D11Renderer&&) = delete;
    D3D11Renderer& operator=(D3D11Renderer&&) = delete;

    [[nodiscard]] VertexBuffer CreateVertexBuffer(std::span<const ColoredVertex> vertices);
    [[nodiscard]] IndexBuffer CreateIndexBuffer(std::span<const std::uint32_t> indices);
    [[nodiscard]] MeshHandle CreateMesh(VertexBuffer&& vertices);
    [[nodiscard]] MeshHandle CreateMesh(VertexBuffer&& vertices, IndexBuffer&& indices);

    // Uploads a decoded image as an immutable texture. The mip chain is generated on the CPU
    // (see BuildMipChain); sRGB textures use an *_SRGB format so filtering happens in linear
    // light. Throws std::invalid_argument for an invalid ImageData (use LoadImageFile/MakeImage
    // to validate untrusted pixels) and std::runtime_error if Direct3D rejects the resource.
    [[nodiscard]] TextureHandle CreateTexture(const ImageData& image,
        const TextureOptions& options = {});
    // One-pixel sRGB texture (solid albedo color).
    [[nodiscard]] TextureHandle CreateSolidTexture(std::array<std::uint8_t, 4> rgba);
    // Engine-owned, deterministic "missing texture" image (magenta/black checker). The same
    // handle is returned on every call; used wherever a texture failed to load.
    [[nodiscard]] const TextureHandle& FallbackTexture() const noexcept { return fallbackTexture_; }

    // Throws std::invalid_argument for non-finite or negative colors, out-of-range sampling
    // enums, or a texture created by another renderer/device.
    [[nodiscard]] MaterialHandle CreateMaterial(
        DirectX::XMFLOAT4 baseColor = {1.0f, 1.0f, 1.0f, 1.0f},
        TextureHandle texture = {}, TextureSampling sampling = {});

    [[nodiscard]] float AspectRatio() const;
    [[nodiscard]] bool RenderFrame(const std::array<float, 4>& clearColor,
        std::span<const RenderItem> items = {}, const FrameMatrices& frame = {});

private:
    friend struct RendererTestAccess;

    void Check(HRESULT result, std::string_view operation) const;
    void CreateRenderTarget();
    void CreateColorPipeline();
    void CreateDefaultTextures();
    void ValidateItems(std::span<const RenderItem> items) const;
    void ValidateTextureOwnership(const TextureHandle& texture) const;
    void DrawFrame(const std::array<float, 4>& clearColor,
        std::span<const RenderItem> items, const FrameMatrices& frame);
    void Resize(UINT width, UINT height);

    static constexpr std::size_t kSamplerFilterCount = 4;
    static constexpr std::size_t kSamplerAddressCount = 2;

    Logger& logger_;
    SDL_Window* window_;
    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> swapChain_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> renderTarget_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> depthTexture_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilView> depthStencilView_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> depthStencilState_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> transformBuffer_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> materialBuffer_;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> vertexShader_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> pixelShader_;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> inputLayout_;
    std::array<Microsoft::WRL::ComPtr<ID3D11SamplerState>,
        kSamplerFilterCount * kSamplerAddressCount> samplers_;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> rasterizerState_;
    TextureHandle whiteTexture_;
    TextureHandle fallbackTexture_;
    UINT width_ = 0;
    UINT height_ = 0;
    bool occluded_ = false;
};

} // namespace hollow
