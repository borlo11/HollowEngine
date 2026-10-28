#pragma once

#include "Engine/Physics/Aabb.h"

#include <DirectXMath.h>

#include <array>
#include <cstddef>
#include <span>

namespace hollow {

// The collision solver of Hollow Engine 0.12: one moving box against a set of immovable boxes. It is
// a pure function of its inputs (no scene, no GPU, no global state, no randomness), so a simulation
// repeats bit for bit when given the same inputs in the same order.
//
// What it does, in this fixed order, for each call (one fixed step):
//   1. Depenetration. Any obstacle that the body overlaps by more than kContactSkin on every axis is
//      resolved by pushing the body out along the axis of MINIMUM penetration, toward the side the
//      body's centre is on (equal centres: toward +). If two axes tie, the axis is chosen in the order
//      y, x, z (a body that is equally deep in the floor and in a wall comes out of the floor). The
//      velocity component that pointed into the obstacle is removed. Up to kMaxDepenetrationPasses
//      passes over all obstacles are made; if some penetration is still left (a body wedged between
//      obstacles that disagree) `unresolved` is set and the body is left where it is.
//   2. Semi-implicit Euler: velocity += acceleration * dt, then position += velocity * dt.
//   3. The displacement is applied ONE AXIS AT A TIME in the fixed order x, z, y. Each axis move is a
//      sweep: the body moves until it touches the nearest obstacle ahead of it (an obstacle whose
//      projection overlaps the body's on the other two axes by more than kContactSkin) and stops there.
//      The velocity component of a blocked axis is set to zero (the collision is inelastic: no
//      bounce, no friction), and a body blocked while moving down on y is `grounded`.
//
// Because every axis move is swept against every obstacle, a body cannot tunnel through a static
// box whatever its speed. What the solver does NOT do: collide moving bodies with each other, handle
// obstacles that move, rotate boxes (see WorldAabb: rotation inflates the box), resolve bodies that
// start wedged between conflicting obstacles beyond the passes above, or do continuous collision
// for a diagonal move (the three axis moves are separate and ordered, so a body moving diagonally
// into an inside corner is stopped on each axis in turn, and one skimming past a convex corner may
// end up on either side depending on the fixed axis order). Several obstacles hit at once are
// handled correctly because the nearest one wins on each axis, independent of their order.

// A face contact tolerance, in world units. Boxes closer than this (or overlapping by less than this)
// are considered touching, which keeps a resting body from jittering in float rounding noise. The
// resting position of a body is therefore the contact surface within this tolerance.
inline constexpr float kContactSkin = 1.0e-4f;
inline constexpr int kMaxDepenetrationPasses = 4;

struct BodyMotion {
    Aabb box;                                  // the body's world box; the solver moves its centre
    DirectX::XMFLOAT3 velocity{0.0f, 0.0f, 0.0f};
    bool grounded = false;                     // output: blocked while moving down in this step
    bool unresolved = false;                   // output: some penetration beyond kContactSkin remains
};

// Result of SweepMove: which axes (0 = x, 1 = y, 2 = z) ended the move short because an obstacle was in
// the way.
struct SweepResult {
    std::array<bool, 3> blocked{};
};

// Stage 3 of StepBody on its own: moves `box` by `displacement`, one axis at a time in the order x, z, y,
// each axis as a sweep that stops at the nearest obstacle ahead (see above for what counts as "ahead").
// Velocities are not touched: reacting to a blocked axis is the caller's business. The contact solver
// (ContactSolver.h) uses it as its safety net against the static boxes.
SweepResult SweepMove(Aabb& box, const DirectX::XMFLOAT3& displacement, std::span<const Aabb> obstacles) noexcept;

// Resolves penetration only (step 1). Returns true when no obstacle penetrates beyond kContactSkin
// afterwards. Exposed for tests and for callers that place bodies by hand.
bool Depenetrate(BodyMotion& body, std::span<const Aabb> obstacles) noexcept;

// One full fixed step (all three stages). `acceleration` is in world units per second squared and `dt`
// is the step length in seconds; both must be finite (dt > 0).
void StepBody(BodyMotion& body, std::span<const Aabb> obstacles,
    const DirectX::XMFLOAT3& acceleration, float dt) noexcept;

} // namespace hollow
