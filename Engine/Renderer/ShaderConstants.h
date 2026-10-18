#pragma once

// CPU-side mirror of the constant buffers read by Engine/Renderer/Shaders/*.hlsl. Every struct is
// laid out exactly like its HLSL cbuffer (16-byte registers, no member straddling a register
// boundary), and the static_asserts below pin sizes and offsets so that a drifting edit on either
// side fails to compile instead of rendering garbage.
//
//   b0  ObjectConstants    vertex shader   once per draw
//   b1  MaterialConstants  pixel shader    once per draw
//   b2  FrameConstants     pixel shader    once per frame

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
    std::array<float, 2> padding{};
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
};

static_assert(std::is_standard_layout_v<ObjectConstants>);
static_assert(sizeof(ObjectConstants) == 192);
static_assert(offsetof(ObjectConstants, worldViewProjection) == 0);
static_assert(offsetof(ObjectConstants, world) == 64);
static_assert(offsetof(ObjectConstants, normalMatrix) == 128);

static_assert(std::is_standard_layout_v<MaterialConstants>);
static_assert(sizeof(MaterialConstants) == 32);
static_assert(offsetof(MaterialConstants, baseColor) == 0);
static_assert(offsetof(MaterialConstants, specularIntensity) == 16);
static_assert(offsetof(MaterialConstants, shininess) == 20);

static_assert(std::is_standard_layout_v<FrameConstants>);
static_assert(kMaxDirectionalLights == 4, "ColoredPixel.hlsl unrolls exactly four lights");
static_assert(sizeof(FrameConstants) == 160);
static_assert(offsetof(FrameConstants, cameraPosition) == 0);
static_assert(offsetof(FrameConstants, ambientColor) == 16);
static_assert(offsetof(FrameConstants, lightDirection) == 32);
static_assert(offsetof(FrameConstants, lightColor) == 96);

} // namespace hollow
