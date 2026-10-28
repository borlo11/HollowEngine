#include "Engine/Physics/PhysicsMaterial.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace hollow {

Result<PhysicsMaterial> ValidateMaterial(const PhysicsMaterial& material) {
    if (!std::isfinite(material.staticFriction) || !std::isfinite(material.dynamicFriction)
            || !std::isfinite(material.restitution)) {
        return MakeError(ErrorCode::InvalidArgument, "A material needs finite friction and restitution values.");
    }
    if (material.dynamicFriction < 0.0f || material.staticFriction > kMaxFriction
            || material.dynamicFriction > material.staticFriction) {
        return MakeError(ErrorCode::OutOfRange, "Friction must satisfy 0 <= dynamic <= static <= "
            + std::to_string(static_cast<int>(kMaxFriction)) + ".");
    }
    if (material.restitution < 0.0f || material.restitution > 1.0f) {
        return MakeError(ErrorCode::OutOfRange, "Restitution must be within [0, 1].");
    }
    return material;
}

PhysicsMaterial CombineMaterials(const PhysicsMaterial& a, const PhysicsMaterial& b) noexcept {
    PhysicsMaterial combined;
    combined.staticFriction = std::sqrt(a.staticFriction * b.staticFriction);
    combined.dynamicFriction = std::sqrt(a.dynamicFriction * b.dynamicFriction);
    combined.restitution = std::max(a.restitution, b.restitution);
    return combined;
}

} // namespace hollow
