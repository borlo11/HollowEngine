// Tests of the 0.13 contact solver on plain arrays of bodies and static boxes (no scene, no GPU).
//
// Every expectation is derived by hand: momentum conservation and the post-collision velocities of
// the elastic and inelastic formulas, Coulomb deceleration mu * g, stop distances v^2 / (2 mu g), resting
// heights. The fixed step is 1/64 s (a power of two) so that times add up exactly.

#include "Engine/Physics/BodySolver.h"
#include "Engine/Physics/BroadPhase.h"
#include "Engine/Physics/Contact.h"
#include "Engine/Physics/ContactSolver.h"
#include "Engine/Physics/PhysicsMaterial.h"

#include "SolverWorld.h"
#include "TestSupport.h"

#include <DirectXMath.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

namespace {

using namespace hollow;
using namespace hollow::test;
using namespace solver_test;
using DirectX::XMFLOAT3;

// ================================================================================================
// Materials and settings
// ================================================================================================

HOLLOW_TEST(MaterialValidationAcceptsOnlyPhysicalValues) {
    RequireValue(ValidateMaterial({}));
    RequireValue(ValidateMaterial(Material(kMaxFriction, kMaxFriction, 1.0f)));
    RequireValue(ValidateMaterial(Material(0.6f, 0.4f, 0.0f)));
    RequireValue(ValidateMaterial(Material(0.5f, 0.5f, 0.5f)));
    RequireError(ValidateMaterial(Material(kNaNf, 0, 0)), ErrorCode::InvalidArgument, "finite");
    RequireError(ValidateMaterial(Material(0, kNaNf, 0)), ErrorCode::InvalidArgument, "finite");
    RequireError(ValidateMaterial(Material(0, 0, kNaNf)), ErrorCode::InvalidArgument, "finite");
    RequireError(ValidateMaterial(Material(std::numeric_limits<float>::infinity(), 0, 0)), ErrorCode::InvalidArgument, "finite");
    RequireError(ValidateMaterial(Material(-0.1f, -0.1f, 0)), ErrorCode::OutOfRange, "Friction");
    RequireError(ValidateMaterial(Material(0.5f, -0.1f, 0)), ErrorCode::OutOfRange, "Friction");
    RequireError(ValidateMaterial(Material(kMaxFriction + 0.5f, 0.1f, 0)), ErrorCode::OutOfRange, "Friction");
    RequireError(ValidateMaterial(Material(0.3f, 0.4f, 0)), ErrorCode::OutOfRange, "Friction"); // dynamic above static
    RequireError(ValidateMaterial(Material(0.5f, 0.4f, -0.01f)), ErrorCode::OutOfRange, "Restitution");
    RequireError(ValidateMaterial(Material(0.5f, 0.4f, 1.01f)), ErrorCode::OutOfRange, "Restitution");
}

HOLLOW_TEST(MaterialsCombineAsGeometricMeanFrictionAndMaximumRestitution) {
    const PhysicsMaterial c = CombineMaterials(Material(0.8f, 0.2f, 0.1f), Material(0.2f, 0.05f, 0.7f));
    RequireNear(c.staticFriction, 0.4, 1e-6, "sqrt(0.8 * 0.2)");
    RequireNear(c.dynamicFriction, 0.1, 1e-6, "sqrt(0.2 * 0.05)");
    RequireNear(c.restitution, 0.7, 1e-6, "the larger restitution");
    const PhysicsMaterial slippery = CombineMaterials(Material(0.9f, 0.9f, 0.0f), Material(0.0f, 0.0f, 0.0f));
    RequireNear(slippery.staticFriction, 0.0, 0.0, "a frictionless surface makes the contact frictionless");
    const PhysicsMaterial flipped = CombineMaterials(Material(0.2f, 0.05f, 0.7f), Material(0.8f, 0.2f, 0.1f));
    RequireNear(flipped.staticFriction, c.staticFriction, 0.0, "symmetric");
    RequireNear(flipped.restitution, c.restitution, 0.0, "symmetric");
}

HOLLOW_TEST(SolverSettingsAreValidated) {
    RequireValue(ValidateSolverSettings({}));
    SolverSettings s;
    RequireValue(ValidateSolverSettings(SolverSettings{1, 1, 1, 0.0f}));
    RequireValue(ValidateSolverSettings(SolverSettings{kMaxSolverIterations, kMaxSolverIterations, kMaxDepenetrationPassesLimit, kMaxRestitutionThreshold}));
    for (const int bad : {0, -1, kMaxSolverIterations + 1}) {
        s = {};
        s.iterations = bad;
        RequireError(ValidateSolverSettings(s), ErrorCode::OutOfRange, "solver iteration");
        s = {};
        s.relaxIterations = bad;
        RequireError(ValidateSolverSettings(s), ErrorCode::OutOfRange, "relax iteration");
    }
    for (const int bad : {0, -3, kMaxDepenetrationPassesLimit + 1}) {
        s = {};
        s.depenetrationPasses = bad;
        RequireError(ValidateSolverSettings(s), ErrorCode::OutOfRange, "depenetration");
    }
    s = {};
    s.restitutionThreshold = kNaNf;
    RequireError(ValidateSolverSettings(s), ErrorCode::InvalidArgument, "finite");
    s.restitutionThreshold = -1.0f;
    RequireError(ValidateSolverSettings(s), ErrorCode::OutOfRange, "threshold");
    s.restitutionThreshold = kMaxRestitutionThreshold + 1.0f;
    RequireError(ValidateSolverSettings(s), ErrorCode::OutOfRange, "threshold");
}

// ================================================================================================
// Narrow phase
// ================================================================================================

HOLLOW_TEST(ContactsExistForFacesThatTouchOrOverlapOnTheClosestAxis) {
    const Aabb a = Box(0, 0, 0, 1, 1, 1);
    for (int axis = 0; axis < 3; ++axis) {
        for (const float sign : {1.0f, -1.0f}) {
            XMFLOAT3 centre{0, 0, 0};
            (axis == 0 ? centre.x : axis == 1 ? centre.y : centre.z) = 2.0f * sign; // touching exactly
            const Aabb b = Box(centre.x, centre.y, centre.z, 1, 1, 1);
            Contact c;
            Require(MakeContact(a, b, c), "touching faces make a contact");
            RequireNear(axis == 0 ? c.normal.x : axis == 1 ? c.normal.y : c.normal.z, sign, 0.0, "normal along the axis, from a to b");
            RequireNear(std::abs(c.normal.x) + std::abs(c.normal.y) + std::abs(c.normal.z), 1.0, 0.0, "unit length");
            RequireNear(c.penetration, 0.0, 1e-6, "no penetration");
            // The contact point lies on the shared plane, in the middle of the 2 x 2 overlap.
            RequireNear(axis == 0 ? c.point.x : axis == 1 ? c.point.y : c.point.z, sign, 1e-6, "on the shared plane");

            Contact reversed;
            Require(MakeContact(b, a, reversed), "symmetric existence");
            RequireNear(reversed.normal.x, -c.normal.x, 0.0, "swapping the boxes flips the normal x");
            RequireNear(reversed.normal.y, -c.normal.y, 0.0, "swapping the boxes flips the normal y");
            RequireNear(reversed.normal.z, -c.normal.z, 0.0, "swapping the boxes flips the normal z");
        }
    }
}

HOLLOW_TEST(ContactToleranceIsTheSkinAndEdgesAreNotContacts) {
    const Aabb a = Box(0, 0, 0, 1, 1, 1);
    Contact c;
    Require(MakeContact(a, Box(0, 2.0f - 0.5f * kContactSkin, 0, 1, 1, 1), c), "overlapping by half a skin");
    Require(MakeContact(a, Box(0, 2.0f + 0.5f * kContactSkin, 0, 1, 1, 1), c), "a gap of half a skin still counts as touching");
    RequireNear(c.penetration, -0.5 * kContactSkin, 1e-7, "the gap is reported as a slightly negative penetration");
    Require(!MakeContact(a, Box(0, 2.0f + 2.0f * kContactSkin, 0, 1, 1, 1), c), "a gap of two skins is no contact");
    Require(!MakeContact(a, Box(0, 2.5f, 0, 1, 1, 1), c), "separated");
    // Touching along an edge or at a corner only: the sweep ignores such touches, so must the contacts.
    Require(!MakeContact(a, Box(2, 2, 0, 1, 1, 1), c), "an edge touch");
    Require(!MakeContact(a, Box(2, 2, 2, 1, 1, 1), c), "a corner touch");
    Require(!MakeContact(a, Box(2, 0.5f, 3, 1, 1, 1), c), "overlapping on two axes but far on the third");
    Require(MakeContact(a, Box(2, 0.5f, 0.5f, 1, 1, 1), c), "a face touch with the others overlapping");
    // A perpendicular overlap of no more than the skin does not count either.
    Require(!MakeContact(a, Box(2, 2.0f - 0.5f * kContactSkin, 0, 1, 1, 1), c), "a perpendicular overlap within the skin");
    Require(MakeContact(a, Box(2, 2.0f - 4.0f * kContactSkin, 0, 1, 1, 1), c), "a perpendicular overlap of four skins");
}

HOLLOW_TEST(ContactAxisIsTheLeastPenetrationWithTiesGoingToYThenXThenZ) {
    const Aabb a = Box(0, 0, 0, 1, 1, 1);
    Contact c;
    // Overlap 0.2 on x, 1.5 on y and z: the x axis.
    Require(MakeContact(a, Box(1.8f, 0.5f, 0.5f, 1, 1, 1), c), "contact");
    RequireNear(c.normal.x, 1.0, 0.0, "x is the shallowest axis");
    RequireNear(c.penetration, 0.2, 1e-6, "its penetration");
    // Overlap 0.4 on y and 0.4 on x: the tie goes to y.
    Require(MakeContact(a, Box(1.6f, 1.6f, 0, 1, 1, 1), c), "contact");
    RequireNear(c.normal.y, 1.0, 0.0, "y wins a tie with x");
    // x against z: the tie goes to x.
    Require(MakeContact(a, Box(1.6f, 0, 1.6f, 1, 1, 1), c), "contact");
    RequireNear(c.normal.x, 1.0, 0.0, "x wins a tie with z");
    // Deeply overlapping boxes still report the shallowest axis.
    Require(MakeContact(a, Box(0.1f, 0.9f, 0.1f, 1, 1, 1), c), "contact");
    RequireNear(c.normal.y, 1.0, 0.0, "the shallowest axis of a deep overlap");
    // Coincident centres: the normal points toward +.
    Require(MakeContact(a, Box(0, 0, 0, 1, 1, 1), c), "contact");
    RequireNear(c.normal.y, 1.0, 0.0, "coincident boxes: +y");
    // The normal points from a toward b.
    Require(MakeContact(a, Box(-1.8f, 0, 0, 1, 1, 1), c), "contact");
    RequireNear(c.normal.x, -1.0, 0.0, "b is on the negative side");
}

HOLLOW_TEST(ContactPointIsTheMiddleOfTheOverlapOnTheContactPlane) {
    const Aabb a = Box(0, 0, 0, 1, 1, 1);
    const Aabb b = Box(1.5f, 0.5f, -0.25f, 1, 1, 1); // overlaps a by 0.5 on x
    Contact c;
    Require(MakeContact(a, b, c), "contact");
    RequireNear(c.normal.x, 1.0, 0.0, "x contact");
    RequireNear(c.penetration, 0.5, 1e-6, "0.5 deep");
    RequireNear(c.point.x, 0.75, 1e-6, "halfway between a's face at 1 and b's face at 0.5");
    RequireNear(c.point.y, 0.25, 1e-6, "the middle of the y overlap [-0.5, 1]");
    RequireNear(c.point.z, -0.125, 1e-6, "the middle of the z overlap [-1, 0.75]");
}

// ================================================================================================
// Broad phase
// ================================================================================================

HOLLOW_TEST(BruteForcePairsAreCanonicalUniqueAndSkipSelf) {
    const std::vector<Aabb> bodies{Box(0, 0, 0, 1, 1, 1), Box(1.5f, 0, 0, 1, 1, 1), Box(100, 0, 0, 1, 1, 1), Box(0.5f, 0.5f, 0, 1, 1, 1)};
    const std::vector<Aabb> statics{Box(0, -1.5f, 0, 5, 0.5f, 5), Box(500, 0, 0, 1, 1, 1)};
    std::vector<CandidatePair> pairs;
    CollectCandidatePairsBruteForce(bodies, statics, kContactSkin, pairs);
    // The reference: every pair whose boxes are within the margin on all three axes, in canonical order.
    std::vector<CandidatePair> reference;
    for (std::uint32_t i = 0; i < bodies.size(); ++i) {
        for (std::uint32_t j = i + 1; j < bodies.size(); ++j) {
            if (Penetration(bodies[i], bodies[j], 0) >= -kContactSkin && Penetration(bodies[i], bodies[j], 1) >= -kContactSkin
                    && Penetration(bodies[i], bodies[j], 2) >= -kContactSkin) {
                reference.push_back({i, j, false});
            }
        }
        for (std::uint32_t s = 0; s < statics.size(); ++s) {
            if (Penetration(bodies[i], statics[s], 0) >= -kContactSkin && Penetration(bodies[i], statics[s], 1) >= -kContactSkin
                    && Penetration(bodies[i], statics[s], 2) >= -kContactSkin) {
                reference.push_back({i, s, true});
            }
        }
    }
    Require(pairs == reference, "the pairs are exactly those whose boxes are within the margin, in canonical order");
    for (const CandidatePair& pair : pairs) {
        Require(pair.bIsStatic || pair.a < pair.b, "no body pairs itself and each body pair appears once, smaller index first");
    }
    // Reusing the vector keeps its capacity and replaces the content.
    const std::size_t capacity = pairs.capacity();
    CollectCandidatePairsBruteForce({}, {}, kContactSkin, pairs);
    RequireEqual(pairs.size(), std::size_t{0}, "no boxes, no pairs");
    Require(pairs.capacity() == capacity, "the storage is reused");
}

HOLLOW_TEST(BruteForceMarginIsRespected) {
    const std::vector<Aabb> bodies{Box(0, 0, 0, 1, 1, 1), Box(2.5f, 0, 0, 1, 1, 1)}; // a gap of 0.5
    std::vector<CandidatePair> pairs;
    CollectCandidatePairsBruteForce(bodies, {}, 0.4f, pairs);
    RequireEqual(pairs.size(), std::size_t{0}, "a gap larger than the margin");
    CollectCandidatePairsBruteForce(bodies, {}, 0.5f, pairs);
    RequireEqual(pairs.size(), std::size_t{1}, "a gap equal to the margin is a candidate");
}

// ================================================================================================
// Momentum exchange between bodies
// ================================================================================================

// Two bodies on the x axis, no gravity: A (mass ma) moves toward B (mass mb) at rest, 3 m ahead.
struct HeadOn {
    World world;
    std::size_t a, b;
    HeadOn(float ma, float mb, float speed, float restitution, XMFLOAT3 velocityB = {}) {
        world.gravity = kNoGravity;
        a = world.AddBody(Body(Box(0, 5, 0, 0.5f, 0.5f, 0.5f), {speed, 0, 0}, ma, Material(0, 0, restitution)));
        b = world.AddBody(Body(Box(3, 5, 0, 0.5f, 0.5f, 0.5f), velocityB, mb, Material(0, 0, restitution)));
    }
    double Momentum() const {
        return world[a].velocity.x / world[a].inverseMass + world[b].velocity.x / world[b].inverseMass;
    }
};

HOLLOW_TEST(EqualMassesInelasticStickToTheirCommonVelocity) {
    HeadOn run(1.0f, 1.0f, 10.0f, 0.0f);
    run.world.Step(60);
    RequireNear(run.world[run.a].velocity.x, 5.0, 1e-4, "A ends at the common velocity");
    RequireNear(run.world[run.b].velocity.x, 5.0, 1e-4, "B too");
    RequireNear(run.Momentum(), 10.0, 1e-4, "momentum is conserved");
    Require(!Penetrating(run.world[run.a].box, run.world[run.b].box), "and they never overlap");
}

HOLLOW_TEST(EqualMassesElasticSwapVelocities) {
    HeadOn run(1.0f, 1.0f, 10.0f, 1.0f);
    run.world.Step(40);
    RequireNear(run.world[run.a].velocity.x, 0.0, 0.05, "A stops (the one-step latency adds a few percent of g dt at most)");
    RequireNear(run.world[run.b].velocity.x, 10.0, 0.05, "B takes the whole speed");
    RequireNear(run.Momentum(), 10.0, 1e-3, "momentum is conserved");
}

HOLLOW_TEST(UnequalMassesFollowTheOneDimensionalCollisionFormulas) {
    // m1 = 1 at 10 m/s into m2 = 10 at rest.
    {
        HeadOn run(1.0f, 10.0f, 10.0f, 0.0f);
        run.world.Step(60);
        RequireNear(run.world[run.a].velocity.x, 10.0 / 11.0, 1e-4, "inelastic: m1 v / (m1 + m2)");
        RequireNear(run.world[run.b].velocity.x, 10.0 / 11.0, 1e-4, "both");
        RequireNear(run.Momentum(), 10.0, 1e-4, "momentum");
    }
    {
        HeadOn run(1.0f, 10.0f, 10.0f, 1.0f);
        run.world.Step(60);
        RequireNear(run.world[run.a].velocity.x, -10.0 * 9.0 / 11.0, 1e-2, "elastic: (m1 - m2) / (m1 + m2) v");
        RequireNear(run.world[run.b].velocity.x, 10.0 * 2.0 / 11.0, 1e-2, "elastic: 2 m1 / (m1 + m2) v");
        RequireNear(run.Momentum(), 10.0, 1e-3, "momentum");
    }
    {
        // The light body is the one at rest: it is flung forward, the heavy one barely slows.
        HeadOn run(10.0f, 1.0f, 10.0f, 1.0f);
        run.world.Step(60);
        RequireNear(run.world[run.a].velocity.x, 10.0 * 9.0 / 11.0, 1e-2, "heavy body after");
        RequireNear(run.world[run.b].velocity.x, 10.0 * 20.0 / 11.0, 1e-2, "light body after");
    }
}

HOLLOW_TEST(BodiesApproachingEachOtherExchangeMomentumAndNeverOverlap) {
    // 5 m/s toward each other, masses 2 and 1, inelastic: common velocity (2*5 - 1*5) / 3 = 5/3.
    World world;
    world.gravity = kNoGravity;
    const std::size_t a = world.AddBody(Body(Box(0, 5, 0, 0.5f, 0.5f, 0.5f), {5, 0, 0}, 2.0f));
    const std::size_t b = world.AddBody(Body(Box(4, 5, 0, 0.5f, 0.5f, 0.5f), {-5, 0, 0}, 1.0f));
    for (int step = 0; step < 80; ++step) {
        world.Step();
        Require(!Penetrating(world[a].box, world[b].box), "never overlapping, at any step");
    }
    RequireNear(world[a].velocity.x, 5.0 / 3.0, 1e-3, "common velocity of A");
    RequireNear(world[b].velocity.x, 5.0 / 3.0, 1e-3, "common velocity of B");
}

HOLLOW_TEST(ContactsBetweenBodiesAreFoundOnEveryAxis) {
    for (int axis = 0; axis < 3; ++axis) {
        World world;
        world.gravity = kNoGravity;
        XMFLOAT3 velocity{0, 0, 0};
        (axis == 0 ? velocity.x : axis == 1 ? velocity.y : velocity.z) = 6.0f;
        XMFLOAT3 offset{0, 0, 0};
        (axis == 0 ? offset.x : axis == 1 ? offset.y : offset.z) = 3.0f;
        const std::size_t a = world.AddBody(Body(Box(0, 10, 0, 0.5f, 0.5f, 0.5f), velocity));
        const std::size_t b = world.AddBody(Body(Box(offset.x, 10 + offset.y, offset.z, 0.5f, 0.5f, 0.5f)));
        world.Step(80);
        const float moved = axis == 0 ? world[a].velocity.x : axis == 1 ? world[a].velocity.y : world[a].velocity.z;
        const float pushed = axis == 0 ? world[b].velocity.x : axis == 1 ? world[b].velocity.y : world[b].velocity.z;
        RequireNear(moved, 3.0, 1e-3, "A leaves with half the speed along the axis");
        RequireNear(pushed, 3.0, 1e-3, "and so does B");
    }
}

// ================================================================================================
// Restitution
// ================================================================================================

HOLLOW_TEST(RestitutionReturnsTheShareOfTheApproachSpeedAboveTheThreshold) {
    // A ball dropped from 5 m (impact about 9.9 m/s) on a ground of restitution 0.5: it leaves at about half
    // that speed, rises to about a quarter of the height (v^2 / 2g with v = 4.95 m/s: 1.25 m) and falls again.
    World world;
    world.AddStatic(kGround, Material(0, 0, 0.5f));
    const std::size_t ball = world.AddBody(Body(Box(0, 5.5f, 0, 0.5f, 0.5f, 0.5f), {}, 1.0f, Material(0, 0, 0.0f)));
    float maxSpeedUp = 0.0f;
    float apex = 0.0f;
    bool bounced = false;
    for (int step = 0; step < 220; ++step) {
        world.Step();
        if (world[ball].velocity.y > maxSpeedUp) {
            maxSpeedUp = world[ball].velocity.y;
        }
        if (maxSpeedUp > 1.0f) {
            bounced = true;
            apex = std::max(apex, world[ball].box.center.y - 0.5f);
        }
    }
    Require(bounced, "the ball bounced");
    RequireNear(maxSpeedUp, 0.5 * std::sqrt(2.0 * 9.81 * 5.0), 0.25, "the take-off speed is restitution * impact speed");
    RequireNear(apex, 1.25, 0.15, "and the first rebound reaches about a quarter of the drop height");
}

HOLLOW_TEST(RestitutionOfZeroNeverBounces) {
    World world;
    world.AddStatic(kGround);
    const std::size_t ball = world.AddBody(Body(Box(0, 5.5f, 0, 0.5f, 0.5f, 0.5f)));
    for (int step = 0; step < 200; ++step) {
        world.Step();
        Require(world[ball].velocity.y <= 1e-4f, "no upward velocity at any step");
    }
    RequireNear(world[ball].box.center.y, 0.5, 2 * kContactSkin, "resting on the ground");
}

HOLLOW_TEST(RestitutionThresholdSuppressesBouncesFromSlowApproaches) {
    // The same elastic ball released from heights whose impact speeds straddle a 1 m/s threshold.
    const auto launch = [](float dropHeight, float threshold) {
        World world;
        world.settings.restitutionThreshold = threshold;
        world.AddStatic(kGround, Material(0, 0, 1.0f));
        const std::size_t ball = world.AddBody(Body(Box(0, 0.5f + dropHeight, 0, 0.5f, 0.5f, 0.5f), {}, 1.0f, Material(0, 0, 1.0f)));
        float best = 0.0f;
        for (int step = 0; step < 200; ++step) {
            world.Step();
            best = std::max(best, world[ball].velocity.y);
        }
        return best;
    };
    Require(launch(0.02f, 1.0f) < 0.01f, "impact at 0.63 m/s: no bounce under a 1 m/s threshold");
    Require(launch(0.2f, 1.0f) > 1.5f, "impact at 2 m/s: bounces");
    Require(launch(0.02f, 0.2f) > 0.3f, "the same slow drop bounces when the threshold is lowered");
    Require(launch(0.2f, 3.0f) < 0.01f, "and a faster one does not under a higher threshold");
}

HOLLOW_TEST(RestingContactsNeverGainEnergyFromRestitution) {
    // A perfectly bouncy box lying on a perfectly bouncy floor: gravity's per-step approach speed (0.15 m/s)
    // is far below the threshold, so it simply rests.
    World world;
    world.AddStatic(kGround, Material(0, 0, 1.0f));
    const std::size_t box = world.AddBody(Body(Box(0, 0.5f, 0, 0.5f, 0.5f, 0.5f), {}, 1.0f, Material(0, 0, 1.0f)));
    for (int step = 0; step < 600; ++step) {
        world.Step();
        RequireNear(world[box].box.center.y, 0.5, 2 * kContactSkin, "it never lifts off");
        Require(std::abs(world[box].velocity.y) < 1e-3f, "and has no velocity");
    }
    Require(world[box].grounded, "grounded");
}

// ================================================================================================
// Friction
// ================================================================================================

HOLLOW_TEST(SlidingDeceleratesAtMuTimesGravityAndStopsWithoutReversing) {
    // mu = 0.5 (both surfaces 0.5): a = mu g = 4.905 m/s^2; from 5 m/s it stops after 1.0194 s and 2.548 m.
    World world;
    world.AddStatic(kGround, Material(0.5f, 0.5f, 0.0f));
    const std::size_t box = world.AddBody(Body(Box(0, 0.5f, 0, 0.5f, 0.5f, 0.5f), {5, 0, 0}, 1.0f, Material(0.5f, 0.5f, 0.0f)));
    const float startX = world[box].box.center.x;
    float previous = world[box].velocity.x;
    int stoppedAt = -1;
    for (int step = 0; step < 200; ++step) {
        world.Step();
        const float v = world[box].velocity.x;
        Require(v >= -1e-5f, "the box never reverses");
        Require(v <= previous + 1e-5f, "and never speeds up");
        previous = v;
        if (stoppedAt < 0 && v < 1e-6f) {
            stoppedAt = step + 1;
        }
    }
    Require(stoppedAt > 0, "it stops");
    RequireNear(stoppedAt * kDtD, 5.0 / (0.5 * 9.81), 0.04, "after v / (mu g) seconds");
    RequireNear(world[box].box.center.x - startX, 25.0 / (2.0 * 0.5 * 9.81), 0.08, "having slid v^2 / (2 mu g)");
    RequireEqual(world[box].velocity.x, 0.0f, "and it is exactly at rest, sticking");
    RequireEqual(world[box].velocity.z, 0.0f, "no sideways drift");
}

HOLLOW_TEST(FrictionActsInTheDirectionOppositeToTheSlideInTheWholeGroundPlane) {
    // Sliding diagonally: the speed shrinks by mu g dt per step along the direction of motion, keeping the direction.
    World world;
    world.AddStatic(kGround, Material(0.4f, 0.4f, 0.0f));
    const std::size_t box = world.AddBody(Body(Box(0, 0.5f, 0, 0.5f, 0.5f, 0.5f), {3, 0, 4}, 1.0f, Material(0.4f, 0.4f, 0.0f)));
    world.Step(20);
    const SolverBody& b = world[box];
    RequireNear(b.velocity.x / b.velocity.z, 3.0 / 4.0, 1e-3, "the direction of the slide is kept");
    const double speed = std::hypot(b.velocity.x, b.velocity.z);
    RequireNear(speed, 5.0 - 0.4 * 9.81 * 20 * kDtD, 0.03, "the speed drops by mu g dt per step");
}

HOLLOW_TEST(StaticFrictionHoldsABodyThatIsBarelyMoving) {
    World world;
    world.AddStatic(kGround, Material(0.8f, 0.5f, 0.0f));
    const std::size_t box = world.AddBody(Body(Box(0, 0.5f, 0, 0.5f, 0.5f, 0.5f), {1e-5f, 0, -1e-5f}, 1.0f, Material(0.8f, 0.5f, 0.0f)));
    world.Step(300);
    RequireEqual(world[box].velocity.x, 0.0f, "the tiny velocity is absorbed");
    RequireEqual(world[box].velocity.z, 0.0f, "in both directions");
    RequireNear(world[box].box.center.x, 0.0, 1e-4, "it did not creep");
}

HOLLOW_TEST(NoFrictionLeavesTheSlideUntouchedAsIn012) {
    World world;
    world.AddStatic(kGround);
    const std::size_t box = world.AddBody(Body(Box(0, 0.5f, 0, 0.5f, 0.5f, 0.5f), {5, 0, 0}));
    world.Step(200);
    RequireNear(world[box].velocity.x, 5.0, 1e-5, "the default material is frictionless");
    Require(world[box].box.center.x > 15.0f, "and the box slides on");
}

HOLLOW_TEST(FrictionFromAMovingKinematicPlatformDragsABodyAlong) {
    World world;
    world.gravity = kGravity;
    world.AddBody(Kinematic(Box(0, -0.5f, 0, 50, 0.5f, 50), {2, 0, 0}, Material(1.0f, 1.0f, 0.0f)));
    const std::size_t crate = world.AddBody(Body(Box(0, 0.5f, 0, 0.5f, 0.5f, 0.5f), {}, 1.0f, Material(1.0f, 1.0f, 0.0f)));
    world.Step(60);
    RequireNear(world[crate].velocity.x, 2.0, 0.02, "the crate reaches the platform's speed");
    Require(world[crate].grounded, "standing on the platform");
    // And it matches the platform from then on.
    const float platformX = world.bodies[0].box.center.x;
    const float crateX = world[crate].box.center.x;
    world.Step(64);
    RequireNear(world.bodies[0].box.center.x - platformX, world[crate].box.center.x - crateX, 0.02, "they move together");
}

HOLLOW_TEST(StaticAndDynamicFrictionDifferWhenTheBodyStartsMoving) {
    // A body pushed with a sideways speed that the static cone can cancel in one step sticks; one that is too fast slides on.
    World world;
    world.AddStatic(kGround, Material(1.0f, 0.2f, 0.0f));
    const std::size_t slow = world.AddBody(Body(Box(0, 0.5f, 0, 0.4f, 0.5f, 0.4f), {0.05f, 0, 0}, 1.0f, Material(1.0f, 0.2f, 0.0f)));
    const std::size_t fast = world.AddBody(Body(Box(10, 0.5f, 0, 0.4f, 0.5f, 0.4f), {4, 0, 0}, 1.0f, Material(1.0f, 0.2f, 0.0f)));
    world.Step(1);
    // Per step the normal impulse is m g dt = 0.153, the static cone 0.153 (mu 1) allows stopping 0.153 m/s: the slow one sticks.
    RequireNear(world[slow].velocity.x, 0.0, 1e-6, "inside the static cone: sticks at once");
    // The fast one loses only the dynamic amount mu_d g dt = 0.2 * 0.153 = 0.0307 m/s.
    RequireNear(world[fast].velocity.x, 4.0 - 0.2 * 9.81 * kDtD, 2e-3, "outside the cone: only the dynamic friction acts");
}

// ================================================================================================
// Resting contacts, stacks and grounded
// ================================================================================================

HOLLOW_TEST(ABodyRestsOnTheGroundWithoutSinkingOrJitter) {
    World world;
    world.AddStatic(kGround, Material(0.5f, 0.5f, 0.0f));
    const std::size_t box = world.AddBody(Body(Box(0, 3.0f, 0, 0.5f, 0.5f, 0.5f), {}, 5.0f, Material(0.5f, 0.5f, 0.0f)));
    world.Step(200);
    const float rest = world[box].box.center.y;
    RequireNear(rest, 0.5, 2 * kContactSkin, "on the surface");
    for (int step = 0; step < 1000; ++step) {
        world.Step();
        RequireNear(world[box].box.center.y, rest, 1e-5, "no sinking or oscillation");
        Require(world[box].grounded, "grounded at every step");
    }
}

HOLLOW_TEST(ASimpleStackOfThreeBodiesSettlesAndStays) {
    World world;
    world.AddStatic(kGround, Material(0.5f, 0.5f, 0.0f));
    std::array<std::size_t, 3> boxes{};
    for (int i = 0; i < 3; ++i) {
        boxes[static_cast<std::size_t>(i)] = world.AddBody(Body(Box(0, 0.5f + 1.02f * static_cast<float>(i), 0, 0.5f, 0.5f, 0.5f), {}, 1.0f, Material(0.5f, 0.5f, 0.0f)));
    }
    world.Step(240);
    for (int i = 0; i < 3; ++i) {
        const SolverBody& b = world[boxes[static_cast<std::size_t>(i)]];
        RequireNear(b.box.center.y, 0.5 + i, 0.01, "stacked at the expected height");
        Require(std::abs(b.velocity.y) < 0.02f, "almost no vertical speed (box " + std::to_string(i) + ": " + std::to_string(b.velocity.y) + ")");
        Require(b.grounded, "each is supported from below");
    }
    // Stays for ten seconds.
    for (int step = 0; step < 640; ++step) {
        world.Step();
    }
    for (int i = 0; i < 3; ++i) {
        RequireNear(world[boxes[static_cast<std::size_t>(i)]].box.center.y, 0.5 + i, 0.012, "still stacked");
    }
    Require(!Penetrating(world[boxes[1]].box, world[boxes[0]].box) && !Penetrating(world[boxes[2]].box, world[boxes[1]].box),
        "without interpenetration");
}

HOLLOW_TEST(AWallContactNeverGroundsABody) {
    World world;
    world.gravity = kNoGravity;
    world.AddStatic(Box(1.5f, 5, 0, 0.5f, 5, 5)); // a wall at x from 1 to 2
    const std::size_t box = world.AddBody(Body(Box(0.5f, 5, 0, 0.5f, 0.5f, 0.5f), {3, 0, 0}));
    world.Step(30);
    Require(!world[box].grounded, "pressed against a vertical face, not grounded");
    Require(!world.workspace.contacts.empty(), "but the contact exists");
    RequireNear(std::abs(world.workspace.contacts.front().normal.x), 1.0, 0.0, "with a horizontal normal");
}

HOLLOW_TEST(GroundedFollowsTheSupportAsABodyWalksOffALedge) {
    World world;
    world.AddStatic(Box(0, 0.5f, 0, 1, 0.5f, 5)); // a platform, top at y = 1, x in [-1, 1]
    const std::size_t box = world.AddBody(Body(Box(0.0f, 1.5f, 0, 0.5f, 0.5f, 0.5f), {2, 0, 0}));
    world.Step(10);
    Require(world[box].grounded, "standing on the platform");
    bool lost = false;
    int lostAt = -1;
    for (int step = 0; step < 120; ++step) {
        world.Step();
        if (!lost && !world[box].grounded) {
            lost = true;
            lostAt = step;
            Require(world[box].box.center.x > 0.9f, "it is no longer grounded once its footprint has left the platform");
        }
    }
    Require(lost, "grounded is lost when the body leaves the ledge");
    Require(lostAt > 0, "not immediately");
}

HOLLOW_TEST(ABodyOnAnotherBodyIsGroundedAndAJumpLosesTheGround) {
    World world;
    world.AddStatic(kGround);
    const std::size_t lower = world.AddBody(Body(Box(0, 0.5f, 0, 0.5f, 0.5f, 0.5f), {}, 10.0f));
    const std::size_t upper = world.AddBody(Body(Box(0, 1.52f, 0, 0.5f, 0.5f, 0.5f)));
    world.Step(120);
    Require(world[lower].grounded && world[upper].grounded, "both are supported (the upper one by the lower body)");
    world.bodies[upper].velocity.y = 6.0f; // a jump
    world.Step(1);
    Require(!world[upper].grounded, "the jump step leaves no support");
    world.Step(20);
    Require(!world[upper].grounded, "and it is airborne");
    Require(world[lower].grounded, "the lower body is unaffected");
}

HOLLOW_TEST(ACeilingContactDoesNotGroundTheBodyBelowIt) {
    World world;
    world.gravity = kNoGravity;
    world.AddStatic(Box(0, 3.5f, 0, 5, 0.5f, 5)); // the underside of the ceiling is at y = 3
    const std::size_t box = world.AddBody(Body(Box(0, 2.0f, 0, 0.5f, 0.5f, 0.5f), {0, 8, 0}));
    world.Step(30);
    RequireNear(world[box].box.center.y, 2.5, 2 * kContactSkin, "stopped under the ceiling");
    Require(!world[box].grounded, "a ceiling does not support anything");
}

// ================================================================================================
// Penetrations, masses, kinematic bodies
// ================================================================================================

HOLLOW_TEST(InitialOverlapIsSharedInProportionToInverseMass) {
    World world;
    world.gravity = kNoGravity;
    const std::size_t heavy = world.AddBody(Body(Box(0, 5, 0, 0.5f, 0.5f, 0.5f), {}, 3.0f));
    const std::size_t light = world.AddBody(Body(Box(0.8f, 5, 0, 0.5f, 0.5f, 0.5f), {}, 1.0f)); // overlaps by 0.2 on x
    world.Step(1);
    const float movedHeavy = std::abs(world[heavy].box.center.x - 0.0f);
    const float movedLight = std::abs(world[light].box.center.x - 0.8f);
    RequireNear(movedHeavy + movedLight, 0.2, 1e-5, "the overlap is removed");
    RequireNear(movedLight / movedHeavy, 3.0, 1e-3, "the light body moves three times as far");
    Require(world[heavy].box.center.x < 0.0f && world[light].box.center.x > 0.8f, "in opposite directions");
    RequireEqual(world.last.unresolvedPairs, std::size_t{0}, "fully resolved");
}

HOLLOW_TEST(StaticAndKinematicParticipantsAreNeverMovedByCorrections) {
    World world;
    world.gravity = kNoGravity;
    const std::size_t wallId = world.AddStatic(Box(0, 5, 0, 1, 5, 5));
    const Aabb wallBefore = world.staticBoxes[wallId];
    const std::size_t sunk = world.AddBody(Body(Box(1.3f, 5, 0, 0.5f, 0.5f, 0.5f))); // 0.2 inside the wall
    const std::size_t pusher = world.AddBody(Kinematic(Box(10, 5, 0, 0.5f, 0.5f, 0.5f)));
    const std::size_t victim = world.AddBody(Body(Box(10.9f, 5, 0, 0.5f, 0.5f, 0.5f))); // 0.1 inside the kinematic body
    world.Step(1);
    RequireNear(world[sunk].box.center.x, 1.5, 1e-5, "the dynamic body is pushed all the way out of the static box");
    Require(std::memcmp(&wallBefore, &world.staticBoxes[wallId], sizeof(Aabb)) == 0, "the static box did not move");
    RequireNear(world[pusher].box.center.x, 10.0, 0.0, "the kinematic body did not move");
    RequireNear(world[victim].box.center.x, 11.0, 1e-5, "all of the correction went to the dynamic body");
}

HOLLOW_TEST(AKinematicBodyPushesDynamicBodiesAndIsNotStoppedByThem) {
    World world;
    world.gravity = kNoGravity;
    const std::size_t mover = world.AddBody(Kinematic(Box(0, 5, 0, 0.5f, 0.5f, 0.5f), {4, 0, 0}));
    const std::size_t crate = world.AddBody(Body(Box(2, 5, 0, 0.5f, 0.5f, 0.5f), {}, 2.0f));
    world.Step(120);
    RequireNear(world[mover].velocity.x, 4.0, 0.0, "its velocity is its own: nothing changes it");
    RequireNear(world[mover].box.center.x, 4.0 * 120 * kDtD, 1e-3, "it moved exactly as commanded");
    Require(world[crate].box.center.x > 4.0f, "the crate was pushed ahead");
    RequireNear(world[crate].velocity.x, 4.0, 0.1, "at the kinematic body's speed");
}

HOLLOW_TEST(KinematicBodiesAreStoppedByStaticBoxes) {
    World world;
    world.gravity = kNoGravity;
    world.AddStatic(Box(5, 5, 0, 0.5f, 5, 5)); // a wall from x = 4.5
    const std::size_t mover = world.AddBody(Kinematic(Box(0, 5, 0, 0.5f, 0.5f, 0.5f), {4, 0, 0}));
    world.Step(200);
    RequireNear(world[mover].box.center.x, 4.0, 2 * kContactSkin, "it stops against the wall");
}

HOLLOW_TEST(ADynamicBodySqueezedAgainstAWallByAKinematicBodyIsReported) {
    World world;
    world.gravity = kNoGravity;
    world.AddStatic(Box(5, 5, 0, 0.5f, 5, 5)); // a wall from x = 4.5
    world.AddBody(Kinematic(Box(0, 5, 0, 0.5f, 0.5f, 0.5f), {6, 0, 0}));
    const std::size_t crate = world.AddBody(Body(Box(3.8f, 5, 0, 0.5f, 0.5f, 0.5f)));
    std::size_t unresolved = 0;
    for (int step = 0; step < 100; ++step) {
        world.Step();
        unresolved += world.last.unresolvedPairs;
        Require(world[crate].box.center.x + 0.5f <= 4.5f + 2 * kContactSkin, "the crate never goes through the wall");
    }
    Require(unresolved > 0, "being squeezed is reported instead of hidden");
}

// ================================================================================================
// High speed, caps, determinism, robustness
// ================================================================================================

HOLLOW_TEST(NoTunnellingThroughAThinDynamicBodyOrAThinWall) {
    World world;
    world.gravity = kNoGravity;
    world.AddStatic(Box(20, 5, 0, 0.025f, 5, 5)); // a 5 cm wall
    const std::size_t bullet = world.AddBody(Body(Box(0, 5, 0, 0.1f, 0.1f, 0.1f), {600, 0, 0}, 0.1f));
    const std::size_t sheet = world.AddBody(Body(Box(10, 5, 0, 0.025f, 1, 1), {}, 1.0f)); // a 5 cm thin dynamic sheet
    for (int step = 0; step < 100; ++step) {
        world.Step();
        Require(world[bullet].box.center.x < 20.0f, "the bullet never gets past the wall");
        Require(!Penetrating(world[bullet].box, world[sheet].box), "nor overlaps the sheet");
    }
    Require(world[sheet].box.center.x > 10.0f, "the sheet was hit and moved");
}

HOLLOW_TEST(AHeavyBodyCannotLaunchALightOneBeyondTheSpeedCap) {
    World world;
    world.gravity = kNoGravity;
    const std::size_t heavy = world.AddBody(Body(Box(0, 5, 0, 0.5f, 0.5f, 0.5f), {9000, 0, 0}, 1.0e6f, Material(0, 0, 1.0f)));
    const std::size_t light = world.AddBody(Body(Box(2, 5, 0, 0.5f, 0.5f, 0.5f), {}, 1.0e-3f, Material(0, 0, 1.0f)));
    for (int step = 0; step < 10; ++step) {
        world.Step();
        Require(std::abs(world[light].velocity.x) <= kMaxSolverSpeed && std::isfinite(world[light].velocity.x), "bounded and finite");
        Require(std::abs(world[heavy].velocity.x) <= kMaxSolverSpeed, "bounded");
    }
}

HOLLOW_TEST(NonFiniteVelocitiesAreResetAndCounted) {
    World world;
    world.AddStatic(kGround);
    const std::size_t box = world.AddBody(Body(Box(0, 0.5f, 0, 0.5f, 0.5f, 0.5f)));
    world.bodies[box].velocity.y = kNaNf;
    world.Step(1);
    Require(std::isfinite(world[box].velocity.x) && std::isfinite(world[box].velocity.y) && std::isfinite(world[box].velocity.z), "all finite again");
    Require(std::isfinite(world[box].box.center.x + world[box].box.center.y + world[box].box.center.z), "and so is the position");
    RequireEqual(world.last.sanitizedBodies, std::size_t{1}, "the repair is counted");
}

HOLLOW_TEST(MassRatiosWithinTheSupportedRangeRestInOrder) {
    // The lower box has mass `lower`, the upper box 1 kg: from a heavy box on a light one (100 : 1) to a light
    // box on a very heavy one (1 : 1e6). All of them settle with the right order and no residual motion.
    for (const float lower : {0.01f, 0.1f, 1.0f, 10.0f, 1.0e3f, 1.0e6f}) {
        World world;
        world.AddStatic(kGround, Material(0.5f, 0.5f, 0.2f));
        const std::size_t big = world.AddBody(Body(Box(0, 0.5f, 0, 1, 0.5f, 1), {}, lower, Material(0.5f, 0.5f, 0.2f)));
        const std::size_t small = world.AddBody(Body(Box(0, 3.0f, 0, 0.3f, 0.3f, 0.3f), {}, 1.0f, Material(0.5f, 0.5f, 0.2f)));
        world.Step(600);
        float worstSpeed = 0.0f;
        for (int step = 0; step < 100; ++step) {
            world.Step();
            worstSpeed = std::max({worstSpeed, std::abs(world[big].velocity.y), std::abs(world[small].velocity.y)});
        }
        const std::string label = " (lower mass " + std::to_string(lower) + ")";
        RequireNear(world[big].box.center.y, 0.5, 0.01, "the big body rests on the ground" + label);
        RequireNear(world[small].box.center.y, 1.3, 0.02, "and the small one rests on it" + label);
        Require(worstSpeed < 1e-3f, "without residual motion" + label + ": " + std::to_string(worstSpeed));
    }
}

HOLLOW_TEST(AThousandToOneHeavyOnLightPairStaysFiniteAndAboveTheGround) {
    // Beyond the supported range (a 1000 kg box on a 1 kg one on the ground) the stack is not quiet, but nothing
    // blows up and nothing goes through the ground.
    World world;
    world.AddStatic(kGround, Material(0.5f, 0.5f, 0.0f));
    const std::size_t light = world.AddBody(Body(Box(0, 0.5f, 0, 0.5f, 0.5f, 0.5f), {}, 1.0f, Material(0.5f, 0.5f, 0.0f)));
    const std::size_t heavy = world.AddBody(Body(Box(0, 3.0f, 0, 0.5f, 0.5f, 0.5f), {}, 1000.0f, Material(0.5f, 0.5f, 0.0f)));
    for (int step = 0; step < 600; ++step) {
        world.Step();
        for (const std::size_t i : {light, heavy}) {
            Require(std::isfinite(world[i].box.center.y) && std::isfinite(world[i].velocity.y), "finite");
            Require(world[i].box.center.y - 0.5f > -0.01f, "never through the ground");
            Require(std::abs(world[i].velocity.y) < 50.0f, "bounded speed");
        }
    }
}

HOLLOW_TEST(MoreIterationsSettleATallStackBetter) {
    const auto residual = [](int iterations) {
        World world;
        world.settings.iterations = iterations;
        world.AddStatic(kGround);
        for (int i = 0; i < 10; ++i) {
            world.AddBody(Body(Box(0, 0.5f + 1.0f * static_cast<float>(i), 0, 0.5f, 0.5f, 0.5f), {}, 1.0f));
        }
        float worst = 0.0f;
        for (int step = 0; step < 300; ++step) {
            world.Step();
        }
        for (int step = 0; step < 100; ++step) {
            world.Step();
            for (const SolverBody& b : world.bodies) {
                worst = std::max(worst, std::abs(b.velocity.y));
            }
        }
        return worst;
    };
    const float one = residual(1);
    const float many = residual(8);
    Require(std::isfinite(one), "even a single iteration stays finite");
    Require(one > 0.05f, "one iteration cannot hold ten boxes (" + std::to_string(one) + " m/s)");
    Require(many < 1e-3f, "the default eight iterations do (" + std::to_string(many) + " m/s)");
}

HOLLOW_TEST(StepsAreDeterministicBitForBit) {
    const auto run = [] {
        World world;
        world.AddStatic(kGround, Material(0.6f, 0.4f, 0.3f));
        world.AddStatic(Box(3, 1, 0, 0.2f, 1, 3), Material(0.2f, 0.1f, 0.6f));
        for (int i = 0; i < 6; ++i) {
            world.AddBody(Body(Box(-1.0f + 0.7f * static_cast<float>(i), 2.0f + 1.2f * static_cast<float>(i), 0.2f * static_cast<float>(i % 3), 0.3f, 0.3f, 0.3f),
                {1.5f - 0.4f * static_cast<float>(i), 0, 0.3f}, 0.5f + static_cast<float>(i), Material(0.6f, 0.4f, 0.3f)));
        }
        std::vector<float> trace;
        for (int step = 0; step < 500; ++step) {
            world.Step();
            for (const SolverBody& b : world.bodies) {
                trace.insert(trace.end(), {b.box.center.x, b.box.center.y, b.box.center.z, b.velocity.x, b.velocity.y, b.velocity.z});
            }
        }
        return trace;
    };
    const std::vector<float> first = run();
    const std::vector<float> second = run();
    Require(first.size() == second.size() && std::memcmp(first.data(), second.data(), first.size() * sizeof(float)) == 0,
        "two runs of the same world agree bit for bit");
}

HOLLOW_TEST(PublishedContactsCarryTheSolverImpulseAndAreInCanonicalOrder) {
    World world;
    world.AddStatic(kGround);
    const std::size_t lower = world.AddBody(Body(Box(0, 0.5f, 0, 0.5f, 0.5f, 0.5f)));
    const std::size_t upper = world.AddBody(Body(Box(0, 1.5f, 0, 0.5f, 0.5f, 0.5f)));
    world.Step(60);
    const std::vector<Contact>& contacts = world.workspace.contacts;
    RequireEqual(contacts.size(), std::size_t{2}, "ground-lower and lower-upper");
    Require(contacts[0].a == lower && contacts[0].b == upper && !contacts[0].bIsStatic, "bodies before statics, in index order");
    Require(contacts[1].a == lower && contacts[1].bIsStatic, "then the static contact of the same body");
    RequireNear(contacts[0].normal.y, 1.0, 0.0, "the upper body is above: the normal points from a (lower) up to b");
    RequireNear(contacts[1].normal.y, -1.0, 0.0, "the ground is below the lower body");
    // Weights: the ground carries both boxes (2 * m g dt), the lower body carries the upper one (m g dt).
    RequireNear(contacts[0].normalImpulse, 9.81 * kDtD, 0.02, "the lower body supports the upper one's weight");
    RequireNear(contacts[1].normalImpulse, 2.0 * 9.81 * kDtD, 0.04, "the ground supports both");
    (void)upper;
}

} // namespace

int main(int argc, char** argv) {
    return hollow::test::RunAll("HollowContactSolverTests", argc, argv);
}
