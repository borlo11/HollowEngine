#pragma once

#include <DirectXMath.h>

#include <array>
#include <cstddef>
#include <cstdint>

namespace hollow {

// Lighting model of the engine (0.09): per-pixel Lambert diffuse plus Blinn-Phong specular, one
// constant ambient term and up to kMaxDirectionalLights directional lights, evaluated in linear
// light and encoded to sRGB at the end (see Engine/Renderer/Shaders/ColoredPixel.hlsl).
//
//   surface = albedo * (ambient + sum_i lightColor_i * max(N.L_i, 0))
//             + sum_i lightColor_i * specularIntensity * max(N.H_i, 0)^shininess   [only if N.L_i > 0]
//   albedo  = vertexColor * material.baseColor * texture      (all in linear light)
//   H_i     = normalize(L_i + V),  V = direction from the surface to the camera
//
// Conventions shared by the CPU and the shader:
//   * Row-major matrices and row vectors (DirectXMath): a position is transformed as p * M.
//   * World space is left-handed; +Y is up. Normals are transformed with the inverse transpose of
//     the world matrix (ComputeNormalMatrix), so they stay perpendicular under non-uniform scale.
//   * Every color written in code (vertex, material, light, ambient) is an sRGB display value in
//     [0, 1]; intensities, specular intensity and shininess are plain linear numbers.
//   * Light intensities are not tone-mapped: the final color is clamped to [0, 1].
//   * No shadows, no attenuation, no point/spot lights, no normal maps.

inline constexpr std::size_t kMaxDirectionalLights = 4;
inline constexpr float kMaxLightIntensity = 10000.0f;
inline constexpr float kMinShininess = 1.0f;
inline constexpr float kMaxShininess = 1024.0f;
inline constexpr float kMaxSpecularIntensity = 100.0f;

struct DirectionalLight {
    // World-space direction in which the light travels, i.e. from the light toward the scene
    // (straight down is {0, -1, 0}). Need not be normalized; must be finite and not zero.
    DirectX::XMFLOAT3 direction{0.0f, -1.0f, 0.0f};
    // sRGB color, each component in [0, 1] (larger values are clamped by the color decode; use
    // `intensity` for brightness).
    DirectX::XMFLOAT3 color{1.0f, 1.0f, 1.0f};
    // Linear multiplier of the decoded color, 0 .. kMaxLightIntensity.
    float intensity = 1.0f;
};

// Lighting of one rendered frame.
//
// A default-constructed FrameLighting is "unlit": white ambient of intensity 1 and no lights, so
// every surface shows exactly albedo * 1 and the output equals the pre-0.09 renderer bit for bit.
struct FrameLighting {
    DirectX::XMFLOAT3 ambientColor{1.0f, 1.0f, 1.0f};
    float ambientIntensity = 1.0f;
    // Only the first `directionalLightCount` entries are used.
    std::array<DirectionalLight, kMaxDirectionalLights> directionalLights{};
    std::uint32_t directionalLightCount = 0;
};

// Blinn-Phong highlight of a material. The highlight is white (dielectric): it takes the color of
// the light, not of the surface.
struct SpecularParams {
    // 0 = matte (default). Scales the highlight; 0 .. kMaxSpecularIntensity.
    float intensity = 0.0f;
    // Blinn-Phong exponent, kMinShininess .. kMaxShininess. Larger values give a tighter highlight.
    float shininess = 32.0f;
};

} // namespace hollow
