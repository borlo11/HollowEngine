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
//   * No attenuation or point/spot lights. Materials can opt into linear-data normal maps.
//   * Shadows: opt-in per frame through FrameLighting::shadow, cast by the FIRST directional light only
//     (see ShadowSettings). The shadowed term is that light's diffuse and specular contribution;
//     ambient light and the other lights are never darkened.

inline constexpr std::size_t kMaxDirectionalLights = 4;
// Side of the square shadow map, in texels (one fixed size for every frame and every window size).
inline constexpr std::uint32_t kShadowMapResolution = 2048;
inline constexpr float kMaxShadowDistance = 1000.0f;
inline constexpr float kMaxShadowDepthBias = 10.0f;
inline constexpr float kMaxLightIntensity = 10000.0f;
inline constexpr float kMinShininess = 1.0f;
inline constexpr float kMaxShininess = 1024.0f;
inline constexpr float kMaxSpecularIntensity = 100.0f;
inline constexpr float kMaxFogDistance = 100000.0f;
inline constexpr float kMinFogRange = 0.001f;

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

// Directional shadow mapping of one frame. The shadow map follows the camera: it is fitted to the bounding
// sphere of the part of the view frustum closer than `maxDistance` (or the far plane, if that is nearer) and
// snapped to whole texels so that the shadows do not shimmer while the camera moves.
//
// When `enabled` is set, the renderer draws every render item into the shadow map (instanced batches
// with a real instanced draw) before the color pass, and the lit pixel shader compares each surface
// point with it using a 3x3 percentage-closer filter. The frame is rendered WITHOUT shadows, with
// no error, when the frame has no directional light, when the projection matrix is not a left-handed
// perspective projection, when `maxDistance` does not reach past the near plane, when the camera is so far
// from the origin that the light volume cannot be represented in floats, or when the renderer could not
// create its shadow resources. (Invalid matrices or lights are still rejected for the whole frame, as
// always: std::invalid_argument before any drawing.)
struct ShadowSettings {
    bool enabled = false;
    // End of the fitted frustum slice, in world units from the camera along its view direction: 0 (exclusive)
    // .. kMaxShadowDistance. Everything up to this distance is inside the shadow map; shadows are also computed
    // beyond it, as far as the bounding sphere reaches (about twice the distance for a 60 degree, 16:9 view),
    // and not beyond. A shorter distance gives sharper shadows.
    float maxDistance = 50.0f;
    // Constant depth bias in world units against shadow acne (self-shadowing), 0 .. kMaxShadowDepthBias.
    // The shader also offsets the lookup point along the surface normal by up to 1.5 texels at
    // grazing angles. Too much bias detaches shadows from their casters (peter-panning).
    float depthBias = 0.05f;
    std::uint32_t resolution = kShadowMapResolution; // 512, 1024, 2048 or 4096; resized only on change
};

// Atmospheric perspective based on radial world-space distance from the camera. Between start
// and end a smoothstep ramp blends the lit surface toward `color` in linear light. Match this
// sRGB color to the sky/clear color to fade distant scenery naturally into the horizon.
// Disabled by default; disabled settings are ignored and preserve the ordinary lighting path.
struct FogSettings {
    bool enabled = false;
    DirectX::XMFLOAT3 color{0.60f, 0.65f, 0.65f}; // sRGB, each component in [0, 1]
    float startDistance = 30.0f; // finite, non-negative world units
    float endDistance = 140.0f; // <= kMaxFogDistance, at least kMinFogRange past start
};

// A procedural atmosphere for outdoor scenes. Colors are sRGB values in [0, 1]. The
// horizon remains at world-space Y = 0 as the camera turns; the first directional light
// supplies the sun direction. Without that light the sky still renders its gradient.
// Only enabled settings are validated. Sky cameras use a left-handed perspective projection.
struct SkySettings {
    bool enabled = false;
    DirectX::XMFLOAT3 horizonColor{0.65f, 0.68f, 0.69f};
    DirectX::XMFLOAT3 zenithColor{0.28f, 0.42f, 0.57f};
    DirectX::XMFLOAT3 sunColor{1.0f, 0.87f, 0.66f};
    float sunIntensity = 1.0f; // finite, 0 .. 10
    float sunSizeDegrees = 0.65f; // angular radius, finite, 0.05 .. 5 degrees
};

struct HemisphereAmbientSettings {
    bool enabled = false;
    DirectX::XMFLOAT3 skyColor{0.65f, 0.75f, 0.90f};
    DirectX::XMFLOAT3 groundColor{0.25f, 0.23f, 0.19f};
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
    // The first directional light (index 0) is the one that casts shadows.
    ShadowSettings shadow{};
    FogSettings fog{};
    SkySettings sky{};
    HemisphereAmbientSettings hemisphere{}; // replaces constant ambient only when enabled
    float timeSeconds = 0.0f; // finite, [-1e6,+1e6]; explicit clock for deterministic material animation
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
