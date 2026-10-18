#pragma once

#include "Engine/Assets/MipChain.h"
#include "Engine/Renderer/RenderHandles.h"

#include <d3d11.h>
#include <wrl/client.h>

#include <cstdint>
#include <memory>
#include <utility>

namespace hollow {

class D3D11Renderer;

// Immutable 2D GPU texture plus its shader resource view. Created only by D3D11Renderer (or the
// AssetManager through it) and shared through TextureHandle: two materials that name the same
// handle share one GPU resource.
class Texture final {
public:
    Texture(const Texture&) = delete;
    Texture& operator=(const Texture&) = delete;
    Texture(Texture&& other) noexcept
        : resource_(std::move(other.resource_)), view_(std::move(other.view_)),
          width_(other.width_), height_(other.height_), mipLevels_(other.mipLevels_),
          colorSpace_(other.colorSpace_) {
        other.width_ = other.height_ = other.mipLevels_ = 0;
    }
    Texture& operator=(Texture&& other) noexcept {
        if (this != &other) {
            resource_ = std::move(other.resource_);
            view_ = std::move(other.view_);
            width_ = other.width_;
            height_ = other.height_;
            mipLevels_ = other.mipLevels_;
            colorSpace_ = other.colorSpace_;
            other.width_ = other.height_ = other.mipLevels_ = 0;
        }
        return *this;
    }
    ~Texture() = default;

    [[nodiscard]] bool IsValid() const noexcept { return view_ != nullptr; }
    [[nodiscard]] std::uint32_t Width() const noexcept { return width_; }
    [[nodiscard]] std::uint32_t Height() const noexcept { return height_; }
    [[nodiscard]] std::uint32_t MipLevels() const noexcept { return mipLevels_; }
    [[nodiscard]] ColorSpace GetColorSpace() const noexcept { return colorSpace_; }
    // Address of the underlying GPU resource; only meaningful for identity comparisons
    // ("do these two textures share one GPU allocation?").
    [[nodiscard]] const void* ResourceIdentity() const noexcept { return resource_.Get(); }

private:
    friend class D3D11Renderer;
    static TextureHandle Create(Microsoft::WRL::ComPtr<ID3D11Texture2D> resource,
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view, std::uint32_t width,
        std::uint32_t height, std::uint32_t mipLevels, ColorSpace colorSpace) {
        return TextureHandle(new Texture(std::move(resource), std::move(view), width, height,
            mipLevels, colorSpace));
    }
    Texture(Microsoft::WRL::ComPtr<ID3D11Texture2D> resource,
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view, std::uint32_t width,
            std::uint32_t height, std::uint32_t mipLevels, ColorSpace colorSpace) noexcept
        : resource_(std::move(resource)), view_(std::move(view)), width_(width),
          height_(height), mipLevels_(mipLevels), colorSpace_(colorSpace) {}

    Microsoft::WRL::ComPtr<ID3D11Texture2D> resource_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view_;
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
    std::uint32_t mipLevels_ = 0;
    ColorSpace colorSpace_ = ColorSpace::Srgb;
};

} // namespace hollow
