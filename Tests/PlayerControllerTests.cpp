#include "Game/PlayerController.h"
#include "TestSupport.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace {

using namespace hollow;
using namespace hollow::game;
using namespace hollow::test;
using DirectX::XMFLOAT3;

constexpr double kStep = 1.0 / 60.0;

struct World {
    Scene scene;
    PhysicsWorld physics{scene};
    PlayerController player{scene, physics, {0.0f, 0.9f, 0.0f}};

    World() { AddStatic({0.0f, -0.5f, 0.0f}, {50.0f, 0.5f, 50.0f}); }

    void AddStatic(XMFLOAT3 position, XMFLOAT3 halfExtents) {
        EntityDesc description;
        description.transform.position = position;
        const EntityId entity = RequireValue(scene.Create(description));
        RequireOk(physics.AddStaticCollider(entity, Aabb{{}, halfExtents}));
    }

    BodyState Body() { return RequireValue(player.Body()); }

    void Run(int frames, double frameSeconds = kStep, float forward = 0.0f,
            float right = 0.0f, float yaw = 0.0f) {
        for (int i = 0; i < frames; ++i) {
            static_cast<void>(RequireValue(player.Update(frameSeconds, forward, right, yaw, false)));
        }
    }
};

HOLLOW_TEST(PlayerController_FallsToTheVisibleFloorAndRemainsGrounded) {
    World world;
    RequireEqual(world.Body().type, BodyType::Kinematic, "the player uses the engine kinematic path");
    RequireOk(world.player.Teleport({0.0f, 4.0f, 0.0f}));
    world.Run(120);
    RequireNear(world.Body().position.y, 0.9, 0.002, "feet rest on the floor");
    Require(world.Body().grounded, "the physics support contact grounds the player");
    const float settled = world.Body().position.y;
    world.Run(120);
    RequireNear(world.Body().position.y, settled, 0.0001, "standing still does not sink or bounce");
}

HOLLOW_TEST(PlayerController_StopsAtWallsAndSlidesAlongTheirSurface) {
    World world;
    world.AddStatic({1.0f, 2.0f, 0.0f}, {0.1f, 2.0f, 20.0f});
    world.Run(120, kStep, 1.0f, 1.0f);
    const BodyState body = world.Body();
    RequireNear(body.position.x, 0.6, 0.002, "player radius keeps its centre outside the wall");
    RequireNear(body.position.z, 7.0 / std::sqrt(2.0), 0.002, "blocked diagonal movement slides along z");
    RequireNear(body.position.y, 0.9, 0.002, "wall sliding does not lift the player");
}

HOLLOW_TEST(PlayerController_DiagonalSpeedIsNormalizedAndMovementFollowsYaw) {
    World world;
    world.Run(60, kStep, 1.0f, 1.0f);
    const BodyState diagonal = world.Body();
    RequireNear(std::hypot(diagonal.position.x, diagonal.position.z), 3.5, 0.002,
        "diagonal travel has the same walk speed");
    RequireOk(world.player.Teleport({0.0f, 0.9f, 0.0f}));
    world.Run(60, kStep, 1.0f, 0.0f, std::numbers::pi_v<float> / 2.0f);
    RequireNear(world.Body().position.x, 3.5, 0.002, "quarter-turn yaw faces +x");
    RequireNear(world.Body().position.z, 0.0, 0.002, "forward follows the facing direction");
}

HOLLOW_TEST(PlayerController_TravelIsIndependentOfRenderedFrameRate) {
    World at30;
    World at60;
    World at144;
    at30.Run(90, 1.0 / 30.0, 1.0f);
    at60.Run(180, 1.0 / 60.0, 1.0f);
    at144.Run(432, 1.0 / 144.0, 1.0f);
    // The accumulator may retain one final step due to floating-point addition of frame times.
    const double oneStepTravel = PlayerController::kWalkSpeed * kStep + 0.0001;
    RequireNear(at30.Body().position.z, 10.5, oneStepTravel, "30 fps simulates three seconds");
    RequireNear(at60.Body().position.z, at30.Body().position.z, oneStepTravel, "60 fps has the same travel");
    RequireNear(at144.Body().position.z, at30.Body().position.z, oneStepTravel, "144 fps has the same travel");
    RequireNear(at144.Body().position.y, at30.Body().position.y, 0.0001, "ground support is frame-rate independent");
}

HOLLOW_TEST(PlayerController_JumpIsConsumedOnceAndAirbornePressDoesNotRepeatOnLanding) {
    World world;
    world.Run(2);
    static_cast<void>(RequireValue(world.player.Update(kStep, 0, 0, 0, true)));
    Require(world.Body().position.y > 0.95f, "press edge launches a grounded player");
    world.Run(9);
    static_cast<void>(RequireValue(world.player.Update(kStep, 0, 0, 0, true)));
    world.Run(100);
    Require(world.Body().grounded, "player lands after the jump");
    RequireNear(world.Body().position.y, 0.9, 0.002, "an airborne edge is not queued until landing");
    world.Run(90);
    RequireNear(world.Body().position.y, 0.9, 0.002, "no new press means no repeated jump");
}

HOLLOW_TEST(PlayerController_BuffersJumpAcrossFramesWithoutAPhysicsStep) {
    World world;
    world.Run(2);
    const AdvanceReport pending = RequireValue(world.player.Update(kStep / 4.0, 0, 0, 0, true));
    RequireEqual(pending.steps, 0, "a short frame does not advance physics");
    const AdvanceReport consumed = RequireValue(world.player.Update(kStep * 3.0 / 4.0, 0, 0, 0, false));
    RequireEqual(consumed.steps, 1, "the accumulated short frames produce one step");
    Require(world.Body().position.y > 0.95f, "the pending jump survives until that step");
}

HOLLOW_TEST(PlayerController_CeilingStopsTheJumpAndAllowsImmediateDescent) {
    World world;
    // Ceiling underside is 2.05: the standing player's head is 1.8, leaving 25 cm of clearance.
    world.AddStatic({0.0f, 2.25f, 0.0f}, {4.0f, 0.2f, 4.0f});
    world.Run(2);
    static_cast<void>(RequireValue(world.player.Update(kStep, 0, 0, 0, true)));
    float maximumY = world.Body().position.y;
    for (int i = 0; i < 20; ++i) {
        world.Run(1);
        maximumY = std::max(maximumY, world.Body().position.y);
    }
    Require(maximumY > 1.1f, "the player actually reached the ceiling");
    Require(maximumY <= 1.152f, "the player's head cannot pass through the ceiling");
    RequireNear(world.Body().position.y, 0.9, 0.002, "ceiling contact cancels upward speed and the player lands promptly");
}

HOLLOW_TEST(PlayerController_TeleportClearsVelocityAndPendingJumpWithoutUsingOldGrounding) {
    World world;
    world.Run(2);
    static_cast<void>(RequireValue(world.player.Update(0.0, 1, 0, 0, true)));
    RequireOk(world.player.Teleport({5.0f, 4.0f, 2.0f}));
    const BodyState teleported = world.Body();
    RequireNear(teleported.position.x, 5.0, 0, "teleport updates the body immediately");
    RequireNear(teleported.previousPosition.y, 4.0, 0, "interpolation history resets at teleport");
    RequireNear(teleported.velocity.x, 0, 0, "teleport clears horizontal velocity");
    RequireNear(teleported.velocity.y, 0, 0, "teleport clears vertical velocity");
    static_cast<void>(RequireValue(world.player.Update(kStep, 0, 0, 0, true)));
    Require(world.Body().position.y < 4.0f, "stale ground contact cannot launch a midair jump");
    world.Run(120);
    RequireNear(world.Body().position.x, 5.0, 0.0001, "previous movement does not continue after teleport");
    RequireNear(world.Body().position.y, 0.9, 0.002, "teleported player falls and settles normally");
}

HOLLOW_TEST(PlayerController_RejectsInvalidInputWithoutMovingOrQueueingAJump) {
    World world;
    world.Run(2);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    RequireError(world.player.Update(kStep, nan, 0, 0, true), ErrorCode::InvalidArgument, "finite");
    RequireError(world.player.Update(-1.0, 0, 0, 0, true), ErrorCode::InvalidArgument, "time");
    RequireError(world.player.Teleport({0, nan, 0}), ErrorCode::InvalidArgument, "finite");
    world.Run(2);
    RequireNear(world.Body().position.y, 0.9, 0.002, "rejected updates do not leave a jump pending");
    RequireNear(world.Body().position.z, 0, 0, "rejected updates do not move the player");
}

} // namespace

int main(int argc, char** argv) {
    return hollow::test::RunAll("HollowPlayerControllerTests", argc, argv);
}
