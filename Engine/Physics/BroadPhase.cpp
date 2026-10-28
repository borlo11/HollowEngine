#include "Engine/Physics/BroadPhase.h"

#include <cmath>

namespace hollow {

bool CollisionFiltersAllow(const CollisionFilter& a, const CollisionFilter& b) noexcept {
    return (a.category & b.mask) != 0 && (b.category & a.mask) != 0;
}
namespace {

bool WithinMargin(const Aabb& a, const Aabb& b, float margin) noexcept {
    return Penetration(a, b, 0) >= -margin && Penetration(a, b, 1) >= -margin && Penetration(a, b, 2) >= -margin;
}

} // namespace

Aabb SweptBox(const Aabb& box, const DirectX::XMFLOAT3& displacement) noexcept {
    Aabb swept;
    swept.center = {box.center.x + 0.5f * displacement.x, box.center.y + 0.5f * displacement.y,
                    box.center.z + 0.5f * displacement.z};
    swept.halfExtents = {box.halfExtents.x + 0.5f * std::abs(displacement.x),
                         box.halfExtents.y + 0.5f * std::abs(displacement.y),
                         box.halfExtents.z + 0.5f * std::abs(displacement.z)};
    return swept;
}

void CollectCandidatePairsBruteForce(std::span<const Aabb> bodyBoxes, std::span<const Aabb> staticBoxes,
        float margin, std::vector<CandidatePair>& out) {
    out.clear();
    for (std::size_t i = 0; i < bodyBoxes.size(); ++i) {
        for (std::size_t j = i + 1; j < bodyBoxes.size(); ++j) {
            if (WithinMargin(bodyBoxes[i], bodyBoxes[j], margin)) {
                out.push_back({static_cast<std::uint32_t>(i), static_cast<std::uint32_t>(j), false});
            }
        }
        for (std::size_t s = 0; s < staticBoxes.size(); ++s) {
            if (WithinMargin(bodyBoxes[i], staticBoxes[s], margin)) {
                out.push_back({static_cast<std::uint32_t>(i), static_cast<std::uint32_t>(s), true});
            }
        }
    }
}

} // namespace hollow
