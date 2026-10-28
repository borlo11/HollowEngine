#include "Engine/Renderer/D3D11Renderer.h"

#include "Engine/Assets/MipChain.h"
#include "Engine/Core/Logger.h"
#include "Engine/Renderer/LightingMath.h"
#include "Engine/Renderer/Visibility.h"

#include "ColoredVertexShader.h"
#include "InstancedVertexShader.h"
#include "ShadowVertexShader.h"
#include "ShadowInstancedVertexShader.h"
#include "ShadowPixelShader.h"
#include "PostProcessVertexShader.h"
#include "PostProcessPixelShader.h"
#include "ColoredPixelShader.h"
#include "SkyPixelShader.h"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_properties.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iterator>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

namespace hollow {
namespace {

// Matches PostData in PostProcessPixel.hlsl. Appended AA settings preserve all existing
// exposure/contrast aggregate call sites and the disabled shader path.
struct PostConstants {
    float exposure = 0.0f;
    float contrast = 1.0f;
    std::array<float, 2> texelSize{};
    std::uint32_t antiAliasing = 0;
    std::array<float, 3> padding{};
};
static_assert(sizeof(PostConstants) == 32);
static_assert(offsetof(PostConstants, texelSize) == 8);
static_assert(offsetof(PostConstants, antiAliasing) == 16);

std::string HexResult(HRESULT result) {
    std::ostringstream output;
    output << "0x" << std::uppercase << std::hex << std::setfill('0')
           << std::setw(8) << static_cast<std::uint32_t>(result);
    return output.str();
}

std::string ToUtf8(const wchar_t* text) {
    const int length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
        text, -1, nullptr, 0, nullptr, nullptr);
    if (length == 0) {
        throw std::runtime_error("GPU name conversion failed (Win32 error "
            + std::to_string(GetLastError()) + ").");
    }

    std::string result(static_cast<std::size_t>(length), '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1,
            result.data(), length, nullptr, nullptr) == 0) {
        throw std::runtime_error("GPU name conversion failed (Win32 error "
            + std::to_string(GetLastError()) + ").");
    }
    result.pop_back();
    return result;
}

// Per-vertex elements of ColoredVertex (slot 0), shared by the color and the shadow input layouts.
std::array<D3D11_INPUT_ELEMENT_DESC, 4> VertexElements() {
    return {{
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,
            static_cast<UINT>(offsetof(ColoredVertex, position)), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0,
            static_cast<UINT>(offsetof(ColoredVertex, color)), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0,
            static_cast<UINT>(offsetof(ColoredVertex, uv)), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,
            static_cast<UINT>(offsetof(ColoredVertex, normal)), D3D11_INPUT_PER_VERTEX_DATA, 0}
    }};
}

// The same plus the per-instance stream (slot 1: world-view-projection, world, normal matrix).
std::array<D3D11_INPUT_ELEMENT_DESC, 16> InstancedElements() {
    const auto vertex = VertexElements();
    return {{
        vertex[0], vertex[1], vertex[2], vertex[3],
        {"INSTANCE_WVP", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INSTANCE_WVP", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INSTANCE_WVP", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INSTANCE_WVP", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INSTANCE_WORLD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 64, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INSTANCE_WORLD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 80, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INSTANCE_WORLD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 96, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INSTANCE_WORLD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 112, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INSTANCE_NORMAL", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 128, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INSTANCE_NORMAL", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 144, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INSTANCE_NORMAL", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 160, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"INSTANCE_NORMAL", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 176, D3D11_INPUT_PER_INSTANCE_DATA, 1}
    }};
}

// Instanced batches larger than this (in total, per frame) are refused before any GPU work: 192 bytes each.
constexpr std::size_t kMaxInstancesPerFrame = 500'000;

constexpr std::size_t SamplerIndex(const TextureSampling& sampling) noexcept {
    return static_cast<std::size_t>(sampling.filter) * 2 + static_cast<std::size_t>(sampling.address);
}

bool IsValidSampling(const TextureSampling& sampling) noexcept {
    return static_cast<unsigned>(sampling.filter) <= static_cast<unsigned>(TextureFilter::Anisotropic)
        && static_cast<unsigned>(sampling.address) <= static_cast<unsigned>(TextureAddress::Clamp);
}

} // namespace

Result<void> ValidatePostProcessSettings(const PostProcessSettings& settings) {
    if (!std::isfinite(settings.exposure) || settings.exposure < -8.0f || settings.exposure > 8.0f) return MakeError(ErrorCode::InvalidArgument, "Post-process exposure must be finite in [-8, 8].");
    if (!std::isfinite(settings.contrast) || settings.contrast < 0.0f || settings.contrast > 4.0f) return MakeError(ErrorCode::InvalidArgument, "Post-process contrast must be finite in [0, 4].");
    return {};
}

D3D11Renderer::D3D11Renderer(Logger& logger, SDL_Window* window, bool vsync)
    : logger_(logger), window_(window), vsync_(vsync) {
    if (!window_) {
        throw std::invalid_argument("Direct3D 11 requires an SDL window.");
    }

    const SDL_PropertiesID properties = SDL_GetWindowProperties(window_);
    if (properties == 0) {
        throw std::runtime_error("Cannot read SDL window properties: "
            + std::string(SDL_GetError()));
    }
    const auto hwnd = static_cast<HWND>(SDL_GetPointerProperty(properties,
        SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    if (!hwnd) {
        throw std::runtime_error("Direct3D 11 requires a Win32 SDL window (HWND missing).");
    }

    int width = 0;
    int height = 0;
    if (!SDL_GetWindowSizeInPixels(window_, &width, &height)) {
        throw std::runtime_error("Cannot read SDL window pixel size: "
            + std::string(SDL_GetError()));
    }
    if (width <= 0 || height <= 0) {
        throw std::runtime_error("Direct3D 11 requires a nonzero initial window size.");
    }
    width_ = static_cast<UINT>(width);
    height_ = static_cast<UINT>(height);

    constexpr D3D_FEATURE_LEVEL levels[] = {
        D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0
    };
    D3D_FEATURE_LEVEL featureLevel = D3D_FEATURE_LEVEL_11_0;
    UINT deviceFlags = 0;
#ifndef NDEBUG
    deviceFlags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
    const auto createDevice = [&](UINT flags) {
        return D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
            flags, levels, static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION,
            device_.ReleaseAndGetAddressOf(), &featureLevel,
            context_.ReleaseAndGetAddressOf());
    };
    HRESULT result = createDevice(deviceFlags);
    if (result == DXGI_ERROR_SDK_COMPONENT_MISSING
            && (deviceFlags & D3D11_CREATE_DEVICE_DEBUG) != 0) {
        logger_.Info("Direct3D debug layer unavailable; retrying without it.");
        deviceFlags &= ~D3D11_CREATE_DEVICE_DEBUG;
        result = createDevice(deviceFlags);
    }
    Check(result, "D3D11CreateDevice (hardware, feature level >= 11.0)");

    Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDevice;
    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    Microsoft::WRL::ComPtr<IDXGIFactory2> factory;
    Check(device_.As(&dxgiDevice), "QueryInterface IDXGIDevice");
    Check(dxgiDevice->GetAdapter(adapter.GetAddressOf()), "IDXGIDevice::GetAdapter");
    Check(adapter->GetParent(IID_PPV_ARGS(factory.GetAddressOf())),
        "IDXGIAdapter::GetParent IDXGIFactory2");

    DXGI_ADAPTER_DESC adapterDescription{};
    Check(adapter->GetDesc(&adapterDescription), "IDXGIAdapter::GetDesc");
    logger_.Info("Direct3D 11 hardware device: " + ToUtf8(adapterDescription.Description)
        + "; feature level " + (featureLevel == D3D_FEATURE_LEVEL_11_1 ? "11.1" : "11.0")
        + "; debug layer "
        + ((deviceFlags & D3D11_CREATE_DEVICE_DEBUG) != 0 ? "enabled." : "disabled."));

    DXGI_SWAP_CHAIN_DESC1 description{};
    description.Width = width_;
    description.Height = height_;
    description.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    description.SampleDesc.Count = 1;
    description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    description.BufferCount = 2;
    description.Scaling = DXGI_SCALING_STRETCH;
    description.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    description.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    Check(factory->CreateSwapChainForHwnd(device_.Get(), hwnd, &description,
        nullptr, nullptr, swapChain_.GetAddressOf()), "IDXGIFactory2::CreateSwapChainForHwnd");
    Check(factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER),
        "IDXGIFactory2::MakeWindowAssociation");
    CreateRenderTarget();
    CreateColorPipeline();
    try {
        CreateSkyResources();
    } catch (const std::exception& error) {
        DestroySkyResources();
        logger_.Warning(std::string("Procedural sky is unavailable: ") + error.what());
    }
    try { CreatePostProcessResources(); } catch (const std::exception& error) { logger_.Warning(std::string("Post-process unavailable: ") + error.what()); DestroyPostProcessResources(); }
    try {
        CreateShadowResources();
    } catch (const std::exception& error) {
        // Shadows are optional: without them every frame is simply lit as before.
        DestroyShadowResources();
        logger_.Warning(std::string("Directional shadows are unavailable: ") + error.what());
    }
    CreateDefaultTextures();
    logger_.Info("Direct3D 11 renderer created: " + std::to_string(width_)
        + " x " + std::to_string(height_) + "; VSync " + (vsync_ ? "enabled." : "disabled."));
}

void D3D11Renderer::CreateSkyResources() {
    Check(device_->CreateVertexShader(HollowPostProcessVertexShader, sizeof(HollowPostProcessVertexShader),
        nullptr, skyVertexShader_.GetAddressOf()), "Create sky fullscreen vertex shader");
    Check(device_->CreatePixelShader(HollowSkyPixelShader, sizeof(HollowSkyPixelShader),
        nullptr, skyPixelShader_.GetAddressOf()), "Create sky pixel shader");
    D3D11_RASTERIZER_DESC rasterizer{};
    rasterizer.FillMode = D3D11_FILL_SOLID;
    rasterizer.CullMode = D3D11_CULL_NONE;
    rasterizer.DepthClipEnable = TRUE;
    Check(device_->CreateRasterizerState(&rasterizer, skyRasterizerState_.GetAddressOf()),
        "Create sky rasterizer");
    D3D11_DEPTH_STENCIL_DESC depth{};
    depth.DepthEnable = FALSE;
    depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
    Check(device_->CreateDepthStencilState(&depth, skyDepthState_.GetAddressOf()), "Create sky depth state");
    skyAvailable_ = true;
}

void D3D11Renderer::DestroySkyResources() noexcept {
    skyAvailable_ = false;
    skyVertexShader_.Reset();
    skyPixelShader_.Reset();
    skyRasterizerState_.Reset();
    skyDepthState_.Reset();
}

void D3D11Renderer::RenderSky() {
    // Background pass: no depth testing or writes. The following color pass explicitly
    // restores its input layout and shaders, as well as the depth/rasterizer states here.
    context_->OMSetDepthStencilState(skyDepthState_.Get(), 0);
    context_->RSSetState(skyRasterizerState_.Get());
    context_->IASetInputLayout(nullptr);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context_->VSSetShader(skyVertexShader_.Get(), nullptr, 0);
    context_->PSSetShader(skyPixelShader_.Get(), nullptr, 0);
    context_->Draw(3, 0);
    context_->OMSetDepthStencilState(depthStencilState_.Get(), 0);
    context_->RSSetState(rasterizerState_.Get());
}

void D3D11Renderer::CreatePostProcessResources() {
    Check(device_->CreateVertexShader(HollowPostProcessVertexShader, sizeof(HollowPostProcessVertexShader), nullptr, postVertexShader_.GetAddressOf()), "Create post vertex shader");
    Check(device_->CreatePixelShader(HollowPostProcessPixelShader, sizeof(HollowPostProcessPixelShader), nullptr, postPixelShader_.GetAddressOf()), "Create post pixel shader");
    D3D11_BUFFER_DESC constant{}; constant.ByteWidth = sizeof(PostConstants); constant.Usage = D3D11_USAGE_DEFAULT; constant.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    Check(device_->CreateBuffer(&constant, nullptr, postBuffer_.GetAddressOf()), "Create post constants");
    D3D11_SAMPLER_DESC sampler{}; sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; sampler.MaxLOD = D3D11_FLOAT32_MAX;
    Check(device_->CreateSamplerState(&sampler, postSampler_.GetAddressOf()), "Create post sampler");
    D3D11_RASTERIZER_DESC rasterizer{};
    rasterizer.FillMode = D3D11_FILL_SOLID;
    rasterizer.CullMode = D3D11_CULL_NONE;
    rasterizer.DepthClipEnable = TRUE;
    Check(device_->CreateRasterizerState(&rasterizer, postRasterizerState_.GetAddressOf()), "Create post rasterizer");
    D3D11_TEXTURE2D_DESC desc{}; desc.Width=width_; desc.Height=height_; desc.MipLevels=1; desc.ArraySize=1; desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM; desc.SampleDesc.Count=1; desc.Usage=D3D11_USAGE_DEFAULT; desc.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
    Check(device_->CreateTexture2D(&desc,nullptr,postTexture_.GetAddressOf()),"Create post texture"); Check(device_->CreateRenderTargetView(postTexture_.Get(),nullptr,postRenderTarget_.GetAddressOf()),"Create post RTV"); Check(device_->CreateShaderResourceView(postTexture_.Get(),nullptr,postResourceView_.GetAddressOf()),"Create post SRV");
    postProcessAvailable_ = true;
}
void D3D11Renderer::DestroyPostProcessResources() noexcept { postProcessAvailable_=false; postTexture_.Reset(); postRenderTarget_.Reset(); postResourceView_.Reset(); postSampler_.Reset(); postRasterizerState_.Reset(); postVertexShader_.Reset(); postPixelShader_.Reset(); postBuffer_.Reset(); }
Result<void> D3D11Renderer::SetPostProcess(const PostProcessSettings& settings) { auto valid=ValidatePostProcessSettings(settings); if(!valid)return valid; postProcess_=settings; return {}; }
void D3D11Renderer::RenderPostProcess() {
    ID3D11RenderTargetView* target = renderTarget_.Get();
    context_->OMSetRenderTargets(1, &target, nullptr);

    D3D11_VIEWPORT viewport{};
    viewport.Width = static_cast<float>(width_);
    viewport.Height = static_cast<float>(height_);
    viewport.MaxDepth = 1.0f;
    context_->RSSetViewports(1, &viewport);
    context_->RSSetState(postRasterizerState_.Get());
    context_->IASetInputLayout(nullptr);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context_->VSSetShader(postVertexShader_.Get(), nullptr, 0);
    context_->PSSetShader(postPixelShader_.Get(), nullptr, 0);

    ID3D11ShaderResourceView* source = postResourceView_.Get();
    context_->PSSetShaderResources(0, 1, &source);
    ID3D11SamplerState* sampler = postSampler_.Get();
    context_->PSSetSamplers(0, 1, &sampler);
    PostConstants values;
    values.exposure = postProcess_.exposure;
    values.contrast = postProcess_.contrast;
    values.texelSize = {1.0f / static_cast<float>(width_), 1.0f / static_cast<float>(height_)};
    values.antiAliasing = postProcess_.antiAliasing ? 1u : 0u;
    context_->UpdateSubresource(postBuffer_.Get(), 0, nullptr, &values, 0, 0);
    ID3D11Buffer* buffer = postBuffer_.Get();
    context_->PSSetConstantBuffers(0, 1, &buffer);
    context_->Draw(3, 0);

    ID3D11ShaderResourceView* none = nullptr;
    context_->PSSetShaderResources(0, 1, &none);
    context_->OMSetRenderTargets(0, nullptr, nullptr);
    context_->RSSetState(rasterizerState_.Get());
}
// The shadow map is a fixed-size depth texture that does not depend on the window, so it is created once and
// survives every Resize; it is released with the renderer (or by DestroyShadowResources when its creation fails
// half-way).
void D3D11Renderer::CreateShadowResources() {
    Check(device_->CreatePixelShader(HollowShadowPixelShader, sizeof(HollowShadowPixelShader), nullptr,
        shadowPixelShader_.GetAddressOf()), "Create alpha-cutout shadow pixel shader");
    // Shaders and input layouts. The layouts are made from the shadow shaders' own bytecode (the elements are
    // the ones of the color pass, so the same vertex and instance buffers can be bound).
    Check(device_->CreateVertexShader(HollowShadowVertexShader, sizeof(HollowShadowVertexShader),
        nullptr, shadowVertexShader_.GetAddressOf()), "ID3D11Device::CreateVertexShader (shadow)");
    Check(device_->CreateVertexShader(HollowShadowInstancedVertexShader, sizeof(HollowShadowInstancedVertexShader),
        nullptr, shadowInstancedVertexShader_.GetAddressOf()), "ID3D11Device::CreateVertexShader (shadow, instanced)");
    const auto elements = VertexElements();
    Check(device_->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()),
        HollowShadowVertexShader, sizeof(HollowShadowVertexShader), shadowInputLayout_.GetAddressOf()),
        "ID3D11Device::CreateInputLayout (shadow)");
    const auto instancedElements = InstancedElements();
    Check(device_->CreateInputLayout(instancedElements.data(), static_cast<UINT>(instancedElements.size()),
        HollowShadowInstancedVertexShader, sizeof(HollowShadowInstancedVertexShader),
        shadowInstancedInputLayout_.GetAddressOf()), "ID3D11Device::CreateInputLayout (shadow, instanced)");

    D3D11_BUFFER_DESC lightMatrix{};
    lightMatrix.ByteWidth = sizeof(DirectX::XMFLOAT4X4);
    lightMatrix.Usage = D3D11_USAGE_DEFAULT;
    lightMatrix.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    Check(device_->CreateBuffer(&lightMatrix, nullptr, shadowBuffer_.GetAddressOf()),
        "ID3D11Device::CreateBuffer (shadow light matrix)");

    // One typeless 24-bit depth texture with a depth-stencil view for the shadow pass and a shader resource
    // view for the lit pixel shader (never bound at the same time: see DrawFrame).
    D3D11_TEXTURE2D_DESC texture{};
    texture.Width = shadowResolution_;
    texture.Height = shadowResolution_;
    texture.MipLevels = 1;
    texture.ArraySize = 1;
    texture.Format = DXGI_FORMAT_R24G8_TYPELESS;
    texture.SampleDesc.Count = 1;
    texture.Usage = D3D11_USAGE_DEFAULT;
    texture.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    Check(device_->CreateTexture2D(&texture, nullptr, shadowTexture_.GetAddressOf()),
        "ID3D11Device::CreateTexture2D (shadow map)");
    D3D11_DEPTH_STENCIL_VIEW_DESC depthView{};
    depthView.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    depthView.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    Check(device_->CreateDepthStencilView(shadowTexture_.Get(), &depthView, shadowDepthView_.GetAddressOf()),
        "ID3D11Device::CreateDepthStencilView (shadow map)");
    D3D11_SHADER_RESOURCE_VIEW_DESC resourceView{};
    resourceView.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    resourceView.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    resourceView.Texture2D.MipLevels = 1;
    Check(device_->CreateShaderResourceView(shadowTexture_.Get(), &resourceView, shadowResourceView_.GetAddressOf()),
        "ID3D11Device::CreateShaderResourceView (shadow map)");

    // (The comparison sampler of the lit shader's s1 is created with the color pipeline, not here: the pixel
    // shader declares it in every frame, so it must exist even when these shadow resources do not.)

    // Same winding and culling as the color pass, plus a hardware depth bias (in units of the 24-bit depth
    // resolution) and a slope-scaled one against acne on surfaces that face the light at a grazing angle.
    // Depth clipping is OFF (depth clamp): a caster further toward the light than the near plane of the light
    // volume (a tall tower far away on the sun's side) is not cut away but written with depth 0, so it still
    // shadows what lies inside the map; one beyond the far plane clamps to 1 and loses the depth test against
    // the cleared map, which is harmless.
    D3D11_RASTERIZER_DESC rasterizer{};
    rasterizer.FillMode = D3D11_FILL_SOLID;
    rasterizer.CullMode = D3D11_CULL_BACK;
    rasterizer.DepthClipEnable = FALSE;
    rasterizer.DepthBias = 1000;
    rasterizer.SlopeScaledDepthBias = 1.5f;
    Check(device_->CreateRasterizerState(&rasterizer, shadowRasterizerState_.GetAddressOf()),
        "ID3D11Device::CreateRasterizerState (shadow)");
    rasterizer.CullMode = D3D11_CULL_NONE;
    Check(device_->CreateRasterizerState(&rasterizer, twoSidedShadowRasterizerState_.GetAddressOf()),
        "Create two-sided shadow rasterizer");

    shadowsAvailable_ = true;
    logger_.Info("Directional shadow map created: " + std::to_string(shadowResolution_) + " x "
        + std::to_string(shadowResolution_) + ", 24-bit depth, hardware comparison sampling.");
}

void D3D11Renderer::DestroyShadowResources() noexcept {
    shadowsAvailable_ = false;
    shadowDepthView_.Reset();
    shadowResourceView_.Reset();
    shadowTexture_.Reset();
    shadowRasterizerState_.Reset();
    twoSidedShadowRasterizerState_.Reset();
    shadowPixelShader_.Reset();
    shadowBuffer_.Reset();
    shadowVertexShader_.Reset();
    shadowInstancedVertexShader_.Reset();
    shadowInputLayout_.Reset();
    shadowInstancedInputLayout_.Reset();
}

D3D11Renderer::~D3D11Renderer() noexcept {
    if (context_) {
        context_->ClearState();
        context_->Flush();
    }
    renderTarget_.Reset();
    DestroyPostProcessResources();
    DestroySkyResources();
    depthStencilView_.Reset();
    depthTexture_.Reset();
    depthStencilState_.Reset();
    transparentDepthState_.Reset();
    alphaBlendState_.Reset();
    DestroyShadowResources();
    shadowSampler_.Reset();
    objectBuffer_.Reset();
    instanceBuffer_.Reset();
    materialBuffer_.Reset();
    frameBuffer_.Reset();
    for (auto& sampler : samplers_) {
        sampler.Reset();
    }
    whiteTexture_.reset();
    fallbackTexture_.reset();
    rasterizerState_.Reset();
    inputLayout_.Reset();
    instancedInputLayout_.Reset();
    pixelShader_.Reset();
    instancedVertexShader_.Reset();
    vertexShader_.Reset();
    swapChain_.Reset();
    context_.Reset();
    device_.Reset();
    logger_.Info("Direct3D 11 renderer destroyed.");
}

VertexBuffer D3D11Renderer::CreateVertexBuffer(std::span<const ColoredVertex> vertices) {
    if (vertices.empty()) {
        throw std::invalid_argument("A vertex buffer requires at least one vertex.");
    }
    if (vertices.size() > std::numeric_limits<UINT>::max() / sizeof(ColoredVertex)) {
        throw std::invalid_argument("Vertex buffer byte size exceeds the Direct3D 11 buffer limit.");
    }

    D3D11_BUFFER_DESC description{};
    description.ByteWidth = static_cast<UINT>(vertices.size_bytes());
    description.Usage = D3D11_USAGE_IMMUTABLE;
    description.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA initialData{};
    initialData.pSysMem = vertices.data();
    Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
    Check(device_->CreateBuffer(&description, &initialData, buffer.GetAddressOf()),
        "ID3D11Device::CreateBuffer (colored vertices)");
    // Zero or non-finite normals are accepted (the pixel shader shades such triangles with their
    // geometric normal) but worth a note: usually they mean a mesh that lost its normals.
    const auto withoutNormal = static_cast<std::size_t>(std::count_if(vertices.begin(), vertices.end(),
        [](const ColoredVertex& vertex) { return !HasUsableNormal(vertex); }));
    logger_.Info("Immutable vertex buffer created: " + std::to_string(vertices.size())
        + " vertices"
        + (withoutNormal == 0 ? std::string()
            : ", " + std::to_string(withoutNormal) + " without a usable normal (flat shading fallback)")
        + ".");
    return VertexBuffer(std::move(buffer), static_cast<std::uint32_t>(vertices.size()), ComputeBounds(vertices));
}

IndexBuffer D3D11Renderer::CreateIndexBuffer(std::span<const std::uint32_t> indices) {
    if (indices.empty() || indices.size() % 3 != 0) {
        throw std::invalid_argument("An index-list buffer requires a nonempty multiple of three indices.");
    }
    if (indices.size() > std::numeric_limits<UINT>::max() / sizeof(std::uint32_t)) {
        throw std::invalid_argument("Index buffer byte size exceeds the Direct3D 11 buffer limit.");
    }
    std::uint32_t maxIndex = 0;
    for (const auto index : indices) {
        maxIndex = (std::max)(maxIndex, index);
    }
    D3D11_BUFFER_DESC description{};
    description.ByteWidth = static_cast<UINT>(indices.size_bytes());
    description.Usage = D3D11_USAGE_IMMUTABLE;
    description.BindFlags = D3D11_BIND_INDEX_BUFFER;
    D3D11_SUBRESOURCE_DATA initialData{};
    initialData.pSysMem = indices.data();
    Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
    Check(device_->CreateBuffer(&description, &initialData, buffer.GetAddressOf()),
        "ID3D11Device::CreateBuffer (indices)");
    return IndexBuffer(std::move(buffer), static_cast<std::uint32_t>(indices.size()), maxIndex);
}

MeshHandle D3D11Renderer::CreateMesh(VertexBuffer&& vertices) {
    if (!vertices.buffer_) {
        throw std::invalid_argument("Cannot create a mesh from a moved-from vertex buffer.");
    }
    if (vertices.VertexCount() % 3 != 0) {
        throw std::invalid_argument("A non-indexed mesh requires a multiple of three vertices.");
    }
    Microsoft::WRL::ComPtr<ID3D11Device> bufferDevice;
    vertices.buffer_->GetDevice(bufferDevice.GetAddressOf());
    if (bufferDevice.Get() != device_.Get()) {
        throw std::invalid_argument("Vertex buffer belongs to a different Direct3D 11 device.");
    }
    return MeshHandle(new Mesh(std::move(vertices)));
}

MeshHandle D3D11Renderer::CreateMesh(VertexBuffer&& vertices, IndexBuffer&& indices) {
    if (!vertices.buffer_) {
        throw std::invalid_argument("Cannot create a mesh from a moved-from vertex buffer.");
    }
    if (!indices.buffer_) {
        throw std::invalid_argument("Cannot create a mesh from a moved-from index buffer.");
    }
    Microsoft::WRL::ComPtr<ID3D11Device> vertexDevice;
    vertices.buffer_->GetDevice(vertexDevice.GetAddressOf());
    if (vertexDevice.Get() != device_.Get()) {
        throw std::invalid_argument("Vertex buffer belongs to a different Direct3D 11 device.");
    }
    Microsoft::WRL::ComPtr<ID3D11Device> indexDevice;
    indices.buffer_->GetDevice(indexDevice.GetAddressOf());
    if (indexDevice.Get() != device_.Get()) {
        throw std::invalid_argument("Index buffer belongs to a different Direct3D 11 device.");
    }
    if (indices.maxIndex_ >= vertices.VertexCount()) {
        throw std::invalid_argument("Mesh index exceeds the vertex buffer range.");
    }
    return MeshHandle(new Mesh(std::move(vertices), std::move(indices)));
}

MeshHandle D3D11Renderer::CreateMesh(const MeshData& mesh) {
    if (auto valid = ValidateMeshData(mesh); !valid) {
        throw std::invalid_argument(valid.GetError().message);
    }
    VertexBuffer vertices = CreateVertexBuffer(mesh.vertices);
    IndexBuffer indices = CreateIndexBuffer(mesh.indices);
    return CreateMesh(std::move(vertices), std::move(indices));
}

TextureHandle D3D11Renderer::CreateTexture(const ImageData& image, const TextureOptions& options) {
    if (static_cast<unsigned>(options.colorSpace) > static_cast<unsigned>(ColorSpace::Linear)) {
        throw std::invalid_argument("Texture options contain an unknown color space.");
    }
    auto chain = BuildMipChain(image, options.colorSpace, options.generateMips);
    if (!chain) {
        throw std::invalid_argument("Cannot create a texture: " + chain.GetError().message);
    }
    const MipChain& mips = chain.Value();

    D3D11_TEXTURE2D_DESC description{};
    description.Width = image.width;
    description.Height = image.height;
    description.MipLevels = static_cast<UINT>(mips.levels.size());
    description.ArraySize = 1;
    description.Format = options.colorSpace == ColorSpace::Srgb
        ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;
    description.SampleDesc.Count = 1;
    description.Usage = D3D11_USAGE_IMMUTABLE;
    description.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    std::vector<D3D11_SUBRESOURCE_DATA> subresources(mips.levels.size());
    for (std::size_t level = 0; level < mips.levels.size(); ++level) {
        subresources[level].pSysMem = mips.LevelData(level);
        subresources[level].SysMemPitch = static_cast<UINT>(mips.levels[level].rowPitch);
    }

    Microsoft::WRL::ComPtr<ID3D11Texture2D> resource;
    Check(device_->CreateTexture2D(&description, subresources.data(), resource.GetAddressOf()),
        "ID3D11Device::CreateTexture2D (immutable texture)");
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
    Check(device_->CreateShaderResourceView(resource.Get(), nullptr, view.GetAddressOf()),
        "ID3D11Device::CreateShaderResourceView (texture)");
    logger_.Info("Texture created: " + std::to_string(image.width) + " x "
        + std::to_string(image.height) + ", " + std::to_string(mips.levels.size())
        + (mips.levels.size() == 1 ? " mip level, " : " mip levels, ")
        + (options.colorSpace == ColorSpace::Srgb ? "sRGB." : "linear."));
    return Texture::Create(std::move(resource), std::move(view), image.width, image.height,
        static_cast<std::uint32_t>(mips.levels.size()), options.colorSpace);
}

TextureHandle D3D11Renderer::CreateSolidTexture(std::array<std::uint8_t, 4> rgba) {
    ImageData image;
    image.width = 1;
    image.height = 1;
    image.pixels.assign(rgba.begin(), rgba.end());
    return CreateTexture(image, TextureOptions{ColorSpace::Srgb, false});
}

void D3D11Renderer::CreateDefaultTextures() {
    // Bound for materials without an albedo texture, so the pixel shader always samples a valid
    // resource and "no texture" is simply white.
    whiteTexture_ = CreateSolidTexture({255, 255, 255, 255});

    // Deterministic "missing texture" image: 16 x 16, 8-texel magenta/black checker cells.
    ImageData checker;
    checker.width = 16;
    checker.height = 16;
    checker.pixels.resize(16 * 16 * 4);
    for (std::uint32_t y = 0; y < 16; ++y) {
        for (std::uint32_t x = 0; x < 16; ++x) {
            const bool magenta = (((x / 8) + (y / 8)) % 2) == 0;
            std::uint8_t* pixel = &checker.pixels[(static_cast<std::size_t>(y) * 16 + x) * 4];
            pixel[0] = magenta ? 255 : 0;
            pixel[1] = 0;
            pixel[2] = magenta ? 255 : 0;
            pixel[3] = 255;
        }
    }
    fallbackTexture_ = CreateTexture(checker, TextureOptions{ColorSpace::Srgb, true});
}

void D3D11Renderer::ValidateTextureOwnership(const TextureHandle& texture) const {
    if (!texture) {
        return;
    }
    if (!texture->resource_) {
        throw std::invalid_argument("A material texture handle refers to a moved-from texture.");
    }
    Microsoft::WRL::ComPtr<ID3D11Device> textureDevice;
    texture->resource_->GetDevice(textureDevice.GetAddressOf());
    if (textureDevice.Get() != device_.Get()) {
        throw std::invalid_argument("Texture belongs to a different Direct3D 11 device.");
    }
}

MaterialHandle D3D11Renderer::CreateMaterial(DirectX::XMFLOAT4 baseColor, TextureHandle texture,
        TextureSampling sampling, SpecularParams specular, TextureHandle normalMap,
        float normalStrength, SurfaceSettings surface, PbrSettings pbr) {
    const std::array<float, 4> components{baseColor.x, baseColor.y, baseColor.z, baseColor.w};
    for (const float component : components) {
        if (!std::isfinite(component) || component < 0.0f) {
            throw std::invalid_argument("A material base color must be finite and non-negative.");
        }
    }
    if (!IsValidSampling(sampling)) {
        throw std::invalid_argument("A material texture sampling mode is out of range.");
    }
    if (auto valid = ValidateSpecular(specular); !valid) {
        throw std::invalid_argument("Invalid material: " + valid.GetError().message);
    }
    ValidateTextureOwnership(texture);
    ValidateTextureOwnership(normalMap);
    if (!std::isfinite(normalStrength) || normalStrength < 0.0f) {
        throw std::invalid_argument("A material normal strength must be finite and non-negative.");
    }
    if (normalMap && normalMap->GetColorSpace() != ColorSpace::Linear) {
        throw std::invalid_argument("A material normal map must use linear color space.");
    }
    if (!std::isfinite(pbr.metallic) || pbr.metallic < 0 || pbr.metallic > 1
            || !std::isfinite(pbr.roughness) || pbr.roughness <= 0 || pbr.roughness > 1
            || !std::isfinite(pbr.ambientOcclusion) || pbr.ambientOcclusion < 0 || pbr.ambientOcclusion > 1)
        throw std::invalid_argument("Invalid PBR settings: metallic/roughness/AO must be finite in range.");
    if (!std::isfinite(surface.alphaCutoff) || surface.alphaCutoff < 0 || surface.alphaCutoff > 1
            || !std::isfinite(surface.waterReflection) || surface.waterReflection < 0 || surface.waterReflection > 1
            || surface.responseMode < 0 || surface.responseMode > 4
            || !std::isfinite(surface.responseStrength) || surface.responseStrength < 0 || surface.responseStrength > 1
            || !std::isfinite(surface.waterBreakupAmount) || surface.waterBreakupAmount < 0 || surface.waterBreakupAmount > 1
            || !std::isfinite(surface.uvVelocity.x) || !std::isfinite(surface.uvVelocity.y)
            || std::abs(surface.uvVelocity.x) > 1000 || std::abs(surface.uvVelocity.y) > 1000) {
        throw std::invalid_argument("Invalid surface cutoff/reflection/response strength [0,1], response mode [0,4], or UV velocity (finite, +/-1000).");
    }
    return Material::Create(baseColor, std::move(texture), sampling, specular,
        std::move(normalMap), normalStrength, surface, pbr);
}

float D3D11Renderer::AspectRatio() const {
    int width = 0;
    int height = 0;
    if (!SDL_GetWindowSizeInPixels(window_, &width, &height)) {
        throw std::runtime_error("Cannot read SDL window pixel size: "
            + std::string(SDL_GetError()));
    }
    const SDL_WindowFlags flags = SDL_GetWindowFlags(window_);
    if (width <= 0 || height <= 0
            || (flags & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN)) != 0) {
        return static_cast<float>(width_) / static_cast<float>(height_);
    }
    return static_cast<float>(width) / static_cast<float>(height);
}

void D3D11Renderer::ValidateItems(std::span<const RenderItem> items) const {
    for (const auto& item : items) {
        if (!item.mesh) {
            throw std::invalid_argument("A render item requires a non-null mesh.");
        }
        if (item.material) {
            // Materials are created by this class, but a material from another renderer could
            // still be passed in; its texture must live on this device.
            ValidateTextureOwnership(item.material->texture_);
            ValidateTextureOwnership(item.material->normalMap_);
        }
        if (!item.mesh->vertices_.buffer_) {
            throw std::invalid_argument("A render item contains a moved-from mesh.");
        }
        Microsoft::WRL::ComPtr<ID3D11Device> vertexDevice;
        item.mesh->vertices_.buffer_->GetDevice(vertexDevice.GetAddressOf());
        if (vertexDevice.Get() != device_.Get()) {
            throw std::invalid_argument("Render item mesh belongs to a different Direct3D 11 device.");
        }
        if (item.mesh->indices_) {
            if (!item.mesh->indices_->buffer_) {
                throw std::invalid_argument("A render item contains a moved-from index buffer.");
            }
            Microsoft::WRL::ComPtr<ID3D11Device> indexDevice;
            item.mesh->indices_->buffer_->GetDevice(indexDevice.GetAddressOf());
            if (indexDevice.Get() != device_.Get()) {
                throw std::invalid_argument("Render item index buffer belongs to a different Direct3D 11 device.");
            }
        }
    }
}

FrameConstants D3D11Renderer::PrepareFrameConstants(const FrameMatrices& frame,
        const FrameLighting& lighting) {
    if (auto matrices = ValidateFrameMatrices(frame); !matrices) {
        throw std::invalid_argument(matrices.GetError().message);
    }
    auto constants = BuildFrameConstants(lighting, frame.view);
    if (!constants) {
        throw std::invalid_argument(constants.GetError().message);
    }
    FrameConstants result = std::move(constants).Value();
    // Fits the shadow map to this frame's camera and light. False (shadows off, no light, a projection that
    // is not a perspective one) leaves the shadow fields zero and the frame is lit without shadows.
    static_cast<void>(ApplyDirectionalShadow(result, frame, lighting));
    if (auto sky = ApplySkyCamera(result, frame); !sky) {
        throw std::invalid_argument(sky.GetError().message);
    }
    return result;
}

bool D3D11Renderer::RenderFrame(const std::array<float, 4>& clearColor,
        std::span<const RenderItem> items, const FrameMatrices& frame,
        const FrameLighting& lighting) {
    ValidateItems(items);
    const FrameConstants frameConstants = PrepareFrameConstants(frame, lighting);

    const SDL_WindowFlags flags = SDL_GetWindowFlags(window_);
    if ((flags & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN)) != 0) {
        return false;
    }

    int width = 0;
    int height = 0;
    if (!SDL_GetWindowSizeInPixels(window_, &width, &height)) {
        throw std::runtime_error("Cannot read SDL window pixel size: "
            + std::string(SDL_GetError()));
    }
    if (width <= 0 || height <= 0) {
        return false;
    }

    if (occluded_) {
        const HRESULT result = swapChain_->Present(0, DXGI_PRESENT_TEST);
        if (result == DXGI_STATUS_OCCLUDED) {
            return false;
        }
        Check(result, "IDXGISwapChain::Present (visibility test)");
        occluded_ = false;
    }
    if (static_cast<UINT>(width) != width_ || static_cast<UINT>(height) != height_) {
        Resize(static_cast<UINT>(width), static_cast<UINT>(height));
    }

    const auto drawStart = std::chrono::steady_clock::now();
    DrawFrame(clearColor, items, frame, frameConstants);
    const auto presentStart = std::chrono::steady_clock::now();
    const HRESULT result = swapChain_->Present(vsync_ ? 1 : 0, 0);
    const auto presentEnd = std::chrono::steady_clock::now();
    stats_.cpuDrawMs = std::chrono::duration<double, std::milli>(presentStart-drawStart).count();
    stats_.cpuPresentMs = std::chrono::duration<double, std::milli>(presentEnd-presentStart).count();
    stats_.presentSyncInterval = vsync_ ? 1u : 0u;
    if (result == DXGI_STATUS_OCCLUDED) {
        occluded_ = true;
        return false;
    }
    Check(result, "IDXGISwapChain::Present");
    return true;
}

struct InstanceData {
    DirectX::XMFLOAT4X4 worldViewProjection;
    DirectX::XMFLOAT4X4 world;
    DirectX::XMFLOAT4X4 normalMatrix;
};
static_assert(sizeof(InstanceData) == 192);

void D3D11Renderer::BuildDrawGroups(std::span<const RenderItem> items) {
    drawGroups_.clear();
    UINT instances = 0;
    for (std::size_t first = 0; first < items.size();) {
        std::size_t end = first + 1;
        while (end < items.size() && items[end].mesh == items[first].mesh
                && items[end].material == items[first].material) {
            ++end;
        }
        DrawGroup group;
        group.first = first;
        group.count = end - first;
        // A batch of identical mesh and material is drawn with one instanced call; a single item or a
        // non-indexed mesh keeps the plain per-item draw.
        group.instanced = group.count >= 2 && items[first].mesh->indices_;
        if (group.instanced) {
            if (group.count > kMaxInstancesPerFrame - instances) {
                throw std::invalid_argument("A frame cannot instance more than "
                    + std::to_string(kMaxInstancesPerFrame) + " items.");
            }
            group.instanceOffset = instances;
            instances += static_cast<UINT>(group.count);
        }
        drawGroups_.push_back(group);
        first = end;
    }
}

void D3D11Renderer::UploadInstances(std::span<const RenderItem> items, const DirectX::XMMATRIX& viewProjection) {
    UINT total = 0;
    for (const DrawGroup& group : drawGroups_) {
        if (group.instanced) {
            total = group.instanceOffset + static_cast<UINT>(group.count);
        }
    }
    if (total == 0) {
        return;
    }
    if (total > instanceCapacity_) {
        const UINT capacity = (std::max)(total, (std::min)(instanceCapacity_ * 2, static_cast<UINT>(kMaxInstancesPerFrame)));
        D3D11_BUFFER_DESC description{};
        description.ByteWidth = capacity * static_cast<UINT>(sizeof(InstanceData));
        description.Usage = D3D11_USAGE_DYNAMIC;
        description.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        description.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        // Created on the side and swapped in only on success: a failed growth leaves the old buffer and its
        // capacity untouched, so the next frame retries (or throws a normal error) instead of mapping nothing.
        Microsoft::WRL::ComPtr<ID3D11Buffer> grown;
        Check(device_->CreateBuffer(&description, nullptr, grown.GetAddressOf()),
            "ID3D11Device::CreateBuffer (instance buffer)");
        instanceBuffer_ = std::move(grown);
        instanceCapacity_ = capacity;
    }
    D3D11_MAPPED_SUBRESOURCE mapped{};
    Check(context_->Map(instanceBuffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped),
        "ID3D11DeviceContext::Map (instances)");
    auto* instances = static_cast<InstanceData*>(mapped.pData);
    for (const DrawGroup& group : drawGroups_) {
        if (!group.instanced) {
            continue;
        }
        for (std::size_t j = 0; j < group.count; ++j) {
            const RenderItem& item = items[group.first + j];
            InstanceData& instance = instances[group.instanceOffset + j];
            DirectX::XMStoreFloat4x4(&instance.worldViewProjection,
                DirectX::XMLoadFloat4x4(&item.world) * viewProjection);
            instance.world = item.world;
            instance.normalMatrix = ComputeNormalMatrix(item.world);
        }
    }
    context_->Unmap(instanceBuffer_.Get(), 0);
}

void D3D11Renderer::RenderShadowPass(std::span<const RenderItem> items, const FrameConstants& frameConstants) {
    // The shadow map is about to become a depth target: it must not be bound as an input at the same time.
    ID3D11ShaderResourceView* noView = nullptr;
    context_->PSSetShaderResources(1, 1, &noView);
    context_->OMSetRenderTargets(0, nullptr, shadowDepthView_.Get());
    D3D11_VIEWPORT viewport{};
    viewport.Width = static_cast<float>(shadowResolution_);
    viewport.Height = static_cast<float>(shadowResolution_);
    viewport.MaxDepth = 1.0f;
    context_->RSSetViewports(1, &viewport);
    context_->ClearDepthStencilView(shadowDepthView_.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
    context_->OMSetDepthStencilState(depthStencilState_.Get(), 0);
    context_->RSSetState(shadowRasterizerState_.Get());
    context_->PSSetShader(nullptr, nullptr, 0); // depth only
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    // b0: the object's world matrix (non-instanced draws); b3: the light's view-projection matrix.
    context_->UpdateSubresource(shadowBuffer_.Get(), 0, nullptr, &frameConstants.shadowViewProjection, 0, 0);
    ID3D11Buffer* lightMatrix = shadowBuffer_.Get();
    context_->VSSetConstantBuffers(3, 1, &lightMatrix);
    ID3D11Buffer* objectConstants = objectBuffer_.Get();
    context_->VSSetConstantBuffers(0, 1, &objectConstants);

    constexpr UINT stride = sizeof(ColoredVertex);
    constexpr UINT offset = 0;
    for (const DrawGroup& group : drawGroups_) {
        const RenderItem& first = items[group.first];
        const bool cutout = first.material && first.material->Surface().alphaCutoff > 0;
        const bool twoSided = first.material && first.material->Surface().twoSided;
        context_->PSSetShader(cutout ? shadowPixelShader_.Get() : nullptr, nullptr, 0);
        context_->RSSetState(twoSided ? twoSidedShadowRasterizerState_.Get() : shadowRasterizerState_.Get());
        if (cutout) BindMaterial(first);
        stats_.shadowItems += group.count;
        const std::uint64_t triangles = (first.mesh->IsIndexed() ? first.mesh->IndexCount() : first.mesh->VertexCount()) / 3;
        stats_.shadowTriangles += triangles * group.count;
        if (group.instanced) {
            context_->IASetInputLayout(shadowInstancedInputLayout_.Get());
            context_->VSSetShader(shadowInstancedVertexShader_.Get(), nullptr, 0);
            ID3D11Buffer* buffers[] = {first.mesh->vertices_.buffer_.Get(), instanceBuffer_.Get()};
            const UINT strides[] = {stride, static_cast<UINT>(sizeof(InstanceData))};
            const UINT offsets[] = {0, group.instanceOffset * static_cast<UINT>(sizeof(InstanceData))};
            context_->IASetVertexBuffers(0, 2, buffers, strides, offsets);
            context_->IASetIndexBuffer(first.mesh->indices_->buffer_.Get(), DXGI_FORMAT_R32_UINT, 0);
            context_->DrawIndexedInstanced(first.mesh->indices_->IndexCount(), static_cast<UINT>(group.count), 0, 0, 0);
            ++stats_.shadowDrawCalls;
            continue;
        }
        context_->IASetInputLayout(shadowInputLayout_.Get());
        context_->VSSetShader(shadowVertexShader_.Get(), nullptr, 0);
        for (std::size_t j = group.first; j < group.first + group.count; ++j) {
            ++stats_.shadowDrawCalls;
            const RenderItem& item = items[j];
            ObjectConstants object{};
            object.world = item.world;
            context_->UpdateSubresource(objectBuffer_.Get(), 0, nullptr, &object, 0, 0);
            ID3D11Buffer* vertexBuffer = item.mesh->vertices_.buffer_.Get();
            context_->IASetVertexBuffers(0, 1, &vertexBuffer, &stride, &offset);
            if (item.mesh->indices_) {
                context_->IASetIndexBuffer(item.mesh->indices_->buffer_.Get(), DXGI_FORMAT_R32_UINT, 0);
                context_->DrawIndexed(item.mesh->indices_->IndexCount(), 0, 0);
            } else {
                context_->IASetIndexBuffer(nullptr, DXGI_FORMAT_R32_UINT, 0);
                context_->Draw(item.mesh->vertices_.VertexCount(), 0);
            }
        }
    }
}

void D3D11Renderer::BindMaterial(const RenderItem& item) {
    MaterialConstants material{};
    ID3D11ShaderResourceView* textureView = whiteTexture_->view_.Get();
    ID3D11ShaderResourceView* normalView = whiteTexture_->view_.Get();
    TextureSampling sampling{};
    if (item.material) {
        material.baseColor = item.material->BaseColor();
        material.specularIntensity = item.material->Specular().intensity;
        material.shininess = item.material->Specular().shininess;
        sampling = item.material->Sampling();
        const auto& surface = item.material->Surface();
        // Keep the pre-response API compatible: legacy waterReflection-only materials
        // still select the water response. Mode 1 explicitly owns the strength, but a
        // zero strength means "use the legacy waterReflection" for old callers.
        int responseMode = surface.responseMode;
        float responseStrength = surface.responseStrength;
        if (responseMode == 0 && surface.waterReflection > 0.0f) {
            responseMode = 1;
            responseStrength = surface.waterReflection;
        } else if (responseMode == 1 && responseStrength <= 0.0f) {
            responseStrength = surface.waterReflection;
        }
        responseMode = std::clamp(responseMode, 0, 4);
        responseStrength = std::clamp(responseStrength, 0.0f, 1.0f);
        const float response = static_cast<float>(responseMode) + responseStrength * 0.1f;
        material.surfaceParams = {surface.alphaCutoff, surface.twoSided ? 1.0f : 0.0f, surface.waterReflection, response};
        material.uvVelocity = {surface.uvVelocity.x, surface.uvVelocity.y, surface.waterBreakupAmount, 0};
        if (item.material->HasTexture()) {
            textureView = item.material->texture_->view_.Get();
        }
        if (item.material->HasNormalMap() && item.material->NormalStrength() > 0.0f) {
            material.normalEnabled = 1.0f;
            material.normalStrength = item.material->NormalStrength();
            normalView = item.material->normalMap_->view_.Get();
        }
    }
    ID3D11Buffer* materialBuffer = materialBuffer_.Get();
    context_->PSSetConstantBuffers(1, 1, &materialBuffer);
    context_->UpdateSubresource(materialBuffer_.Get(), 0, nullptr, &material, 0, 0);
    context_->PSSetShaderResources(0, 1, &textureView);
    context_->PSSetShaderResources(2, 1, &normalView);
    PbrMaterialConstants pbr{};
    if (item.material) { pbr.enabled = item.material->Pbr().enabled ? 1.0f : 0.0f; pbr.metallic = item.material->Pbr().metallic;
        pbr.roughness = item.material->Pbr().roughness; pbr.ambientOcclusion = item.material->Pbr().ambientOcclusion; }
    ID3D11Buffer* pbrBuffer = pbrMaterialBuffer_.Get();
    context_->PSSetConstantBuffers(4, 1, &pbrBuffer);
    context_->UpdateSubresource(pbrMaterialBuffer_.Get(), 0, nullptr, &pbr, 0, 0);
    ID3D11SamplerState* sampler = samplers_[SamplerIndex(sampling)].Get();
    context_->PSSetSamplers(0, 1, &sampler);
}

void D3D11Renderer::DrawFrame(const std::array<float, 4>& clearColor,
        std::span<const RenderItem> items, const FrameMatrices& frame,
        const FrameConstants& frameConstants) {
    const DirectX::XMMATRIX viewProjection = DirectX::XMLoadFloat4x4(&frame.view)
        * DirectX::XMLoadFloat4x4(&frame.projection);

    stats_ = {};
    stats_.submittedItems = items.size();
    const auto submitted = items;
    if (frustumCullingEnabled_) {
        DirectX::XMFLOAT4X4 cameraMatrix;
        DirectX::XMStoreFloat4x4(&cameraMatrix, viewProjection);
        const auto cameraFrustum = ExtractFrustum(cameraMatrix);
        visibleItems_.clear();
        for (const auto& item : submitted) {
            if (IntersectsFrustum(cameraFrustum, item.mesh->Bounds(), item.world)) visibleItems_.push_back(item);
        }
        items = visibleItems_;
    }
    stats_.visibleItems = items.size();
    stats_.culledItems = submitted.size() - items.size();
    // Blended surfaces follow every opaque item, farthest first, and cast no shadow. Frames without
    // them keep the caller's order untouched (and therefore the same draw groups as before).
    const auto blended = [](const RenderItem& item) { return item.material && item.material->Surface().alphaBlend; };
    if (std::any_of(items.begin(), items.end(), blended)) {
        const DirectX::XMFLOAT3 eye = frameConstants.cameraPosition;
        const auto distance = [&](const RenderItem& item) {
            const auto& bounds = item.mesh->Bounds();
            const DirectX::XMVECTOR center = DirectX::XMVector3TransformCoord(DirectX::XMVectorSet(
                (bounds.min.x + bounds.max.x) * .5f, (bounds.min.y + bounds.max.y) * .5f,
                (bounds.min.z + bounds.max.z) * .5f, 1.0f), DirectX::XMLoadFloat4x4(&item.world));
            return DirectX::XMVectorGetX(DirectX::XMVector3LengthSq(
                DirectX::XMVectorSubtract(center, DirectX::XMLoadFloat3(&eye))));
        };
        orderedItems_.clear();
        for (const auto& item : items) if (!blended(item)) orderedItems_.push_back(item);
        const auto firstBlended = orderedItems_.size();
        for (const auto& item : items) if (blended(item)) orderedItems_.push_back(item);
        std::stable_sort(orderedItems_.begin() + static_cast<std::ptrdiff_t>(firstBlended), orderedItems_.end(),
            [&](const RenderItem& a, const RenderItem& b) { return distance(a) > distance(b); });
        stats_.blendedItems = orderedItems_.size() - firstBlended;
        items = orderedItems_;
    }
    gpuProfiler_.BeginFrame(context_.Get());
    struct TimingGuard {
        GpuProfiler& profiler;
        ID3D11DeviceContext* context;
        ~TimingGuard() noexcept { profiler.EndFrame(context); }
    } timingGuard{gpuProfiler_, context_.Get()};

    const bool usePostProcess = postProcessAvailable_ && postProcess_.enabled;
    ID3D11RenderTargetView* target = usePostProcess ? postRenderTarget_.Get() : renderTarget_.Get();
    context_->OMSetRenderTargets(1, &target, depthStencilView_.Get());
    // The shadow map is a depth target in the shadow pass and a shader input in the color pass, never both
    // at once. Whatever happens in this frame - an exception included - slots t1/t2 are empty when it
    // ends: the next frame can bind the shadow depth target, and no normal-map resource is retained.
    struct ShadowInputGuard {
        ID3D11DeviceContext* context;
        ~ShadowInputGuard() noexcept {
            ID3D11ShaderResourceView* none[] = {nullptr, nullptr};
            context->PSSetShaderResources(1, 2, none);
        }
    } shadowInputGuard{context_.Get()};

    // The shadow pass, when this frame has a shadow map to draw (the frame asked for one - its shadow matrix
    // and parameters are set - and the resources exist). Otherwise the shadow fields of the constants are
    // zeroed, so the pixel shader cannot read a map that was not drawn.
    FrameConstants constants = frameConstants;
    if (constants.shadowParams.x > 0.5f) {
        const auto requested = static_cast<UINT>(std::lround(1.0f / constants.shadowParams.w));
        if (requested != shadowResolution_) {
            DestroyShadowResources();
            shadowResolution_ = requested;
            try { CreateShadowResources(); }
            catch (const std::exception& error) {
                DestroyShadowResources();
                logger_.Warning(std::string("Shadow quality allocation unavailable: ") + error.what());
            }
        }
    }
    const bool shadowed = constants.shadowParams.x > 0.5f && shadowsAvailable_;
    if (!shadowed) {
        constants.shadowViewProjection = DirectX::XMFLOAT4X4{};
        constants.shadowParams = DirectX::XMFLOAT4{};
    }
    ID3D11Buffer* earlyFrameBuffer = frameBuffer_.Get();
    context_->PSSetConstantBuffers(2, 1, &earlyFrameBuffer);
    context_->UpdateSubresource(frameBuffer_.Get(), 0, nullptr, &constants, 0, 0);
    if (shadowed) {
        auto casters = submitted;
        if (std::any_of(submitted.begin(), submitted.end(), blended)) {
            opaqueCasters_.clear();
            for (const auto& item : submitted) if (!blended(item)) opaqueCasters_.push_back(item);
            casters = opaqueCasters_;
        }
        if (frustumCullingEnabled_) {
            const auto lightFrustum = ExtractFrustum(constants.shadowViewProjection);
            shadowItems_.clear();
            for (const auto& item : casters) {
                // The shadow rasterizer clamps depth, so retain casters beyond near/far planes.
                if (IntersectsFrustum(lightFrustum, item.mesh->Bounds(), item.world, false)) shadowItems_.push_back(item);
            }
            casters = shadowItems_;
        }
        BuildDrawGroups(casters);
        UploadInstances(casters, viewProjection);
        RenderShadowPass(casters, constants);
    }
    gpuProfiler_.Mark(context_.Get(), 1);
    BuildDrawGroups(items);
    UploadInstances(items, viewProjection);

    // The color pass sets every piece of state it depends on; nothing is inherited from the shadow pass
    // (render targets, viewport, rasterizer and depth state, shaders, input layout, buffers, shadow input).
    // Flip-model presentation unbinds the back buffer, so it is bound again every frame too.
    target = usePostProcess ? postRenderTarget_.Get() : renderTarget_.Get();
    context_->OMSetRenderTargets(1, &target, depthStencilView_.Get());
    D3D11_VIEWPORT viewport{};
    viewport.Width = static_cast<float>(width_);
    viewport.Height = static_cast<float>(height_);
    viewport.MaxDepth = 1.0f;
    context_->RSSetViewports(1, &viewport);
    context_->OMSetDepthStencilState(depthStencilState_.Get(), 0);
    context_->ClearRenderTargetView(target, clearColor.data());
    context_->ClearDepthStencilView(depthStencilView_.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);

    // b0: per draw, vertex shader. b1: per draw, pixel shader. b2: per frame, pixel shader.
    ID3D11Buffer* objectConstants = objectBuffer_.Get();
    context_->VSSetConstantBuffers(0, 1, &objectConstants);
    ID3D11Buffer* materialConstants = materialBuffer_.Get();
    context_->PSSetConstantBuffers(1, 1, &materialConstants);
    ID3D11Buffer* frameBuffer = frameBuffer_.Get();
    context_->PSSetConstantBuffers(2, 1, &frameBuffer);
    context_->UpdateSubresource(frameBuffer_.Get(), 0, nullptr, &constants, 0, 0);
    if (constants.skyHorizonColor.w > 0.5f && skyAvailable_) {
        RenderSky();
    }

    // t1/s1: the shadow map and its comparison sampler (t1 stays empty when the frame has no shadows).
    ID3D11ShaderResourceView* shadowView = shadowed ? shadowResourceView_.Get() : nullptr;
    context_->PSSetShaderResources(1, 1, &shadowView);
    ID3D11SamplerState* shadowSampler = shadowSampler_.Get();
    context_->PSSetSamplers(1, 1, &shadowSampler);

    context_->IASetInputLayout(inputLayout_.Get());
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context_->VSSetShader(vertexShader_.Get(), nullptr, 0);
    context_->PSSetShader(pixelShader_.Get(), nullptr, 0);
    context_->RSSetState(rasterizerState_.Get());
    constexpr UINT stride = sizeof(ColoredVertex);
    constexpr UINT offset = 0;


    bool blending = false;
    for (const DrawGroup& group : drawGroups_) {
        const auto& first = items[group.first];
        if (!blending && blended(first)) {
            // Opaque items are complete; everything after this point is a blended surface.
            blending = true;
            context_->OMSetBlendState(alphaBlendState_.Get(), nullptr, 0xffffffffu);
            context_->OMSetDepthStencilState(transparentDepthState_.Get(), 0);
        }
        const bool twoSided = first.material && first.material->Surface().twoSided;
        context_->RSSetState(twoSided ? twoSidedRasterizerState_.Get() : rasterizerState_.Get());
        const std::uint64_t triangles = (first.mesh->IsIndexed() ? first.mesh->IndexCount() : first.mesh->VertexCount()) / 3;
        stats_.colorTriangles += triangles * group.count;
        if (group.instanced) {
            const RenderItem& item = items[group.first];
            BindMaterial(item);
            ID3D11Buffer* buffers[] = {item.mesh->vertices_.buffer_.Get(), instanceBuffer_.Get()};
            const UINT strides[] = {stride, static_cast<UINT>(sizeof(InstanceData))};
            const UINT offsets[] = {0, group.instanceOffset * static_cast<UINT>(sizeof(InstanceData))};
            context_->IASetInputLayout(instancedInputLayout_.Get());
            context_->VSSetShader(instancedVertexShader_.Get(), nullptr, 0);
            context_->IASetVertexBuffers(0, 2, buffers, strides, offsets);
            context_->IASetIndexBuffer(item.mesh->indices_->buffer_.Get(), DXGI_FORMAT_R32_UINT, 0);
            context_->DrawIndexedInstanced(item.mesh->indices_->IndexCount(), static_cast<UINT>(group.count), 0, 0, 0);
            ++stats_.colorDrawCalls;
            context_->IASetInputLayout(inputLayout_.Get());
            context_->VSSetShader(vertexShader_.Get(), nullptr, 0);
            continue;
        }
        for (std::size_t j = group.first; j < group.first + group.count; ++j) {
            ++stats_.colorDrawCalls;
            const RenderItem& item = items[j];
            ObjectConstants object{};
            DirectX::XMStoreFloat4x4(&object.worldViewProjection,
                DirectX::XMLoadFloat4x4(&item.world) * viewProjection);
            object.world = item.world;
            object.normalMatrix = ComputeNormalMatrix(item.world);
            context_->UpdateSubresource(objectBuffer_.Get(), 0, nullptr, &object, 0, 0);
            BindMaterial(item);
            ID3D11Buffer* vertexBuffer = item.mesh->vertices_.buffer_.Get();
            context_->IASetVertexBuffers(0, 1, &vertexBuffer, &stride, &offset);
            if (item.mesh->indices_) {
                context_->IASetIndexBuffer(item.mesh->indices_->buffer_.Get(), DXGI_FORMAT_R32_UINT, 0);
                context_->DrawIndexed(item.mesh->indices_->IndexCount(), 0, 0);
            } else {
                context_->IASetIndexBuffer(nullptr, DXGI_FORMAT_R32_UINT, 0);
                context_->Draw(item.mesh->vertices_.VertexCount(), 0);
            }
        }
    }
    if (blending) {
        context_->OMSetBlendState(nullptr, nullptr, 0xffffffffu);
        context_->OMSetDepthStencilState(depthStencilState_.Get(), 0);
    }
    gpuProfiler_.Mark(context_.Get(), 2);
    if (usePostProcess) {
        RenderPostProcess();
    }
    gpuProfiler_.Mark(context_.Get(), 3);
    gpuProfiler_.EndFrame(context_.Get());
    stats_.gpu = gpuProfiler_.Latest();
}

void D3D11Renderer::Check(HRESULT result, std::string_view operation) const {
    if (SUCCEEDED(result)) {
        return;
    }
    std::string message = std::string(operation) + " failed (HRESULT "
        + HexResult(result) + ").";
    if (device_ && (result == DXGI_ERROR_DEVICE_REMOVED
            || result == DXGI_ERROR_DEVICE_RESET || result == DXGI_ERROR_DEVICE_HUNG
            || result == DXGI_ERROR_DRIVER_INTERNAL_ERROR)) {
        message += " Device removal reason: " + HexResult(device_->GetDeviceRemovedReason()) + ".";
    }
    throw std::runtime_error(message);
}

void D3D11Renderer::CreateRenderTarget() {
    Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;
    Check(swapChain_->GetBuffer(0, IID_PPV_ARGS(backBuffer.GetAddressOf())),
        "IDXGISwapChain::GetBuffer");
    Check(device_->CreateRenderTargetView(backBuffer.Get(), nullptr,
        renderTarget_.ReleaseAndGetAddressOf()), "ID3D11Device::CreateRenderTargetView");

    D3D11_TEXTURE2D_DESC depthDescription{};
    depthDescription.Width = width_;
    depthDescription.Height = height_;
    depthDescription.MipLevels = 1;
    depthDescription.ArraySize = 1;
    depthDescription.Format = DXGI_FORMAT_D32_FLOAT;
    depthDescription.SampleDesc.Count = 1;
    depthDescription.Usage = D3D11_USAGE_DEFAULT;
    depthDescription.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    Check(device_->CreateTexture2D(&depthDescription, nullptr,
        depthTexture_.ReleaseAndGetAddressOf()), "ID3D11Device::CreateTexture2D (depth buffer)");
    Check(device_->CreateDepthStencilView(depthTexture_.Get(), nullptr,
        depthStencilView_.ReleaseAndGetAddressOf()), "ID3D11Device::CreateDepthStencilView");

    D3D11_VIEWPORT viewport{};
    viewport.Width = static_cast<float>(width_);
    viewport.Height = static_cast<float>(height_);
    viewport.MaxDepth = 1.0f;
    context_->RSSetViewports(1, &viewport);
}

void D3D11Renderer::CreateColorPipeline() {
    static_assert(std::is_standard_layout_v<ColoredVertex>);
    Check(device_->CreateVertexShader(HollowColoredVertexShader, sizeof(HollowColoredVertexShader),
        nullptr, vertexShader_.GetAddressOf()), "ID3D11Device::CreateVertexShader");
    Check(device_->CreateVertexShader(HollowInstancedVertexShader, sizeof(HollowInstancedVertexShader),
        nullptr, instancedVertexShader_.GetAddressOf()), "ID3D11Device::CreateVertexShader (instanced)");
    Check(device_->CreatePixelShader(HollowColoredPixelShader, sizeof(HollowColoredPixelShader),
        nullptr, pixelShader_.GetAddressOf()), "ID3D11Device::CreatePixelShader");

    const auto elements = VertexElements();
    Check(device_->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()),
        HollowColoredVertexShader, sizeof(HollowColoredVertexShader), inputLayout_.GetAddressOf()),
        "ID3D11Device::CreateInputLayout (colored vertices)");
    const auto instancedElements = InstancedElements();
    Check(device_->CreateInputLayout(instancedElements.data(), static_cast<UINT>(instancedElements.size()),
        HollowInstancedVertexShader, sizeof(HollowInstancedVertexShader), instancedInputLayout_.GetAddressOf()),
        "ID3D11Device::CreateInputLayout (instanced vertices)");

    D3D11_RASTERIZER_DESC rasterizer{};
    rasterizer.FillMode = D3D11_FILL_SOLID;
    rasterizer.CullMode = D3D11_CULL_BACK;
    rasterizer.DepthClipEnable = TRUE;
    Check(device_->CreateRasterizerState(&rasterizer, rasterizerState_.GetAddressOf()),
        "ID3D11Device::CreateRasterizerState");
    rasterizer.CullMode = D3D11_CULL_NONE;
    Check(device_->CreateRasterizerState(&rasterizer, twoSidedRasterizerState_.GetAddressOf()),
        "Create two-sided color rasterizer");

    const auto createConstantBuffer = [&](UINT byteWidth, ID3D11Buffer** buffer, const char* operation) {
        // Constant buffer sizes must be a multiple of 16 bytes (the ShaderConstants.h structs are).
        D3D11_BUFFER_DESC description{};
        description.ByteWidth = byteWidth;
        description.Usage = D3D11_USAGE_DEFAULT;
        description.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        Check(device_->CreateBuffer(&description, nullptr, buffer), operation);
    };
    createConstantBuffer(sizeof(ObjectConstants), objectBuffer_.GetAddressOf(),
        "ID3D11Device::CreateBuffer (object constants)");
    createConstantBuffer(sizeof(MaterialConstants), materialBuffer_.GetAddressOf(),
        "ID3D11Device::CreateBuffer (material constants)");
    createConstantBuffer(sizeof(PbrMaterialConstants), pbrMaterialBuffer_.GetAddressOf(),
        "ID3D11Device::CreateBuffer (PBR material constants)");
    createConstantBuffer(sizeof(FrameConstants), frameBuffer_.GetAddressOf(),
        "ID3D11Device::CreateBuffer (frame constants)");
    // One immutable sampler per (filter, address) pair; materials select by index at draw time.
    constexpr std::array<D3D11_FILTER, kSamplerFilterCount> filters{
        D3D11_FILTER_MIN_MAG_MIP_POINT, D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT,
        D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_FILTER_ANISOTROPIC};
    constexpr std::array<D3D11_TEXTURE_ADDRESS_MODE, kSamplerAddressCount> addresses{
        D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_CLAMP};
    for (std::size_t filter = 0; filter < kSamplerFilterCount; ++filter) {
        for (std::size_t address = 0; address < kSamplerAddressCount; ++address) {
            D3D11_SAMPLER_DESC samplerDescription{};
            samplerDescription.Filter = filters[filter];
            samplerDescription.AddressU = addresses[address];
            samplerDescription.AddressV = addresses[address];
            samplerDescription.AddressW = addresses[address];
            samplerDescription.MaxAnisotropy = 8;
            samplerDescription.ComparisonFunc = D3D11_COMPARISON_NEVER;
            samplerDescription.MaxLOD = D3D11_FLOAT32_MAX;
            Check(device_->CreateSamplerState(&samplerDescription,
                samplers_[filter * kSamplerAddressCount + address].GetAddressOf()),
                "ID3D11Device::CreateSamplerState");
        }
    }
    // s1: the comparison sampler of the shadow lookup. The lit pixel shader declares it in every frame, so it is
    // bound (and must exist) whether or not the shadow resources do. Result 1 where the receiver is not behind
    // the stored depth (LESS_EQUAL), bilinear between the four texels around the lookup; outside the map
    // everything counts as lit (border = far).
    D3D11_SAMPLER_DESC shadowSamplerDescription{};
    shadowSamplerDescription.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    shadowSamplerDescription.AddressU = D3D11_TEXTURE_ADDRESS_BORDER;
    shadowSamplerDescription.AddressV = D3D11_TEXTURE_ADDRESS_BORDER;
    shadowSamplerDescription.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
    shadowSamplerDescription.BorderColor[0] = shadowSamplerDescription.BorderColor[1]
        = shadowSamplerDescription.BorderColor[2] = shadowSamplerDescription.BorderColor[3] = 1.0f;
    shadowSamplerDescription.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    shadowSamplerDescription.MaxLOD = D3D11_FLOAT32_MAX;
    Check(device_->CreateSamplerState(&shadowSamplerDescription, shadowSampler_.GetAddressOf()),
        "ID3D11Device::CreateSamplerState (shadow comparison)");

    CD3D11_DEPTH_STENCIL_DESC depthDescription(D3D11_DEFAULT);
    depthDescription.DepthEnable = TRUE;
    depthDescription.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    depthDescription.DepthFunc = D3D11_COMPARISON_LESS;
    Check(device_->CreateDepthStencilState(&depthDescription, depthStencilState_.GetAddressOf()),
        "ID3D11Device::CreateDepthStencilState");
    // Blended glazing: tested against the opaque depth, never written, so panes behind panes and
    // the room behind them stay visible. Alpha accumulates as coverage for the readback.
    depthDescription.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    Check(device_->CreateDepthStencilState(&depthDescription, transparentDepthState_.GetAddressOf()),
        "ID3D11Device::CreateDepthStencilState (blended surfaces)");
    D3D11_BLEND_DESC blendDescription{};
    auto& blendTarget = blendDescription.RenderTarget[0];
    blendTarget.BlendEnable = TRUE;
    blendTarget.SrcBlend = D3D11_BLEND_SRC_ALPHA;
    blendTarget.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    blendTarget.BlendOp = D3D11_BLEND_OP_ADD;
    blendTarget.SrcBlendAlpha = D3D11_BLEND_ONE;
    blendTarget.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    blendTarget.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    blendTarget.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    Check(device_->CreateBlendState(&blendDescription, alphaBlendState_.GetAddressOf()),
        "ID3D11Device::CreateBlendState (blended surfaces)");
    logger_.Info("Colored 3D shader pipeline created: per-pixel lighting (ambient, "
        + std::to_string(kMaxDirectionalLights) + " directional lights, Blinn-Phong), "
        "world-view-projection and depth testing.");
}

void D3D11Renderer::Resize(UINT width, UINT height) {
    context_->OMSetRenderTargets(0, nullptr, nullptr);
    DestroyPostProcessResources();
    renderTarget_.Reset();
    depthStencilView_.Reset();
    depthTexture_.Reset();
    Check(swapChain_->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0),
        "IDXGISwapChain::ResizeBuffers");
    width_ = width;
    height_ = height;
    CreateRenderTarget();
    try {
        CreatePostProcessResources();
    } catch (const std::exception& error) {
        DestroyPostProcessResources();
        logger_.Warning(std::string("Post-process unavailable after resize: ") + error.what());
    }
    logger_.Info("Direct3D 11 back buffer resized: " + std::to_string(width_)
        + " x " + std::to_string(height_) + ".");
}

} // namespace hollow
