#pragma once

#include <array>
#include <cstddef>

namespace hollow {

// One vertex of the engine's lit, textured, vertex-colored pipeline (48 bytes, tightly packed;
// this is also the Direct3D input layout, see D3D11Renderer::CreateColorPipeline).
//
//   position  object-space position
//   color     sRGB vertex color; it tints (multiplies) the material base color and the albedo texture
//   uv        texture coordinates, u to the right and v downwards (image row 0 is v = 0)
//   normal    object-space surface normal, pointing out of the front (clockwise) face. It does not
//             have to be unit length (the shader normalizes the interpolated normal) and it must
//             describe the same side as the winding. A zero or non-finite normal is not an error:
//             the shader then shades the triangle with its geometric (flat) normal instead.
//
// All four values are required on purpose: a vertex that silently lacks its normal would light
// as a flat triangle without anybody noticing. Code that has no meaningful normal (e.g. unlit
// screen-space quads) says so by passing one explicitly.
struct ColoredVertex {
    std::array<float, 3> position{};
    std::array<float, 4> color{1.0f, 1.0f, 1.0f, 1.0f};
    std::array<float, 2> uv{};
    std::array<float, 3> normal{};

    constexpr ColoredVertex() = default;
    constexpr ColoredVertex(std::array<float, 3> positionValue, std::array<float, 4> colorValue,
            std::array<float, 2> uvValue, std::array<float, 3> normalValue) noexcept
        : position(positionValue), color(colorValue), uv(uvValue), normal(normalValue) {}
};

static_assert(sizeof(ColoredVertex) == 48, "ColoredVertex is the GPU vertex layout");
static_assert(offsetof(ColoredVertex, position) == 0);
static_assert(offsetof(ColoredVertex, color) == 12);
static_assert(offsetof(ColoredVertex, uv) == 28);
static_assert(offsetof(ColoredVertex, normal) == 36);

// True when the vertex normal can be used for lighting: finite and not (nearly) zero. The same
// range is accepted by the pixel shader, which normalizes whatever it receives after interpolation.
[[nodiscard]] inline bool HasUsableNormal(const ColoredVertex& vertex) noexcept {
    const double x = vertex.normal[0];
    const double y = vertex.normal[1];
    const double z = vertex.normal[2];
    const double lengthSquared = x * x + y * y + z * z;
    // Both comparisons are false for NaN.
    return lengthSquared > 1.0e-30 && lengthSquared < 1.0e30;
}

} // namespace hollow
