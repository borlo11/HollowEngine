#pragma once

#include "Engine/Assets/MeshData.h"
#include <array>

namespace hollow {

// Six world-space inward planes for the Direct3D clip volume (-w..w, -w..w, 0..w).
// Row-vector matrices, including off-center perspective and orthographic projections.
struct VisibilityFrustum {
    std::array<DirectX::XMFLOAT4,6> planes{};
    bool valid = false;
};

[[nodiscard]] VisibilityFrustum ExtractFrustum(const DirectX::XMFLOAT4X4& viewProjection) noexcept;
// Transforms the actual local mesh AABB, conservatively enclosing rotation, reflection and shear.
// Unknown/non-finite data is retained, never optimistically hidden. Touching a plane is visible.
[[nodiscard]] bool IntersectsFrustum(const VisibilityFrustum& frustum, const MeshBounds& localBounds,
    const DirectX::XMFLOAT4X4& world, bool includeDepthPlanes=true) noexcept;

} // namespace hollow
