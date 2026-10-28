#pragma once

// CPU-side mirror of the constant buffers read by Engine/Renderer/Shaders/*.hlsl. Every struct is
// laid out exactly like its HLSL cbuffer (16-byte registers, no member straddling a register
// boundary), and the static_asserts below pin sizes and offsets so that a drifting edit on either
// side fails to compile instead of rendering garbage.
//
//   b0  ObjectConstants    vertex shader   once per draw
//   b1  MaterialConstants  pixel shader    once per draw
//   b2  FrameConstants     pixel shader    once per frame
//   b3  shadow light matrix (one row_major float4x4)  vertex shader  once per shadow pass

#include "Engine/Renderer/Lighting.h"

#include <DirectXMath.h>

#include <array>
#include <cstddef>
#include <type_traits>

namespace hollow {

// Row-major storage and row vectors: position * world * view * projection. The matrices are copied
// as they are; there is no transpose anywhere between DirectXMath and HLSL (`row_major` in the
// cbuffer plus mul(vector, matrix) in the shader).
struct ObjectConstants {
    DirectX::XMFLOAT4X4 worldViewProjection{};
    DirectX::XMFLOAT4X4 world{};
    // Inverse transpose of the upper-left 3x3 of `world` (zero if that block is not invertible);
    // normals are transformed as row vectors, n * normalMatrix. See ComputeNormalMatrix.
    DirectX::XMFLOAT4X4 normalMatrix{};
};

struct MaterialConstants {
    DirectX::XMFLOAT4 baseColor{1.0f, 1.0f, 1.0f, 1.0f}; // sRGB
    float specularIntensity = 0.0f;
    float shininess = 32.0f;
    float normalEnabled = 0.0f;
    float normalStrength = 0.0f;
    DirectX::XMFLOAT4 surfaceParams{}; // cutoff, two-sided, water strength, packed response mode
    DirectX::XMFLOAT4 uvVelocity{}; // xy: UV units/second; z: water breakup amount; w unused
};

// Opt-in PBR controls. Kept in a separate register so the legacy ABI is untouched.
struct PbrMaterialConstants {
    float enabled = 0.0f;
    float metallic = 0.0f;
    float roughness = 1.0f;
    float ambientOcclusion = 1.0f;
};

struct FrameConstants {
    DirectX::XMFLOAT3 cameraPosition{};      // world space
    float padding0 = 0.0f;
    DirectX::XMFLOAT3 ambientColor{};        // linear light, already multiplied by the intensity
    float padding1 = 0.0f;
    // Unit vector from the surface toward the light (the negated light direction); w unused.
    std::array<DirectX::XMFLOAT4, kMaxDirectionalLights> lightDirection{};
    // Linear light color already multiplied by the intensity; w unused. Entries of lights that
    // are not in use are zero, so the shader can always evaluate all of them.
    std::array<DirectX::XMFLOAT4, kMaxDirectionalLights> lightColor{};
    // World -> shadow-map clip space of the first directional light (row vectors, same convention as every
    // other matrix; orthographic, z in [0, 1], 0 nearest to the light). Zero when no shadow map is used.
    DirectX::XMFLOAT4X4 shadowViewProjection{};
    // x: 1 when the lit shader must sample the shadow map this frame, 0 otherwise (then nothing else here
    //    is read). y: constant depth bias in shadow-map depth units. z: world size of one shadow texel,
    //    scales the normal-offset bias. w: 1 / kShadowMapResolution, the UV size of one texel.
    DirectX::XMFLOAT4 shadowParams{};
    // RGB: fog color decoded to linear light; w unused. Zero when fog is disabled.
    DirectX::XMFLOAT4 fogColor{};
    // x: enabled (1/0), y: start distance, z: reciprocal of (end - start), w unused.
    // All zero when disabled; shader must not evaluate the distance in that case.
    DirectX::XMFLOAT4 fogParams{};
    // Sky settings use this same per-frame buffer (b2) in SkyPixel.hlsl. All fields
    // stay zero when disabled, so the ordinary clear/background path is unchanged.
    DirectX::XMFLOAT4 skyHorizonColor{}; // linear RGB; w: sky enabled
    DirectX::XMFLOAT4 skyZenithColor{};  // linear RGB; w unused
    DirectX::XMFLOAT4 skySunColor{};     // linear RGB * intensity; w unused
    DirectX::XMFLOAT4 skySunDirection{}; // xyz: toward sun (zero without light); w: cosine angular radius
    // Unnormalized world-space viewing ray = forward + NDC.x * right + NDC.y * up.
    // One shared normalization of these three vectors preserves their field-of-view ratios.
    DirectX::XMFLOAT4 skyRayForward{};
    DirectX::XMFLOAT4 skyRayRight{};
    DirectX::XMFLOAT4 skyRayUp{};
    DirectX::XMFLOAT4 hemisphereSky{}; // linear RGB * intensity; w enabled
    DirectX::XMFLOAT4 hemisphereGround{}; // linear RGB * intensity; w unused
};

static_assert(std::is_standard_layout_v<ObjectConstants>);
static_assert(sizeof(ObjectConstants) == 192);
static_assert(offsetof(ObjectConstants, worldViewProjection) == 0);
static_assert(offsetof(ObjectConstants, world) == 64);
static_assert(offsetof(ObjectConstants, normalMatrix) == 128);

static_assert(std::is_standard_layout_v<MaterialConstants>);
static_assert(sizeof(MaterialConstants) == 64);
static_assert(sizeof(PbrMaterialConstants) == 16);
static_assert(offsetof(MaterialConstants, baseColor) == 0);
static_assert(offsetof(MaterialConstants, specularIntensity) == 16);
static_assert(offsetof(MaterialConstants, shininess) == 20);
static_assert(offsetof(MaterialConstants, normalEnabled) == 24);
static_assert(offsetof(MaterialConstants, normalStrength) == 28);

static_assert(std::is_standard_layout_v<FrameConstants>);
static_assert(kMaxDirectionalLights == 4, "ColoredPixel.hlsl unrolls exactly four lights");
static_assert(sizeof(FrameConstants) == 416);
static_assert(offsetof(FrameConstants, cameraPosition) == 0);
static_assert(offsetof(FrameConstants, ambientColor) == 16);
static_assert(offsetof(FrameConstants, lightDirection) == 32);
static_assert(offsetof(FrameConstants, lightColor) == 96);
static_assert(offsetof(FrameConstants, shadowViewProjection) == 160);
static_assert(offsetof(FrameConstants, shadowParams) == 224);
static_assert(offsetof(FrameConstants, fogColor) == 240);
static_assert(offsetof(FrameConstants, fogParams) == 256);
static_assert(offsetof(FrameConstants, skyHorizonColor) == 272);
static_assert(offsetof(FrameConstants, skyZenithColor) == 288);
static_assert(offsetof(FrameConstants, skySunColor) == 304);
static_assert(offsetof(FrameConstants, skySunDirection) == 320);
static_assert(offsetof(FrameConstants, skyRayForward) == 336);
static_assert(offsetof(FrameConstants, skyRayRight) == 352);
static_assert(offsetof(FrameConstants, skyRayUp) == 368);
static_assert(offsetof(FrameConstants, hemisphereSky) == 384);
static_assert(offsetof(FrameConstants, hemisphereGround) == 400);
static_assert(offsetof(MaterialConstants, surfaceParams) == 32);
static_assert(offsetof(MaterialConstants, uvVelocity) == 48);

} // namespace hollow
