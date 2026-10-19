#include "Engine/Physics/BodySolver.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace hollow {
namespace {

using DirectX::XMFLOAT3;

[[nodiscard]] float& Component(XMFLOAT3& v, int axis) noexcept {
    return axis == 0 ? v.x : (axis == 1 ? v.y : v.z);
}

[[nodiscard]] float Component(const XMFLOAT3& v, int axis) noexcept {
    return axis == 0 ? v.x : (axis == 1 ? v.y : v.z);
}

// Depenetration prefers y, then x, then z on a tie.
constexpr std::array<int, 3> kResolveOrder{1, 0, 2};
// Movement is applied x, then z, then y: horizontal motion is settled first, so the vertical sweep
// of the same step sees the final footprint when deciding whether the body is standing on something.
constexpr std::array<int, 3> kMoveOrder{0, 2, 1};

[[nodiscard]] bool PenetratesBeyondSkin(const Aabb& body, const Aabb& obstacle) noexcept {
    return Penetration(body, obstacle, 0) > kContactSkin && Penetration(body, obstacle, 1) > kContactSkin
        && Penetration(body, obstacle, 2) > kContactSkin;
}

} // namespace

bool Depenetrate(BodyMotion& body, std::span<const Aabb> obstacles) noexcept {
    for (int pass = 0; pass < kMaxDepenetrationPasses; ++pass) {
        bool moved = false;
        for (const Aabb& obstacle : obstacles) {
            if (!PenetratesBeyondSkin(body.box, obstacle)) {
                continue;
            }
            int axis = kResolveOrder[0];
            for (std::size_t i = 1; i < kResolveOrder.size(); ++i) {
                if (Penetration(body.box, obstacle, kResolveOrder[i]) < Penetration(body.box, obstacle, axis)) {
                    axis = kResolveOrder[i];
                }
            }
            const float depth = Penetration(body.box, obstacle, axis);
            const bool above = Component(body.box.center, axis) >= Component(obstacle.center, axis);
            Component(body.box.center, axis) += above ? depth : -depth;
            float& velocity = Component(body.velocity, axis);
            if ((above && velocity < 0.0f) || (!above && velocity > 0.0f)) {
                velocity = 0.0f;
            }
            moved = true;
        }
        if (!moved) {
            break;
        }
    }
    for (const Aabb& obstacle : obstacles) {
        if (PenetratesBeyondSkin(body.box, obstacle)) {
            return false;
        }
    }
    return true;
}

void StepBody(BodyMotion& body, std::span<const Aabb> obstacles, const XMFLOAT3& acceleration,
        float dt) noexcept {
    body.grounded = false;
    body.unresolved = !Depenetrate(body, obstacles);

    body.velocity.x += acceleration.x * dt;
    body.velocity.y += acceleration.y * dt;
    body.velocity.z += acceleration.z * dt;

    for (const int axis : kMoveOrder) {
        const float displacement = Component(body.velocity, axis) * dt;
        // Only a shortcut: a move of length zero can never be blocked, so skipping it changes no result.
        if (displacement == 0.0f) {
            continue;
        }
        const bool positive = displacement > 0.0f;
        const int other1 = (axis + 1) % 3;
        const int other2 = (axis + 2) % 3;

        float allowed = std::abs(displacement);
        bool blocked = false;
        for (const Aabb& obstacle : obstacles) {
            // Only obstacles in the way on the other two axes can stop this move; sliding along a
            // face (or merely touching an edge) must not.
            if (Penetration(body.box, obstacle, other1) <= kContactSkin
                    || Penetration(body.box, obstacle, other2) <= kContactSkin) {
                continue;
            }
            const float bodyCentre = Component(body.box.center, axis);
            const float bodyHalf = Component(body.box.halfExtents, axis);
            const float obstacleCentre = Component(obstacle.center, axis);
            const float obstacleHalf = Component(obstacle.halfExtents, axis);
            // Free space between the body's leading face and the obstacle's facing side.
            float gap = positive ? (obstacleCentre - obstacleHalf) - (bodyCentre + bodyHalf)
                                 : (bodyCentre - bodyHalf) - (obstacleCentre + obstacleHalf);
            if (gap < -kContactSkin) {
                continue; // behind the body, or already past this face
            }
            gap = std::max(gap, 0.0f);
            if (gap < allowed) {
                allowed = gap;
                blocked = true;
            }
        }
        Component(body.box.center, axis) += positive ? allowed : -allowed;
        if (blocked) {
            Component(body.velocity, axis) = 0.0f;
            if (axis == 1 && !positive) {
                body.grounded = true;
            }
        }
    }
}

} // namespace hollow
