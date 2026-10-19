#include "Engine/World/Transform.h"

#include <cmath>
#include <string>

namespace hollow {
namespace {

[[nodiscard]] bool Finite(const DirectX::XMFLOAT3& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

[[nodiscard]] bool ScaleInRange(float value) noexcept {
    return value >= kMinTransformScale && value <= kMaxTransformScale; // false for NaN
}

} // namespace

Result<Transform> NormalizeTransform(const Transform& transform) {
    using namespace DirectX;
    if (!Finite(transform.position)) {
        return MakeError(ErrorCode::InvalidArgument, "Transform position must be finite.");
    }
    if (std::abs(transform.position.x) > kMaxTransformCoordinate
            || std::abs(transform.position.y) > kMaxTransformCoordinate
            || std::abs(transform.position.z) > kMaxTransformCoordinate) {
        return MakeError(ErrorCode::OutOfRange, "Transform position must stay within +/- "
            + std::to_string(static_cast<long long>(kMaxTransformCoordinate)) + " units.");
    }
    const XMFLOAT4& q = transform.rotation;
    if (!std::isfinite(q.x) || !std::isfinite(q.y) || !std::isfinite(q.z) || !std::isfinite(q.w)) {
        return MakeError(ErrorCode::InvalidArgument, "Transform rotation must be finite.");
    }
    // Squared length in double: components up to the float maximum would overflow a float sum.
    const double lengthSquared = static_cast<double>(q.x) * q.x + static_cast<double>(q.y) * q.y
        + static_cast<double>(q.z) * q.z + static_cast<double>(q.w) * q.w;
    if (!(lengthSquared > 1.0e-12)) {
        return MakeError(ErrorCode::InvalidArgument,
            "Transform rotation must be a non-zero quaternion of reasonable magnitude.");
    }
    if (!Finite(transform.scale)) {
        return MakeError(ErrorCode::InvalidArgument, "Transform scale must be finite.");
    }
    if (!ScaleInRange(transform.scale.x) || !ScaleInRange(transform.scale.y)
            || !ScaleInRange(transform.scale.z)) {
        return MakeError(ErrorCode::OutOfRange, "Transform scale components must be within ["
            + std::to_string(kMinTransformScale) + ", " + std::to_string(kMaxTransformScale)
            + "]; negative (mirroring) scale is not supported.");
    }

    Transform result = transform;
    const double inverseLength = 1.0 / std::sqrt(lengthSquared);
    result.rotation = {static_cast<float>(q.x * inverseLength), static_cast<float>(q.y * inverseLength),
                       static_cast<float>(q.z * inverseLength), static_cast<float>(q.w * inverseLength)};
    return result;
}

DirectX::XMMATRIX LocalMatrix(const Transform& transform) noexcept {
    using namespace DirectX;
    return XMMatrixScaling(transform.scale.x, transform.scale.y, transform.scale.z)
        * XMMatrixRotationQuaternion(XMLoadFloat4(&transform.rotation))
        * XMMatrixTranslation(transform.position.x, transform.position.y, transform.position.z);
}

DirectX::XMFLOAT4 RotationAroundY(float radians) noexcept {
    const float half = radians * 0.5f;
    return {0.0f, std::sin(half), 0.0f, std::cos(half)};
}

bool IsFinite(const DirectX::XMFLOAT4X4& matrix) noexcept {
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            if (!std::isfinite(matrix.m[row][column])) {
                return false;
            }
        }
    }
    return true;
}

} // namespace hollow
