#pragma once

#include "Engine/Core/Result.h"

#include <DirectXMath.h>

namespace hollow {

// Position, rotation and scale of an entity relative to its parent (or to the world for a root).
//
// Conventions (the same as the renderer's, see Lighting.h):
//   * DirectXMath row-vector form: a point is transformed as p * M, so a local matrix is
//     Scale * Rotation * Translation (scale first, then rotate, then move) and a world matrix is
//     local * parentWorld (the child's own transform is applied first, the parent's last).
//   * Left-handed, +Y up. Rotation is a quaternion (x, y, z, w), identity = (0, 0, 0, 1).
//   * Scale is per axis, applied in the entity's own axes before the rotation. Under a rotated
//     child of a non-uniformly scaled parent the composed matrix can contain a shear; it is kept
//     as a matrix (never decomposed back), and the renderer's inverse-transpose normal matrix
//     keeps the lighting correct for it.
//
// Valid values (see NormalizeTransform): every component finite; |position| <= kMaxTransformCoordinate;
// scale components within [kMinTransformScale, kMaxTransformScale] - negative scale is NOT supported
// because a mirrored mesh flips its triangle winding and would be culled inside out; the rotation
// quaternion is finite and not (nearly) zero. A quaternion that is not unit length is normalized.
struct Transform {
    DirectX::XMFLOAT3 position{0.0f, 0.0f, 0.0f};
    DirectX::XMFLOAT4 rotation{0.0f, 0.0f, 0.0f, 1.0f};
    DirectX::XMFLOAT3 scale{1.0f, 1.0f, 1.0f};
};

inline constexpr float kMaxTransformCoordinate = 1.0e7f;
inline constexpr float kMinTransformScale = 1.0e-4f;
inline constexpr float kMaxTransformScale = 1.0e4f;

// Validates `transform` and returns it with the rotation normalized (InvalidArgument otherwise,
// the message names the offending part).
[[nodiscard]] Result<Transform> NormalizeTransform(const Transform& transform);

// Scale * Rotation * Translation. Expects a transform accepted by NormalizeTransform.
[[nodiscard]] DirectX::XMMATRIX LocalMatrix(const Transform& transform) noexcept;

// Unit quaternion for a rotation of `radians` around the +Y axis (left-handed: +X turns toward -Z
// looking down from +Y, the same direction as XMMatrixRotationY).
[[nodiscard]] DirectX::XMFLOAT4 RotationAroundY(float radians) noexcept;

// True when all 16 entries are finite.
[[nodiscard]] bool IsFinite(const DirectX::XMFLOAT4X4& matrix) noexcept;

} // namespace hollow
