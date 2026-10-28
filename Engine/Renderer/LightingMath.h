#pragma once

// CPU-side math and validation behind the lighting pipeline. Everything here is independent of
// Direct3D, so it is covered by tests that need no GPU (Tests/LightingMathTests.cpp).

#include "Engine/Core/Result.h"
#include "Engine/Renderer/FrameMatrices.h"
#include "Engine/Renderer/Lighting.h"
#include "Engine/Renderer/ShaderConstants.h"

#include <DirectXMath.h>

#include <cstdint>

namespace hollow {

// Each Validate* function returns an InvalidArgument error that names the offending field.
[[nodiscard]] Result<void> ValidateSpecular(const SpecularParams& specular);
// Also validates shadow, fog and sky settings (only when each feature is enabled).
[[nodiscard]] Result<void> ValidateLighting(const FrameLighting& lighting);
// View and projection must contain only finite numbers.
[[nodiscard]] Result<void> ValidateFrameMatrices(const FrameMatrices& frame);

// The light-space transform of a directional shadow map, fitted to the camera.
struct DirectionalShadowTransform {
    // World -> shadow-map clip space for row vectors (position * viewProjection): an orthographic
    // projection along `lightDirection`, x and y in [-1, 1] (y up), z in [0, 1] with 0 nearest to the
    // light, the same left-handed row-vector convention as every other matrix of the renderer.
    DirectX::XMFLOAT4X4 viewProjection{};
    float depthRange = 1.0f;       // world units spanned by z = 0 .. 1
    float texelWorldSize = 1.0f;   // world units covered by one texel of the shadow map
};

// Fits a shadow map of `resolution` x `resolution` texels around the part of the camera frustum nearer
// than `maxDistance` (or the far plane): the bounding sphere of that frustum slice, so the transform does
// not change size when the camera turns, with its center snapped to whole texels in light space, so the
// shadow edges do not shimmer when the camera moves. Casters between the sphere and the light are covered
// by extending the depth range by one sphere radius toward the light.
//
// `lightDirection` is the direction in which the light travels (need not be normalized). The camera is
// read from `frame.view` (position and viewing direction) and the field of view, aspect ratio, near and
// far plane from `frame.projection`, which must be a left-handed perspective projection as produced by
// XMMatrixPerspectiveFovLH. InvalidArgument (naming the problem) for a zero or non-finite direction,
// non-finite matrices, a view that is not invertible, a projection that is not a perspective projection,
// a `maxDistance` that is not positive and finite or does not reach past the near plane, or a
// `resolution` below 16.
[[nodiscard]] Result<DirectionalShadowTransform> BuildDirectionalShadowMatrix(
    const DirectX::XMFLOAT3& lightDirection, const FrameMatrices& frame, float maxDistance,
    std::uint32_t resolution);

// Fills the shadow fields of `constants` (shadowViewProjection and shadowParams) for this frame and returns
// true when the shadow map is to be used. Returns false, leaving both fields zero, when shadows are not
// enabled, the frame has no directional light, or the transform cannot be built (for instance an
// orthographic projection): the frame is then lit without shadows, deterministically. The first
// directional light is the one that casts the shadow.
[[nodiscard]] bool ApplyDirectionalShadow(FrameConstants& constants, const FrameMatrices& frame,
    const FrameLighting& lighting);

// The matrix that transforms object-space normals (row vectors, n * N) into world space for the
// given world matrix: the inverse transpose of its upper-left 3x3, i.e. cofactor(A) / det(A).
// Unlike the world matrix itself it keeps normals perpendicular to the surface under non-uniform
// scale, and it flips nothing under mirroring. The result is not normalized (the shader does that)
// and carries no translation: bottom-right element 1, the rest of row 3 and column 3 zero.
//
// If the 3x3 block cannot be inverted (a zero scale, non-finite values) the result is the zero
// matrix: every normal then becomes zero and the shader falls back to the geometric normal of the
// triangle it is actually rasterizing. The world matrix is assumed to be affine.
[[nodiscard]] DirectX::XMFLOAT4X4 ComputeNormalMatrix(const DirectX::XMFLOAT4X4& world) noexcept;

// World-space camera position implied by a view matrix (world -> view): the translation of the
// inverse of `view`. Deriving it from the matrix that is actually used for rendering means the
// specular term can never disagree with the picture. Fails for matrices that are not finite or
// not invertible.
[[nodiscard]] Result<DirectX::XMFLOAT3> CameraPositionFromView(const DirectX::XMFLOAT4X4& view);

// Validates `lighting` and packs it, together with the camera position derived from `view`, into
// the per-frame constant buffer: directions normalized and negated (pointing toward the light),
// sRGB colors decoded to linear light and multiplied by their intensities, unused lights zeroed.
[[nodiscard]] Result<FrameConstants> BuildFrameConstants(const FrameLighting& lighting,
    const DirectX::XMFLOAT4X4& view);

// Completes an enabled sky's viewing rays from the actual camera matrices, independently
// of camera translation. Disabled skies leave constants untouched. Enabled skies require
// a finite, invertible left-handed perspective projection and a usable view transform.
[[nodiscard]] Result<void> ApplySkyCamera(FrameConstants& constants, const FrameMatrices& frame);

} // namespace hollow
