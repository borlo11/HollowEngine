#include "Engine/Renderer/D3D11Renderer.h"

#include "Engine/Core/Logger.h"

#include "ColoredVertexShader.h"
#include "ColoredPixelShader.h"

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_properties.h>

#include <algorithm>
#include <array>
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

namespace hollow {
namespace {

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

} // namespace

D3D11Renderer::D3D11Renderer(Logger& logger, SDL_Window* window)
    : logger_(logger), window_(window) {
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
    logger_.Info("Direct3D 11 renderer created: " + std::to_string(width_)
        + " x " + std::to_string(height_) + "; VSync enabled.");
}

D3D11Renderer::~D3D11Renderer() noexcept {
    if (context_) {
        context_->ClearState();
        context_->Flush();
    }
    renderTarget_.Reset();
    depthStencilView_.Reset();
    depthTexture_.Reset();
    depthStencilState_.Reset();
    transformBuffer_.Reset();
    materialBuffer_.Reset();
    samplerState_.Reset();
    rasterizerState_.Reset();
    inputLayout_.Reset();
    pixelShader_.Reset();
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
    logger_.Info("Immutable vertex buffer created: " + std::to_string(vertices.size())
        + " vertices.");
    return VertexBuffer(std::move(buffer), static_cast<std::uint32_t>(vertices.size()));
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

std::shared_ptr<const Texture> D3D11Renderer::CreateSolidTexture(std::array<std::uint8_t, 4> rgba) {
    D3D11_TEXTURE2D_DESC description{};
    description.Width = 1;
    description.Height = 1;
    description.MipLevels = 1;
    description.ArraySize = 1;
    description.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    description.SampleDesc.Count = 1;
    description.Usage = D3D11_USAGE_IMMUTABLE;
    description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data{};
    data.pSysMem = rgba.data();
    data.SysMemPitch = sizeof(rgba);
    Microsoft::WRL::ComPtr<ID3D11Texture2D> resource;
    Check(device_->CreateTexture2D(&description, &data, resource.GetAddressOf()),
        "ID3D11Device::CreateTexture2D (solid texture)");
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
    Check(device_->CreateShaderResourceView(resource.Get(), nullptr, view.GetAddressOf()),
        "ID3D11Device::CreateShaderResourceView (solid texture)");
    return Texture::Create(std::move(resource), std::move(view));
}

MaterialHandle D3D11Renderer::CreateMaterial(DirectX::XMFLOAT4 baseColor,
        std::shared_ptr<const Texture> texture) {
    return Material::Create(baseColor, std::move(texture));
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
        if (item.material && item.material->HasTexture()) {
            // Material texture ownership is immutable and validated at binding time.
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

bool D3D11Renderer::RenderFrame(const std::array<float, 4>& clearColor,
        std::span<const RenderItem> items, const FrameMatrices& frame) {
    ValidateItems(items);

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

    DrawFrame(clearColor, items, frame);
    const HRESULT result = swapChain_->Present(1, 0);
    if (result == DXGI_STATUS_OCCLUDED) {
        occluded_ = true;
        return false;
    }
    Check(result, "IDXGISwapChain::Present");
    return true;
}

void D3D11Renderer::DrawFrame(const std::array<float, 4>& clearColor,
        std::span<const RenderItem> items, const FrameMatrices& frame) {
    // Flip-model presentation unbinds the back buffer; bind it again every frame.
    ID3D11RenderTargetView* target = renderTarget_.Get();
    context_->OMSetRenderTargets(1, &target, depthStencilView_.Get());
    context_->OMSetDepthStencilState(depthStencilState_.Get(), 0);
    context_->ClearRenderTargetView(target, clearColor.data());
    context_->ClearDepthStencilView(depthStencilView_.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
    const DirectX::XMMATRIX viewProjection = DirectX::XMLoadFloat4x4(&frame.view)
        * DirectX::XMLoadFloat4x4(&frame.projection);
    ID3D11Buffer* constants = transformBuffer_.Get();
    context_->VSSetConstantBuffers(0, 1, &constants);
    ID3D11Buffer* materialConstants = materialBuffer_.Get();
    context_->VSSetConstantBuffers(1, 1, &materialConstants);
    context_->PSSetConstantBuffers(1, 1, &materialConstants);
    ID3D11SamplerState* sampler = samplerState_.Get();
    context_->PSSetSamplers(0, 1, &sampler);
    context_->IASetInputLayout(inputLayout_.Get());
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context_->VSSetShader(vertexShader_.Get(), nullptr, 0);
    context_->PSSetShader(pixelShader_.Get(), nullptr, 0);
    context_->RSSetState(rasterizerState_.Get());
    constexpr UINT stride = sizeof(ColoredVertex);
    constexpr UINT offset = 0;
    for (const auto& item : items) {
        const DirectX::XMMATRIX world = DirectX::XMLoadFloat4x4(&item.world);
        RenderTransform transform{};
        DirectX::XMStoreFloat4x4(&transform.worldViewProjection, world * viewProjection);
        context_->UpdateSubresource(transformBuffer_.Get(), 0, nullptr,
            &transform.worldViewProjection, 0, 0);
        struct MaterialConstants { DirectX::XMFLOAT4 baseColor; float hasTexture; float padding[3]; } material{};
        if (item.material) {
            material.baseColor = item.material->BaseColor();
            material.hasTexture = item.material->HasTexture() ? 1.0f : 0.0f;
        } else {
            material.baseColor = {1.0f, 1.0f, 1.0f, 1.0f};
        }
        context_->UpdateSubresource(materialBuffer_.Get(), 0, nullptr, &material, 0, 0);
        ID3D11ShaderResourceView* textureView = nullptr;
        if (item.material && item.material->HasTexture()) textureView = item.material->texture_->view_.Get();
        context_->PSSetShaderResources(0, 1, &textureView);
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
    static_assert(sizeof(RenderTransform) == 64);
    Check(device_->CreateVertexShader(HollowColoredVertexShader, sizeof(HollowColoredVertexShader),
        nullptr, vertexShader_.GetAddressOf()), "ID3D11Device::CreateVertexShader");
    Check(device_->CreatePixelShader(HollowColoredPixelShader, sizeof(HollowColoredPixelShader),
        nullptr, pixelShader_.GetAddressOf()), "ID3D11Device::CreatePixelShader");

    const D3D11_INPUT_ELEMENT_DESC elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,
            static_cast<UINT>(offsetof(ColoredVertex, position)), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0,
            static_cast<UINT>(offsetof(ColoredVertex, color)), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0,
            static_cast<UINT>(offsetof(ColoredVertex, uv)), D3D11_INPUT_PER_VERTEX_DATA, 0}
    };
    Check(device_->CreateInputLayout(elements, static_cast<UINT>(std::size(elements)),
        HollowColoredVertexShader, sizeof(HollowColoredVertexShader), inputLayout_.GetAddressOf()),
        "ID3D11Device::CreateInputLayout (colored vertices)");

    D3D11_RASTERIZER_DESC rasterizer{};
    rasterizer.FillMode = D3D11_FILL_SOLID;
    rasterizer.CullMode = D3D11_CULL_BACK;
    rasterizer.DepthClipEnable = TRUE;
    Check(device_->CreateRasterizerState(&rasterizer, rasterizerState_.GetAddressOf()),
        "ID3D11Device::CreateRasterizerState");

    D3D11_BUFFER_DESC transformDescription{};
    transformDescription.ByteWidth = sizeof(RenderTransform);
    transformDescription.Usage = D3D11_USAGE_DEFAULT;
    transformDescription.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    Check(device_->CreateBuffer(&transformDescription, nullptr,
        transformBuffer_.GetAddressOf()), "ID3D11Device::CreateBuffer (render transform)");
    D3D11_BUFFER_DESC materialDescription{};
    materialDescription.ByteWidth = 32;
    materialDescription.Usage = D3D11_USAGE_DEFAULT;
    materialDescription.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    Check(device_->CreateBuffer(&materialDescription, nullptr,
        materialBuffer_.GetAddressOf()), "ID3D11Device::CreateBuffer (material)");
    D3D11_SAMPLER_DESC samplerDescription{};
    samplerDescription.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    samplerDescription.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
    samplerDescription.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
    samplerDescription.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    samplerDescription.MaxLOD = D3D11_FLOAT32_MAX;
    Check(device_->CreateSamplerState(&samplerDescription, samplerState_.GetAddressOf()),
        "ID3D11Device::CreateSamplerState");

    CD3D11_DEPTH_STENCIL_DESC depthDescription(D3D11_DEFAULT);
    depthDescription.DepthEnable = TRUE;
    depthDescription.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    depthDescription.DepthFunc = D3D11_COMPARISON_LESS;
    Check(device_->CreateDepthStencilState(&depthDescription, depthStencilState_.GetAddressOf()),
        "ID3D11Device::CreateDepthStencilState");
    logger_.Info("Colored 3D shader pipeline created: world-view-projection and depth testing.");
}

void D3D11Renderer::Resize(UINT width, UINT height) {
    context_->OMSetRenderTargets(0, nullptr, nullptr);
    renderTarget_.Reset();
    depthStencilView_.Reset();
    depthTexture_.Reset();
    Check(swapChain_->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0),
        "IDXGISwapChain::ResizeBuffers");
    width_ = width;
    height_ = height;
    CreateRenderTarget();
    logger_.Info("Direct3D 11 back buffer resized: " + std::to_string(width_)
        + " x " + std::to_string(height_) + ".");
}

} // namespace hollow
