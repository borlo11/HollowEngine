// Collision and physics tests (0.12). CPU only: boxes, the body solver, the fixed-step accumulator
// and the PhysicsWorld on top of a Scene need no window, device or GPU.
//
// Four layers, from the bottom up:
//   * Aabb          - validation, strict overlap, world box of a transformed collider;
//   * BodySolver    - one box against static boxes (gravity, landing, walls, penetration, tunnelling);
//   * FixedStep     - frame times to whole steps, the step limit and its discard policy;
//   * PhysicsWorld  - components keyed by EntityId, ownership of the transform, destruction, flags.
// A fixed step of 1/64 s is used where exact arithmetic helps (a power of two adds up without error).

#include "Engine/Physics/Aabb.h"
#include "Engine/Physics/BodySolver.h"
#include "Engine/Physics/FixedStep.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/World/Scene.h"
#include "Engine/World/Transform.h"

#include "Game/DemoWorld.h"

#include "TestSupport.h"

#include <DirectXMath.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <numbers>
#include <span>
#include <vector>

namespace {

using namespace hollow;
using namespace hollow::test;
using DirectX::XMFLOAT3;
using DirectX::XMFLOAT4X4;
namespace demo = hollow::game::demo;

constexpr double kStep = 1.0 / 64.0;
constexpr float kStepF = 1.0f / 64.0f;
constexpr XMFLOAT3 kGravity{0.0f, -9.81f, 0.0f};
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr float kNaNf = std::numeric_limits<float>::quiet_NaN();
constexpr float kInff = std::numeric_limits<float>::infinity();

Aabb Box(float cx, float cy, float cz, float hx, float hy, float hz) {
    return Aabb{{cx, cy, cz}, {hx, hy, hz}};
}

XMFLOAT4X4 Matrix(const DirectX::XMMATRIX& matrix) {
    XMFLOAT4X4 result;
    DirectX::XMStoreFloat4x4(&result, matrix);
    return result;
}

void RequireBox(const Aabb& actual, const Aabb& expected, double tolerance, std::string_view label,
        std::source_location location = std::source_location::current()) {
    const std::string name(label);
    RequireNear(actual.center.x, expected.center.x, tolerance, name + " centre x", location);
    RequireNear(actual.center.y, expected.center.y, tolerance, name + " centre y", location);
    RequireNear(actual.center.z, expected.center.z, tolerance, name + " centre z", location);
    RequireNear(actual.halfExtents.x, expected.halfExtents.x, tolerance, name + " half x", location);
    RequireNear(actual.halfExtents.y, expected.halfExtents.y, tolerance, name + " half y", location);
    RequireNear(actual.halfExtents.z, expected.halfExtents.z, tolerance, name + " half z", location);
}

// ================================================================================================
// Aabb
// ================================================================================================

HOLLOW_TEST(AabbValidationAcceptsOnlyUsableBoxes) {
    RequireValue(ValidateAabb(Box(0, 0, 0, 0.5f, 0.5f, 0.5f)));
    RequireValue(ValidateAabb(Box(1.0e7f, -1.0e7f, 0, kMinHalfExtent, kMaxHalfExtent, 1)));
    for (int axis = 0; axis < 3; ++axis) {
        const auto withHalf = [axis](float value) {
            Aabb box = Box(0, 0, 0, 1, 1, 1);
            (axis == 0 ? box.halfExtents.x : axis == 1 ? box.halfExtents.y : box.halfExtents.z) = value;
            return box;
        };
        const auto withCenter = [axis](float value) {
            Aabb box = Box(0, 0, 0, 1, 1, 1);
            (axis == 0 ? box.center.x : axis == 1 ? box.center.y : box.center.z) = value;
            return box;
        };
        RequireError(ValidateAabb(withHalf(0.0f)), ErrorCode::OutOfRange, "zero (or negative) thickness");
        RequireError(ValidateAabb(withHalf(-1.0f)), ErrorCode::OutOfRange, "zero (or negative) thickness");
        RequireError(ValidateAabb(withHalf(kMinHalfExtent * 0.5f)), ErrorCode::OutOfRange, "half-extents");
        RequireError(ValidateAabb(withHalf(kMaxHalfExtent * 2.0f)), ErrorCode::OutOfRange, "half-extents");
        RequireError(ValidateAabb(withHalf(kNaNf)), ErrorCode::InvalidArgument, "finite");
        RequireError(ValidateAabb(withHalf(kInff)), ErrorCode::InvalidArgument, "finite");
        RequireError(ValidateAabb(withCenter(kNaNf)), ErrorCode::InvalidArgument, "finite");
        RequireError(ValidateAabb(withCenter(-kInff)), ErrorCode::InvalidArgument, "finite");
        RequireError(ValidateAabb(withCenter(kMaxColliderCoordinate * 2.0f)), ErrorCode::OutOfRange, "centre");
        RequireError(ValidateAabb(withCenter(-kMaxColliderCoordinate * 2.0f)), ErrorCode::OutOfRange, "centre");
        RequireValue(ValidateAabb(withHalf(kMinHalfExtent)));
        RequireValue(ValidateAabb(withHalf(kMaxHalfExtent)));
        RequireValue(ValidateAabb(withCenter(kMaxColliderCoordinate)));
    }
}

HOLLOW_TEST(AabbPenetrationDepthIsTheOverlapOfTheProjections) {
    const Aabb a = Box(0, 0, 0, 1, 2, 3);
    const Aabb b = Box(1.5f, -1.0f, 5.0f, 1, 1, 1);
    RequireNear(Penetration(a, b, 0), 0.5, 1e-6, "x: 1 + 1 - 1.5");
    RequireNear(Penetration(a, b, 1), 2.0, 1e-6, "y: 2 + 1 - 1");
    RequireNear(Penetration(a, b, 2), -1.0, 1e-6, "z: 3 + 1 - 5 (a gap)");
    RequireNear(Penetration(a, b, 0), Penetration(b, a, 0), 0.0, "symmetric");
}

HOLLOW_TEST(AabbOverlapNeedsPositiveVolume) {
    const Aabb a = Box(0, 0, 0, 1, 1, 1);
    Require(Overlaps(a, a), "identical boxes overlap");
    Require(Overlaps(a, Box(0.5f, 0.5f, 0.5f, 1, 1, 1)), "partial overlap on every axis");
    Require(Overlaps(a, Box(0, 0, 0, 0.1f, 0.1f, 0.1f)), "a box inside another");
    Require(Overlaps(Box(0, 0, 0, 0.1f, 0.1f, 0.1f), a), "and the other way round");
    Require(Overlaps(a, Box(1.999f, 0, 0, 1, 1, 1)), "a sliver of penetration counts");

    // Separation on one axis is enough, in either direction.
    for (const float offset : {2.5f, -2.5f}) {
        Require(!Overlaps(a, Box(offset, 0, 0, 1, 1, 1)), "separated on x");
        Require(!Overlaps(a, Box(0, offset, 0, 1, 1, 1)), "separated on y");
        Require(!Overlaps(a, Box(0, 0, offset, 1, 1, 1)), "separated on z");
        Require(!Overlaps(Box(offset, 0, 0, 1, 1, 1), a), "symmetric");
    }
    // Overlapping on two axes but not the third is no overlap.
    Require(!Overlaps(a, Box(0.5f, 0.5f, 3.0f, 1, 1, 1)), "x and y overlap, z does not");
}

HOLLOW_TEST(AabbBoxesThatMerelyTouchDoNotOverlap) {
    const Aabb a = Box(0, 0, 0, 1, 1, 1);
    for (const float sign : {1.0f, -1.0f}) {
        Require(!Overlaps(a, Box(2.0f * sign, 0, 0, 1, 1, 1)), "touching faces (x)");
        Require(!Overlaps(a, Box(0, 2.0f * sign, 0, 1, 1, 1)), "touching faces (y)");
        Require(!Overlaps(a, Box(0, 0, 2.0f * sign, 1, 1, 1)), "touching faces (z)");
        Require(!Overlaps(a, Box(2.0f * sign, 2.0f * sign, 0, 1, 1, 1)), "touching along an edge");
        Require(!Overlaps(a, Box(2.0f * sign, 2.0f * sign, 2.0f * sign, 1, 1, 1)), "touching at a corner");
        Require(!Overlaps(a, Box(2.0f * sign, 0.5f, -0.5f, 1, 1, 1)), "touching faces, offset sideways");
    }
    Require(!Overlaps(a, Box(2.001f, 0, 0, 1, 1, 1)), "a tiny gap is a gap");
    RequireEqual(Penetration(a, Box(2, 0, 0, 1, 1, 1), 0), 0.0f, "touching means exactly zero penetration");
}

HOLLOW_TEST(WorldAabbCarriesTheBoxThroughTheMatrix) {
    const Aabb local = Box(1.0f, 2.0f, 3.0f, 0.5f, 1.0f, 1.5f);
    RequireBox(WorldAabb(local, Matrix(DirectX::XMMatrixIdentity())), local, 1e-6, "identity");
    RequireBox(WorldAabb(local, Matrix(DirectX::XMMatrixTranslation(10, 20, 30))),
        Box(11, 22, 33, 0.5f, 1.0f, 1.5f), 1e-6, "translation moves the centre only");
    // Scale acts on the centre offset as well as on the extents: (1,2,3)*(2,3,4) = (2,6,12).
    RequireBox(WorldAabb(local, Matrix(DirectX::XMMatrixScaling(2, 3, 4))),
        Box(2, 6, 12, 1.0f, 3.0f, 6.0f), 1e-6, "scale");
    RequireBox(WorldAabb(local, Matrix(DirectX::XMMatrixScaling(2, 3, 4) * DirectX::XMMatrixTranslation(1, 1, 1))),
        Box(3, 7, 13, 1.0f, 3.0f, 6.0f), 1e-6, "scale then translation");
    // A quarter turn about +Y sends +X to -Z (left-handed, as the rest of the engine): the extents
    // along x and z swap, and the centre offset (1,2,3) goes to (3,2,-1).
    RequireBox(WorldAabb(local, Matrix(DirectX::XMMatrixRotationY(std::numbers::pi_v<float> * 0.5f))),
        Box(3, 2, -1, 1.5f, 1.0f, 0.5f), 1e-5, "quarter turn about y");
    RequireBox(WorldAabb(local, Matrix(DirectX::XMMatrixRotationZ(std::numbers::pi_v<float> * 0.5f))),
        Box(-2, 1, 3, 1.0f, 0.5f, 1.5f), 1e-5, "quarter turn about z");
}

HOLLOW_TEST(RotatingABoxMakesItsWorldBoxLarger) {
    const Aabb square = Box(0, 0, 0, 1, 1, 1);
    const float eighth = std::numbers::pi_v<float> * 0.25f;
    const Aabb turned = WorldAabb(square, Matrix(DirectX::XMMatrixRotationY(eighth)));
    // A unit-half-extent square turned 45 degrees reaches sqrt(2) along both axes.
    RequireNear(turned.halfExtents.x, std::sqrt(2.0), 1e-5, "x grows by 41 %");
    RequireNear(turned.halfExtents.z, std::sqrt(2.0), 1e-5, "z grows by 41 %");
    RequireNear(turned.halfExtents.y, 1.0, 1e-6, "y is unaffected");
    Require(Overlaps(turned, Box(2.2f, 0, 0, 1, 1, 1)),
        "the enlarged box collides where the turned geometry would not (there is no oriented box)");
}

HOLLOW_TEST(WorldAabbContainsEveryTransformedCornerAndIsTight) {
    std::uint32_t seed = 99;
    const auto next = [&seed](float low, float high) {
        seed = seed * 1664525u + 1013904223u;
        return low + (high - low) * static_cast<float>((seed >> 8) & 0xFFFF) / 65535.0f;
    };
    for (int round = 0; round < 300; ++round) {
        const Aabb local = Box(next(-2, 2), next(-2, 2), next(-2, 2), next(0.1f, 2), next(0.1f, 2), next(0.1f, 2));
        const DirectX::XMMATRIX world = DirectX::XMMatrixScaling(next(0.2f, 3), next(0.2f, 3), next(0.2f, 3))
            * DirectX::XMMatrixRotationRollPitchYaw(next(-3, 3), next(-3, 3), next(-3, 3))
            * DirectX::XMMatrixTranslation(next(-50, 50), next(-50, 50), next(-50, 50));
        const Aabb box = WorldAabb(local, Matrix(world));
        std::array<float, 3> lowest{1e30f, 1e30f, 1e30f};
        std::array<float, 3> highest{-1e30f, -1e30f, -1e30f};
        for (int corner = 0; corner < 8; ++corner) {
            const XMFLOAT3 point{local.center.x + ((corner & 1) ? 1 : -1) * local.halfExtents.x,
                local.center.y + ((corner & 2) ? 1 : -1) * local.halfExtents.y,
                local.center.z + ((corner & 4) ? 1 : -1) * local.halfExtents.z};
            XMFLOAT3 moved;
            DirectX::XMStoreFloat3(&moved, DirectX::XMVector3TransformCoord(DirectX::XMLoadFloat3(&point), world));
            const std::array<float, 3> values{moved.x, moved.y, moved.z};
            const std::array<float, 3> centre{box.center.x, box.center.y, box.center.z};
            const std::array<float, 3> half{box.halfExtents.x, box.halfExtents.y, box.halfExtents.z};
            for (std::size_t axis = 0; axis < 3; ++axis) {
                Require(std::abs(values[axis] - centre[axis]) <= half[axis] + 1e-3f, "every corner lies inside the box");
                lowest[axis] = std::min(lowest[axis], values[axis]);
                highest[axis] = std::max(highest[axis], values[axis]);
            }
        }
        RequireNear((lowest[0] + highest[0]) * 0.5, box.center.x, 2e-3, "tight centre x");
        RequireNear((highest[0] - lowest[0]) * 0.5, box.halfExtents.x, 2e-3, "tight half x");
        RequireNear((highest[1] - lowest[1]) * 0.5, box.halfExtents.y, 2e-3, "tight half y");
        RequireNear((highest[2] - lowest[2]) * 0.5, box.halfExtents.z, 2e-3, "tight half z");
    }
}

// ================================================================================================
// BodySolver
// ================================================================================================

BodyMotion Motion(const Aabb& box, XMFLOAT3 velocity = {}) {
    BodyMotion motion;
    motion.box = box;
    motion.velocity = velocity;
    return motion;
}

void Steps(BodyMotion& body, std::span<const Aabb> obstacles, int count, XMFLOAT3 acceleration = kGravity) {
    for (int i = 0; i < count; ++i) {
        StepBody(body, obstacles, acceleration, kStepF);
    }
}

// Resting contact leaves the boxes within a float rounding of touching, which the strict Overlaps may
// report as a sliver of overlap. What the solver promises is "no penetration beyond kContactSkin".
bool Penetrates(const Aabb& a, const Aabb& b) {
    return Penetration(a, b, 0) > kContactSkin && Penetration(a, b, 1) > kContactSkin
        && Penetration(a, b, 2) > kContactSkin;
}

// The floor used by most solver cases: top face at y = 0.
const Aabb kFloor = Box(0, -0.5f, 0, 50, 0.5f, 50);

HOLLOW_TEST(FreeFallFollowsSemiImplicitEuler) {
    BodyMotion body = Motion(Box(0, 100, 0, 0.5f, 0.5f, 0.5f), {2.0f, 0.0f, 0.0f});
    for (int n = 1; n <= 100; ++n) {
        StepBody(body, {}, kGravity, kStepF);
        // v_n = v_0 + n*g*dt ; y_n = y_0 + g*dt^2 * n(n+1)/2 (velocity is updated before the position).
        RequireNear(body.velocity.y, n * -9.81 * kStep, 1e-3, "velocity");
        RequireNear(body.box.center.y, 100.0 - 9.81 * kStep * kStep * n * (n + 1) / 2.0, 1e-3, "height");
        RequireNear(body.box.center.x, 2.0 * kStep * n, 1e-4, "horizontal motion is unaffected by gravity");
        Require(!body.grounded, "a falling body is not grounded");
    }
}

HOLLOW_TEST(BodyLandsAndRestsOnTheFloorWithoutJitter) {
    const std::array<Aabb, 1> world{kFloor};
    BodyMotion body = Motion(Box(0, 5, 0, 0.3f, 0.3f, 0.3f));
    int landedAt = -1;
    for (int step = 0; step < 200; ++step) {
        StepBody(body, world, kGravity, kStepF);
        if (landedAt < 0 && body.grounded) {
            landedAt = step;
        }
    }
    Require(landedAt > 40 && landedAt < 80, "a 4.7 m fall takes about one second (64 steps), landed at " + std::to_string(landedAt));
    RequireNear(body.box.center.y, 0.3, kContactSkin, "resting on the surface within the contact tolerance");
    RequireEqual(body.velocity.y, 0.0f, "the blocked axis has no velocity");
    Require(body.grounded, "and the body is grounded");
    Require(!body.unresolved, "no penetration is left");

    // Resting for a long time: no drift, no oscillation, grounded every single step.
    const float restingHeight = body.box.center.y;
    for (int step = 0; step < 1000; ++step) {
        StepBody(body, world, kGravity, kStepF);
        Require(body.grounded, "grounded at every resting step");
        RequireNear(body.box.center.y, restingHeight, 1e-6, "no drift while resting");
        RequireEqual(body.velocity.y, 0.0f, "no residual velocity");
    }
}

HOLLOW_TEST(BodyStopsOnTopOfAnObstacleNotOnTheFloor) {
    const std::array<Aabb, 2> world{kFloor, Box(0, 0.75f, 0, 0.75f, 0.75f, 0.75f)}; // a crate, top at 1.5
    BodyMotion body = Motion(Box(0.2f, 6, 0.1f, 0.3f, 0.3f, 0.3f));
    Steps(body, world, 300);
    RequireNear(body.box.center.y, 1.8, kContactSkin, "on the crate: 1.5 + 0.3");
    Require(body.grounded, "grounded on the crate");
}

HOLLOW_TEST(WallStopsOnlyTheBlockedAxis) {
    // A wall across x at 3..3.4; the body slides along the floor toward it with some z velocity too.
    const std::array<Aabb, 2> world{kFloor, Box(3.2f, 1, 0, 0.2f, 1, 10)};
    BodyMotion body = Motion(Box(0, 0.3f, 0, 0.3f, 0.3f, 0.3f), {5.0f, 0.0f, 2.0f});
    Steps(body, world, 128);
    RequireNear(body.box.center.x, 3.0 - 0.3, kContactSkin, "stopped against the wall face");
    RequireEqual(body.velocity.x, 0.0f, "the blocked axis loses its velocity");
    RequireNear(body.velocity.z, 2.0, 1e-6, "the free axis keeps it");
    Require(body.box.center.z > 2.0f, "and the body kept sliding along the wall");
    Require(body.grounded, "it stays on the floor while sliding");
    Require(!Penetrates(body.box, world[1]), "never inside the wall");
}

HOLLOW_TEST(BodyWalksOffAnEdgeAndFalls) {
    const std::array<Aabb, 2> world{kFloor, Box(0, 0.5f, 0, 1, 0.5f, 1)}; // a 1 m high slab spanning -1..1
    BodyMotion body = Motion(Box(0, 1.3f, 0, 0.3f, 0.3f, 0.3f), {1.0f, 0.0f, 0.0f});
    Steps(body, world, 30);
    Require(body.grounded && std::abs(body.box.center.y - 1.3f) < 1e-3f, "standing on the slab");
    Steps(body, world, 128);
    RequireNear(body.box.center.y, 0.3, kContactSkin, "walked off the edge and landed on the floor");
    Require(body.box.center.x > 1.0f, "past the slab");
}

HOLLOW_TEST(FastBodyCannotTunnelThroughAThinWall) {
    const std::array<Aabb, 2> world{kFloor, Box(5.0f, 1, 0, 0.05f, 1, 5)}; // a 10 cm wall
    // 600 m/s is 9.4 m per step: far more than the wall is thick.
    BodyMotion body = Motion(Box(0, 1, 0, 0.1f, 0.1f, 0.1f), {600.0f, 0.0f, 0.0f});
    Steps(body, world, 20, {0.0f, 0.0f, 0.0f});
    RequireNear(body.box.center.x, 5.0 - 0.05 - 0.1, kContactSkin, "stopped at the wall");
    RequireEqual(body.velocity.x, 0.0f, "velocity removed");

    // The same at the highest speed the physics system accepts, straight down onto the floor.
    BodyMotion diver = Motion(Box(0, 500, 0, 0.1f, 0.1f, 0.1f), {0.0f, -kMaxBodySpeed, 0.0f});
    Steps(diver, world, 10); // with gravity: pressed against the floor on every step after the impact
    RequireNear(diver.box.center.y, 0.1, kContactSkin, "never below the floor");
    Require(diver.grounded, "and grounded");
}

HOLLOW_TEST(InsideCornerStopsTheBodyOnBothAxes) {
    const std::array<Aabb, 3> world{kFloor, Box(5.2f, 1, 0, 0.2f, 1, 20), Box(0, 1, 5.2f, 20, 1, 0.2f)};
    BodyMotion body = Motion(Box(0, 0.5f, 0, 0.5f, 0.5f, 0.5f), {4.0f, 0.0f, 4.0f});
    Steps(body, world, 200);
    RequireNear(body.box.center.x, 5.0 - 0.5, kContactSkin, "against the x wall");
    RequireNear(body.box.center.z, 5.0 - 0.5, kContactSkin, "against the z wall");
    RequireEqual(body.velocity.x, 0.0f, "x velocity gone");
    RequireEqual(body.velocity.z, 0.0f, "z velocity gone");
    Require(!Penetrates(body.box, world[1]) && !Penetrates(body.box, world[2]), "inside neither wall");
}

HOLLOW_TEST(SeveralObstaclesInTheWayTheNearestOneWinsInAnyOrder) {
    const Aabb closeWall = Box(4.0f, 1, 0, 0.5f, 1, 5);
    const Aabb distantWall = Box(8.0f, 1, 0, 0.5f, 1, 5);
    const Aabb tallWall = Box(4.0f, 1, 0, 0.5f, 3, 5); // overlaps the close one entirely
    for (const auto& world : {std::array<Aabb, 3>{closeWall, distantWall, tallWall},
             std::array<Aabb, 3>{distantWall, tallWall, closeWall}, std::array<Aabb, 3>{tallWall, closeWall, distantWall}}) {
        BodyMotion body = Motion(Box(0, 1, 0, 0.5f, 0.5f, 0.5f), {20.0f, 0.0f, 0.0f});
        Steps(body, world, 30, {0.0f, 0.0f, 0.0f});
        RequireNear(body.box.center.x, 3.0, kContactSkin, "the nearest face, whatever the list order");
    }
}

HOLLOW_TEST(FlushContactIsNotAPenetrationAndDoesNotBlockSliding) {
    const Aabb wall = Box(2.0f, 1, 0, 0.5f, 1, 10); // x from 1.5 to 2.5
    const std::array<Aabb, 1> world{wall};
    // Flush against the wall's left face, sliding along z: the wall must not stop that.
    BodyMotion slider = Motion(Box(1.0f, 1, 0, 0.5f, 0.5f, 0.5f), {0.0f, 0.0f, 3.0f});
    Steps(slider, world, 64, {0.0f, 0.0f, 0.0f});
    RequireNear(slider.box.center.x, 1.0, 1e-6, "not pushed anywhere");
    RequireNear(slider.box.center.z, 3.0, 1e-3, "slid freely along the face");
    Require(!slider.unresolved, "flush contact is not an unresolved penetration");

    // Flush and pushing into the wall: stays put, velocity removed, no jitter.
    BodyMotion pusher = Motion(Box(1.0f, 1, 0, 0.5f, 0.5f, 0.5f), {2.0f, 0.0f, 0.0f});
    Steps(pusher, world, 10, {0.0f, 0.0f, 0.0f});
    RequireNear(pusher.box.center.x, 1.0, kContactSkin, "held against the wall");
    RequireEqual(pusher.velocity.x, 0.0f, "no velocity into the wall");

    // Skimming over the top of a box (touching, not overlapping on y) is not blocked either.
    const std::array<Aabb, 1> slab{Box(5, 0.5f, 0, 1, 0.5f, 1)};
    BodyMotion skimmer = Motion(Box(0, 1.5f, 0, 0.5f, 0.5f, 0.5f), {4.0f, 0.0f, 0.0f});
    Steps(skimmer, slab, 100, {0.0f, 0.0f, 0.0f});
    Require(skimmer.box.center.x > 6.0f, "passed over the slab");
}

HOLLOW_TEST(PenetrationIsResolvedAlongTheShallowestAxis) {
    // Half sunk into the floor: out through the top.
    {
        const std::array<Aabb, 1> world{kFloor};
        BodyMotion body = Motion(Box(0, 0.0f, 0, 0.5f, 0.5f, 0.5f));
        Require(Depenetrate(body, world), "resolved");
        RequireNear(body.box.center.y, 0.5, 1e-6, "lifted until it touches the surface");
        RequireNear(body.box.center.x, 0.0, 0.0, "x untouched");
        Require(!Penetrates(body.box, world[0]), "no penetration afterwards");
    }
    // Slightly inside a wall's side: out sideways, toward the side the centre is on.
    {
        const std::array<Aabb, 1> world{Box(3, 2, 0, 0.5f, 2, 10)}; // x 2.5 .. 3.5, a tall wall
        BodyMotion fromLeft = Motion(Box(2.3f, 1, 0, 0.5f, 0.5f, 0.5f));
        Require(Depenetrate(fromLeft, world), "resolved");
        RequireNear(fromLeft.box.center.x, 2.0, 1e-6, "pushed out to the left face");
        BodyMotion fromRight = Motion(Box(3.7f, 1, 0, 0.5f, 0.5f, 0.5f));
        Require(Depenetrate(fromRight, world), "resolved");
        RequireNear(fromRight.box.center.x, 4.0, 1e-6, "pushed out to the right face");
    }
    // z axis.
    {
        const std::array<Aabb, 1> world{Box(0, 2, 5, 10, 2, 0.5f)};
        BodyMotion body = Motion(Box(0, 1, 4.6f, 0.5f, 0.5f, 0.5f));
        Require(Depenetrate(body, world), "resolved");
        RequireNear(body.box.center.z, 4.0, 1e-6, "pushed out along z");
    }
    // A tie between y and x is resolved upward (order y, x, z); equal centres push toward +.
    {
        const std::array<Aabb, 1> world{Box(0, 0, 0, 1, 1, 10)};
        BodyMotion tie = Motion(Box(0.5f, 0.5f, 0, 0.5f, 0.5f, 0.5f)); // y and x penetrate by 1.0 - 0.0 = same
        // overlap on x: 1 + 0.5 - 0.5 = 1.0 ; on y: 1 + 0.5 - 0.5 = 1.0 ; on z: 10.5.
        Require(Depenetrate(tie, world), "resolved");
        RequireNear(tie.box.center.y, 1.5, 1e-6, "the tie goes to y (up)");
        RequireNear(tie.box.center.x, 0.5, 1e-6, "and x stays");
        BodyMotion same = Motion(Box(0, 0, 0, 0.25f, 0.25f, 0.25f)); // dead centre: x 1.25, y 1.25, z 10.25
        Require(Depenetrate(same, world), "resolved");
        RequireNear(same.box.center.y, 1.25, 1e-6, "equal centres: out through +y (shallowest, first in the order)");
    }
}

HOLLOW_TEST(DepenetrationRemovesOnlyTheVelocityIntoTheObstacle) {
    const std::array<Aabb, 1> world{kFloor};
    BodyMotion falling = Motion(Box(0, 0.2f, 0, 0.5f, 0.5f, 0.5f), {1.0f, -3.0f, 0.5f});
    Require(Depenetrate(falling, world), "resolved");
    RequireEqual(falling.velocity.y, 0.0f, "the downward velocity into the floor is removed");
    RequireEqual(falling.velocity.x, 1.0f, "sideways velocity stays");
    BodyMotion rising = Motion(Box(0, 0.2f, 0, 0.5f, 0.5f, 0.5f), {0.0f, 4.0f, 0.0f});
    Require(Depenetrate(rising, world), "resolved");
    RequireEqual(rising.velocity.y, 4.0f, "a body already moving out keeps its velocity");
}

HOLLOW_TEST(PenetrationOfSeveralObstaclesIsResolvedInPassesAndWedgingIsReported) {
    // Two stacked slabs overlapping the body: one pass lifts it out of the first and into the next,
    // the second pass finishes the job.
    {
        const std::array<Aabb, 2> world{Box(0, 0, 0, 5, 0.5f, 5), Box(0, 0.8f, 0, 5, 0.5f, 5)};
        BodyMotion body = Motion(Box(0, 0.3f, 0, 0.5f, 0.5f, 0.5f));
        Require(Depenetrate(body, world), "resolved after a few passes");
        Require(!Penetrates(body.box, world[0]) && !Penetrates(body.box, world[1]), "clear of both");
    }
    // Wedged between two walls that are closer together than the body is wide: unresolvable.
    {
        const std::array<Aabb, 2> world{Box(-0.9f, 2, 0, 0.5f, 2, 5), Box(0.9f, 2, 0, 0.5f, 2, 5)};
        BodyMotion body = Motion(Box(0, 1, 0, 0.6f, 0.5f, 0.5f)); // 1.2 wide in a 0.8 gap
        Require(!Depenetrate(body, world), "reported as unresolved");
        BodyMotion stepped = Motion(Box(0, 1, 0, 0.6f, 0.5f, 0.5f));
        StepBody(stepped, world, {0.0f, 0.0f, 0.0f}, kStepF);
        Require(stepped.unresolved, "StepBody flags it too");
    }
}

HOLLOW_TEST(GroundedMeansBlockedWhileMovingDown) {
    const std::array<Aabb, 1> world{kFloor};
    // Moving up from the floor: not grounded, even though it started on it.
    BodyMotion jumper = Motion(Box(0, 0.3f, 0, 0.3f, 0.3f, 0.3f), {0.0f, 6.0f, 0.0f});
    StepBody(jumper, world, kGravity, kStepF);
    Require(!jumper.grounded, "rising");
    int groundedAgain = -1;
    for (int step = 0; step < 200; ++step) {
        StepBody(jumper, world, kGravity, kStepF);
        if (jumper.grounded) {
            groundedAgain = step;
            break;
        }
    }
    Require(groundedAgain > 30, "landed after the arc (6 m/s up: about 1.2 s)");
    RequireNear(jumper.box.center.y, 0.3, kContactSkin, "back on the floor");
    // Without gravity nothing presses the body down, so it is not reported as grounded.
    BodyMotion floating = Motion(Box(0, 0.3f, 0, 0.3f, 0.3f, 0.3f));
    Steps(floating, world, 10, {0.0f, 0.0f, 0.0f});
    Require(!floating.grounded, "zero gravity: resting but not pressed down");
    // Hitting the underside of a ceiling blocks the body but is not 'grounded'.
    const std::array<Aabb, 1> ceiling{Box(0, 3, 0, 5, 0.5f, 5)};
    BodyMotion header = Motion(Box(0, 2.0f, 0, 0.3f, 0.3f, 0.3f), {0.0f, 10.0f, 0.0f});
    bool blocked = false;
    for (int i = 0; i < 20; ++i) {
        StepBody(header, ceiling, {0.0f, 0.0f, 0.0f}, kStepF);
        Require(!header.grounded, "a ceiling hit is never ground, at any step");
        blocked = blocked || header.velocity.y == 0.0f;
    }
    Require(blocked, "the ceiling did stop the body");
    RequireNear(header.box.center.y, 2.5 - 0.3, kContactSkin, "stopped by the ceiling");
}

HOLLOW_TEST(SolverIsDeterministic) {
    const std::array<Aabb, 3> world{kFloor, Box(2, 0.75f, 1, 0.75f, 0.75f, 0.75f), Box(-3, 1, 2, 0.2f, 1, 3)};
    const auto run = [&world] {
        BodyMotion body = Motion(Box(-1.0f, 4, 0.5f, 0.3f, 0.3f, 0.3f), {1.7f, 2.0f, 0.9f});
        std::vector<float> trace;
        for (int step = 0; step < 400; ++step) {
            StepBody(body, world, kGravity, kStepF);
            trace.insert(trace.end(), {body.box.center.x, body.box.center.y, body.box.center.z,
                body.velocity.x, body.velocity.y, body.velocity.z, body.grounded ? 1.0f : 0.0f});
        }
        return trace;
    };
    const std::vector<float> first = run();
    const std::vector<float> second = run();
    Require(first.size() == second.size()
        && std::memcmp(first.data(), second.data(), first.size() * sizeof(float)) == 0,
        "two runs of the same scenario agree bit for bit");
}

HOLLOW_TEST(MovementIsAppliedOneAxisAtATimeInTheOrderXZY) {
    // A box whose near corner is at (0.5, 0.5) and a body flush against that corner, pushing
    // diagonally into it. x is moved first: the body is not yet over the box in z (flush), so x is free;
    // then z is blocked by the box's face. Moving z first would give the mirror image.
    const std::array<Aabb, 1> world{Box(2.75f, 1, 2.75f, 2.25f, 1, 2.25f)}; // x and z from 0.5 to 5
    BodyMotion body = Motion(Box(0, 1, 0, 0.5f, 0.5f, 0.5f), {4.0f, 0.0f, 4.0f});
    StepBody(body, world, {0.0f, 0.0f, 0.0f}, kStepF);
    RequireNear(body.box.center.x, 4.0 * kStep, 1e-6, "x moved first and freely");
    RequireNear(body.box.center.z, 0.0, 1e-6, "z was then stopped by the face x had just slid along");
    RequireEqual(body.velocity.z, 0.0f, "so z lost its velocity");
    RequireNear(body.velocity.x, 4.0, 0.0, "and x kept it");

    // y comes last: a body at the very edge of a platform, moving out fast, leaves the platform's
    // footprint in x first and therefore is NOT held up by it in the same step.
    const std::array<Aabb, 1> slab{Box(0, 0.5f, 0, 1, 0.5f, 1)}; // top at y = 1, x from -1 to 1
    BodyMotion walker = Motion(Box(1.25f, 1.3f, 0, 0.3f, 0.3f, 0.3f), {10.0f, 0.0f, 0.0f});
    StepBody(walker, slab, kGravity, kStepF);
    Require(walker.box.center.x > 1.4f, "moved off the slab");
    Require(!walker.grounded, "and, having left it before the vertical move, is no longer supported in that step");
    BodyMotion stayer = Motion(Box(0.5f, 1.3f, 0, 0.3f, 0.3f, 0.3f), {1.0f, 0.0f, 0.0f});
    StepBody(stayer, slab, kGravity, kStepF);
    Require(stayer.grounded, "while a body still over the slab is");
}

HOLLOW_TEST(PenetrationNeedsASecondPassWhenTheListOrderIsUnlucky) {
    // The wall pushes the body to the right, into the step, which the first pass had no reason to touch;
    // the second pass lifts the body out of the step. Listing the step first makes it need both passes.
    const Aabb wall = Box(-1.0f, 0, 0, 1.0f, 5, 10);           // x from -2 to 0
    const Aabb step = Box(1.95f, -0.475f, 0, 1.05f, 0.525f, 10); // x from 0.9 to 3, top at 0.05
    const std::array<Aabb, 2> world{step, wall};
    BodyMotion body = Motion(Box(0.1f, 0.5f, 0, 0.5f, 0.5f, 0.5f));
    Require(Depenetrate(body, world), "resolved in two passes");
    RequireNear(body.box.center.x, 0.5, 1e-5, "pushed out of the wall");
    RequireNear(body.box.center.y, 0.55, 1e-5, "and lifted off the step");
    Require(!Penetrates(body.box, wall) && !Penetrates(body.box, step), "clear of both");
}

HOLLOW_TEST(ObstaclesSeparatedOnOneAxisAreNeverTouched) {
    // Overlapping on x and y but far away in z: nothing happens, for every axis choice.
    const std::array<Aabb, 1> farInZ{Box(0, 0, 50, 5, 5, 1)};
    BodyMotion body = Motion(Box(0, 0, 0, 0.5f, 0.5f, 0.5f));
    Require(Depenetrate(body, farInZ), "not penetrating");
    RequireNear(body.box.center.z, 0.0, 0.0, "not pushed");
    const std::array<Aabb, 1> farInX{Box(50, 0, 0, 1, 5, 5)};
    Require(Depenetrate(body, farInX), "not penetrating");
    const std::array<Aabb, 1> farInY{Box(0, 50, 0, 5, 1, 5)};
    Require(Depenetrate(body, farInY), "not penetrating");
    RequireNear(body.box.center.x, 0.0, 0.0, "x untouched");
    RequireNear(body.box.center.y, 0.0, 0.0, "y untouched");
}

HOLLOW_TEST(GravityActsOnEveryAxisOfTheSolver) {
    BodyMotion body = Motion(Box(0, 0, 0, 0.5f, 0.5f, 0.5f));
    for (int i = 0; i < 64; ++i) {
        StepBody(body, {}, {1.5f, -2.0f, 3.0f}, kStepF);
    }
    RequireNear(body.velocity.x, 1.5, 1e-4, "x acceleration");
    RequireNear(body.velocity.y, -2.0, 1e-4, "y acceleration");
    RequireNear(body.velocity.z, 3.0, 1e-4, "z acceleration");
}

HOLLOW_TEST(GroundedIsRecomputedEveryStep) {
    const std::array<Aabb, 1> world{kFloor};
    BodyMotion body = Motion(Box(0, 0.3f, 0, 0.3f, 0.3f, 0.3f));
    StepBody(body, world, kGravity, kStepF);
    Require(body.grounded, "resting on the floor");
    body.velocity.y = 6.0f; // a jump
    StepBody(body, world, kGravity, kStepF);
    Require(!body.grounded, "the step after the jump starts is not grounded, although the previous one was");
    // And a body that is carried off a ledge stops being grounded in the same step.
    BodyMotion walker = Motion(Box(0.0f, 1.3f, 0, 0.3f, 0.3f, 0.3f));
    const std::array<Aabb, 1> slab{Box(0, 0.5f, 0, 1, 0.5f, 1)};
    StepBody(walker, slab, kGravity, kStepF);
    Require(walker.grounded, "standing on the slab");
    walker.box.center.x = 5.0f; // lifted off to one side by something else
    StepBody(walker, slab, kGravity, kStepF);
    Require(!walker.grounded, "no longer grounded once nothing is below it");
}

HOLLOW_TEST(SlightPenetrationWithinTheSkinIsLeftAloneAndArrivingFlushIsNotABlock) {
    const std::array<Aabb, 1> world{kFloor};
    // Sunk into the floor by half the contact tolerance and pressed down: it must not be moved at all
    // (neither pushed up nor dragged further in).
    const float sunk = 0.3f - 0.5f * kContactSkin;
    BodyMotion body = Motion(Box(0, sunk, 0, 0.3f, 0.3f, 0.3f), {0.0f, -1.0f, 0.0f});
    StepBody(body, world, {0.0f, 0.0f, 0.0f}, kStepF);
    RequireNear(body.box.center.y, sunk, 1e-7, "a penetration within the skin is tolerated, the body stays put");
    RequireEqual(body.velocity.y, 0.0f, "and it is blocked, so the velocity into the floor is removed");
    Require(body.grounded, "and it counts as standing on the floor");

    // A move that ends exactly flush with the surface (a gap equal to the whole displacement, all values
    // exact in binary) arrives without being blocked: the body keeps its velocity and is not yet grounded.
    BodyMotion arriving = Motion(Box(0, 0.5f + kStepF, 0, 0.5f, 0.5f, 0.5f), {0.0f, -1.0f, 0.0f});
    StepBody(arriving, world, {0.0f, 0.0f, 0.0f}, kStepF);
    RequireNear(arriving.box.center.y, 0.5, 1e-7, "it arrives exactly on the surface");
    RequireEqual(arriving.velocity.y, -1.0f, "without having been blocked");
    Require(!arriving.grounded, "so it is not grounded until the next step presses it down");
    StepBody(arriving, world, {0.0f, 0.0f, 0.0f}, kStepF);
    Require(arriving.grounded, "which then blocks it");
    RequireEqual(arriving.velocity.y, 0.0f, "and removes the velocity");
}

// ================================================================================================
// FixedStepAccumulator
// ================================================================================================

HOLLOW_TEST(AccumulatorGrantsWholeStepsAndCarriesTheRest) {
    FixedStepAccumulator stepper(kStep, 10);
    auto plan = RequireValue(stepper.Accumulate(kStep * 3.5));
    RequireEqual(plan.steps, 3, "three whole steps");
    RequireNear(plan.discardedSeconds, 0.0, 0.0, "nothing discarded");
    RequireNear(stepper.RemainderSeconds(), kStep * 0.5, 1e-12, "half a step carried");
    RequireNear(stepper.Alpha(), 0.5, 1e-9, "alpha is the fraction of the next step");

    plan = RequireValue(stepper.Accumulate(kStep * 0.5));
    RequireEqual(plan.steps, 1, "the carried half plus a new half makes a step");
    RequireNear(stepper.RemainderSeconds(), 0.0, 1e-12, "nothing left");

    plan = RequireValue(stepper.Accumulate(0.0));
    RequireEqual(plan.steps, 0, "no time, no step");
    plan = RequireValue(stepper.Accumulate(kStep * 0.25));
    RequireEqual(plan.steps, 0, "a short frame grants nothing...");
    for (int i = 0; i < 3; ++i) {
        plan = RequireValue(stepper.Accumulate(kStep * 0.25));
    }
    RequireEqual(plan.steps, 1, "...but the fractions add up to a step");
}

HOLLOW_TEST(AccumulatorRejectsInvalidInputsWithoutChangingState) {
    FixedStepAccumulator stepper(kStep, 5);
    static_cast<void>(RequireValue(stepper.Accumulate(kStep * 0.5)));
    for (const double bad : {kNaN, std::numeric_limits<double>::infinity(), -0.001}) {
        RequireError(stepper.Accumulate(bad), ErrorCode::InvalidArgument, "finite and not negative");
    }
    RequireError(stepper.Accumulate(FixedStepAccumulator::kMaxElapsedSeconds * 2.0), ErrorCode::OutOfRange, "implausibly");
    RequireNear(stepper.RemainderSeconds(), kStep * 0.5, 0.0, "the carried time survived the rejected calls");
    RequireThrows<std::invalid_argument>([] { FixedStepAccumulator bad(0.0, 5); }, "zero step");
    RequireThrows<std::invalid_argument>([] { FixedStepAccumulator bad(-1.0, 5); }, "negative step");
    RequireThrows<std::invalid_argument>([] { FixedStepAccumulator bad(kNaN, 5); }, "NaN step");
    RequireThrows<std::invalid_argument>([] { FixedStepAccumulator bad(0.5, 5); }, "step over 100 ms");
    RequireThrows<std::invalid_argument>([] { FixedStepAccumulator bad(1.0e-4, 5); }, "step under 1 ms");
    RequireThrows<std::invalid_argument>([] { FixedStepAccumulator bad(kStep, 0); }, "no steps allowed");
    RequireThrows<std::invalid_argument>([] { FixedStepAccumulator bad(kStep, 101); }, "too many steps");
    const FixedStepAccumulator edge(FixedStepAccumulator::kMinStepSeconds, FixedStepAccumulator::kMaxStepsLimit);
    RequireEqual(edge.MaxStepsPerFrame(), FixedStepAccumulator::kMaxStepsLimit, "the limits themselves are accepted");
    FixedStepAccumulator edge2(FixedStepAccumulator::kMaxStepSeconds, 1);
    RequireNear(edge2.StepSeconds(), 0.1, 0.0, "the accessors report the configuration");
    RequireEqual(edge2.MaxStepsPerFrame(), 1, "step limit");
}

HOLLOW_TEST(AccumulatorDiscardsTheExcessAndReportsIt) {
    FixedStepAccumulator stepper(kStep, 5);
    const double elapsed = 10.0;
    const auto plan = RequireValue(stepper.Accumulate(elapsed));
    RequireEqual(plan.steps, 5, "capped at the per-frame limit");
    Require(plan.discardedSeconds > 9.6, "the rest of the long frame is dropped and reported");
    Require(stepper.RemainderSeconds() >= 0.0 && stepper.RemainderSeconds() < kStep, "less than a step is kept");
    // Nothing is lost silently: simulated + discarded + carried = the real elapsed time.
    RequireNear(plan.steps * kStep + plan.discardedSeconds + stepper.RemainderSeconds(), elapsed, 1e-9, "time is conserved");
    // And the next, normal frame is not affected by the stall.
    const auto next = RequireValue(stepper.Accumulate(kStep));
    RequireEqual(next.steps, 1, "back to normal");
    RequireNear(next.discardedSeconds, 0.0, 0.0, "nothing discarded");

    // Exactly the limit is not an excess.
    FixedStepAccumulator exact(kStep, 5);
    const auto fits = RequireValue(exact.Accumulate(kStep * 5));
    RequireEqual(fits.steps, 5, "five steps fit");
    RequireNear(fits.discardedSeconds, 0.0, 0.0, "and nothing is dropped");
    const auto over = RequireValue(exact.Accumulate(kStep * 6));
    RequireEqual(over.steps, 5, "six steps do not");
    RequireNear(over.discardedSeconds, kStep, 1e-12, "exactly one step is dropped");
}

HOLLOW_TEST(AnExcessFrameKeepsTheFractionalRemainder) {
    // 10.5 steps of time with a limit of 5: five are simulated, five whole steps are dropped, and the
    // half step that is left over is neither dropped nor counted as discarded.
    FixedStepAccumulator stepper(kStep, 5);
    const auto plan = RequireValue(stepper.Accumulate(kStep * 10.5));
    RequireEqual(plan.steps, 5, "the limit");
    RequireNear(plan.discardedSeconds, kStep * 5.0, 1e-12, "five whole steps dropped, not the fraction");
    RequireNear(stepper.RemainderSeconds(), kStep * 0.5, 1e-12, "the fraction is carried");
    const auto next = RequireValue(stepper.Accumulate(kStep * 0.5));
    RequireEqual(next.steps, 1, "and completes a step with the next half step");
    RequireNear(plan.steps * kStep + plan.discardedSeconds + kStep * 0.5, kStep * 10.5, 1e-12, "time is conserved");
}

HOLLOW_TEST(AccumulatorNeverLoopsLongerThanTheStepLimit) {
    FixedStepAccumulator stepper(kStep, 3);
    for (const double stall : {1.0e3, 1.0e6, FixedStepAccumulator::kMaxElapsedSeconds}) {
        const auto plan = RequireValue(stepper.Accumulate(stall));
        RequireEqual(plan.steps, 3, "bounded whatever the stall");
        Require(plan.discardedSeconds > stall * 0.99, "and the stall is reported");
        Require(stepper.RemainderSeconds() < kStep, "with a sane remainder");
    }
}

HOLLOW_TEST(StepCountDoesNotDependOnHowTheTimeIsSplit) {
    const auto stepsFor = [](const std::vector<double>& frames) {
        FixedStepAccumulator stepper(kStep, 100);
        int total = 0;
        for (const double frame : frames) {
            total += RequireValue(stepper.Accumulate(frame)).steps;
        }
        return total;
    };
    // One second in all, in binary fractions (exact sums): 64 steps however it is cut up.
    const std::vector<double> whole{1.0};
    const std::vector<double> even(64, kStep);
    const std::vector<double> uneven{0.5, 0.25, 0.125, 0.0625, 0.03125, 0.015625, 0.015625};
    std::vector<double> tiny(256, kStep / 4.0);
    RequireEqual(stepsFor(whole), 64, "one long frame");
    RequireEqual(stepsFor(even), 64, "sixty-four frames");
    RequireEqual(stepsFor(uneven), 64, "uneven frames");
    RequireEqual(stepsFor(tiny), 64, "quarter-step frames");
}

// ================================================================================================
// PhysicsWorld on a Scene
// ================================================================================================

PhysicsSettings TestSettings() {
    PhysicsSettings settings;
    settings.fixedStepSeconds = kStep;
    settings.maxStepsPerFrame = 100;
    return settings;
}

EntityId NewEntity(Scene& scene, XMFLOAT3 position, XMFLOAT3 scale = {1, 1, 1}, EntityId parent = {}) {
    EntityDesc description;
    description.transform.position = position;
    description.transform.scale = scale;
    description.parent = parent;
    return RequireValue(scene.Create(description));
}

EntityId AddFloor(Scene& scene, PhysicsWorld& physics) {
    const EntityId id = NewEntity(scene, {0, -0.5f, 0});
    RequireOk(physics.AddStaticCollider(id, Box(0, 0, 0, 50, 0.5f, 50)));
    return id;
}

EntityId AddWall(Scene& scene, PhysicsWorld& physics, XMFLOAT3 center, XMFLOAT3 half) {
    const EntityId id = NewEntity(scene, center);
    RequireOk(physics.AddStaticCollider(id, Box(0, 0, 0, half.x, half.y, half.z)));
    return id;
}

EntityId AddBody(Scene& scene, PhysicsWorld& physics, XMFLOAT3 position, float half = 0.3f,
        DynamicBodyDesc desc = {}) {
    const EntityId id = NewEntity(scene, position);
    RequireOk(physics.AddDynamicBody(id, Box(0, 0, 0, half, half, half), desc));
    return id;
}

AdvanceReport Run(PhysicsWorld& physics, int steps) {
    AdvanceReport last;
    for (int i = 0; i < steps; ++i) {
        last = RequireValue(physics.Advance(kStep));
    }
    return last;
}

// BodyState has padding after its flags, so it is compared field by field (the floats bit for bit).
bool SameBits(const BodyState& a, const BodyState& b) {
    return std::memcmp(&a.position, &b.position, sizeof(XMFLOAT3)) == 0
        && std::memcmp(&a.velocity, &b.velocity, sizeof(XMFLOAT3)) == 0
        && std::memcmp(&a.mass, &b.mass, sizeof(float)) == 0 && a.grounded == b.grounded && a.active == b.active;
}

XMFLOAT3 PositionOf(Scene& scene, EntityId id) {
    return RequireValue(scene.GetTransform(id)).position;
}

HOLLOW_TEST(PhysicsSettingsAreValidated) {
    Scene scene;
    RequireThrows<std::invalid_argument>([&] {
        PhysicsSettings settings; settings.gravity = {0, kNaNf, 0}; PhysicsWorld world(scene, settings); }, "NaN gravity");
    RequireThrows<std::invalid_argument>([&] {
        PhysicsSettings settings; settings.gravity = {0, -2000.0f, 0}; PhysicsWorld world(scene, settings); }, "absurd gravity");
    RequireThrows<std::invalid_argument>([&] {
        PhysicsSettings settings; settings.fixedStepSeconds = 0.0; PhysicsWorld world(scene, settings); }, "no step");
    RequireThrows<std::invalid_argument>([&] {
        PhysicsSettings settings; settings.maxStepsPerFrame = 0; PhysicsWorld world(scene, settings); }, "no steps per frame");
    PhysicsWorld defaults(scene);
    RequireNear(defaults.Settings().gravity.y, -9.81, 1e-6, "default gravity is 9.81 m/s^2 down");
    RequireNear(defaults.Settings().fixedStepSeconds, 1.0 / 60.0, 1e-12, "default step is 1/60 s");
}

HOLLOW_TEST(ComponentsAreRegisteredAndValidated) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    const EntityId a = NewEntity(scene, {0, 0, 0});
    const EntityId b = NewEntity(scene, {1, 0, 0});
    const Aabb unit = Box(0, 0, 0, 0.5f, 0.5f, 0.5f);

    RequireOk(physics.AddStaticCollider(a, unit));
    RequireOk(physics.AddDynamicBody(b, unit));
    RequireEqual(physics.StaticColliderCount(), std::size_t{1}, "one static collider");
    RequireEqual(physics.DynamicBodyCount(), std::size_t{1}, "one dynamic body");
    Require(physics.Contains(a) && physics.Contains(b), "both known");

    // One component per entity.
    RequireError(physics.AddStaticCollider(a, unit), ErrorCode::InvalidArgument, "already has a physics component");
    RequireError(physics.AddDynamicBody(a, unit), ErrorCode::InvalidArgument, "already has a physics component");
    RequireError(physics.AddStaticCollider(b, unit), ErrorCode::InvalidArgument, "already has a physics component");
    RequireError(physics.AddDynamicBody(b, unit), ErrorCode::InvalidArgument, "already has a physics component");

    const EntityId c = NewEntity(scene, {2, 0, 0});
    RequireError(physics.AddStaticCollider(c, Box(0, 0, 0, 0, 1, 1)), ErrorCode::OutOfRange, "zero (or negative) thickness");
    RequireError(physics.AddStaticCollider(c, Box(0, 0, kNaNf, 1, 1, 1)), ErrorCode::InvalidArgument, "finite");
    DynamicBodyDesc bad;
    for (const float mass : {0.0f, -1.0f, kNaNf, kInff, kMaxBodyMass * 2.0f}) {
        bad = {};
        bad.mass = mass;
        RequireError(physics.AddDynamicBody(c, unit, bad), ErrorCode::InvalidArgument, "mass");
    }
    for (const float scale : {kNaNf, kInff, kMaxGravityScale * 2.0f, -kMaxGravityScale * 2.0f}) {
        bad = {};
        bad.gravityScale = scale;
        RequireError(physics.AddDynamicBody(c, unit, bad), ErrorCode::InvalidArgument, "gravity scale");
    }
    bad = {};
    bad.velocity = {kNaNf, 0, 0};
    RequireError(physics.AddDynamicBody(c, unit, bad), ErrorCode::InvalidArgument, "finite");
    bad.velocity = {0, kMaxBodySpeed * 2.0f, 0};
    RequireError(physics.AddDynamicBody(c, unit, bad), ErrorCode::OutOfRange, "velocity component");
    RequireEqual(physics.DynamicBodyCount(), std::size_t{1}, "none of the rejected bodies was added");
    Require(!physics.Contains(c), "and the entity has no component");

    // A dynamic body owns its world position, so it must be a root entity; a static collider may sit
    // anywhere in a hierarchy.
    const EntityId parent = NewEntity(scene, {0, 0, 0});
    const EntityId child = NewEntity(scene, {0, 1, 0}, {1, 1, 1}, parent);
    RequireError(physics.AddDynamicBody(child, unit), ErrorCode::InvalidArgument, "root entity");
    RequireOk(physics.AddStaticCollider(child, unit));

    // Stale and null ids.
    RequireOk(scene.Destroy(c));
    RequireError(physics.AddStaticCollider(c, unit), ErrorCode::NotFound, "stale");
    RequireError(physics.AddDynamicBody(kNullEntity, unit), ErrorCode::NotFound, "stale");

    // Removing.
    RequireOk(physics.Remove(a));
    Require(!physics.Contains(a), "removed");
    RequireError(physics.Remove(a), ErrorCode::NotFound, "no physics component");
    RequireOk(physics.AddDynamicBody(a, unit));
    Require(scene.IsAlive(a), "removing a component leaves the entity alone");
}

HOLLOW_TEST(BodyQueriesAndCommandsOnlyAcceptLiveDynamicBodies) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    const EntityId wall = AddWall(scene, physics, {0, 1, 5}, {5, 1, 0.5f});
    const EntityId body = AddBody(scene, physics, {0, 3, 0});
    const EntityId plain = NewEntity(scene, {9, 9, 9});
    for (const EntityId notABody : {wall, plain, kNullEntity}) {
        RequireError(physics.GetBody(notABody), ErrorCode::NotFound, "dynamic body");
        RequireError(physics.SetVelocity(notABody, {1, 0, 0}), ErrorCode::NotFound, "dynamic body");
        RequireError(physics.ApplyImpulse(notABody, {1, 0, 0}), ErrorCode::NotFound, "dynamic body");
        RequireError(physics.Teleport(notABody, {1, 0, 0}), ErrorCode::NotFound, "dynamic body");
    }
    RequireError(physics.SetActive(plain, false), ErrorCode::NotFound, "no live physics component");
    const BodyState state = RequireValue(physics.GetBody(body));
    RequireNear(state.position.y, 3.0, 0.0, "initial position comes from the entity");
    RequireNear(state.mass, 1.0, 0.0, "mass");
    Require(state.active && !state.grounded, "active, not grounded");
}

HOLLOW_TEST(BodyFallsAndRestsOnTheGroundAndTheSceneFollows) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    AddFloor(scene, physics);
    const EntityId body = AddBody(scene, physics, {1, 6, -2});

    Run(physics, 40);
    const BodyState falling = RequireValue(physics.GetBody(body));
    Require(falling.position.y < 6.0f && falling.position.y > 0.5f && !falling.grounded, "still in the air after 40 steps");
    Require(falling.velocity.y < -3.0f, "and accelerating downward");

    Run(physics, 200);
    const BodyState rest = RequireValue(physics.GetBody(body));
    RequireNear(rest.position.y, 0.3, kContactSkin, "resting on the ground: half-extent above the surface");
    RequireNear(rest.position.x, 1.0, 0.0, "no sideways drift");
    RequireNear(rest.position.z, -2.0, 0.0, "no sideways drift");
    RequireEqual(rest.velocity.y, 0.0f, "no residual velocity");
    Require(rest.grounded, "grounded");
    const XMFLOAT3 inScene = PositionOf(scene, body);
    Require(std::memcmp(&inScene, &rest.position, sizeof(XMFLOAT3)) == 0,
        "the scene holds exactly the position the physics system owns");
    RequireEqual(physics.Stats().unresolvedPenetrations, std::uint64_t{0}, "nothing was wedged");

    // Resting is stable for a long time.
    const float height = rest.position.y;
    for (int i = 0; i < 1000; ++i) {
        Run(physics, 1);
        RequireNear(RequireValue(physics.GetBody(body)).position.y, height, 1e-6, "no oscillation or sinking");
    }
}

HOLLOW_TEST(BodyRestsOnTopOfAStaticObstacle) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    AddFloor(scene, physics);
    AddWall(scene, physics, {0, 0.75f, 0}, {0.75f, 0.75f, 0.75f}); // a crate with its top at 1.5
    const EntityId onCrate = AddBody(scene, physics, {0.2f, 6, 0.1f});
    const EntityId beside = AddBody(scene, physics, {2.5f, 6, 0});
    Run(physics, 400);
    RequireNear(RequireValue(physics.GetBody(onCrate)).position.y, 1.8, kContactSkin, "on the crate");
    RequireNear(RequireValue(physics.GetBody(beside)).position.y, 0.3, kContactSkin, "on the ground beside it");
}

HOLLOW_TEST(BodyMovingIntoAnObstacleStops) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    AddFloor(scene, physics);
    AddWall(scene, physics, {4, 1, 0}, {0.25f, 1, 5});
    DynamicBodyDesc desc;
    desc.velocity = {3.0f, 0.0f, 1.0f};
    const EntityId body = AddBody(scene, physics, {0, 0.3f, 0}, 0.3f, desc);
    Run(physics, 200);
    const BodyState state = RequireValue(physics.GetBody(body));
    RequireNear(state.position.x, 4.0 - 0.25 - 0.3, kContactSkin, "stopped against the wall's face");
    RequireEqual(state.velocity.x, 0.0f, "its velocity into the wall is gone");
    RequireNear(state.velocity.z, 1.0, 1e-6, "its velocity along the wall is not");
    Require(state.grounded, "still on the ground");
}

HOLLOW_TEST(ImpulseVelocityAndGravityScaleChangeTheMotion) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    DynamicBodyDesc heavy;
    heavy.mass = 4.0f;
    heavy.gravityScale = 0.0f;
    const EntityId body = AddBody(scene, physics, {0, 10, 0}, 0.3f, heavy);
    RequireOk(physics.ApplyImpulse(body, {8.0f, 0.0f, -4.0f}));
    const BodyState pushed = RequireValue(physics.GetBody(body));
    RequireNear(pushed.velocity.x, 2.0, 1e-6, "impulse / mass");
    RequireNear(pushed.velocity.z, -1.0, 1e-6, "impulse / mass");
    Run(physics, 64); // one second without gravity: constant velocity
    const BodyState drifted = RequireValue(physics.GetBody(body));
    RequireNear(drifted.position.x, 2.0, 1e-4, "constant velocity with gravity scale 0");
    RequireNear(drifted.position.y, 10.0, 0.0, "no fall");

    RequireOk(physics.SetVelocity(body, {0.0f, 0.0f, 0.0f}));
    RequireError(physics.ApplyImpulse(body, {kNaNf, 0, 0}), ErrorCode::InvalidArgument, "finite");
    RequireError(physics.ApplyImpulse(body, {1.0e12f, 0, 0}), ErrorCode::OutOfRange, "velocity component");
    RequireError(physics.SetVelocity(body, {0, 0, kNaNf}), ErrorCode::InvalidArgument, "finite");
    RequireError(physics.SetVelocity(body, {0, 0, kMaxBodySpeed * 2.0f}), ErrorCode::OutOfRange, "velocity component");
    RequireNear(RequireValue(physics.GetBody(body)).velocity.x, 0.0, 0.0, "rejected commands changed nothing");

    // Negative gravity scale rises; a double scale falls twice as fast.
    DynamicBodyDesc light;
    light.gravityScale = -1.0f;
    const EntityId balloon = AddBody(scene, physics, {5, 10, 0}, 0.3f, light);
    DynamicBodyDesc twice;
    twice.gravityScale = 2.0f;
    const EntityId stone = AddBody(scene, physics, {-5, 10, 0}, 0.3f, twice);
    const EntityId normal = AddBody(scene, physics, {-8, 10, 0});
    Run(physics, 32);
    Require(RequireValue(physics.GetBody(balloon)).position.y > 10.5f, "rises");
    const float fallNormal = 10.0f - RequireValue(physics.GetBody(normal)).position.y;
    const float fallTwice = 10.0f - RequireValue(physics.GetBody(stone)).position.y;
    RequireNear(fallTwice, fallNormal * 2.0, 1e-3, "gravity scale 2 doubles the fall");
}

HOLLOW_TEST(WorldGravityIsConfigurable) {
    Scene scene;
    PhysicsSettings settings = TestSettings();
    settings.gravity = {4.0f, 0.0f, -2.5f}; // sideways
    PhysicsWorld physics(scene, settings);
    const EntityId body = AddBody(scene, physics, {0, 5, 0});
    Run(physics, 64);
    const BodyState state = RequireValue(physics.GetBody(body));
    RequireNear(state.velocity.x, 4.0, 1e-3, "accelerates along +x");
    RequireNear(state.velocity.z, -2.5, 1e-3, "and along -z");
    RequireNear(state.position.y, 5.0, 0.0, "and not along y");

    // The per-body scale multiplies every component of the world gravity.
    DynamicBodyDesc floating;
    floating.gravityScale = 0.0f;
    const EntityId immune = AddBody(scene, physics, {0, 20, 0}, 0.3f, floating);
    DynamicBodyDesc doubled;
    doubled.gravityScale = 2.0f;
    const EntityId heavy = AddBody(scene, physics, {0, 30, 0}, 0.3f, doubled);
    Run(physics, 64);
    const BodyState untouched = RequireValue(physics.GetBody(immune));
    RequireNear(untouched.velocity.x, 0.0, 0.0, "scale 0: no pull along x");
    RequireNear(untouched.velocity.z, 0.0, 0.0, "scale 0: no pull along z");
    const BodyState strong = RequireValue(physics.GetBody(heavy));
    RequireNear(strong.velocity.x, 8.0, 1e-3, "scale 2: twice the pull along x");
    RequireNear(strong.velocity.z, -5.0, 1e-3, "scale 2: twice the pull along z");
}

HOLLOW_TEST(PhysicsOwnsThePositionButTheSceneOwnsRotationAndScale) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    AddFloor(scene, physics);
    const EntityId body = AddBody(scene, physics, {0, 3, 0});
    Run(physics, 300);
    RequireNear(PositionOf(scene, body).y, 0.3, kContactSkin, "settled");

    // Moving the entity behind the physics system's back does not stick: the next simulated step
    // writes the body's own position back.
    RequireOk(scene.SetPosition(body, {20, 20, 20}));
    Run(physics, 1);
    RequireNear(PositionOf(scene, body).x, 0.0, 0.0, "x restored");
    RequireNear(PositionOf(scene, body).y, 0.3, kContactSkin, "y restored");
    RequireNear(PositionOf(scene, body).z, 0.0, 0.0, "z restored");

    // Teleport is the sanctioned way: the scene sees it at once, and the body falls from there.
    RequireOk(physics.Teleport(body, {5, 4, 5}));
    RequireNear(PositionOf(scene, body).y, 4.0, 0.0, "visible immediately");
    RequireNear(RequireValue(physics.GetBody(body)).position.x, 5.0, 0.0, "and owned by the physics system");
    RequireError(physics.Teleport(body, {kNaNf, 0, 0}), ErrorCode::InvalidArgument, "position");
    RequireError(physics.Teleport(body, {0, 1.0e9f, 0}), ErrorCode::OutOfRange, "position");
    RequireNear(PositionOf(scene, body).y, 4.0, 0.0, "a rejected teleport changes nothing");
    Run(physics, 300);
    RequireNear(PositionOf(scene, body).y, 0.3, kContactSkin, "landed again");
    RequireNear(PositionOf(scene, body).x, 5.0, 0.0, "where it was put");

    // Scale and rotation come from the scene and size the box every step.
    Transform stretched = RequireValue(scene.GetTransform(body));
    stretched.scale = {1.0f, 2.0f, 1.0f};
    RequireOk(scene.SetTransform(body, stretched));
    Run(physics, 5);
    RequireNear(PositionOf(scene, body).y, 0.6, 2 * kContactSkin, "twice as tall: the body rises to rest on the ground (half 0.6)");
    stretched.scale = {1.0f, 1.0f, 1.0f};
    stretched.rotation = RotationAroundY(std::numbers::pi_v<float> * 0.25f);
    RequireOk(scene.SetTransform(body, stretched));
    RequireOk(physics.Teleport(body, {5, 2, 5}));
    Run(physics, 200);
    RequireNear(PositionOf(scene, body).y, 0.3, kContactSkin, "turning about the vertical axis does not change the height");
    stretched.rotation = {std::sin(std::numbers::pi_v<float> * 0.125f), 0.0f, 0.0f, std::cos(std::numbers::pi_v<float> * 0.125f)};
    RequireOk(scene.SetTransform(body, stretched));
    Run(physics, 5);
    RequireNear(PositionOf(scene, body).y, 0.3 * std::sqrt(2.0), 1e-3, "tipped 45 degrees: the box enlarges to 0.3 * sqrt(2)");
}

HOLLOW_TEST(StaticCollidersFollowTheirEntitiesAndScale) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    AddFloor(scene, physics);
    // A platform parented to a moving node: its collider is carried by the composed world matrix.
    const EntityId node = NewEntity(scene, {0, 0, 0});
    const EntityId platform = NewEntity(scene, {0, 1, 0}, {2, 0.5f, 2}, node);
    RequireOk(physics.AddStaticCollider(platform, Box(0, 0, 0, 0.75f, 0.75f, 0.75f)));
    // World box: centre (0,1,0), half (1.5, 0.375, 1.5) -> top face at 1.375.
    const EntityId body = AddBody(scene, physics, {0, 5, 0});
    Run(physics, 300);
    RequireNear(PositionOf(scene, body).y, 1.375 + 0.3, kContactSkin, "on the scaled platform");

    // Lift the node by half a metre (less than the platform is thick): the platform's box moves up
    // into the body, which is pushed up out of the overlap and rests on the new top.
    RequireOk(scene.SetPosition(node, {0, 0.5f, 0}));
    Run(physics, 5);
    RequireNear(PositionOf(scene, body).y, 1.875 + 0.3, 2 * kContactSkin, "carried up with the platform");
    // Slide it away sideways: the body drops to the ground.
    RequireOk(scene.SetPosition(node, {20, 2, 0}));
    Run(physics, 200);
    RequireNear(PositionOf(scene, body).y, 0.3, kContactSkin, "nothing under it any more");
}

HOLLOW_TEST(InactiveCollidersAndBodiesTakeNoPart) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    AddFloor(scene, physics);
    const EntityId platform = AddWall(scene, physics, {0, 1, 0}, {2, 0.25f, 2}); // top at 1.25
    const EntityId body = AddBody(scene, physics, {0, 4, 0});
    Run(physics, 300);
    RequireNear(PositionOf(scene, body).y, 1.25 + 0.3, kContactSkin, "on the platform");

    // The collider's own flag.
    RequireOk(physics.SetActive(platform, false));
    Run(physics, 200);
    RequireNear(PositionOf(scene, body).y, 0.3, kContactSkin, "an inactive collider is ignored: the body falls to the ground");
    RequireOk(physics.SetActive(platform, true));
    RequireOk(physics.Teleport(body, {0, 4, 0}));
    Run(physics, 300);
    RequireNear(PositionOf(scene, body).y, 1.55, kContactSkin, "active again");

    // The entity's activation in the scene (the collider's entity, then an ancestor of it).
    RequireOk(scene.SetActive(platform, false));
    Run(physics, 200);
    RequireNear(PositionOf(scene, body).y, 0.3, kContactSkin, "a collider on an inactive entity is ignored");
    RequireOk(scene.SetActive(platform, true));

    // A body switched off stays where it is, in either way.
    RequireOk(physics.Teleport(body, {0, 8, 0}));
    RequireOk(physics.SetActive(body, false));
    Require(!RequireValue(physics.GetBody(body)).active, "reported inactive");
    Run(physics, 50);
    RequireNear(PositionOf(scene, body).y, 8.0, 0.0, "an inactive body does not move");
    RequireOk(physics.SetActive(body, true));
    RequireOk(scene.SetActive(body, false));
    Run(physics, 50);
    RequireNear(RequireValue(physics.GetBody(body)).position.y, 8.0, 0.0, "nor does a body on an inactive entity");
    RequireOk(scene.SetActive(body, true));
    Run(physics, 5);
    Require(RequireValue(physics.GetBody(body)).position.y < 8.0f, "and it falls again when re-enabled");
}

HOLLOW_TEST(DestroyingEntitiesRemovesTheirPhysics) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    AddFloor(scene, physics);
    const EntityId platform = AddWall(scene, physics, {0, 1, 0}, {2, 0.25f, 2});
    const EntityId body = AddBody(scene, physics, {0, 4, 0});
    const EntityId other = AddBody(scene, physics, {8, 4, 0});
    RequireEqual(physics.StaticColliderCount(), std::size_t{2}, "ground and platform");
    RequireEqual(physics.DynamicBodyCount(), std::size_t{2}, "two bodies");
    Run(physics, 300);
    RequireNear(PositionOf(scene, body).y, 1.55, kContactSkin, "resting on the platform");

    // Destroying the platform: its collider goes, and the body falls on the next step.
    RequireOk(scene.Destroy(platform));
    Require(!physics.Contains(platform), "a destroyed entity is not 'contained' even before the clean-up");
    Run(physics, 1);
    RequireEqual(physics.StaticColliderCount(), std::size_t{1}, "its collider was removed");
    Run(physics, 200);
    RequireNear(PositionOf(scene, body).y, 0.3, kContactSkin, "and the body fell through the gap to the ground");

    // Destroying a body.
    RequireOk(scene.Destroy(body));
    RequireError(physics.GetBody(body), ErrorCode::NotFound, "dynamic body");
    RequireError(physics.SetVelocity(body, {1, 0, 0}), ErrorCode::NotFound, "dynamic body");
    Run(physics, 1);
    RequireEqual(physics.DynamicBodyCount(), std::size_t{1}, "the body was removed");
    Require(physics.Contains(other) && scene.IsAlive(other), "the other body is untouched");

    // The freed slots are reused by new entities, which must not inherit anything.
    const EntityId newcomer = NewEntity(scene, {3, 3, 3});
    Require(newcomer.index == platform.index || newcomer.index == body.index, "a slot was reused");
    Require(!physics.Contains(newcomer), "a recycled slot carries no physics component");
    RequireError(physics.GetBody(newcomer), ErrorCode::NotFound, "dynamic body");
    Run(physics, 5);
    RequireNear(PositionOf(scene, newcomer).y, 3.0, 0.0, "and the newcomer is not simulated");
    RequireOk(physics.AddDynamicBody(newcomer, Box(0, 0, 0, 0.3f, 0.3f, 0.3f)));
    Run(physics, 300);
    RequireNear(PositionOf(scene, newcomer).y, 0.3, kContactSkin, "until it is given a body of its own");

    // Destroying the parent of a static collider removes the collider with the subtree.
    const EntityId node = NewEntity(scene, {0, 0, 0});
    const EntityId child = NewEntity(scene, {20, 1, 0}, {1, 1, 1}, node);
    RequireOk(physics.AddStaticCollider(child, Box(0, 0, 0, 1, 1, 1)));
    const std::size_t before = physics.StaticColliderCount();
    RequireOk(scene.Destroy(node));
    Run(physics, 1);
    RequireEqual(physics.StaticColliderCount(), before - 1, "the collider went with its entity's subtree");
    physics.Prune();
}

HOLLOW_TEST(SeveralCollidersAndBodiesSettleWhereExpected) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    AddFloor(scene, physics);
    AddWall(scene, physics, {-3, 0.75f, 2}, {0.75f, 0.75f, 0.75f});  // top 1.5
    AddWall(scene, physics, {3, 0.15f, 2}, {1.2f, 0.15f, 1.2f});     // top 0.3
    AddWall(scene, physics, {0, 1.0f, 8}, {4, 1.0f, 0.25f});         // a wall across z, 8 +/- 0.25
    const EntityId a = AddBody(scene, physics, {-3, 7, 2});
    const EntityId b = AddBody(scene, physics, {3, 5, 2});
    const EntityId c = AddBody(scene, physics, {0, 3, 0});
    DynamicBodyDesc moving;
    moving.velocity = {0, 0, 4};
    const EntityId d = AddBody(scene, physics, {0, 0.3f, 3}, 0.3f, moving);
    Run(physics, 500);
    RequireNear(PositionOf(scene, a).y, 1.8, kContactSkin, "a: on the 1.5 high crate");
    RequireNear(PositionOf(scene, b).y, 0.6, kContactSkin, "b: on the 0.3 high slab");
    RequireNear(PositionOf(scene, c).y, 0.3, kContactSkin, "c: on the ground");
    RequireNear(PositionOf(scene, d).z, 8.0 - 0.25 - 0.3, kContactSkin, "d: slid on the ground into the wall");
    for (const EntityId id : {a, b, c, d}) {
        Require(RequireValue(physics.GetBody(id)).grounded, "all four are grounded");
    }
    RequireEqual(physics.Stats().unresolvedPenetrations, std::uint64_t{0}, "no wedged body");
}

HOLLOW_TEST(BodiesCollideWithEachOtherSince013) {
    // The one intended behaviour change of 0.13: in 0.12 dynamic bodies passed through each other (they collided
    // with static colliders only, and this test documented that limit); now the upper body lands on the lower one.
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    AddFloor(scene, physics);
    const EntityId lower = AddBody(scene, physics, {0, 0.3f, 0});
    const EntityId upper = AddBody(scene, physics, {0, 4, 0});
    Run(physics, 300);
    RequireNear(PositionOf(scene, lower).y, 0.3, kContactSkin, "lower on the ground");
    RequireNear(PositionOf(scene, upper).y, 0.9, 2 * kContactSkin, "upper rests on top of it (0.3 + 0.3 + 0.3)");
    Require(RequireValue(physics.GetBody(upper)).grounded, "supported by the lower body");
}

HOLLOW_TEST(FrameTimeFeedsTheFixedStepAndTheExcessIsDiscardedAndReported) {
    Scene scene;
    PhysicsSettings settings = TestSettings();
    settings.maxStepsPerFrame = 5;
    PhysicsWorld physics(scene, settings);
    const EntityId body = AddBody(scene, physics, {0, 1000, 0});

    auto report = RequireValue(physics.Advance(kStep * 2.5));
    RequireEqual(report.steps, 2, "two whole steps");
    RequireNear(report.alpha, 0.5, 1e-9, "half a step pending");
    Require(RequireValue(physics.GetBody(body)).position.y < 1000.0f, "the body moved");

    // A one second stall: five steps, the rest dropped and counted.
    const float before = RequireValue(physics.GetBody(body)).position.y;
    report = RequireValue(physics.Advance(1.0));
    RequireEqual(report.steps, 5, "capped");
    Require(report.discardedSeconds > 0.6, "the dropped time is reported");
    RequireEqual(physics.Stats().framesWithDiscard, std::uint64_t{1}, "one frame dropped time");
    RequireNear(physics.Stats().discardedSeconds, report.discardedSeconds, 0.0, "and the total says so");
    RequireEqual(physics.Stats().steps, std::uint64_t{7}, "seven steps simulated in all");
    Require(RequireValue(physics.GetBody(body)).position.y < before, "the body kept falling during the capped steps");

    // The simulation did NOT run the missing steps: the body is where five steps put it.
    const double v0 = 2 * 9.81 * kStep; // velocity after the first two steps
    double velocity = v0;
    double y = 1000.0 - 9.81 * kStep * kStep * (2.0 * 3.0 / 2.0); // height after two steps
    for (int i = 0; i < 5; ++i) {
        velocity += 9.81 * kStep;
        y -= velocity * kStep;
    }
    RequireNear(RequireValue(physics.GetBody(body)).position.y, y, 5e-3, "exactly five more steps were taken");

    // Invalid frame times are rejected with nothing changed.
    const BodyState snapshot = RequireValue(physics.GetBody(body));
    RequireError(physics.Advance(kNaN), ErrorCode::InvalidArgument, "finite and not negative");
    RequireError(physics.Advance(-0.1), ErrorCode::InvalidArgument, "finite and not negative");
    RequireError(physics.Advance(1.0e12), ErrorCode::OutOfRange, "implausibly");
    const BodyState after = RequireValue(physics.GetBody(body));
    Require(SameBits(snapshot, after), "the rejected frames changed nothing");
    report = RequireValue(physics.Advance(0.0));
    RequireEqual(report.steps, 0, "a zero-length frame simulates nothing");
}

HOLLOW_TEST(SameInputsGiveBitIdenticalSimulations) {
    const auto simulate = [] {
        Scene scene;
        PhysicsSettings settings;
        settings.fixedStepSeconds = 1.0 / 60.0;
        settings.maxStepsPerFrame = 4;
        PhysicsWorld physics(scene, settings);
        AddFloor(scene, physics);
        AddWall(scene, physics, {0, 0.75f, 0}, {0.75f, 0.75f, 0.75f});
        AddWall(scene, physics, {3, 1, 0}, {0.2f, 1, 4});
        std::vector<EntityId> bodies;
        DynamicBodyDesc moving;
        moving.velocity = {1.5f, 0.5f, 0.7f};
        bodies.push_back(AddBody(scene, physics, {-2, 5, -1}, 0.3f, moving));
        bodies.push_back(AddBody(scene, physics, {0.3f, 7, 0.2f}));
        bodies.push_back(AddBody(scene, physics, {2, 3, 1}, 0.4f, moving));
        std::vector<float> trace;
        std::uint32_t seed = 7;
        for (int frame = 0; frame < 600; ++frame) {
            seed = seed * 1664525u + 1013904223u;
            const double frameSeconds = 0.004 + 0.03 * static_cast<double>((seed >> 8) & 0xFF) / 255.0; // 4..34 ms
            RequireValue(physics.Advance(frameSeconds));
            for (const EntityId id : bodies) {
                const BodyState state = RequireValue(physics.GetBody(id));
                trace.insert(trace.end(), {state.position.x, state.position.y, state.position.z,
                    state.velocity.x, state.velocity.y, state.velocity.z, state.grounded ? 1.0f : 0.0f});
            }
        }
        return trace;
    };
    const std::vector<float> first = simulate();
    const std::vector<float> second = simulate();
    Require(first.size() == second.size()
        && std::memcmp(first.data(), second.data(), first.size() * sizeof(float)) == 0,
        "two complete runs agree bit for bit");
}

HOLLOW_TEST(SimulationDoesNotDependOnHowFramesAreSplit) {
    const auto simulate = [](const std::vector<double>& frames) {
        Scene scene;
        PhysicsWorld physics(scene, TestSettings());
        AddFloor(scene, physics);
        DynamicBodyDesc moving;
        moving.velocity = {1.0f, 0.0f, 0.5f};
        const EntityId body = AddBody(scene, physics, {0, 3, 0}, 0.3f, moving);
        for (const double frame : frames) {
            RequireValue(physics.Advance(frame));
        }
        return RequireValue(physics.GetBody(body));
    };
    // The same 40 steps (0.625 s) as one frame, as 40 frames, and as uneven binary fractions.
    const BodyState one = simulate({40 * kStep});
    const BodyState many = simulate(std::vector<double>(40, kStep));
    const BodyState uneven = simulate({20 * kStep, 10 * kStep, 5 * kStep, 2 * kStep, 2 * kStep, kStep});
    const BodyState split = simulate(std::vector<double>(160, kStep / 4.0));
    Require(SameBits(one, many), "one frame equals forty");
    Require(SameBits(one, uneven), "and uneven frames");
    Require(SameBits(one, split), "and quarter-step frames");
}

HOLLOW_TEST(ReparentedAndRunawayBodiesAreSwitchedOffSafely) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    // A dynamic body re-parented after registration can no longer own its world position.
    const EntityId parent = NewEntity(scene, {0, 0, 0});
    const EntityId body = AddBody(scene, physics, {0, 5, 0});
    RequireOk(scene.SetParent(body, parent));
    Run(physics, 3);
    Require(!RequireValue(physics.GetBody(body)).active, "switched off");
    RequireEqual(physics.Stats().disabledBodies, std::uint64_t{1}, "and counted");
    RequireNear(PositionOf(scene, body).y, 5.0, 0.0, "left where it was");

    // A body that falls out of the range the scene accepts is frozen instead of corrupting it.
    const EntityId faller = AddBody(scene, physics, {0, -9.9999e6f, 0});
    DynamicBodyDesc fast;
    fast.velocity = {0, -kMaxBodySpeed, 0};
    RequireOk(physics.SetVelocity(faller, fast.velocity));
    Run(physics, 5);
    Require(!RequireValue(physics.GetBody(faller)).active, "switched off at the edge of the world");
    RequireEqual(physics.Stats().disabledBodies, std::uint64_t{2}, "counted");
    Require(std::isfinite(PositionOf(scene, faller).y) && std::abs(PositionOf(scene, faller).y) <= kMaxTransformCoordinate,
        "the scene never saw an out-of-range position");
}

HOLLOW_TEST(BodyStartingInsideACollisionBoxIsPushedOut) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    AddFloor(scene, physics);
    AddWall(scene, physics, {4, 1, 0}, {0.5f, 1, 4});
    const EntityId sunk = AddBody(scene, physics, {0, 0.0f, 0}); // half inside the ground
    const EntityId inWall = AddBody(scene, physics, {3.6f, 1, 0}); // inside the wall's left side
    Run(physics, 5);
    RequireNear(PositionOf(scene, sunk).y, 0.3, kContactSkin, "lifted out of the ground");
    RequireNear(PositionOf(scene, inWall).x, 3.5 - 0.3, 2 * kContactSkin, "pushed out of the wall's side");
    Run(physics, 100);
    RequireEqual(physics.Stats().unresolvedPenetrations, std::uint64_t{0}, "nothing is wedged");
}

HOLLOW_TEST(ComponentValidationLimitsAreInclusive) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    const Aabb unit = Box(0, 0, 0, 0.5f, 0.5f, 0.5f);
    DynamicBodyDesc limit;
    limit.mass = kMaxBodyMass;
    limit.gravityScale = kMaxGravityScale;
    limit.velocity = {kMaxBodySpeed, -kMaxBodySpeed, kMaxBodySpeed};
    const EntityId a = NewEntity(scene, {0, 0, 0});
    RequireOk(physics.AddDynamicBody(a, unit, limit));
    limit.gravityScale = -kMaxGravityScale;
    const EntityId b = NewEntity(scene, {5, 0, 0});
    RequireOk(physics.AddDynamicBody(b, unit, limit));
    RequireOk(physics.SetVelocity(a, {-kMaxBodySpeed, kMaxBodySpeed, -kMaxBodySpeed}));
    PhysicsSettings extreme = TestSettings();
    extreme.gravity = {kMaxGravity, -kMaxGravity, kMaxGravity};
    PhysicsWorld strong(scene, extreme); // the extreme gravity itself is accepted
    RequireNear(strong.Settings().gravity.y, -kMaxGravity, 0.0, "kept");
    // One step further out of range is refused.
    limit.mass = kMaxBodyMass * 1.01f;
    const EntityId c = NewEntity(scene, {9, 0, 0});
    RequireError(physics.AddDynamicBody(c, unit, limit), ErrorCode::InvalidArgument, "mass");
}

HOLLOW_TEST(NonFiniteVectorsAreRejectedOnEveryAxis) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    const Aabb unit = Box(0, 0, 0, 0.5f, 0.5f, 0.5f);
    const EntityId body = NewEntity(scene, {0, 0, 0});
    RequireOk(physics.AddDynamicBody(body, unit));
    for (int axis = 0; axis < 3; ++axis) {
        for (const float bad : {kNaNf, kInff, -kInff}) {
            XMFLOAT3 v{0, 0, 0};
            (axis == 0 ? v.x : axis == 1 ? v.y : v.z) = bad;
            RequireError(physics.SetVelocity(body, v), ErrorCode::InvalidArgument, "finite");
            RequireError(physics.ApplyImpulse(body, v), ErrorCode::InvalidArgument, "finite");
            RequireError(physics.Teleport(body, v), ErrorCode::InvalidArgument, "position");
            DynamicBodyDesc desc;
            desc.velocity = v;
            const EntityId other = NewEntity(scene, {0, 0, 0});
            RequireError(physics.AddDynamicBody(other, unit, desc), ErrorCode::InvalidArgument, "finite");
            RequireThrows<std::invalid_argument>([&] {
                PhysicsSettings settings;
                settings.gravity = v;
                PhysicsWorld world(scene, settings);
            }, "non-finite gravity");
        }
        // Finite but too large.
        XMFLOAT3 big{0, 0, 0};
        (axis == 0 ? big.x : axis == 1 ? big.y : big.z) = kMaxBodySpeed * 1.5f;
        RequireError(physics.SetVelocity(body, big), ErrorCode::OutOfRange, "velocity component");
        XMFLOAT3 negative{0, 0, 0};
        (axis == 0 ? negative.x : axis == 1 ? negative.y : negative.z) = -kMaxBodySpeed * 1.5f;
        RequireError(physics.SetVelocity(body, negative), ErrorCode::OutOfRange, "velocity component");
        RequireThrows<std::invalid_argument>([&] {
            PhysicsSettings settings;
            settings.gravity = {axis == 0 ? 2000.0f : 0.0f, axis == 1 ? -2000.0f : 0.0f, axis == 2 ? 2000.0f : 0.0f};
            PhysicsWorld world(scene, settings);
        }, "absurd gravity");
    }
}

HOLLOW_TEST(ImpulsesChangeVelocityOnEveryAxisByImpulseOverMass) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    DynamicBodyDesc desc;
    desc.mass = 2.0f;
    desc.gravityScale = 0.0f;
    desc.velocity = {1.0f, 1.0f, 1.0f};
    const EntityId body = AddBody(scene, physics, {0, 10, 0}, 0.3f, desc);
    RequireOk(physics.ApplyImpulse(body, {4.0f, -6.0f, 10.0f}));
    const BodyState state = RequireValue(physics.GetBody(body));
    RequireNear(state.velocity.x, 3.0, 1e-6, "x: 1 + 4 / 2");
    RequireNear(state.velocity.y, -2.0, 1e-6, "y: 1 - 6 / 2");
    RequireNear(state.velocity.z, 6.0, 1e-6, "z: 1 + 10 / 2");
    Run(physics, 64);
    const XMFLOAT3 moved = PositionOf(scene, body);
    RequireNear(moved.x, 3.0, 1e-4, "one second at 3 m/s");
    RequireNear(moved.y, 8.0, 1e-4, "and -2 m/s");
    RequireNear(moved.z, 6.0, 1e-4, "and 6 m/s");
}

HOLLOW_TEST(RecycledEntitySlotsNeverInheritOrBlockPhysicsComponents) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    const Aabb unit = Box(0, 0, 0, 0.5f, 0.5f, 0.5f);
    const EntityId first = NewEntity(scene, {0, 5, 0});
    RequireOk(physics.AddDynamicBody(first, unit));
    RequireOk(scene.Destroy(first));
    // The slot is reused at once, before the physics system has had any chance to clean up.
    const EntityId second = NewEntity(scene, {1, 6, 1});
    RequireEqual(second.index, first.index, "same slot");
    Require(!physics.Contains(second), "the newcomer has no component, although a stale record still sits at its index");
    RequireError(physics.GetBody(second), ErrorCode::NotFound, "dynamic body");
    RequireError(physics.SetVelocity(second, {1, 0, 0}), ErrorCode::NotFound, "dynamic body");
    RequireOk(physics.AddStaticCollider(second, unit)); // and it can take a component of its own
    Require(physics.Contains(second), "which it then has");
    RequireEqual(physics.DynamicBodyCount(), std::size_t{0}, "the dead body was dropped on the way");
    RequireEqual(physics.StaticColliderCount(), std::size_t{1}, "and the new collider counted");
    RequireError(physics.GetBody(first), ErrorCode::NotFound, "dynamic body");
}

HOLLOW_TEST(ColliderOffsetFromTheEntityOriginMovesTheBodyByItsBox) {
    // A collider whose box is not centred on the entity: the entity's position is its origin (here the
    // bottom of the box), and the box, not the origin, is what rests on the ground.
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    AddFloor(scene, physics);
    const EntityId body = NewEntity(scene, {1, 4, 2});
    RequireOk(physics.AddDynamicBody(body, Box(0.5f, 0.5f, -0.25f, 0.5f, 0.5f, 0.25f)));
    Run(physics, 300);
    const XMFLOAT3 position = PositionOf(scene, body);
    RequireNear(position.y, 0.0, kContactSkin, "the origin ends on the ground because the box extends 1 m above it");
    RequireNear(position.x, 1.0, 1e-6, "x unchanged");
    RequireNear(position.z, 2.0, 1e-6, "z unchanged");
    Require(RequireValue(physics.GetBody(body)).grounded, "grounded");
    // And the same box scaled and turned: the offset is carried through the entity's own transform.
    const EntityId turned = NewEntity(scene, {-3, 4, 0}, {2, 1, 1});
    RequireOk(physics.AddDynamicBody(turned, Box(0, 0.5f, 0, 0.5f, 0.5f, 0.5f)));
    Run(physics, 300);
    RequireNear(PositionOf(scene, turned).y, 0.0, kContactSkin, "the scaled box rests on its bottom face too");
}
HOLLOW_TEST(RemovingOneComponentLeavesTheOthersAlone) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    std::vector<EntityId> colliders;
    for (int i = 0; i < 5; ++i) {
        colliders.push_back(AddWall(scene, physics, {static_cast<float>(i * 5), 1, 0}, {1, 1, 1}));
    }
    std::vector<EntityId> bodies;
    for (int i = 0; i < 4; ++i) {
        bodies.push_back(AddBody(scene, physics, {static_cast<float>(i * 5), 3, 20}));
    }
    RequireOk(physics.Remove(colliders[2]));
    RequireOk(physics.Remove(bodies[1]));
    RequireEqual(physics.StaticColliderCount(), std::size_t{4}, "one collider fewer");
    RequireEqual(physics.DynamicBodyCount(), std::size_t{3}, "one body fewer");
    for (std::size_t i = 0; i < colliders.size(); ++i) {
        RequireEqual(physics.Contains(colliders[i]), i != 2, "only the removed collider is gone");
    }
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        RequireEqual(physics.Contains(bodies[i]), i != 1, "only the removed body is gone");
    }
    // The survivors still work: the body at x = 15 (index 3) falls and the removed one stays put.
    Run(physics, 20);
    Require(PositionOf(scene, bodies[3]).y < 3.0f, "a remaining body still falls");
    RequireNear(PositionOf(scene, bodies[1]).y, 3.0, 0.0, "the removed body is not simulated");
}

HOLLOW_TEST(WedgedBodiesAreCountedByThePhysicsWorld) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    AddWall(scene, physics, {-0.9f, 2, 0}, {0.5f, 10, 5});
    AddWall(scene, physics, {0.9f, 2, 0}, {0.5f, 10, 5});
    const EntityId trapped = NewEntity(scene, {0, 1, 0}, {1.2f, 1, 1}); // 1.2 wide in a 0.8 gap
    RequireOk(physics.AddDynamicBody(trapped, Box(0, 0, 0, 0.5f, 0.25f, 0.25f)));
    RequireEqual(physics.Stats().unresolvedPenetrations, std::uint64_t{0}, "nothing yet");
    Run(physics, 3);
    Require(physics.Stats().unresolvedPenetrations >= 3, "every step of a wedged body is reported");
}

// ================================================================================================
// The demo world (Game/DemoWorld.h): the layout the player sees, with the settling positions the
// README documents.
// ================================================================================================

struct DemoRun {
    Scene scene;
    PhysicsWorld physics;
    std::array<EntityId, demo::kPartCount> entities{};
    explicit DemoRun(const PhysicsSettings& settings = {}) : physics(scene, settings) {
        for (std::size_t i = 0; i < demo::kParts.size(); ++i) {
            entities[i] = RequireValue(demo::SpawnPart(scene, physics, demo::kParts[i]));
        }
    }
    EntityId Entity(std::string_view name) const {
        for (std::size_t i = 0; i < demo::kParts.size(); ++i) {
            if (name == demo::kParts[i].name) {
                return entities[i];
            }
        }
        throw TestFailure("no demo part named " + std::string(name));
    }
    BodyState Body(std::string_view name) { return RequireValue(physics.GetBody(Entity(name))); }
    Aabb WorldBox(std::string_view name) {
        for (std::size_t i = 0; i < demo::kParts.size(); ++i) {
            if (name == demo::kParts[i].name) {
                return WorldAabb(demo::kParts[i].collider, RequireValue(scene.WorldMatrix(entities[i])));
            }
        }
        throw TestFailure("no demo part named " + std::string(name));
    }
    void AdvanceSeconds(double seconds) {
        const int frames = static_cast<int>(std::lround(seconds * 60.0));
        for (int i = 0; i < frames; ++i) {
            RequireValue(physics.Advance(1.0 / 60.0));
        }
    }
};

HOLLOW_TEST(DemoWorldHasTheDocumentedShape) {
    DemoRun demoRun;
    std::size_t statics = 0, bodies = 0, ghosts = 0;
    for (const demo::Part& part : demo::kParts) {
        statics += part.role == demo::Role::Static ? 1 : 0;
        bodies += part.role == demo::Role::Dynamic ? 1 : 0;
        ghosts += part.role == demo::Role::None ? 1 : 0;
    }
    RequireEqual(statics, std::size_t{3}, "ground, crate and the solid platform collide");
    RequireEqual(bodies, std::size_t{5}, "five moving bodies");
    RequireEqual(ghosts, std::size_t{1}, "and one object that looks solid but has no collider");
    RequireEqual(demoRun.physics.StaticColliderCount(), statics, "colliders registered");
    RequireEqual(demoRun.physics.DynamicBodyCount(), bodies, "bodies registered");
    // The ground collider's top face is the visible plane at y = 0; the crate's top is at 1.5.
    RequireNear(demoRun.WorldBox("ground").center.y + demoRun.WorldBox("ground").halfExtents.y, 0.0, 1e-6, "ground surface");
    RequireNear(demoRun.WorldBox("centre crate").center.y + demoRun.WorldBox("centre crate").halfExtents.y,
        demo::kCrateTop, 1e-6, "crate top");
    RequireNear(demoRun.WorldBox("solid platform").center.y + demoRun.WorldBox("solid platform").halfExtents.y,
        demo::kPlatformTop, 1e-6, "platform top");
    // The ghost platform has exactly the solid platform's shape and size.
    RequireNear(demoRun.WorldBox("ghost platform").halfExtents.x, demoRun.WorldBox("solid platform").halfExtents.x, 0.0, "same width");
    RequireNear(demoRun.WorldBox("ghost platform").halfExtents.y, demoRun.WorldBox("solid platform").halfExtents.y, 0.0, "same height");
    Require(!demoRun.physics.Contains(demoRun.Entity("ghost platform")), "but no collider");
    Require(demoRun.physics.Contains(demoRun.Entity("solid platform")), "unlike the solid one");
}

HOLLOW_TEST(DemoBodiesSettleWhereTheReadmeSaysAndStayThere) {
    DemoRun demoRun;
    demoRun.AdvanceSeconds(2.0);
    const double tolerance = kContactSkin;
    RequireNear(demoRun.Body("body on the crate").position.y, demo::kRestOnCrate, tolerance, "on the crate");
    RequireNear(demoRun.Body("body on the solid platform").position.y, demo::kRestOnPlatform, tolerance, "on the solid platform");
    RequireNear(demoRun.Body("body over the ghost platform").position.y, demo::kRestOnGround, tolerance,
        "through the ghost platform, onto the ground");
    RequireNear(demoRun.Body("body on the ground").position.y, demo::kRestOnGround, tolerance, "on the ground");
    const BodyState slider = demoRun.Body("slider into the platform");
    RequireNear(slider.position.z, demo::kSliderStopZ, tolerance, "the slider stopped against the platform's side");
    RequireNear(slider.position.y, demo::kRestOnGround, tolerance, "still on the ground");
    RequireEqual(slider.velocity.z, 0.0f, "its forward velocity is gone");
    RequireNear(slider.position.x, -1.6, 1e-6, "and it never drifted sideways");

    // Everything is grounded and still, now and for the next eight seconds: no oscillation, no creep.
    std::array<XMFLOAT3, demo::kPartCount> settled{};
    for (std::size_t i = 0; i < demo::kParts.size(); ++i) {
        if (demo::kParts[i].role == demo::Role::Dynamic) {
            const BodyState state = RequireValue(demoRun.physics.GetBody(demoRun.entities[i]));
            Require(state.grounded, std::string(demo::kParts[i].name) + " is grounded after 2 s");
            RequireEqual(state.velocity.y, 0.0f, std::string(demo::kParts[i].name) + " has stopped falling");
            settled[i] = state.position;
        }
    }
    for (int second = 0; second < 8; ++second) {
        demoRun.AdvanceSeconds(1.0);
        for (std::size_t i = 0; i < demo::kParts.size(); ++i) {
            if (demo::kParts[i].role == demo::Role::Dynamic) {
                const BodyState state = RequireValue(demoRun.physics.GetBody(demoRun.entities[i]));
                Require(state.grounded, std::string(demo::kParts[i].name) + " stays grounded");
                RequireNear(state.position.y, settled[i].y, 1e-5, std::string(demo::kParts[i].name) + " does not sink or bounce");
                RequireNear(state.position.x, settled[i].x, 1e-5, std::string(demo::kParts[i].name) + " does not drift in x");
                RequireNear(state.position.z, settled[i].z, 1e-5, std::string(demo::kParts[i].name) + " does not drift in z");
            }
        }
    }
    RequireEqual(demoRun.physics.Stats().unresolvedPenetrations, std::uint64_t{0}, "nothing was ever wedged");
}

HOLLOW_TEST(DemoShowsCollisionAgainstGraphicInterpenetration) {
    DemoRun demoRun;
    demoRun.AdvanceSeconds(3.0);
    const Aabb solidBody = [&] {
        Transform t = RequireValue(demoRun.scene.GetTransform(demoRun.Entity("body on the solid platform")));
        return WorldAabb(demo::kCubeCollider, Matrix(LocalMatrix(t)));
    }();
    const Aabb ghostBody = [&] {
        Transform t = RequireValue(demoRun.scene.GetTransform(demoRun.Entity("body over the ghost platform")));
        return WorldAabb(demo::kCubeCollider, Matrix(LocalMatrix(t)));
    }();
    // Over the solid platform the body rests on top: the two shapes touch but share no volume.
    Require(Penetration(solidBody, demoRun.WorldBox("solid platform"), 1) <= kContactSkin,
        "the body on the solid platform is not inside it");
    // Over the ghost platform the body went straight through: its shape is plainly inside the
    // platform's, a graphic interpenetration the physics system knows nothing about.
    Require(Overlaps(ghostBody, demoRun.WorldBox("ghost platform")), "the body over the ghost platform sank into it");
    Require(Penetration(ghostBody, demoRun.WorldBox("ghost platform"), 1) > 0.2f, "by a clearly visible amount");
    Require(RequireValue(demoRun.physics.GetBody(demoRun.Entity("body over the ghost platform"))).position.y
        < RequireValue(demoRun.physics.GetBody(demoRun.Entity("body on the solid platform"))).position.y,
        "so it ends lower than the body that was held up");
}

HOLLOW_TEST(DemoRestartRepeatsTheSameFall) {
    DemoRun demoRun;
    demoRun.AdvanceSeconds(3.0);
    std::array<BodyState, demo::kPartCount> first{};
    for (std::size_t i = 0; i < demo::kParts.size(); ++i) {
        if (demo::kParts[i].role == demo::Role::Dynamic) {
            first[i] = RequireValue(demoRun.physics.GetBody(demoRun.entities[i]));
        }
    }
    // Restart: every body goes back to its start, with its starting velocity, and the second run
    // ends exactly where the first did.
    for (std::size_t i = 0; i < demo::kParts.size(); ++i) {
        if (demo::kParts[i].role == demo::Role::Dynamic) {
            RequireOk(demo::RestartBody(demoRun.physics, demoRun.entities[i], demo::kParts[i]));
            const BodyState restarted = RequireValue(demoRun.physics.GetBody(demoRun.entities[i]));
            RequireNear(restarted.position.y, demo::kParts[i].position.y, 0.0, "back at its start height");
            RequireNear(restarted.velocity.z, demo::kParts[i].velocity.z, 0.0, "with its starting velocity");
            RequireNear(RequireValue(demoRun.scene.GetTransform(demoRun.entities[i])).position.y, demo::kParts[i].position.y,
                0.0, "and the scene shows it there");
        }
    }
    demoRun.AdvanceSeconds(3.0);
    for (std::size_t i = 0; i < demo::kParts.size(); ++i) {
        if (demo::kParts[i].role == demo::Role::Dynamic) {
            const BodyState again = RequireValue(demoRun.physics.GetBody(demoRun.entities[i]));
            RequireNear(again.position.x, first[i].position.x, 1e-4, std::string(demo::kParts[i].name) + " x");
            RequireNear(again.position.y, first[i].position.y, 1e-4, std::string(demo::kParts[i].name) + " y");
            RequireNear(again.position.z, first[i].position.z, 1e-4, std::string(demo::kParts[i].name) + " z");
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    return hollow::test::RunAll("HollowPhysicsTests", argc, argv);
}
