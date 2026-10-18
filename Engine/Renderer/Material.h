#pragma once

#include "Engine/Renderer/RenderHandles.h"
#include "Engine/Renderer/Texture.h"
#include "Engine/Renderer/TextureTypes.h"

#include <DirectXMath.h>

#include <memory>
#include <utility>

namespace hollow {

class D3D11Renderer;

// Immutable surface description: base color (multiplies vertex color and the albedo texture),
// optional albedo texture and the sampler used to read it. A material without a texture renders
// with base color * vertex color only. Materials are cheap and many can share one texture.
class Material final {
public:
    Material(const Material&) = delete;
    Material& operator=(const Material&) = delete;
    Material(Material&&) = delete;
    Material& operator=(Material&&) = delete;
    ~Material() = default;

    [[nodiscard]] const DirectX::XMFLOAT4& BaseColor() const noexcept { return baseColor_; }
    [[nodiscard]] bool HasTexture() const noexcept { return texture_ && texture_->IsValid(); }
    [[nodiscard]] const TextureHandle& AlbedoTexture() const noexcept { return texture_; }
    [[nodiscard]] const TextureSampling& Sampling() const noexcept { return sampling_; }

private:
    friend class D3D11Renderer;
    static MaterialHandle Create(DirectX::XMFLOAT4 baseColor, TextureHandle texture,
            TextureSampling sampling) {
        return MaterialHandle(new Material(baseColor, std::move(texture), sampling));
    }
    Material(DirectX::XMFLOAT4 baseColor, TextureHandle texture, TextureSampling sampling)
        : baseColor_(baseColor), texture_(std::move(texture)), sampling_(sampling) {}

    DirectX::XMFLOAT4 baseColor_;
    TextureHandle texture_;
    TextureSampling sampling_;
};

} // namespace hollow
