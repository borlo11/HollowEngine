#pragma once

#include "Engine/Core/Result.h"

#include <DirectXMath.h>

namespace hollow {

// Axis-aligned bounding box described by its centre and half-extents (the distance from the centre to
// each face). The same type is used for a collider as authored (in the space of its entity) and for
// the world-space box derived from it.
//
// Valid box (see ValidateAabb): every value finite, |centre| <= kMaxColliderCoordinate and every
// half-extent within [kMinHalfExtent, kMaxHalfExtent]. A box of zero thickness is NOT valid: it has
// no volume, so no collision response could be defined for it (use a thin box, e.g. 0.01, for a
// sheet).
struct Aabb {
    DirectX::XMFLOAT3 center{0.0f, 0.0f, 0.0f};
    DirectX::XMFLOAT3 halfExtents{0.5f, 0.5f, 0.5f};
};

inline constexpr float kMinHalfExtent = 1.0e-4f;
inline constexpr float kMaxHalfExtent = 1.0e6f;
inline constexpr float kMaxColliderCoordinate = 1.0e7f;

// Returns the box unchanged if valid, InvalidArgument (not finite) or OutOfRange (limits) otherwise.
[[nodiscard]] Result<Aabb> ValidateAabb(const Aabb& box);

// How far the two boxes interpenetrate along one axis (0 = x, 1 = y, 2 = z): the sum of the
// half-extents minus the distance between the centres. Positive means the projections overlap,
// zero means they touch exactly, negative is the gap between them.
[[nodiscard]] float Penetration(const Aabb& a, const Aabb& b, int axis) noexcept;

// True when the boxes share volume: the projections overlap on all three axes with a positive
// depth. **Boxes that merely touch (a shared face, edge or corner) do not overlap.**
[[nodiscard]] bool Overlaps(const Aabb& a, const Aabb& b) noexcept;

// The world-space box of a collider: `local` carried through the affine `world` matrix (row-vector
// form, as produced by Scene::WorldMatrix). It is the smallest axis-aligned box containing the
// transformed local box, computed exactly for translation, scale, rotation and shear
// (half-extent_k = sum_i |M_ik| * localHalfExtent_i). Consequently a rotated collider grows: turned
// by 45 degrees around Y a square box becomes about 41 % wider in x and z. There is no oriented box
// (OBB) in this engine. Expects a finite `world`.
[[nodiscard]] Aabb WorldAabb(const Aabb& local, const DirectX::XMFLOAT4X4& world) noexcept;

} // namespace hollow
