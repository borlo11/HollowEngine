#pragma once

#include "Engine/Renderer/ColoredVertex.h"
#include "Engine/Renderer/RenderTransform.h"
#include "Engine/Renderer/VertexBuffer.h"

#include <SDL3/SDL_video.h>

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <array>
#include <span>
#include <string_view>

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
    [[nodiscard]] float AspectRatio() const;
    [[nodiscard]] bool RenderFrame(const std::array<float, 4>& clearColor,
        const VertexBuffer* geometry = nullptr, const RenderTransform& transform = {});

private:
    friend struct RendererTestAccess;

    void Check(HRESULT result, std::string_view operation) const;
    void CreateRenderTarget();
    void CreateColorPipeline();
    void DrawFrame(const std::array<float, 4>& clearColor, const VertexBuffer* geometry,
        const RenderTransform& transform = {});
    void Resize(UINT width, UINT height);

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
    Microsoft::WRL::ComPtr<ID3D11VertexShader> vertexShader_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> pixelShader_;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> inputLayout_;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> rasterizerState_;
    UINT width_ = 0;
    UINT height_ = 0;
    bool occluded_ = false;
};

} // namespace hollow
