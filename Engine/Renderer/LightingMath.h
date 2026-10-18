#pragma once

// CPU-side math and validation behind the lighting pipeline. Everything here is independent of
// Direct3D, so it is covered by tests that need no GPU (Tests/LightingMathTests.cpp).

#include "Engine/Core/Result.h"
#include "Engine/Renderer/FrameMatrices.h"
#include "Engine/Renderer/Lighting.h"
#include "Engine/Renderer/ShaderConstants.h"

#include <DirectXMath.h>

namespace hollow {

// Each Validate* function returns an InvalidArgument error that names the offending field.
[[nodiscard]] Result<void> ValidateSpecular(const SpecularParams& specular);
[[nodiscard]] Result<void> ValidateLighting(const FrameLighting& lighting);
// View and projection must contain only finite numbers.
[[nodiscard]] Result<void> ValidateFrameMatrices(const FrameMatrices& frame);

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

} // namespace hollow
