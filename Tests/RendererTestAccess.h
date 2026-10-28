#pragma once

#include "Engine/Renderer/D3D11Renderer.h"

#include <dxgi1_4.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>
#include <span>
#include <chrono>

namespace hollow {

struct CapturedFrame {
    UINT width;
    UINT height;
    std::vector<std::uint8_t> rgba;
};

// What is bound to the pipeline after a frame, read back from the device context.
struct PipelineSnapshot {
    bool shadowMapBoundAsInput = false;   // pixel-shader slot t1 (the shadow map SRV)
    bool backBufferBound = false;         // output merger: the swap chain render target ...
    bool mainDepthBound = false;          // ... and the ordinary depth buffer (not the shadow map's)
    UINT viewportWidth = 0;
    UINT viewportHeight = 0;
};

// The depth values of the shadow map, row by row (1.0 = nothing drawn there).
struct CapturedShadowMap {
    UINT width = 0;
    UINT height = 0;
    std::vector<float> depth;
};

// Test-only access to the renderer's internals: readback of the actual GPU render target and of the shadow
// map, the state left bound after a frame, the debug-layer messages and the resource lifecycle.
struct RendererTestAccess {
    struct BenchmarkTarget {
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> view;
    };
    static BenchmarkTarget CreateBenchmarkTarget(D3D11Renderer& renderer) {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width=renderer.width_;desc.Height=renderer.height_;desc.MipLevels=1;desc.ArraySize=1;
        desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;desc.SampleDesc.Count=1;
        desc.Usage=D3D11_USAGE_DEFAULT;desc.BindFlags=D3D11_BIND_RENDER_TARGET;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        renderer.Check(renderer.device_->CreateTexture2D(&desc,nullptr,texture.GetAddressOf()),"Create offscreen benchmark texture");
        BenchmarkTarget result;
        renderer.Check(renderer.device_->CreateRenderTargetView(texture.Get(),nullptr,result.view.GetAddressOf()),"Create offscreen benchmark target");
        return result;
    }
    // Production passes and shaders, but a separate texture and no swap-chain Present/readback.
    static void DrawBenchmarkOffscreen(D3D11Renderer& renderer,const BenchmarkTarget& target,
            const std::array<float,4>& clear,std::span<const RenderItem> items,
            const FrameMatrices& frame,const FrameLighting& lighting) {
        renderer.ValidateItems(items);
        const auto constants=renderer.PrepareFrameConstants(frame,lighting);
        auto original=renderer.renderTarget_;
        renderer.renderTarget_=target.view;
        const auto begin=std::chrono::steady_clock::now();
        try {renderer.DrawFrame(clear,items,frame,constants);} catch (...) {renderer.renderTarget_=original;throw;}
        renderer.stats_.cpuDrawMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
        renderer.renderTarget_=original;
    }
    static void FlushBenchmark(D3D11Renderer& renderer) {renderer.context_->Flush();}
    static DXGI_SWAP_CHAIN_DESC1 SwapChainDescription(D3D11Renderer& renderer) {
        DXGI_SWAP_CHAIN_DESC1 result{};renderer.Check(renderer.swapChain_->GetDesc1(&result),"Benchmark swap-chain description");return result;
    }
    static DXGI_OUTPUT_DESC OutputDescription(D3D11Renderer& renderer) {
        Microsoft::WRL::ComPtr<IDXGIOutput> output;
        renderer.Check(renderer.swapChain_->GetContainingOutput(output.GetAddressOf()),"Benchmark display output");
        DXGI_OUTPUT_DESC desc{};renderer.Check(output->GetDesc(&desc),"Benchmark output description");return desc;
    }
    static bool ShadowsAvailable(const D3D11Renderer& renderer) { return renderer.shadowsAvailable_; }
    // Local (dedicated) video memory this process has committed on the renderer's adapter
    // (DXGI 1.4 QueryVideoMemoryInfo, segment group LOCAL). The offline tools have no other
    // D3D client, so this is the whole renderer footprint: resources, swap chain and driver.
    struct VideoMemoryUsage { UINT64 current = 0, budget = 0; bool available = false; };
    static VideoMemoryUsage LocalVideoMemory(D3D11Renderer& renderer) {
        VideoMemoryUsage result;
        Microsoft::WRL::ComPtr<IDXGIDevice> device;
        Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
        Microsoft::WRL::ComPtr<IDXGIAdapter3> adapter3;
        DXGI_QUERY_VIDEO_MEMORY_INFO info{};
        if (FAILED(renderer.device_.As(&device)) || FAILED(device->GetAdapter(adapter.GetAddressOf()))
            || FAILED(adapter.As(&adapter3)) || FAILED(adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) {
            return result;
        }
        result.current = info.CurrentUsage;
        result.budget = info.Budget;
        result.available = true;
        return result;
    }
    // The per-frame constants exactly as RenderFrame prepares them (shadow matrix and parameters included).
    static FrameConstants PrepareFrameConstants(const FrameMatrices& frame, const FrameLighting& lighting) {
        return D3D11Renderer::PrepareFrameConstants(frame, lighting);
    }
    static void DestroyShadowResources(D3D11Renderer& renderer) { renderer.DestroyShadowResources(); }
    static void CreateShadowResources(D3D11Renderer& renderer) { renderer.CreateShadowResources(); }
    static void Resize(D3D11Renderer& renderer, UINT width, UINT height) { renderer.Resize(width, height); }
    static std::size_t DrawGroupCount(const D3D11Renderer& renderer) { return renderer.drawGroups_.size(); }
    static std::size_t InstancedGroupCount(const D3D11Renderer& renderer) {
        std::size_t count = 0;
        for (const auto& group : renderer.drawGroups_) {
            count += group.instanced ? 1 : 0;
        }
        return count;
    }

    static PipelineSnapshot Snapshot(D3D11Renderer& renderer) {
        PipelineSnapshot snapshot;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> shadowInput;
        renderer.context_->PSGetShaderResources(1, 1, shadowInput.GetAddressOf());
        snapshot.shadowMapBoundAsInput = shadowInput != nullptr;
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target;
        Microsoft::WRL::ComPtr<ID3D11DepthStencilView> depth;
        renderer.context_->OMGetRenderTargets(1, target.GetAddressOf(), depth.GetAddressOf());
        snapshot.backBufferBound = target != nullptr && target.Get() == renderer.renderTarget_.Get();
        snapshot.mainDepthBound = depth != nullptr && depth.Get() == renderer.depthStencilView_.Get();
        UINT count = 1;
        D3D11_VIEWPORT viewport{};
        renderer.context_->RSGetViewports(&count, &viewport);
        snapshot.viewportWidth = static_cast<UINT>(viewport.Width);
        snapshot.viewportHeight = static_cast<UINT>(viewport.Height);
        return snapshot;
    }

    // Debug-layer messages of severity warning or worse stored since the last call (the layer exists in
    // Debug builds on machines that have it). `layerPresent` tells whether there was a layer to ask.
    static std::vector<std::string> TakeDebugMessages(D3D11Renderer& renderer, bool& layerPresent) {
        std::vector<std::string> messages;
        Microsoft::WRL::ComPtr<ID3D11InfoQueue> queue;
        layerPresent = SUCCEEDED(renderer.device_.As(&queue));
        if (!layerPresent) {
            return messages;
        }
        const UINT64 stored = queue->GetNumStoredMessages();
        for (UINT64 index = 0; index < stored; ++index) {
            SIZE_T length = 0;
            if (FAILED(queue->GetMessage(index, nullptr, &length))) {
                continue;
            }
            std::vector<std::uint8_t> bytes(length);
            auto* message = reinterpret_cast<D3D11_MESSAGE*>(bytes.data());
            if (SUCCEEDED(queue->GetMessage(index, message, &length))
                    && message->Severity <= D3D11_MESSAGE_SEVERITY_WARNING) {
                messages.emplace_back(message->pDescription, message->DescriptionByteLength > 0 ? message->DescriptionByteLength - 1 : 0);
            }
        }
        queue->ClearStoredMessages();
        return messages;
    }

    static CapturedShadowMap CaptureShadowMap(D3D11Renderer& renderer) {
        if (!renderer.shadowTexture_) {
            throw std::runtime_error("The renderer has no shadow map.");
        }
        D3D11_TEXTURE2D_DESC description{};
        renderer.shadowTexture_->GetDesc(&description);
        description.Usage = D3D11_USAGE_STAGING;
        description.BindFlags = 0;
        description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
        renderer.Check(renderer.device_->CreateTexture2D(&description, nullptr, staging.GetAddressOf()),
            "Test shadow map staging texture creation");
        renderer.context_->CopyResource(staging.Get(), renderer.shadowTexture_.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        renderer.Check(renderer.context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Test shadow map map");
        struct UnmapGuard {
            ID3D11DeviceContext* context;
            ID3D11Resource* resource;
            ~UnmapGuard() { context->Unmap(resource, 0); }
        } guard{renderer.context_.Get(), staging.Get()};
        CapturedShadowMap captured;
        captured.width = description.Width;
        captured.height = description.Height;
        captured.depth.resize(static_cast<std::size_t>(description.Width) * description.Height);
        const auto* bytes = static_cast<const std::uint8_t*>(mapped.pData);
        for (UINT y = 0; y < description.Height; ++y) {
            const auto* row = reinterpret_cast<const std::uint32_t*>(bytes + static_cast<std::size_t>(mapped.RowPitch) * y);
            for (UINT x = 0; x < description.Width; ++x) {
                // R24G8: depth in the low 24 bits (unorm), stencil in the high 8.
                captured.depth[static_cast<std::size_t>(y) * description.Width + x] =
                    static_cast<float>(row[x] & 0x00FFFFFFu) / 16777215.0f;
            }
        }
        return captured;
    }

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
