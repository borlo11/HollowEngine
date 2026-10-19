#include "Engine/Physics/Aabb.h"

#include <cmath>
#include <string>

namespace hollow {
namespace {

[[nodiscard]] float Component(const DirectX::XMFLOAT3& v, int axis) noexcept {
    return axis == 0 ? v.x : (axis == 1 ? v.y : v.z);
}

[[nodiscard]] bool Finite(const DirectX::XMFLOAT3& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

[[nodiscard]] bool HalfExtentInRange(float value) noexcept {
    return value >= kMinHalfExtent && value <= kMaxHalfExtent; // false for NaN
}

} // namespace

Result<Aabb> ValidateAabb(const Aabb& box) {
    if (!Finite(box.center) || !Finite(box.halfExtents)) {
        return MakeError(ErrorCode::InvalidArgument, "A box needs a finite centre and finite half-extents.");
    }
    if (std::abs(box.center.x) > kMaxColliderCoordinate || std::abs(box.center.y) > kMaxColliderCoordinate
            || std::abs(box.center.z) > kMaxColliderCoordinate) {
        return MakeError(ErrorCode::OutOfRange, "A box centre must stay within +/- "
            + std::to_string(static_cast<long long>(kMaxColliderCoordinate)) + " units.");
    }
    if (!HalfExtentInRange(box.halfExtents.x) || !HalfExtentInRange(box.halfExtents.y)
            || !HalfExtentInRange(box.halfExtents.z)) {
        return MakeError(ErrorCode::OutOfRange, "Box half-extents must be within ["
            + std::to_string(kMinHalfExtent) + ", " + std::to_string(kMaxHalfExtent)
            + "]; a box of zero (or negative) thickness is not supported.");
    }
    return box;
}

float Penetration(const Aabb& a, const Aabb& b, int axis) noexcept {
    return Component(a.halfExtents, axis) + Component(b.halfExtents, axis)
        - std::abs(Component(a.center, axis) - Component(b.center, axis));
}

bool Overlaps(const Aabb& a, const Aabb& b) noexcept {
    return Penetration(a, b, 0) > 0.0f && Penetration(a, b, 1) > 0.0f && Penetration(a, b, 2) > 0.0f;
}

Aabb WorldAabb(const Aabb& local, const DirectX::XMFLOAT4X4& world) noexcept {
    const DirectX::XMFLOAT3& c = local.center;
    const DirectX::XMFLOAT3& h = local.halfExtents;
    Aabb result;
    // Row-vector form: the image of the point p is p.x * row0 + p.y * row1 + p.z * row2 + row3.
    result.center = {
        c.x * world._11 + c.y * world._21 + c.z * world._31 + world._41,
        c.x * world._12 + c.y * world._22 + c.z * world._32 + world._42,
        c.x * world._13 + c.y * world._23 + c.z * world._33 + world._43,
    };
    result.halfExtents = {
        std::abs(world._11) * h.x + std::abs(world._21) * h.y + std::abs(world._31) * h.z,
        std::abs(world._12) * h.x + std::abs(world._22) * h.y + std::abs(world._32) * h.z,
        std::abs(world._13) * h.x + std::abs(world._23) * h.y + std::abs(world._33) * h.z,
    };
    return result;
}

} // namespace hollow
