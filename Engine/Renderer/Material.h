#pragma once

#include "Engine/Renderer/Lighting.h"
#include "Engine/Renderer/RenderHandles.h"
#include "Engine/Renderer/Texture.h"
#include "Engine/Renderer/TextureTypes.h"

#include <DirectXMath.h>

#include <memory>
#include <utility>

namespace hollow {

class D3D11Renderer;

// Immutable surface description: base color (multiplies vertex color and the albedo texture),
// optional albedo texture and the sampler used to read it, plus the Blinn-Phong highlight
// (specular intensity and shininess, see Lighting.h). A material without a texture renders with
// base color * vertex color only. Materials are cheap and many can share one texture.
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
    [[nodiscard]] const SpecularParams& Specular() const noexcept { return specular_; }

private:
    friend class D3D11Renderer;
    static MaterialHandle Create(DirectX::XMFLOAT4 baseColor, TextureHandle texture,
            TextureSampling sampling, SpecularParams specular) {
        return MaterialHandle(new Material(baseColor, std::move(texture), sampling, specular));
    }
    Material(DirectX::XMFLOAT4 baseColor, TextureHandle texture, TextureSampling sampling,
            SpecularParams specular)
        : baseColor_(baseColor), texture_(std::move(texture)), sampling_(sampling),
          specular_(specular) {}

    DirectX::XMFLOAT4 baseColor_;
    TextureHandle texture_;
    TextureSampling sampling_;
    SpecularParams specular_;
};

} // namespace hollow
