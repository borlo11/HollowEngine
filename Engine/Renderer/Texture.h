#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <cstdint>
#include <utility>

namespace hollow {

class D3D11Renderer;

class Texture final {
public:
    Texture(const Texture&) = delete;
    Texture& operator=(const Texture&) = delete;
    Texture(Texture&& other) noexcept
        : resource_(std::move(other.resource_)), view_(std::move(other.view_)) {}
    Texture& operator=(Texture&& other) noexcept {
        if (this != &other) {
            resource_ = std::move(other.resource_);
            view_ = std::move(other.view_);
        }
        return *this;
    }
    ~Texture() = default;

    [[nodiscard]] bool IsValid() const noexcept { return view_ != nullptr; }

private:
    friend class D3D11Renderer;
    static std::shared_ptr<const Texture> Create(
        Microsoft::WRL::ComPtr<ID3D11Texture2D> resource,
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view) {
        return std::shared_ptr<const Texture>(new Texture(std::move(resource), std::move(view)));
    }
    Texture(Microsoft::WRL::ComPtr<ID3D11Texture2D> resource,
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view) noexcept
        : resource_(std::move(resource)), view_(std::move(view)) {}

    Microsoft::WRL::ComPtr<ID3D11Texture2D> resource_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view_;
};

} // namespace hollow
