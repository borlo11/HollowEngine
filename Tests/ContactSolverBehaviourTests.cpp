// Behaviour of the 0.13 contact solver on plain arrays (no scene, no GPU): the speculative narrow phase, arrival
// and landing at any speed, restitution (energy, threshold, once per contact), independence from body order,
// the static-box safety net, kinematic bodies, persistence of impulses, stacks and mass ratios, and properties
// that must hold in random closed rooms (nothing escapes, nothing explodes, nothing gains energy).
//
// Every expectation is derived by hand or by comparison with the 0.12 single-body solver, which stays in the code as
// the reference. The fixed step is 1/64 s so that times add up exactly.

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
#include <string>
#include <vector>

namespace {

using namespace hollow;
using namespace hollow::test;
using namespace solver_test;
using DirectX::XMFLOAT3;

XMFLOAT3 AlongAxis(int axis, float value) {
    XMFLOAT3 v{0.0f, 0.0f, 0.0f};
    (axis == 0 ? v.x : axis == 1 ? v.y : v.z) = value;
    return v;
}

// ================================================================================================
// The speculative narrow phase and the swept box
// ================================================================================================

HOLLOW_TEST(SpeculativeContactMeasuresTheGapOnEachAxisAndFacesTheApproachingBody) {
    const Aabb a = Box(0, 0, 0, 0.5f, 0.5f, 0.5f);
    for (int axis = 0; axis < 3; ++axis) {
        for (const float sign : {1.0f, -1.0f}) {
            const XMFLOAT3 centre = AlongAxis(axis, 3.0f * sign); // a gap of 2 between the facing sides
            const Aabb b = Box(centre.x, centre.y, centre.z, 0.5f, 0.5f, 0.5f);
            const XMFLOAT3 move = AlongAxis(axis, -4.0f * sign); // b closes in by 4 during the step
            Contact c;
            Require(MakeSpeculativeContact(a, b, move, c), "they meet during the step");
            Require(c.speculative, "marked speculative");
            RequireNear(Component(c.normal, axis), sign, 0.0, "the normal points from a to b");
            RequireNear(c.penetration, -2.0, 1e-6, "the penetration is minus the gap");

            Contact reversed;
            Require(MakeSpeculativeContact(b, a, AlongAxis(axis, 4.0f * sign), reversed), "the same pair the other way round");
            RequireNear(Component(reversed.normal, axis), -sign, 0.0, "the normal flips with the order");
            RequireNear(reversed.penetration, -2.0, 1e-6, "the gap does not");
        }
    }
}

HOLLOW_TEST(SpeculativeContactNeedsTheGapToCloseWithinTheStep) {
    const Aabb a = Box(0, 0, 0, 0.5f, 0.5f, 0.5f);
    const Aabb b = Box(3, 0, 0, 0.5f, 0.5f, 0.5f); // a gap of 2 along x
    Contact c;
    Require(!MakeSpeculativeContact(a, b, {-1.99f, 0, 0}, c), "1.99 of the 2 units: not yet");
    Require(MakeSpeculativeContact(a, b, {-2.0f, 0, 0}, c), "exactly the gap: touching at the end of the step");
    Require(MakeSpeculativeContact(a, b, {-5.0f, 0, 0}, c), "more than the gap");
    Require(!MakeSpeculativeContact(a, b, {2.0f, 0, 0}, c), "moving away");
    Require(!MakeSpeculativeContact(a, b, {0, 0, 0}, c), "not moving relative to each other");
    Require(!MakeSpeculativeContact(a, b, {kNaNf, 0, 0}, c), "a NaN displacement is no contact");
    Require(!MakeSpeculativeContact(a, b, {kNaNf, kNaNf, kNaNf}, c), "and neither is an all-NaN one");
}

HOLLOW_TEST(SpeculativeContactIgnoresPairsThatTouchOverlapOrMiss) {
    const Aabb a = Box(0, 0, 0, 0.5f, 0.5f, 0.5f);
    Contact c;
    Require(!MakeSpeculativeContact(a, Box(0.8f, 0, 0, 0.5f, 0.5f, 0.5f), {-1, 0, 0}, c), "overlapping now: a touching contact's business");
    Require(!MakeSpeculativeContact(a, Box(1.0f, 0, 0, 0.5f, 0.5f, 0.5f), {-1, 0, 0}, c), "touching now");
    Require(!MakeSpeculativeContact(a, Box(3, 1.2f, 0, 0.5f, 0.5f, 0.5f), {-4, 0, 0}, c), "passing beside it on y");
    Require(!MakeSpeculativeContact(a, Box(3, 1.0f, 0, 0.5f, 0.5f, 0.5f), {-4, 0, 0}, c), "sliding exactly along an edge is a miss");
    Require(!MakeSpeculativeContact(a, Box(3, 1.2f, 0, 0.5f, 0.5f, 0.5f), {-4, -0.1f, 0}, c), "meeting only after the step");
    Require(!MakeSpeculativeContact(a, Box(3, 0, 5, 0.5f, 0.5f, 0.5f), {-4, 0, 0}, c), "passing beside it on z");
}

HOLLOW_TEST(SpeculativeEntryAxisIsTheLastAxisToCloseAndTiesGoToYThenX) {
    const Aabb a = Box(0, 0, 0, 0.5f, 0.5f, 0.5f);
    const Aabb b = Box(3, 3, 0, 0.5f, 0.5f, 0.5f); // a gap of 2 on x and on y
    Contact c;
    Require(MakeSpeculativeContact(a, b, {-4, -3, 0}, c), "x closes at t = 0.5, y at 0.667");
    RequireNear(c.normal.y, 1.0, 0.0, "y closes last: that is the face that is hit");
    Require(MakeSpeculativeContact(a, b, {-3, -4, 0}, c), "x closes at t = 0.667, y at 0.5");
    RequireNear(c.normal.x, 1.0, 0.0, "x closes last");
    Require(MakeSpeculativeContact(a, b, {-4, -4, 0}, c), "both at 0.5");
    RequireNear(c.normal.y, 1.0, 0.0, "a tie goes to y");
    Require(!MakeSpeculativeContact(a, b, {-4, -2, 0}, c), "x leaves exactly when y arrives: the boxes only graze a corner");
}

HOLLOW_TEST(SweptBoxContainsTheWholeMove) {
    const Aabb swept = SweptBox(Box(1, 2, 3, 0.5f, 0.5f, 0.5f), {2, -4, 0});
    RequireNear(swept.center.x, 2.0, 0.0, "centre halfway along the move");
    RequireNear(swept.center.y, 0.0, 0.0, "also downward");
    RequireNear(swept.center.z, 3.0, 0.0, "unchanged without motion");
    RequireNear(swept.halfExtents.x, 1.5, 0.0, "grown by half the length on each side");
    RequireNear(swept.halfExtents.y, 2.5, 0.0, "also for a negative move");
    RequireNear(swept.halfExtents.z, 0.5, 0.0, "unchanged without motion");
    const Aabb still = SweptBox(Box(1, 2, 3, 0.5f, 0.5f, 0.5f), {0, 0, 0});
    RequireNear(still.center.y, 2.0, 0.0, "no move, no change");
    RequireNear(still.halfExtents.y, 0.5, 0.0, "no move, no change");
}

// ================================================================================================
// The static-box sweep of step 5, warm starting on its own, ResolvePenetrations
// ================================================================================================

HOLLOW_TEST(IntegrationStopsDynamicBodiesAtStaticBoxesAndCancelsOnlyTheBlockedAxis) {
    World world;
    world.AddStatic(Box(5, 0, 0, 0.5f, 5, 5)); // a wall from x = 4.5
    const std::size_t dynamic = world.AddBody(Body(Box(4, 0, 0, 0.5f, 0.5f, 0.5f), {10, 2, -3}));
    const std::size_t kinematic = world.AddBody(Kinematic(Box(4, 0, 3, 0.5f, 0.5f, 0.5f), {10, 2, -3}));
    const std::size_t free = world.AddBody(Body(Box(0, 40, 0, 0.5f, 0.5f, 0.5f), {10, 2, -3}));
    const std::size_t blocks = IntegrateBodies(world.bodies, world.Statics(), kDt);
    RequireEqual(blocks, std::size_t{2}, "the dynamic and the kinematic body were stopped, the free one not");
    RequireNear(world[dynamic].box.center.x, 4.0, 0.0, "stopped at the wall");
    RequireEqual(world[dynamic].velocity.x, 0.0f, "its velocity along the blocked axis is cancelled");
    RequireNear(world[dynamic].velocity.y, 2.0, 0.0, "the others are not");
    RequireNear(world[dynamic].velocity.z, -3.0, 0.0, "touched");
    RequireNear(world[dynamic].box.center.y, 2.0 * kDtD, 1e-7, "and the motion along them went ahead");
    RequireNear(world[kinematic].box.center.x, 4.0, 0.0, "the kinematic body is stopped too");
    RequireNear(world[kinematic].velocity.x, 10.0, 0.0, "but its velocity is its owner's");
    RequireNear(world[free].box.center.x, 10.0 * kDtD, 1e-6, "the free body moved");
    RequireNear(world[free].velocity.x, 10.0, 0.0, "at its own speed");
}

HOLLOW_TEST(WarmStartCarriesImpulsesOnlyToTheSamePairOfKeyedParticipantsAndNormal) {
    SolverWorkspace workspace;
    Contact before;
    before.keyA = 1;
    before.keyB = 2;
    before.normal = {0, 1, 0};
    before.normalImpulse = 3.0f;
    before.tangentImpulse[0] = 0.5f;
    before.tangentImpulse[1] = 0.25f;
    std::vector<Contact> previous{before};

    Contact same = before;
    same.normalImpulse = 0.0f;
    same.tangentImpulse[0] = same.tangentImpulse[1] = 0.0f;
    Contact otherNormal = same;
    otherNormal.normal = {1, 0, 0};
    Contact otherPair = same;
    otherPair.keyB = 3;
    Contact unkeyed = same;
    unkeyed.keyA = 0;
    Contact speculative = same;
    speculative.speculative = true;
    Contact swapped = same;
    swapped.keyA = 2;
    swapped.keyB = 1;
    std::vector<Contact> now{same, otherNormal, otherPair, unkeyed, speculative, swapped};
    WarmStartContacts(now, previous, workspace);
    RequireNear(now[0].normalImpulse, 3.0, 0.0, "the same pair and normal keeps its normal impulse");
    RequireNear(now[0].tangentImpulse[0], 0.5, 0.0, "and its friction impulses");
    RequireNear(now[0].tangentImpulse[1], 0.25, 0.0, "both");
    for (std::size_t i = 1; i < now.size(); ++i) {
        RequireNear(now[i].normalImpulse, 0.0, 0.0, "every other contact starts cold (" + std::to_string(i) + ")");
        RequireNear(now[i].tangentImpulse[0] + now[i].tangentImpulse[1], 0.0, 0.0, "also its friction");
    }
}

HOLLOW_TEST(PenetrationsThatAStaticBoxBlocksAreNotPushedThroughIt) {
    // A crate between a wall and a body that overlaps it: the correction would put the crate into the wall.
    World world;
    world.gravity = kNoGravity;
    world.AddStatic(Box(5, 5, 0, 0.5f, 5, 5)); // a wall from x = 4.5
    const std::size_t crate = world.AddBody(Body(Box(4.0f, 5, 0, 0.5f, 0.5f, 0.5f))); // touching the wall
    world.AddBody(Body(Box(3.3f, 5, 0, 0.5f, 0.5f, 0.5f), {}, 1.0f)); // overlaps the crate by 0.2
    for (int step = 0; step < 20; ++step) {
        world.Step();
        Require(world[crate].box.center.x + 0.5f <= 4.5f + 2 * kContactSkin, "the crate is never pushed into the wall");
    }
}

// ================================================================================================
// Arrival and landing
// ================================================================================================

HOLLOW_TEST(AFastFallLandsExactlyOnTheSurfaceAtAnySpeedWithZeroVelocity) {
    for (const float speed : {1.0f, 10.0f, 100.0f, 1000.0f, 5000.0f}) {
        for (const bool gravity : {true, false}) {
            World world;
            world.gravity = gravity ? kGravity : kNoGravity;
            world.AddStatic(Box(0, -0.025f, 0, 100, 0.025f, 100)); // a 5 cm slab, top at y = 0
            const std::size_t body = world.AddBody(Body(Box(0, 2.5f, 0, 0.5f, 0.5f, 0.5f), {0, -speed, 0}));
            int landedAt = -1;
            for (int step = 0; step < 300 && landedAt < 0; ++step) {
                world.Step();
                Require(world[body].box.center.y - 0.5f >= -2 * kContactSkin, "never below the surface (speed " + std::to_string(speed) + ")");
                if (world[body].grounded) {
                    landedAt = step;
                }
            }
            const std::string label = " (speed " + std::to_string(speed) + (gravity ? ", gravity" : ", no gravity") + ")";
            Require(landedAt >= 0, "it lands" + label);
            RequireNear(world[body].box.center.y, 0.5, 2 * kContactSkin, "resting on the surface" + label);
            RequireEqual(world[body].velocity.y, 0.0f, "with exactly zero velocity on the landing step" + label);
            world.Step(30);
            RequireNear(world[body].box.center.y, 0.5, 2 * kContactSkin, "and it stays" + label);
        }
    }
}

HOLLOW_TEST(SingleBodyScenesFollowThe012SolverStepForStep) {
    struct Scene012 {
        const char* name;
        Aabb start;
        XMFLOAT3 velocity;
        std::vector<Aabb> statics;
    };
    const std::vector<Scene012> scenes{
        {"drop", Box(0, 3.5f, 0, 0.5f, 0.5f, 0.5f), {0, 0, 0}, {kGround}},
        {"throw down and sideways", Box(0, 2.5f, 0, 0.5f, 0.5f, 0.5f), {3, -12, 1}, {kGround}},
        {"fast fall", Box(1, 40, 2, 0.4f, 0.6f, 0.3f), {0, -60, 0}, {kGround}},
        {"slide into a wall", Box(0, 0.5f, 0, 0.5f, 0.5f, 0.5f), {6, 0, 0}, {kGround, Box(8, 2, 0, 0.5f, 2, 5)}},
        {"fall onto a ledge", Box(0, 5, 0, 0.5f, 0.5f, 0.5f), {0.2f, 0, 0}, {kGround, Box(0, 1, 0, 3, 1, 3)}},
        {"into a corner", Box(0, 0.5f, 0, 0.5f, 0.5f, 0.5f), {5, 0, 5}, {kGround, Box(4, 2, 0, 0.5f, 2, 5), Box(0, 2, 4, 5, 2, 0.5f)}},
    };
    for (const Scene012& scene : scenes) {
        World world;
        for (const Aabb& box : scene.statics) {
            world.AddStatic(box);
        }
        const std::size_t body = world.AddBody(Body(scene.start, scene.velocity));
        BodyMotion reference;
        reference.box = scene.start;
        reference.velocity = scene.velocity;
        for (int step = 0; step < 240; ++step) {
            StepBody(reference, scene.statics, kGravity, kDt);
            world.Step();
            const std::string label = std::string(scene.name) + ", step " + std::to_string(step);
            RequireNear(world[body].box.center.x, reference.box.center.x, 5e-4, "x: " + label);
            RequireNear(world[body].box.center.y, reference.box.center.y, 5e-4, "y: " + label);
            RequireNear(world[body].box.center.z, reference.box.center.z, 5e-4, "z: " + label);
            RequireNear(world[body].velocity.x, reference.velocity.x, 2e-3, "vx: " + label);
            RequireNear(world[body].velocity.y, reference.velocity.y, 2e-3, "vy: " + label);
            RequireNear(world[body].velocity.z, reference.velocity.z, 2e-3, "vz: " + label);
        }
    }
}

HOLLOW_TEST(ABodyThatWalksOffALedgeStartsFallingOneStepLaterThanIn012) {
    // The documented difference: the contact that holds the body up is solved at the start of the step, so the step
    // in which the body leaves the platform is still a step of support; 0.12 let it fall at once.
    World world;
    const Aabb platform = Box(0, 0.5f, 0, 1, 0.5f, 5); // top at y = 1, x in [-1, 1]
    world.AddStatic(platform);
    world.gravity = kGravity;
    const std::size_t body = world.AddBody(Body(Box(0, 1.5f, 0, 0.5f, 0.5f, 0.5f), {2, 0, 0}));
    BodyMotion reference;
    reference.box = Box(0, 1.5f, 0, 0.5f, 0.5f, 0.5f);
    reference.velocity = {2, 0, 0};
    int referenceFalls = -1;
    int solverFalls = -1;
    for (int step = 0; step < 100; ++step) {
        StepBody(reference, std::span<const Aabb>(&platform, 1), kGravity, kDt);
        world.Step();
        if (referenceFalls < 0 && reference.box.center.y < 1.5f - 1e-3f) {
            referenceFalls = step;
        }
        if (solverFalls < 0 && world[body].box.center.y < 1.5f - 1e-3f) {
            solverFalls = step;
        }
    }
    Require(referenceFalls > 0 && solverFalls > 0, "both fall off the platform");
    RequireEqual(solverFalls - referenceFalls, 1, "the solver lets go one step after 0.12 does");
}

// ================================================================================================
// Restitution
// ================================================================================================

HOLLOW_TEST(RestitutionNeverRaisesTheApexAboveTheDropHeight) {
    for (const float restitution : {0.5f, 0.8f, 0.9f, 1.0f}) {
        World world;
        world.AddStatic(kGround, Material(0, 0, restitution));
        const std::size_t ball = world.AddBody(Body(Box(0, 5.5f, 0, 0.5f, 0.5f, 0.5f), {}, 1.0f, Material(0, 0, restitution)));
        float highestAfterTheFirstBounce = 0.0f;
        float previousApex = 5.0f;
        float apex = 0.0f;
        bool rising = false;
        int bounces = 0;
        for (int step = 0; step < 64 * 25; ++step) {
            world.Step();
            const float height = world[ball].box.center.y - 0.5f;
            if (world[ball].velocity.y > 0.5f) {
                rising = true;
            }
            if (rising) {
                apex = std::max(apex, height);
                if (world[ball].velocity.y < 0.0f) { // the top of a bounce
                    Require(apex <= previousApex + 0.05f, "each rebound is no higher than the one before (e = " + std::to_string(restitution) + ")");
                    highestAfterTheFirstBounce = std::max(highestAfterTheFirstBounce, apex);
                    previousApex = apex;
                    apex = 0.0f;
                    rising = false;
                    ++bounces;
                }
            }
        }
        Require(highestAfterTheFirstBounce <= 5.0f + 0.25f, "never above the drop height (e = " + std::to_string(restitution) + ")");
        Require(bounces >= 2, "it bounced repeatedly (e = " + std::to_string(restitution) + ")");
        if (restitution < 1.0f) {
            Require(std::abs(world[ball].velocity.y) < 1e-3f && world[ball].grounded,
                "and it comes to rest (e = " + std::to_string(restitution) + ")");
        }
    }
}

HOLLOW_TEST(RestitutionThresholdIsMeasuredAgainstTheApproachSpeedExactly) {
    const auto bounceSpeed = [](float approach) {
        World world;
        world.gravity = kNoGravity;
        world.settings.restitutionThreshold = 1.0f;
        world.AddStatic(Box(3, 0, 0, 0.5f, 5, 5), Material(0, 0, 1.0f)); // a wall from x = 2.5
        const std::size_t ball = world.AddBody(Body(Box(0, 0, 0, 0.5f, 0.5f, 0.5f), {approach, 0, 0}, 1.0f, Material(0, 0, 1.0f)));
        float best = 0.0f;
        for (int step = 0; step < 400; ++step) {
            world.Step();
            best = std::min(best, world[ball].velocity.x);
        }
        return -best;
    };
    RequireNear(bounceSpeed(1.0f), 0.0, 1e-6, "an approach at the threshold does not bounce");
    RequireNear(bounceSpeed(1.0f + 1.0e-3f), 1.001, 2e-3, "just above it bounces at full restitution");
    RequireNear(bounceSpeed(8.0f), 8.0, 2e-3, "and so does a fast one");
}

HOLLOW_TEST(AHighGravityScaleDoesNotMakeARestingBodyHop) {
    // g dt of 4.6 m/s per step is far above the 1 m/s threshold, but the approach speed is measured before gravity.
    World world;
    world.AddStatic(kGround, Material(0, 0, 1.0f));
    const std::size_t box = world.AddBody(Body(Box(0, 0.5f, 0, 0.5f, 0.5f, 0.5f), {}, 1.0f, Material(0, 0, 1.0f)));
    world.bodies[box].gravityScale = 30.0f;
    for (int step = 0; step < 300; ++step) {
        world.Step();
        RequireNear(world[box].box.center.y, 0.5, 2 * kContactSkin, "it does not lift off");
        RequireEqual(world[box].velocity.y, 0.0f, "and has no velocity");
    }
}

HOLLOW_TEST(RestitutionIsAppliedOncePerContactWhateverTheIterationCount) {
    for (const int iterations : {1, 2, 8, 64}) {
        World world;
        world.gravity = kNoGravity;
        world.settings.iterations = iterations;
        const std::size_t a = world.AddBody(Body(Box(0, 5, 0, 0.5f, 0.5f, 0.5f), {5, 0, 0}, 1.0f, Material(0, 0, 0.5f)));
        const std::size_t b = world.AddBody(Body(Box(4, 5, 0, 0.5f, 0.5f, 0.5f), {-5, 0, 0}, 1.0f, Material(0, 0, 0.5f)));
        world.Step(60);
        const std::string label = " (" + std::to_string(iterations) + " iterations)";
        RequireNear(world[a].velocity.x, -2.5, 1e-3, "A leaves at half the approach speed" + label);
        RequireNear(world[b].velocity.x, 2.5, 1e-3, "and so does B" + label);
    }
}

HOLLOW_TEST(ElasticExchangeBetweenAThousandToOneMassesFollowsTheFormulas) {
    World world;
    world.gravity = kNoGravity;
    const std::size_t light = world.AddBody(Body(Box(0, 5, 0, 0.5f, 0.5f, 0.5f), {10, 0, 0}, 1.0f, Material(0, 0, 1.0f)));
    const std::size_t heavy = world.AddBody(Body(Box(3, 5, 0, 0.5f, 0.5f, 0.5f), {}, 1000.0f, Material(0, 0, 1.0f)));
    world.Step(80);
    RequireNear(world[light].velocity.x, -10.0 * 999.0 / 1001.0, 1e-2, "the light body bounces back at nearly its speed");
    RequireNear(world[heavy].velocity.x, 10.0 * 2.0 / 1001.0, 1e-3, "the heavy body creeps ahead");
    RequireNear(world.bodies[light].velocity.x + 1000.0 * world.bodies[heavy].velocity.x, 10.0, 1e-2, "momentum");
}

// ================================================================================================
// Independence from the order of the bodies
// ================================================================================================

HOLLOW_TEST(AFastBodyBehindASlowOneCollidesWhateverTheIndexOrder) {
    for (const bool fastFirst : {true, false}) {
        World world;
        world.gravity = kNoGravity;
        const SolverBody fast = Body(Box(0, 5, 0, 0.5f, 0.5f, 0.5f), {10, 0, 0});
        const SolverBody slow = Body(Box(3, 5, 0, 0.5f, 0.5f, 0.5f), {2, 0, 0});
        const std::size_t fastIndex = world.AddBody(fastFirst ? fast : slow);
        const std::size_t slowIndex = world.AddBody(fastFirst ? slow : fast);
        const std::size_t fastBody = fastFirst ? fastIndex : slowIndex;
        const std::size_t slowBody = fastFirst ? slowIndex : fastIndex;
        world.Step(120);
        const std::string label = fastFirst ? " (fast body listed first)" : " (fast body listed second)";
        RequireNear(world[fastBody].velocity.x, 6.0, 1e-3, "they leave at the common velocity" + label);
        RequireNear(world[slowBody].velocity.x, 6.0, 1e-3, "both" + label);
        Require(world[fastBody].box.center.x < world[slowBody].box.center.x, "and never swapped places" + label);
        Require(!Penetrating(world[fastBody].box, world[slowBody].box), "or overlap" + label);
    }
}

HOLLOW_TEST(MirrorSceneGivesMirrorResults) {
    const auto run = [](bool mirrored) {
        World world;
        world.gravity = kNoGravity;
        const float s = mirrored ? -1.0f : 1.0f;
        world.AddBody(Body(Box(s * -2.0f, 5, 0, 0.5f, 0.5f, 0.5f), {s * 5.0f, 0, 0}, 2.0f, Material(0, 0, 0.6f)));
        world.AddBody(Body(Box(s * 2.0f, 5, 0, 0.5f, 0.5f, 0.5f), {s * -5.0f, 0, 0}, 1.0f, Material(0, 0, 0.6f)));
        world.Step(90);
        return std::array<float, 4>{world[0].velocity.x * s, world[1].velocity.x * s, world[0].box.center.x * s, world[1].box.center.x * s};
    };
    const auto normal = run(false);
    const auto mirrored = run(true);
    for (std::size_t i = 0; i < normal.size(); ++i) {
        RequireNear(mirrored[i], normal[i], 1e-3, "quantity " + std::to_string(i) + " is the same in the mirror image");
    }
}

// ================================================================================================
// The safety net against static boxes
// ================================================================================================

HOLLOW_TEST(ABodyThatHitsAWallAndSlidesPastItsEdgeDoesNotKeepItsSpeedIntoTheWall) {
    // The wall face at x = 4.5 spans z in [-1, 1]. The body moves diagonally, is stopped by the face and slides in z
    // past the wall's end; it must not have kept its x velocity, which would carry it round the corner.
    World world;
    world.gravity = kNoGravity;
    world.AddStatic(Box(5, 5, 0, 0.5f, 5, 1));
    const std::size_t body = world.AddBody(Body(Box(4.0f - 1.0f, 5, 0.6f, 0.5f, 0.5f, 0.5f), {40, 0, 30}));
    for (int step = 0; step < 60; ++step) {
        world.Step();
        Require(world[body].box.center.x <= 4.0f + 2 * kContactSkin || world[body].box.center.z - 0.5f > 1.0f,
            "the body is not inside the wall at step " + std::to_string(step));
    }
    RequireNear(world[body].velocity.x, 0.0, 1e-6, "the speed into the wall is gone");
    Require(world[body].box.center.x <= 4.0f + 2 * kContactSkin, "and it never got round the wall's end");
}

HOLLOW_TEST(NoTunnellingThroughThinStaticBoxesAtAnySpeed) {
    for (const float speed : {50.0f, 600.0f, 3000.0f, 9000.0f}) {
        for (int axis = 0; axis < 3; ++axis) {
            World world;
            world.gravity = kNoGravity;
            const XMFLOAT3 wallCentre = AlongAxis(axis, 20.0f);
            world.AddStatic(Box(wallCentre.x, wallCentre.y, wallCentre.z,
                axis == 0 ? 0.005f : 5.0f, axis == 1 ? 0.005f : 5.0f, axis == 2 ? 0.005f : 5.0f)); // a 1 cm sheet
            const std::size_t body = world.AddBody(Body(Box(0, 0, 0, 0.1f, 0.1f, 0.1f), AlongAxis(axis, speed), 0.5f));
            for (int step = 0; step < 40; ++step) {
                world.Step();
                Require(Component(world[body].box.center, axis) < 20.0f - 0.005f + 2 * kContactSkin + 1e-3f,
                    "stopped by the sheet (axis " + std::to_string(axis) + ", speed " + std::to_string(speed) + ")");
            }
        }
    }
}

// ================================================================================================
// Kinematic bodies
// ================================================================================================

HOLLOW_TEST(KinematicBodiesNeverProduceNonFiniteValuesAgainstStaticsOrEachOther) {
    World world;
    world.gravity = kGravity;
    world.AddStatic(kGround);
    world.AddStatic(Box(5, 5, 0, 0.5f, 5, 5));
    const std::size_t mover = world.AddBody(Kinematic(Box(0, 1.0f, 0, 0.5f, 0.5f, 0.5f), {6, 0, 0}));
    const std::size_t overlapping = world.AddBody(Kinematic(Box(0.2f, 1.0f, 0, 0.5f, 0.5f, 0.5f), {-1, 0, 0}));
    const std::size_t standing = world.AddBody(Kinematic(Box(-5, 0.5f, 0, 0.5f, 0.5f, 0.5f)));
    const std::size_t crate = world.AddBody(Body(Box(2, 0.5f, 0, 0.5f, 0.5f, 0.5f)));
    for (int step = 0; step < 300; ++step) {
        world.Step();
        for (const SolverBody& body : world.bodies) {
            Require(std::isfinite(body.box.center.x) && std::isfinite(body.box.center.y) && std::isfinite(body.box.center.z), "finite position");
            Require(std::isfinite(body.velocity.x) && std::isfinite(body.velocity.y) && std::isfinite(body.velocity.z), "finite velocity");
        }
    }
    RequireNear(world[mover].velocity.x, 6.0, 0.0, "a kinematic velocity is never changed by the engine");
    RequireNear(world[overlapping].velocity.x, -1.0, 0.0, "not even when two kinematic bodies overlap");
    RequireNear(world[mover].box.center.x, 4.0, 2 * kContactSkin, "the mover stopped at the wall");
    Require(world[standing].grounded, "a kinematic body standing on the ground is grounded (the player controller relies on it)");
    Require(world[crate].grounded, "the crate lies on the ground");
    RequireEqual(world.last.sanitizedBodies, std::size_t{0}, "nothing had to be repaired");
}

HOLLOW_TEST(ABodyOnARisingKinematicPlatformRisesWithItAndStaysGrounded) {
    World world;
    world.AddBody(Kinematic(Box(0, -0.5f, 0, 5, 0.5f, 5), {0, 1, 0})); // top at y = 0, rising at 1 m/s
    const std::size_t crate = world.AddBody(Body(Box(0, 0.5f, 0, 0.5f, 0.5f, 0.5f)));
    world.Step(64);
    RequireNear(world[crate].box.center.y, 1.5, 0.01, "one second later the crate is 1 m higher");
    RequireNear(world[crate].velocity.y, 1.0, 1e-3, "moving with the platform");
    Require(world[crate].grounded, "and grounded");
    world.Step(64);
    RequireNear(world[crate].box.center.y, 2.5, 0.01, "still riding");
}

// ================================================================================================
// Persistence of impulses, published contacts
// ================================================================================================

HOLLOW_TEST(ARestingContactPublishesTheWeightImpulseEveryStepAndAnArrivalPublishesNone) {
    World world;
    world.AddStatic(kGround);
    const std::size_t ball = world.AddBody(Body(Box(0, 0.7f, 0, 0.5f, 0.5f, 0.5f)));
    bool arrived = false;
    for (int step = 0; step < 200; ++step) {
        world.Step();
        if (!arrived && !world.workspace.contacts.empty()) {
            arrived = true;
            RequireNear(world.workspace.contacts[0].normalImpulse, 0.0, 0.0,
                "a pair that only started touching during the step carries no impulse");
            RequireNear(world[ball].velocity.y, 0.0, 0.0, "and the body is at rest after its landing step");
        } else if (arrived && step > 100) {
            RequireEqual(world.workspace.contacts.size(), std::size_t{1}, "one contact");
            RequireNear(world.workspace.contacts[0].normalImpulse, 9.81 * kDtD, 1e-5, "the weight of the body for one step");
        }
    }
    Require(arrived, "the ball landed");
}

// ================================================================================================
// Stacks and mass ratios
// ================================================================================================

HOLLOW_TEST(StacksOfFiveTenAndTwentyBoxesAreQuietAtTheDefaultIterations) {
    for (const int count : {5, 10, 20}) {
        World world;
        world.AddStatic(kGround, Material(0.5f, 0.5f, 0.0f));
        for (int i = 0; i < count; ++i) {
            world.AddBody(Body(Box(0, 0.5f + static_cast<float>(i), 0, 0.5f, 0.5f, 0.5f), {}, 1.0f, Material(0.5f, 0.5f, 0.0f)));
        }
        world.Step(300);
        float fastest = 0.0f;
        float drift = 0.0f;
        for (int step = 0; step < 300; ++step) {
            world.Step();
            for (int i = 0; i < count; ++i) {
                const SolverBody& b = world.bodies[static_cast<std::size_t>(i)];
                fastest = std::max(fastest, std::abs(b.velocity.y));
                drift = std::max(drift, std::abs(b.box.center.y - (0.5f + static_cast<float>(i))));
                Require(b.grounded, "every box is supported");
            }
        }
        Require(fastest < 1e-3f, "a stack of " + std::to_string(count) + " is quiet: " + std::to_string(fastest) + " m/s");
        Require(drift < 3e-3f, "and does not sink: " + std::to_string(drift));
    }
}

HOLLOW_TEST(ASidewaysPushOnAStackIsHeldByFriction) {
    // Five boxes with friction on a floor with friction: a sideways speed of one box below the static limit is absorbed.
    World world;
    world.AddStatic(kGround, Material(1.0f, 0.8f, 0.0f));
    for (int i = 0; i < 5; ++i) {
        world.AddBody(Body(Box(0, 0.5f + static_cast<float>(i), 0, 0.5f, 0.5f, 0.5f), {}, 1.0f, Material(1.0f, 0.8f, 0.0f)));
    }
    world.Step(120);
    world.bodies[4].velocity.x = 0.05f;
    world.Step(120);
    for (int i = 0; i < 5; ++i) {
        RequireNear(world[static_cast<std::size_t>(i)].box.center.x, 0.0, 0.05, "the stack did not walk away (box " + std::to_string(i) + ")");
    }
}

// ================================================================================================
// Properties in random closed rooms
// ================================================================================================

struct Room {
    World world;
    float half = 5.0f;
};

// A closed room (floor, ceiling, four walls, all 1 thick) with `count` random bodies on a grid, random velocities and
// random materials. Bodies never start overlapping.
Room MakeRoom(std::uint32_t seed, int count, bool gravity, bool kinematic) {
    Lcg random(seed);
    Room room;
    World& world = room.world;
    world.gravity = gravity ? kGravity : kNoGravity;
    const float h = room.half;
    const PhysicsMaterial wallMaterial = Material(random.Range(0.0f, 1.0f), 0.0f, random.Range(0.0f, 1.0f));
    PhysicsMaterial wall = wallMaterial;
    wall.dynamicFriction = wall.staticFriction * random.Range(0.0f, 1.0f);
    world.AddStatic(Box(0, -0.5f, 0, h + 1, 0.5f, h + 1), wall);
    world.AddStatic(Box(0, 2 * h + 0.5f, 0, h + 1, 0.5f, h + 1), wall);
    world.AddStatic(Box(-h - 0.5f, h, 0, 0.5f, h + 1, h + 1), wall);
    world.AddStatic(Box(h + 0.5f, h, 0, 0.5f, h + 1, h + 1), wall);
    world.AddStatic(Box(0, h, -h - 0.5f, h + 1, h + 1, 0.5f), wall);
    world.AddStatic(Box(0, h, h + 0.5f, h + 1, h + 1, 0.5f), wall);
    for (int i = 0; i < count; ++i) {
        const int cell = i;
        const float x = -3.0f + 2.0f * static_cast<float>(cell % 4);
        const float y = 1.0f + 2.0f * static_cast<float>((cell / 4) % 4);
        const float z = -3.0f + 2.0f * static_cast<float>(cell / 16);
        const Aabb box = Box(x + random.Range(-0.2f, 0.2f), y, z + random.Range(-0.2f, 0.2f),
            random.Range(0.2f, 0.7f), random.Range(0.2f, 0.7f), random.Range(0.2f, 0.7f));
        PhysicsMaterial material = Material(random.Range(0.0f, 1.0f), 0.0f, random.Range(0.0f, 1.0f));
        material.dynamicFriction = material.staticFriction * random.Range(0.0f, 1.0f);
        const XMFLOAT3 velocity{random.Range(-8, 8), random.Range(-8, 8), random.Range(-8, 8)};
        if (kinematic && i % 5 == 4) {
            world.AddBody(Kinematic(box, {velocity.x * 0.25f, 0.0f, velocity.z * 0.25f}, material));
        } else {
            const float masses[] = {0.2f, 1.0f, 5.0f};
            world.AddBody(Body(box, velocity, masses[random.Int(0, 2)], material));
        }
    }
    return room;
}

bool InsideTheRoom(const Aabb& box, float half) {
    const float slack = 0.01f;
    return box.center.x - box.halfExtents.x >= -half - slack && box.center.x + box.halfExtents.x <= half + slack
        && box.center.y - box.halfExtents.y >= -slack && box.center.y + box.halfExtents.y <= 2 * half + slack
        && box.center.z - box.halfExtents.z >= -half - slack && box.center.z + box.halfExtents.z <= half + slack;
}

HOLLOW_TEST(RandomClosedRoomsStayClosedFiniteAndOutOfTheWalls) {
    for (std::uint32_t seed = 1; seed <= 40; ++seed) {
        Room room = MakeRoom(seed, 12, seed % 2 == 0, false);
        World& world = room.world;
        for (int step = 0; step < 500; ++step) {
            world.Step();
            for (std::size_t i = 0; i < world.bodies.size(); ++i) {
                const SolverBody& b = world[i];
                const std::string where = " (seed " + std::to_string(seed) + ", step " + std::to_string(step) + ", body " + std::to_string(i) + ")";
                Require(std::isfinite(b.box.center.x + b.box.center.y + b.box.center.z), "finite position" + where);
                Require(std::isfinite(b.velocity.x + b.velocity.y + b.velocity.z), "finite velocity" + where);
                Require(std::abs(b.velocity.x) <= kMaxSolverSpeed && std::abs(b.velocity.y) <= kMaxSolverSpeed
                        && std::abs(b.velocity.z) <= kMaxSolverSpeed, "bounded speed" + where);
                Require(InsideTheRoom(b.box, room.half), "inside the room" + where);
            }
        }
    }
}

HOLLOW_TEST(RandomClosedRoomsWithoutGravityDoNotGainKineticEnergy) {
    // Sequential impulses are not strictly energy-conserving when a light body is jammed between a heavy one and a
    // wall (the iterations cannot take back impulses that were right a step ago), so a single step may add a few
    // percent; what must hold is that nothing accumulates: the energy never ends above where it started and no
    // step adds more than 5 %.
    double worstStep = 0.0;
    for (std::uint32_t seed = 100; seed < 140; ++seed) {
        Room room = MakeRoom(seed, 10, false, false);
        World& world = room.world;
        double energy = KineticEnergy(world);
        const double start = energy;
        double peak = energy;
        for (int step = 0; step < 400; ++step) {
            world.Step();
            const double now = KineticEnergy(world);
            if (energy > 1.0) {
                worstStep = std::max(worstStep, now / energy - 1.0);
            }
            Require(now <= energy * 1.05 + 1e-3, "no step adds more than 5 % (seed " + std::to_string(seed) + ", step "
                + std::to_string(step) + ": " + std::to_string(energy) + " -> " + std::to_string(now) + ")");
            energy = now;
            peak = std::max(peak, now);
        }
        Require(energy <= start, "the energy ends below where it started (seed " + std::to_string(seed) + ")");
        Require(peak <= start * 1.02 + 1e-3, "and never rose far above it (seed " + std::to_string(seed) + ")");
    }
    Require(worstStep < 0.05, "the worst single step added " + std::to_string(worstStep * 100.0) + " %");
}

HOLLOW_TEST(IsolatedBodiesConserveMomentumInEveryCollision) {
    for (std::uint32_t seed = 200; seed < 230; ++seed) {
        Lcg random(seed);
        World world;
        world.gravity = kNoGravity;
        for (int i = 0; i < 8; ++i) {
            const Aabb box = Box(-3.0f + 2.0f * static_cast<float>(i % 4) + random.Range(-0.3f, 0.3f), 2.0f * static_cast<float>(i / 4) + random.Range(-0.3f, 0.3f),
                random.Range(-0.3f, 0.3f), 0.5f, 0.5f, 0.5f);
            PhysicsMaterial material = Material(random.Range(0.0f, 1.0f), 0.0f, random.Range(0.0f, 1.0f));
            material.dynamicFriction = material.staticFriction * random.Range(0.0f, 1.0f);
            const float masses[] = {0.5f, 1.0f, 4.0f};
            world.AddBody(Body(box, {random.Range(-6, 6), random.Range(-6, 6), random.Range(-6, 6)}, masses[random.Int(0, 2)], material));
        }
        const XMFLOAT3 start = Momentum(world);
        world.Step(300);
        const XMFLOAT3 end = Momentum(world);
        const std::string label = " (seed " + std::to_string(seed) + ")";
        RequireNear(end.x, start.x, 5e-3, "momentum x" + label);
        RequireNear(end.y, start.y, 5e-3, "momentum y" + label);
        RequireNear(end.z, start.z, 5e-3, "momentum z" + label);
    }
}

HOLLOW_TEST(RandomRoomsWithKinematicMoversStayFiniteAndNeverPutBodiesThroughStaticBoxes) {
    for (std::uint32_t seed = 300; seed < 325; ++seed) {
        Room room = MakeRoom(seed, 15, true, true);
        World& world = room.world;
        for (int step = 0; step < 400; ++step) {
            world.Step();
            for (std::size_t i = 0; i < world.bodies.size(); ++i) {
                const SolverBody& b = world[i];
                const std::string where = " (seed " + std::to_string(seed) + ", step " + std::to_string(step) + ", body " + std::to_string(i) + ")";
                Require(std::isfinite(b.box.center.x + b.box.center.y + b.box.center.z + b.velocity.x + b.velocity.y + b.velocity.z), "finite" + where);
                for (const Aabb& wall : world.staticBoxes) {
                    Require(!(Penetration(b.box, wall, 0) > 2e-3f && Penetration(b.box, wall, 1) > 2e-3f && Penetration(b.box, wall, 2) > 2e-3f),
                        "no body inside a wall" + where);
                }
            }
        }
    }
}

HOLLOW_TEST(RandomRoomsAreDeterministic) {
    const auto run = [] {
        Room room = MakeRoom(77, 14, true, true);
        std::vector<float> trace;
        for (int step = 0; step < 300; ++step) {
            room.world.Step();
            for (const SolverBody& b : room.world.bodies) {
                trace.insert(trace.end(), {b.box.center.x, b.box.center.y, b.box.center.z, b.velocity.x, b.velocity.y, b.velocity.z});
            }
        }
        return trace;
    };
    const std::vector<float> first = run();
    const std::vector<float> second = run();
    Require(first.size() == second.size() && std::memcmp(first.data(), second.data(), first.size() * sizeof(float)) == 0,
        "two runs agree bit for bit");
}

// ================================================================================================
// Memory
// ================================================================================================

HOLLOW_TEST(ASteadySceneStopsGrowingTheWorkspace) {
    Room room = MakeRoom(5, 16, true, false);
    World& world = room.world;
    world.Step(600); // reach a steady state (everything lying around)
    const auto capacities = [&] {
        const SolverWorkspace& w = world.workspace;
        return std::array<std::size_t, 7>{w.boxes.capacity(), w.pairs.capacity(), w.forcelessVelocities.capacity(),
            w.startContacts.capacity(), w.contacts.capacity(), w.rows.capacity(), w.previousByKey.capacity()};
    };
    const auto before = capacities();
    world.Step(300);
    RequireEqual(capacities() == before, true, "no scratch vector grew in 300 further steps");
}

HOLLOW_TEST(BodiesStaySeparatedWhateverIsAskedOfTheSolverSettings) {
    // The extremes of every setting: nothing explodes, nothing escapes.
    const std::vector<SolverSettings> all{
        {1, 1, 1, 0.0f},
        {kMaxSolverIterations, kMaxSolverIterations, kMaxDepenetrationPassesLimit, kMaxRestitutionThreshold},
        {1, kMaxSolverIterations, 1, 100.0f},
        {kMaxSolverIterations, 1, kMaxDepenetrationPassesLimit, 0.0f},
    };
    for (const SolverSettings& settings : all) {
        Room room = MakeRoom(9, 12, true, true);
        room.world.settings = settings;
        for (int step = 0; step < 300; ++step) {
            room.world.Step();
            for (const SolverBody& b : room.world.bodies) {
                Require(std::isfinite(b.box.center.y + b.velocity.y), "finite");
                Require(InsideTheRoom(b.box, room.half), "inside the room");
            }
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    return hollow::test::RunAll("HollowContactSolverBehaviourTests", argc, argv);
}
