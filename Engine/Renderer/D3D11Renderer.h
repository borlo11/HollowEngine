#pragma once

#include "Engine/Assets/ImageData.h"
#include "Engine/Core/Result.h"
#include "Engine/Assets/MeshData.h"
#include "Engine/Renderer/ColoredVertex.h"
#include "Engine/Renderer/FrameMatrices.h"
#include "Engine/Renderer/GpuProfiler.h"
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
#include <vector>
#include <string_view>
#include <cstdint>

namespace hollow {

class Logger;

struct PostProcessSettings {
    bool enabled = false;
    float exposure = 0.0f;
    float contrast = 1.0f;
    bool antiAliasing = false;
};

[[nodiscard]] Result<void> ValidatePostProcessSettings(const PostProcessSettings& settings);

struct RendererStats {
    std::size_t submittedItems = 0;
    std::size_t visibleItems = 0;
    std::size_t culledItems = 0;
    std::size_t shadowItems = 0;
    std::uint64_t colorDrawCalls = 0;
    std::uint64_t shadowDrawCalls = 0;
    std::uint64_t colorTriangles = 0;
    std::uint64_t shadowTriangles = 0;
    std::size_t blendedItems = 0; // visible alphaBlend items, drawn last and far to near
    GpuTimings gpu{};
    double cpuDrawMs = 0;
    double cpuPresentMs = 0;
    unsigned presentSyncInterval = 0;
};

class D3D11Renderer final {
public:
    // The SDL window and logger must outlive the renderer; use on the main thread.
    D3D11Renderer(Logger& logger, SDL_Window* window, bool vsync = true);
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
    // renderer/device. Normal maps must be uploaded with ColorSpace::Linear; normalStrength must
    // be finite and non-negative (0 disables the map, 1 preserves its authored slope). A material
    // without specular parameters is matte. No normal map leaves the existing lighting unchanged.
    [[nodiscard]] MaterialHandle CreateMaterial(
        DirectX::XMFLOAT4 baseColor = {1.0f, 1.0f, 1.0f, 1.0f},
        TextureHandle texture = {}, TextureSampling sampling = {}, SpecularParams specular = {},
         TextureHandle normalMap = {}, float normalStrength = 1.0f, SurfaceSettings surface = {},
         PbrSettings pbr = {});

    void SetGpuTimingEnabled(bool enabled) { gpuProfiler_.Enable(device_.Get(), enabled); }
    void PollGpuTimings() { gpuProfiler_.Poll(context_.Get()); }
    [[nodiscard]] std::size_t ConsumeGpuTimings(std::span<GpuTimings> output) noexcept { return gpuProfiler_.ConsumeCompleted(output); }
    [[nodiscard]] GpuProfilerStats GpuTimingStatistics() const noexcept { return gpuProfiler_.Statistics(); }
    [[nodiscard]] std::uint64_t CurrentGpuFrameId() const noexcept { return gpuProfiler_.CurrentFrameId(); }
    [[nodiscard]] const RendererStats& Stats() const noexcept { return stats_; }
    void SetFrustumCullingEnabled(bool enabled) noexcept { frustumCullingEnabled_ = enabled; }

    [[nodiscard]] float AspectRatio() const;
    [[nodiscard]] PostProcessSettings PostProcess() const noexcept { return postProcess_; }
    [[nodiscard]] Result<void> SetPostProcess(const PostProcessSettings& settings);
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
    void CreateSkyResources();
    void DestroySkyResources() noexcept;
    void RenderSky();
    void CreateDefaultTextures();
    // Creates the shadow map, its views, rasterizer state, constant buffer, shaders and input layouts (the
    // comparison sampler belongs to the color pipeline, see shadowSampler_).
    // Throws like the other Create* functions; the constructor catches it, releases whatever was created
    // (DestroyShadowResources) and carries on without shadows.
    void CreateShadowResources();
    void CreatePostProcessResources();
    void DestroyPostProcessResources() noexcept;
    void RenderPostProcess();
    void BindMaterial(const RenderItem& item);
    void DestroyShadowResources() noexcept;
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

    // The consecutive items of a frame that share a mesh and a material form one group. An indexed group of
    // two or more items is drawn with one instanced call (its per-instance data is the range
    // [instanceOffset, instanceOffset + count) of the frame's instance buffer); every other item is drawn
    // on its own. The shadow pass and the color pass walk the same groups.
    struct DrawGroup {
        std::size_t first = 0;
        std::size_t count = 0;
        UINT instanceOffset = 0;
        bool instanced = false;
    };
    void BuildDrawGroups(std::span<const RenderItem> items);
    // Writes the per-instance data of every instanced group into the instance buffer with one Map, growing
    // the buffer first if needed.
    void UploadInstances(std::span<const RenderItem> items, const DirectX::XMMATRIX& viewProjection);
    // Draws every item into the shadow map with the light matrix of `frameConstants` (depth only).
    void RenderShadowPass(std::span<const RenderItem> items, const FrameConstants& frameConstants);

    static constexpr std::size_t kSamplerFilterCount = 4;
    static constexpr std::size_t kSamplerAddressCount = 2;

    Logger& logger_;
    SDL_Window* window_;
    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> swapChain_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> renderTarget_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> depthTexture_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> postTexture_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> postRenderTarget_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> postResourceView_;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> postSampler_;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> postRasterizerState_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilView> depthStencilView_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> depthStencilState_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> transparentDepthState_; // depth test, no writes
    Microsoft::WRL::ComPtr<ID3D11BlendState> alphaBlendState_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> shadowTexture_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilView> shadowDepthView_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> shadowResourceView_;
    // The shadow lookup's comparison sampler (s1). Part of the color pipeline, not of the optional shadow
    // resources: the lit pixel shader declares it in every frame.
    Microsoft::WRL::ComPtr<ID3D11SamplerState> shadowSampler_;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> shadowRasterizerState_;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> twoSidedRasterizerState_;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> twoSidedShadowRasterizerState_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> shadowPixelShader_;
    UINT shadowResolution_ = kShadowMapResolution;
    Microsoft::WRL::ComPtr<ID3D11Buffer> objectBuffer_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> instanceBuffer_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> shadowBuffer_;      // b3 of the shadow pass: the light's view-projection
    UINT instanceCapacity_ = 0;
    std::vector<DrawGroup> drawGroups_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> materialBuffer_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> pbrMaterialBuffer_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> frameBuffer_;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> vertexShader_;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> instancedVertexShader_;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> shadowVertexShader_;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> shadowInstancedVertexShader_;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> instancedInputLayout_;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> shadowInputLayout_;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> shadowInstancedInputLayout_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> pixelShader_;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> postVertexShader_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> postPixelShader_;
    // Separate from optional post-processing: an outdoor sky remains available even when
    // the scene post-process texture could not be created, and survives target resizes.
    Microsoft::WRL::ComPtr<ID3D11VertexShader> skyVertexShader_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> skyPixelShader_;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> skyRasterizerState_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> skyDepthState_;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> postInputLayout_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> postBuffer_;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> inputLayout_;
    std::array<Microsoft::WRL::ComPtr<ID3D11SamplerState>,
        kSamplerFilterCount * kSamplerAddressCount> samplers_;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> rasterizerState_;
    TextureHandle whiteTexture_;
    TextureHandle fallbackTexture_;
    UINT width_ = 0;
    UINT height_ = 0;
    bool occluded_ = false;
    bool vsync_ = true;
    // True while the shadow resources exist. When false (creation failed) every frame is drawn without shadows.
    bool shadowsAvailable_ = false;
    bool postProcessAvailable_ = false;
    bool skyAvailable_ = false;
    PostProcessSettings postProcess_{};
    GpuProfiler gpuProfiler_;
    RendererStats stats_{};
    bool frustumCullingEnabled_ = false;
    std::vector<RenderItem> visibleItems_;
    std::vector<RenderItem> shadowItems_;
    std::vector<RenderItem> orderedItems_;  // opaque items, then blended ones far to near
    std::vector<RenderItem> opaqueCasters_; // shadow casters without blended surfaces
};

} // namespace hollow
