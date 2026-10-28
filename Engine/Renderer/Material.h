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

// Optional surface effects. All defaults retain the original opaque rendering path.
struct SurfaceSettings {
    float alphaCutoff = 0.0f; // 0 disables cutout; otherwise discard alpha below this [0,1] threshold
    bool twoSided = false;
    DirectX::XMFLOAT2 uvVelocity{0, 0}; // UV units/second, driven by FrameLighting::timeSeconds
    float waterReflection = 0.0f; // [0,1], cheap procedural sky reflection with dielectric Fresnel
    float waterBreakupAmount = 0.0f; // [0,1], opt-in world-space multi-frequency breakup
    // 1 water, 2 near cutout foliage,
    // 3 glazing: dielectric Fresnel mixes a procedural environment (sky above the horizon, the
    //   ground hemisphere below) and the sun highlight over the base color; with alphaBlend the
    //   base alpha is the pane's opacity and the scene behind shows through where Fresnel is low,
    // 4 authored foliage: vertex normals describe the crown and are kept on back faces (no
    //   two-sided flip); wrapped diffuse plus translucency toward the shadow-casting light.
    int responseMode = 0;
    float responseStrength = 0.0f;
    // Blended transparency: drawn after every opaque item, far to near, without depth writes,
    // and left out of the shadow map. Meant for thin glazing; opaque items keep their order.
    bool alphaBlend = false;
};

struct PbrSettings {
    bool enabled = false;
    float metallic = 0.0f;
    float roughness = 1.0f;
    float ambientOcclusion = 1.0f;
};

// Immutable surface description: base color (multiplies vertex color and the albedo texture),
// optional albedo texture and the sampler used to read it, plus the Blinn-Phong highlight
// (specular intensity and shininess, see Lighting.h). An optional linear-data tangent-space normal
// map uses the same UVs/sampler; its +X/+Y axes follow increasing U/V, and +Z is the surface normal.
// A material without an albedo texture renders with base color * vertex color only.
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
    [[nodiscard]] bool HasNormalMap() const noexcept { return normalMap_ && normalMap_->IsValid(); }
    [[nodiscard]] const TextureHandle& NormalMap() const noexcept { return normalMap_; }
    [[nodiscard]] float NormalStrength() const noexcept { return normalStrength_; }
    [[nodiscard]] const SurfaceSettings& Surface() const noexcept { return surface_; }
    [[nodiscard]] const PbrSettings& Pbr() const noexcept { return pbr_; }

private:
    friend class D3D11Renderer;
    static MaterialHandle Create(DirectX::XMFLOAT4 baseColor, TextureHandle texture,
            TextureSampling sampling, SpecularParams specular, TextureHandle normalMap,
            float normalStrength, SurfaceSettings surface, PbrSettings pbr = {}) {
        return MaterialHandle(new Material(baseColor, std::move(texture), sampling, specular,
            std::move(normalMap), normalStrength, surface, pbr));
    }
    Material(DirectX::XMFLOAT4 baseColor, TextureHandle texture, TextureSampling sampling,
            SpecularParams specular, TextureHandle normalMap, float normalStrength, SurfaceSettings surface,
            PbrSettings pbr)
        : baseColor_(baseColor), texture_(std::move(texture)), sampling_(sampling),
          specular_(specular), normalMap_(std::move(normalMap)), normalStrength_(normalStrength), surface_(surface),
          pbr_(pbr) {}

    DirectX::XMFLOAT4 baseColor_;
    TextureHandle texture_;
    TextureSampling sampling_;
    SpecularParams specular_;
    TextureHandle normalMap_;
    float normalStrength_ = 1.0f;
    SurfaceSettings surface_{};
    PbrSettings pbr_{};
};

} // namespace hollow
