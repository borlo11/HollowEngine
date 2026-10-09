#pragma once

#include "Engine/Renderer/Texture.h"

#include <DirectXMath.h>

#include <memory>

namespace hollow {

class D3D11Renderer;
class Material;
using MaterialHandle = std::shared_ptr<const Material>;

class Material final {
public:
    Material(const Material&) = delete;
    Material& operator=(const Material&) = delete;
    Material(Material&&) = delete;
    Material& operator=(Material&&) = delete;
    ~Material() = default;

    [[nodiscard]] const DirectX::XMFLOAT4& BaseColor() const noexcept { return baseColor_; }
    [[nodiscard]] bool HasTexture() const noexcept { return texture_ && texture_->IsValid(); }

private:
    friend class D3D11Renderer;
    static MaterialHandle Create(DirectX::XMFLOAT4 baseColor,
        std::shared_ptr<const Texture> texture) {
        return MaterialHandle(new Material(baseColor, std::move(texture)));
    }
    Material(DirectX::XMFLOAT4 baseColor, std::shared_ptr<const Texture> texture)
        : baseColor_(baseColor), texture_(std::move(texture)) {}

    DirectX::XMFLOAT4 baseColor_;
    std::shared_ptr<const Texture> texture_;
};

} // namespace hollow
