#include "Engine/Physics/Contact.h"

#include "Engine/Physics/BodySolver.h"

#include <algorithm>
#include <array>
#include <limits>

namespace hollow {
namespace {

using DirectX::XMFLOAT3;

float Component(const XMFLOAT3& v, int axis) noexcept {
    return axis == 0 ? v.x : (axis == 1 ? v.y : v.z);
}

void SetComponent(XMFLOAT3& v, int axis, float value) noexcept {
    (axis == 0 ? v.x : (axis == 1 ? v.y : v.z)) = value;
}

// Ties between axes are broken in the order y, x, z, like the depenetration of the 0.12 solver.
constexpr std::array<int, 3> kAxisPreference{1, 0, 2};

} // namespace

bool MakeContact(const Aabb& a, const Aabb& b, Contact& out) noexcept {
    int axis = kAxisPreference[0];
    float depth = Penetration(a, b, axis);
    for (std::size_t i = 1; i < kAxisPreference.size(); ++i) {
        const float candidate = Penetration(a, b, kAxisPreference[i]);
        if (candidate < depth) {
            axis = kAxisPreference[i];
            depth = candidate;
        }
    }
    if (depth < -kContactSkin) {
        return false; // separated by more than the skin on the closest axis
    }
    for (int other = 0; other < 3; ++other) {
        if (other != axis && Penetration(a, b, other) <= kContactSkin) {
            return false; // an edge or corner touch, or a miss on a perpendicular axis
        }
    }

    const float sign = Component(b.center, axis) >= Component(a.center, axis) ? 1.0f : -1.0f;
    out.normal = {0.0f, 0.0f, 0.0f};
    SetComponent(out.normal, axis, sign);
    out.penetration = depth;
    for (int k = 0; k < 3; ++k) {
        if (k == axis) {
            // The contact plane: halfway between the two facing sides (they coincide when touching).
            const float faceOfA = Component(a.center, k) + sign * Component(a.halfExtents, k);
            const float faceOfB = Component(b.center, k) - sign * Component(b.halfExtents, k);
            SetComponent(out.point, k, 0.5f * (faceOfA + faceOfB));
        } else {
            const float low = std::max(Component(a.center, k) - Component(a.halfExtents, k),
                                       Component(b.center, k) - Component(b.halfExtents, k));
            const float high = std::min(Component(a.center, k) + Component(a.halfExtents, k),
                                        Component(b.center, k) + Component(b.halfExtents, k));
            SetComponent(out.point, k, 0.5f * (low + high));
        }
    }
    out.speculative = false;
    return true;
}

bool MakeSpeculativeContact(const Aabb& a, const Aabb& b, const XMFLOAT3& displacement, Contact& out) noexcept {
    // Slab test of the relative motion: on each axis, the interval of time (in steps, 0 = now, 1 = the end of
    // the step) during which the projections of the boxes overlap; the boxes overlap while all three intervals do.
    float enter = -std::numeric_limits<float>::infinity();
    float leave = std::numeric_limits<float>::infinity();
    int entryAxis = -1;
    for (const int axis : kAxisPreference) {
        const float aLow = Component(a.center, axis) - Component(a.halfExtents, axis);
        const float aHigh = Component(a.center, axis) + Component(a.halfExtents, axis);
        const float bLow = Component(b.center, axis) - Component(b.halfExtents, axis);
        const float bHigh = Component(b.center, axis) + Component(b.halfExtents, axis);
        const float move = Component(displacement, axis);
        if (move == 0.0f) {
            if (!(bHigh > aLow && bLow < aHigh)) {
                return false; // apart on this axis and not moving along it: they never meet
            }
            continue;
        }
        const float t1 = (aLow - bHigh) / move;
        const float t2 = (aHigh - bLow) / move;
        const float low = std::min(t1, t2);
        const float high = std::max(t1, t2);
        if (low > enter) { // strict: on a tie the earlier axis of the preference order stays the entry axis
            enter = low;
            entryAxis = axis;
        }
        leave = std::min(leave, high);
    }
    if (entryAxis < 0 || !(enter > 0.0f) || !(enter < leave) || enter > 1.0f) {
        return false; // no relative motion, overlapping now, already past, too far for this step, or a miss
    }

    const bool bAhead = Component(b.center, entryAxis) >= Component(a.center, entryAxis);
    const float gap = bAhead
        ? (Component(b.center, entryAxis) - Component(b.halfExtents, entryAxis))
            - (Component(a.center, entryAxis) + Component(a.halfExtents, entryAxis))
        : (Component(a.center, entryAxis) - Component(a.halfExtents, entryAxis))
            - (Component(b.center, entryAxis) + Component(b.halfExtents, entryAxis));
    out.normal = {0.0f, 0.0f, 0.0f};
    SetComponent(out.normal, entryAxis, bAhead ? 1.0f : -1.0f);
    out.point = {0.0f, 0.0f, 0.0f};
    out.penetration = -std::max(gap, 0.0f);
    out.speculative = true;
    return true;
}

} // namespace hollow
