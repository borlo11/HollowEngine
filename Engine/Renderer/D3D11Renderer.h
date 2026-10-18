#pragma once

#include "Engine/Assets/ImageData.h"
#include "Engine/Assets/MeshData.h"
#include "Engine/Renderer/ColoredVertex.h"
#include "Engine/Renderer/FrameMatrices.h"
#include "Engine/Renderer/IndexBuffer.h"
#include "Engine/Renderer/Lighting.h"
#include "Engine/Renderer/Material.h"
#include "Engine/Renderer/Mesh.h"
#include "Engine/Renderer/RenderHandles.h"
#include "Engine/Renderer/RenderItem.h"
#include "Engine/Renderer/ShaderConstants.h"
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
    // Uploads CPU mesh data (an imported model part, say) as an immutable indexed mesh. The data is
    // validated first (ValidateMeshData: counts and limits, every index below the vertex count,
    // finite attributes) and std::invalid_argument carries the reason - no Direct3D resource is
    // created for a mesh that would not draw correctly. Throws std::runtime_error if Direct3D
    // rejects the buffers.
    [[nodiscard]] MeshHandle CreateMesh(const MeshData& mesh);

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
    // enums or specular parameters (see ValidateSpecular), or a texture created by another
    // renderer/device. A material without specular parameters is matte.
    [[nodiscard]] MaterialHandle CreateMaterial(
        DirectX::XMFLOAT4 baseColor = {1.0f, 1.0f, 1.0f, 1.0f},
        TextureHandle texture = {}, TextureSampling sampling = {}, SpecularParams specular = {});

    [[nodiscard]] float AspectRatio() const;
    // Draws and presents one frame. Throws std::invalid_argument, before touching the GPU, for
    // invalid items, a non-finite or non-invertible view matrix, or invalid lighting. The default
    // lighting is "unlit" (white ambient, no lights), which reproduces the colors exactly as
    // authored; the camera position used for specular highlights is derived from `frame.view`.
    [[nodiscard]] bool RenderFrame(const std::array<float, 4>& clearColor,
        std::span<const RenderItem> items = {}, const FrameMatrices& frame = {},
        const FrameLighting& lighting = {});

private:
    friend struct RendererTestAccess;

    void Check(HRESULT result, std::string_view operation) const;
    void CreateRenderTarget();
    void CreateColorPipeline();
    void CreateDefaultTextures();
    void ValidateItems(std::span<const RenderItem> items) const;
    void ValidateTextureOwnership(const TextureHandle& texture) const;
    // Validates the frame matrices and lighting and packs the per-frame constants (throws
    // std::invalid_argument). Called before any GPU work so a rejected frame changes nothing.
    [[nodiscard]] static FrameConstants PrepareFrameConstants(const FrameMatrices& frame,
        const FrameLighting& lighting);
    void DrawFrame(const std::array<float, 4>& clearColor,
        std::span<const RenderItem> items, const FrameMatrices& frame,
        const FrameConstants& frameConstants);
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
    Microsoft::WRL::ComPtr<ID3D11Buffer> objectBuffer_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> materialBuffer_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> frameBuffer_;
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
