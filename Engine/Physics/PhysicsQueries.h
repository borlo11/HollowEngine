#pragma once

#include "Engine/Physics/Aabb.h"
#include "Engine/Physics/PhysicsWorld.h"

#include <cstdint>
#include <span>
#include <vector>

namespace hollow {

struct PhysicsQueryHit {
    EntityId entity;
    float fraction = 0.0f;
    DirectX::XMFLOAT3 point{};
    DirectX::XMFLOAT3 normal{};
    bool isStatic = false;
};

struct PhysicsQueryFilter {
    CollisionFilter filter;
    bool includeStatics = true;
    bool includeBodies = true;
};

class PhysicsQueries final {
public:
    [[nodiscard]] static std::vector<PhysicsQueryHit> RaycastAabb(
        std::span<const PhysicsQueryHit> candidates, const DirectX::XMFLOAT3& origin,
        const DirectX::XMFLOAT3& direction, float maxDistance, PhysicsQueryFilter filter = {});
};

} // namespace hollow
