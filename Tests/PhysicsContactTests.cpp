// PhysicsWorld on a Scene, the 0.13 features: collisions between bodies, materials (friction and bounce), kinematic
// bodies, published contacts, the pre-step callback, previous positions, order of processing, statistics.
// (The 0.12 behaviour of the same class is covered by PhysicsTests.cpp.)

#include "Engine/Physics/BodySolver.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/World/Scene.h"

#include "TestSupport.h"

#include <DirectXMath.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace hollow;
using namespace hollow::test;
using DirectX::XMFLOAT3;

constexpr double kStep = 1.0 / 64.0;
constexpr float kNaNf = std::numeric_limits<float>::quiet_NaN();

Aabb Box(float cx, float cy, float cz, float hx, float hy, float hz) {
    return Aabb{{cx, cy, cz}, {hx, hy, hz}};
}

PhysicsMaterial Material(float staticFriction, float dynamicFriction, float restitution) {
    return PhysicsMaterial{staticFriction, dynamicFriction, restitution};
}

PhysicsSettings TestSettings() {
    PhysicsSettings settings;
    settings.fixedStepSeconds = kStep;
    settings.maxStepsPerFrame = 100;
    return settings;
}

EntityId NewEntity(Scene& scene, XMFLOAT3 position) {
    EntityDesc description;
    description.transform.position = position;
    return RequireValue(scene.Create(description));
}

EntityId AddFloor(Scene& scene, PhysicsWorld& physics, PhysicsMaterial material = {}) {
    const EntityId id = NewEntity(scene, {0, -0.5f, 0});
    RequireOk(physics.AddStaticCollider(id, Box(0, 0, 0, 50, 0.5f, 50), material));
    return id;
}

EntityId AddWall(Scene& scene, PhysicsWorld& physics, XMFLOAT3 center, XMFLOAT3 half) {
    const EntityId id = NewEntity(scene, center);
    RequireOk(physics.AddStaticCollider(id, Box(0, 0, 0, half.x, half.y, half.z)));
    return id;
}

EntityId AddBody(Scene& scene, PhysicsWorld& physics, XMFLOAT3 position, float half = 0.3f, DynamicBodyDesc desc = {}) {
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

XMFLOAT3 PositionOf(Scene& scene, EntityId id) {
    return RequireValue(scene.GetTransform(id)).position;
}

// ================================================================================================
// Components: materials, kinds, masses
// ================================================================================================

HOLLOW_TEST(MaterialsAndBodyKindsAreValidatedAndReadBack) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    const EntityId a = NewEntity(scene, {0, 0, 0});
    const EntityId b = NewEntity(scene, {2, 0, 0});
    const Aabb unit = Box(0, 0, 0, 0.5f, 0.5f, 0.5f);

    RequireError(physics.AddStaticCollider(a, unit, Material(0.3f, 0.5f, 0.0f)), ErrorCode::OutOfRange, "Friction");
    RequireError(physics.AddStaticCollider(a, unit, Material(0.5f, 0.3f, 1.5f)), ErrorCode::OutOfRange, "Restitution");
    RequireError(physics.AddStaticCollider(a, unit, Material(kNaNf, 0.3f, 0.0f)), ErrorCode::InvalidArgument, "finite");
    Require(!physics.Contains(a), "a collider with a bad material was not added");

    DynamicBodyDesc desc;
    desc.material = Material(0.6f, 0.4f, 0.3f);
    desc.mass = 3.0f;
    RequireOk(physics.AddDynamicBody(b, unit, desc));
    const BodyState state = RequireValue(physics.GetBody(b));
    RequireEqual(state.material.staticFriction, 0.6f, "static friction is read back");
    RequireEqual(state.material.dynamicFriction, 0.4f, "dynamic friction");
    RequireEqual(state.material.restitution, 0.3f, "restitution");
    RequireNear(state.mass, 3.0, 0.0, "mass");
    Require(state.type == BodyType::Dynamic, "a dynamic body by default");

    const EntityId c = NewEntity(scene, {4, 0, 0});
    desc = {};
    desc.material = Material(0.5f, 0.6f, 0.0f);
    RequireError(physics.AddDynamicBody(c, unit, desc), ErrorCode::OutOfRange, "Friction");
    desc = {};
    desc.type = static_cast<BodyType>(7);
    RequireError(physics.AddDynamicBody(c, unit, desc), ErrorCode::InvalidArgument, "body type");
    desc.type = BodyType::Kinematic;
    RequireOk(physics.AddDynamicBody(c, unit, desc));
    Require(RequireValue(physics.GetBody(c)).type == BodyType::Kinematic, "a kinematic body reads back as one");
    RequireError(physics.ApplyImpulse(c, {1, 0, 0}), ErrorCode::InvalidArgument, "kinematic");
    RequireOk(physics.SetVelocity(c, {1, 0, 0}));
}

HOLLOW_TEST(MassIsBoundedBelowSoThatTheInverseStaysFinite) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    const Aabb unit = Box(0, 0, 0, 0.5f, 0.5f, 0.5f);
    DynamicBodyDesc desc;
    desc.mass = kMinBodyMass;
    RequireOk(physics.AddDynamicBody(NewEntity(scene, {0, 0, 0}), unit, desc));
    desc.mass = kMaxBodyMass;
    RequireOk(physics.AddDynamicBody(NewEntity(scene, {3, 0, 0}), unit, desc));
    for (const float mass : {kMinBodyMass * 0.5f, 1.0e-30f, 1.0e-39f, 0.0f}) {
        desc.mass = mass;
        RequireError(physics.AddDynamicBody(NewEntity(scene, {6, 0, 0}), unit, desc), ErrorCode::InvalidArgument, "mass");
    }
}

// ================================================================================================
// Collisions between bodies, bounce and friction through the world
// ================================================================================================

HOLLOW_TEST(BodiesPileUpOnEachOtherAndStayQuiet) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    AddFloor(scene, physics);
    std::array<EntityId, 4> pile{};
    for (std::size_t i = 0; i < pile.size(); ++i) {
        pile[i] = AddBody(scene, physics, {0.02f * static_cast<float>(i), 1.0f + 1.5f * static_cast<float>(i), 0});
    }
    Run(physics, 400);
    for (std::size_t i = 0; i < pile.size(); ++i) {
        const BodyState state = RequireValue(physics.GetBody(pile[i]));
        RequireNear(state.position.y, 0.3 + 0.6 * static_cast<double>(i), 2e-3, "box " + std::to_string(i) + " rests on the one below");
        Require(state.grounded, "supported");
        Require(std::abs(state.velocity.y) < 1e-3f, "and quiet");
    }
    RequireEqual(physics.Stats().unresolvedPenetrations, std::uint64_t{0}, "nothing was ever wedged");
}

HOLLOW_TEST(RestitutionAndFrictionActThroughTheWorld) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    AddFloor(scene, physics, Material(0.5f, 0.5f, 0.6f));

    DynamicBodyDesc bouncy;
    bouncy.material = Material(0.5f, 0.5f, 0.6f);
    const EntityId ball = AddBody(scene, physics, {-3, 5.3f, 0}, 0.3f, bouncy);
    DynamicBodyDesc slider;
    slider.material = Material(0.5f, 0.5f, 0.0f);
    slider.velocity = {5, 0, 0};
    const EntityId box = AddBody(scene, physics, {0, 0.3f, 5}, 0.3f, slider);

    float rebound = 0.0f;
    float apex = 0.0f;
    bool rising = false;
    for (int step = 0; step < 64 * 4; ++step) {
        Run(physics, 1);
        const BodyState state = RequireValue(physics.GetBody(ball));
        if (state.velocity.y > 1.0f) {
            rising = true;
        }
        if (rising) {
            rebound = std::max(rebound, state.velocity.y);
            apex = std::max(apex, state.position.y - 0.3f);
            if (state.velocity.y < 0.0f) {
                break;
            }
        }
    }
    RequireNear(rebound, 0.6 * std::sqrt(2.0 * 9.81 * 5.0), 0.3, "the ball leaves at restitution * impact speed");
    RequireNear(apex, 0.36 * 5.0, 0.25, "and rises to restitution squared of the drop height");

    Run(physics, 64 * 3);
    const BodyState stopped = RequireValue(physics.GetBody(box));
    RequireNear(stopped.velocity.x, 0.0, 1e-6, "the sliding box has stopped");
    RequireNear(stopped.position.x, 25.0 / (2.0 * 0.5 * 9.81), 0.1, "after v^2 / (2 mu g)");
}

HOLLOW_TEST(StaticColliderMaterialsDecideHowMuchAnObjectSlides) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    AddFloor(scene, physics, Material(0.0f, 0.0f, 0.0f));
    const EntityId rough = NewEntity(scene, {0, 0.5f, 20});
    RequireOk(physics.AddStaticCollider(rough, Box(0, 0, 0, 4, 0.5f, 4), Material(1.0f, 1.0f, 0.0f))); // a rough patch
    DynamicBodyDesc desc;
    desc.material = Material(1.0f, 1.0f, 0.0f);
    desc.velocity = {0, 0, 4};
    const EntityId onSmooth = AddBody(scene, physics, {-10, 0.3f, 0}, 0.3f, desc);
    desc.velocity = {4, 0, 0};
    const EntityId onRough = AddBody(scene, physics, {-2, 1.3f, 20}, 0.3f, desc);
    Run(physics, 64 * 2);
    RequireNear(RequireValue(physics.GetBody(onSmooth)).velocity.z, 4.0, 1e-4, "no friction on the smooth floor");
    RequireNear(RequireValue(physics.GetBody(onRough)).velocity.x, 0.0, 1e-4, "friction 1 stops the other one");
}

// ================================================================================================
// Kinematic bodies
// ================================================================================================

HOLLOW_TEST(AKinematicBodyIsDrivenByTheCallbackPushesCratesAndStopsAtWalls) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    AddFloor(scene, physics);
    AddWall(scene, physics, {10, 2, 0}, {0.5f, 2, 5});
    DynamicBodyDesc kinematic;
    kinematic.type = BodyType::Kinematic;
    const EntityId player = AddBody(scene, physics, {0, 0.5f, 0}, 0.5f, kinematic);
    DynamicBodyDesc crateDesc;
    crateDesc.mass = 2.0f;
    const EntityId crate = AddBody(scene, physics, {3, 0.5f, 0}, 0.5f, crateDesc);

    int calls = 0;
    const PreStepCallback drive = [&](double dt) {
        ++calls;
        RequireNear(dt, kStep, 1e-12, "the callback gets the step length");
        RequireOk(physics.SetVelocity(player, {3, 0, 0}));
    };
    for (int frame = 0; frame < 64 * 5; ++frame) {
        RequireValue(physics.Advance(kStep, drive));
    }
    RequireEqual(calls, 64 * 5, "one call per step");
    const BodyState state = RequireValue(physics.GetBody(player));
    Require(state.grounded, "a kinematic body on the floor is grounded");
    RequireNear(state.position.y, 0.5, 2e-4, "it does not fall: no gravity for a kinematic body");
    Require(state.position.x < 10.0f - 0.5f - 0.5f + 2e-4f, "it stopped at the wall (or at the crate pinned there)");
    Require(PositionOf(scene, crate).x > 3.0f, "the crate was pushed ahead");
    Require(PositionOf(scene, crate).x + 0.5f <= 9.5f + 2e-4f, "but never into the wall");
}

HOLLOW_TEST(ADynamicBodySqueezedAgainstAWallByAKinematicBodyIsCountedNotTeleported) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    AddWall(scene, physics, {5, 5, 0}, {0.5f, 5, 5});
    PhysicsSettings noGravity = TestSettings();
    DynamicBodyDesc kinematic;
    kinematic.type = BodyType::Kinematic;
    kinematic.velocity = {6, 0, 0};
    AddBody(scene, physics, {0, 5, 0}, 0.5f, kinematic);
    DynamicBodyDesc floating;
    floating.gravityScale = 0.0f;
    const EntityId crate = AddBody(scene, physics, {3.8f, 5, 0}, 0.5f, floating);
    for (int step = 0; step < 100; ++step) {
        Run(physics, 1);
        Require(PositionOf(scene, crate).x + 0.5f <= 4.5f + 2e-4f, "the crate stays on this side of the wall");
    }
    Require(physics.Stats().unresolvedPenetrations > 0, "the squeeze is reported");
    (void)noGravity;
}

// ================================================================================================
// Published contacts
// ================================================================================================

HOLLOW_TEST(ContactsExposeBodiesNormalPointPenetrationAndImpulse) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    RequireEqual(physics.Contacts().size(), std::size_t{0}, "no contacts before the first step");
    const EntityId floor = AddFloor(scene, physics);
    const EntityId lower = AddBody(scene, physics, {0, 0.3f, 0});
    const EntityId upper = AddBody(scene, physics, {0, 0.9f, 0});
    Run(physics, 100);
    const std::span<const ContactInfo> contacts = physics.Contacts();
    RequireEqual(contacts.size(), std::size_t{2}, "lower-upper and lower-floor");
    const ContactInfo& pair = contacts[0];
    const ContactInfo& ground = contacts[1];
    Require(pair.a == lower && pair.b == upper && !pair.bIsStatic, "the body pair comes first, in canonical order");
    Require(ground.a == lower && ground.b == floor && ground.bIsStatic, "then the static contact of the same body");
    RequireNear(pair.normal.y, 1.0, 0.0, "the upper body is above the lower one");
    RequireNear(ground.normal.y, -1.0, 0.0, "the floor is below the lower one");
    RequireNear(pair.point.y, 0.6, 2e-4, "the contact point is on the shared face");
    RequireNear(ground.point.y, 0.0, 2e-4, "also on the floor");
    Require(pair.penetration <= kContactSkin && pair.penetration >= -kContactSkin, "touching within the skin");
    RequireNear(pair.normalImpulse, 9.81 * kStep, 1e-4, "the upper body's weight for one step");
    RequireNear(ground.normalImpulse, 2.0 * 9.81 * kStep, 2e-4, "both bodies' weight for one step");

    RequireOk(physics.Remove(lower));
    RequireEqual(physics.Contacts().size(), std::size_t{0}, "removing a body drops the contacts that may name it");
}

HOLLOW_TEST(ContactsNeverNameDestroyedEntities) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    AddFloor(scene, physics);
    const EntityId lower = AddBody(scene, physics, {0, 0.3f, 0});
    AddBody(scene, physics, {0, 0.9f, 0});
    Run(physics, 60);
    RequireEqual(physics.Contacts().size(), std::size_t{2}, "two contacts");
    RequireOk(scene.Destroy(lower));
    Run(physics, 1);
    for (const ContactInfo& contact : physics.Contacts()) {
        Require(scene.IsAlive(contact.a) && scene.IsAlive(contact.b), "every entity named by a contact is alive");
    }
}

HOLLOW_TEST(ContactsOfTheLatestStepSurviveAnAdvanceThatRunsNoStep) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    AddFloor(scene, physics);
    AddBody(scene, physics, {0, 0.3f, 0});
    Run(physics, 30);
    const std::size_t before = physics.Contacts().size();
    Require(before > 0, "there is a contact");
    const AdvanceReport report = RequireValue(physics.Advance(kStep * 0.25));
    RequireEqual(report.steps, 0, "a quarter step runs no step");
    RequireEqual(physics.Contacts().size(), before, "the contacts are the ones of the last step that ran");
}

// ================================================================================================
// The pre-step callback and previous positions
// ================================================================================================

HOLLOW_TEST(TheCallbackRunsOncePerStepBeforeItAndMayNotReenterAdvance) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    DynamicBodyDesc kinematic;
    kinematic.type = BodyType::Kinematic;
    const EntityId mover = AddBody(scene, physics, {0, 0, 0}, 0.5f, kinematic);

    std::vector<float> seenAtCall;
    const PreStepCallback callback = [&](double) {
        seenAtCall.push_back(RequireValue(physics.GetBody(mover)).position.x);
        RequireOk(physics.SetVelocity(mover, {static_cast<float>(seenAtCall.size()), 0, 0}));
    };
    const AdvanceReport report = RequireValue(physics.Advance(kStep * 3.5, callback));
    RequireEqual(report.steps, 3, "three steps");
    RequireEqual(seenAtCall.size(), std::size_t{3}, "three calls");
    RequireNear(seenAtCall[0], 0.0, 0.0, "the first call sees the position before the first step");
    RequireNear(seenAtCall[1], 1.0 * kStep, 1e-6, "the velocity set in call n is the velocity of step n");
    RequireNear(seenAtCall[2], 3.0 * kStep, 1e-6, "1 then 2 units per second");
    RequireNear(RequireValue(physics.GetBody(mover)).position.x, 6.0 * kStep, 1e-6, "and 3 for the third step");

    const PreStepCallback reenter = [&](double) {
        RequireError(physics.Advance(kStep), ErrorCode::InvalidArgument, "callback");
    };
    RequireValue(physics.Advance(kStep, reenter));

    const PreStepCallback thrower = [](double) { throw std::runtime_error("from the callback"); };
    RequireThrows<std::runtime_error>([&] { static_cast<void>(physics.Advance(kStep, thrower)); }, "the exception reaches the caller");
    RequireValue(physics.Advance(kStep)); // and the world is still usable
}

HOLLOW_TEST(InterpolatedPositionUsesPreviousAndCurrentWithoutChangingState) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    DynamicBodyDesc moving;
    moving.gravityScale = 0.0f;
    moving.velocity = {4, 0, 0};
    const EntityId body = AddBody(scene, physics, {2, 5, 0}, 0.3f, moving);
    Run(physics, 1);
    const BodyState before = RequireValue(physics.GetBody(body));
    const XMFLOAT3 middle = RequireValue(physics.InterpolatedPosition(body, 0.5));
    RequireNear(middle.x, (before.previousPosition.x + before.position.x) * 0.5, 1e-6,
        "interpolation is halfway between fixed-step endpoints");
    const BodyState after = RequireValue(physics.GetBody(body));
    RequireNear(after.position.x, before.position.x, 0.0, "interpolation does not mutate the body");
    RequireError(physics.InterpolatedPosition(body, -0.1), ErrorCode::InvalidArgument, "alpha");
    RequireError(physics.InterpolatedPosition(body, 1.1), ErrorCode::InvalidArgument, "alpha");
}

HOLLOW_TEST(PhysicsTopologyCannotChangeInsideThePreStepCallback) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    const EntityId body = AddBody(scene, physics, {0, 2, 0});
    const EntityId extra = NewEntity(scene, {4, 2, 0});
    bool checked = false;
    const PreStepCallback callback = [&](double) {
        RequireError(physics.AddStaticCollider(extra, Box(0, 0, 0, 1, 1, 1)),
            ErrorCode::InvalidArgument, "during Advance");
        RequireError(physics.Remove(body), ErrorCode::InvalidArgument, "during Advance");
        checked = true;
    };
    RequireValue(physics.Advance(kStep, callback));
    Require(checked, "the callback ran");
    Require(physics.Contains(body), "the body was not removed during the step");
    Require(!physics.Contains(extra), "the deferred collider was not added during the step");
}

HOLLOW_TEST(PreviousPositionIsTheStartOfTheLatestStep) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    DynamicBodyDesc moving;
    moving.gravityScale = 0.0f;
    moving.velocity = {2, 0, 0};
    const EntityId body = AddBody(scene, physics, {1, 5, 0}, 0.3f, moving);
    BodyState state = RequireValue(physics.GetBody(body));
    RequireNear(state.previousPosition.x, 1.0, 0.0, "before the first step the previous position is the position");
    Run(physics, 1);
    state = RequireValue(physics.GetBody(body));
    RequireNear(state.previousPosition.x, 1.0, 0.0, "after one step: where the step began");
    RequireNear(state.position.x, 1.0 + 2.0 * kStep, 1e-6, "and the body has moved");
    Run(physics, 1);
    state = RequireValue(physics.GetBody(body));
    RequireNear(state.previousPosition.x, 1.0 + 2.0 * kStep, 1e-6, "after two steps");
    RequireOk(physics.Teleport(body, {7, 5, 0}));
    state = RequireValue(physics.GetBody(body));
    RequireNear(state.previousPosition.x, 7.0, 0.0, "a teleport is a jump, not a movement to interpolate");
}

// ================================================================================================
// Order of processing, statistics, determinism
// ================================================================================================

// Four boxes dropped in a pile, created in the order given by `order`, in a scene whose slots were churned first.
std::vector<float> PileTrace(bool churnSlots) {
    Scene scene;
    if (churnSlots) {
        // Free the slots so that the next entities get indices in the opposite order to their creation.
        const EntityId x = NewEntity(scene, {0, 0, 0});
        const EntityId y = NewEntity(scene, {0, 0, 0});
        const EntityId z = NewEntity(scene, {0, 0, 0});
        const EntityId w = NewEntity(scene, {0, 0, 0});
        RequireOk(scene.Destroy(x));
        RequireOk(scene.Destroy(y));
        RequireOk(scene.Destroy(z));
        RequireOk(scene.Destroy(w));
    }
    PhysicsWorld physics(scene, TestSettings());
    AddFloor(scene, physics, Material(0.5f, 0.4f, 0.2f));
    DynamicBodyDesc desc;
    desc.material = Material(0.5f, 0.4f, 0.2f);
    std::vector<EntityId> boxes;
    for (int i = 0; i < 4; ++i) {
        desc.mass = 1.0f + static_cast<float>(i);
        desc.velocity = {0.3f * static_cast<float>(i), 0, 0.1f};
        boxes.push_back(AddBody(scene, physics, {0.1f * static_cast<float>(i), 1.0f + 0.9f * static_cast<float>(i), 0}, 0.4f, desc));
    }
    std::vector<float> trace;
    for (int step = 0; step < 200; ++step) {
        Run(physics, 1);
        for (const EntityId id : boxes) {
            const BodyState state = RequireValue(physics.GetBody(id));
            trace.insert(trace.end(), {state.position.x, state.position.y, state.position.z, state.velocity.x, state.velocity.y, state.velocity.z});
        }
    }
    return trace;
}

HOLLOW_TEST(TheSimulationDependsOnTheOrderOfCreationNotOnEntityIndices) {
    const std::vector<float> plain = PileTrace(false);
    const std::vector<float> churned = PileTrace(true);
    Require(plain.size() == churned.size() && std::memcmp(plain.data(), churned.data(), plain.size() * sizeof(float)) == 0,
        "the same components added in the same order behave identically whatever the scene's slot history");
}

HOLLOW_TEST(StatisticsCountContactsPairsAndTheStaticSweep) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    AddFloor(scene, physics);
    DynamicBodyDesc falling;
    falling.velocity = {0, -20, 0};
    AddBody(scene, physics, {0, 3, 0}, 0.3f, falling);
    AddBody(scene, physics, {5, 0.3f, 0});
    const PhysicsStats before = physics.Stats();
    RequireEqual(before.steps, std::uint64_t{0}, "nothing simulated yet");
    const AdvanceReport report = Run(physics, 60);
    const PhysicsStats stats = physics.Stats();
    RequireEqual(stats.steps, std::uint64_t{60}, "sixty steps");
    Require(stats.candidatePairs > 0 && stats.contactsSolved > 0, "pairs and contacts were counted");
    Require(stats.speculativeContacts > 0, "the fast body met the floor through a speculative contact");
    Require(stats.speculativeContacts <= stats.contactsSolved, "a subset of the contacts");
    RequireEqual(stats.sanitizedBodies, std::uint64_t{0}, "nothing needed repair");
    RequireEqual(report.steps, 1, "the last call ran a step");
    Require(report.contactsSolved > 0, "the report of a call counts its contacts");
}

HOLLOW_TEST(AWorldWithBodiesCollidingAndRestingIsDeterministic) {
    const auto run = [] {
        Scene scene;
        PhysicsWorld physics(scene, TestSettings());
        AddFloor(scene, physics, Material(0.6f, 0.4f, 0.3f));
        AddWall(scene, physics, {6, 2, 0}, {0.5f, 2, 6});
        std::vector<EntityId> bodies;
        for (int i = 0; i < 8; ++i) {
            DynamicBodyDesc desc;
            desc.mass = 0.5f + static_cast<float>(i % 3);
            desc.material = Material(0.6f, 0.4f, 0.3f);
            desc.velocity = {2.0f + static_cast<float>(i), 0, 0.5f * static_cast<float>(i % 2)};
            bodies.push_back(AddBody(scene, physics, {-3.0f + 0.9f * static_cast<float>(i), 0.4f + 0.5f * static_cast<float>(i), 0.1f * static_cast<float>(i)}, 0.35f, desc));
        }
        std::vector<float> trace;
        for (int step = 0; step < 300; ++step) {
            Run(physics, 1);
            for (const EntityId id : bodies) {
                const BodyState state = RequireValue(physics.GetBody(id));
                trace.insert(trace.end(), {state.position.x, state.position.y, state.position.z, state.velocity.x, state.velocity.y, state.velocity.z});
            }
            for (const ContactInfo& contact : physics.Contacts()) {
                trace.push_back(contact.normalImpulse);
            }
        }
        return trace;
    };
    const std::vector<float> first = run();
    const std::vector<float> second = run();
    Require(first.size() == second.size() && std::memcmp(first.data(), second.data(), first.size() * sizeof(float)) == 0,
        "two identical worlds agree bit for bit, contacts included");
}

HOLLOW_TEST(ATeleportIntoGeometryIsResolvedWithoutPassingThroughStaticBoxes) {
    Scene scene;
    PhysicsWorld physics(scene, TestSettings());
    AddFloor(scene, physics);
    const EntityId body = AddBody(scene, physics, {0, 0.3f, 0}, 0.3f);
    Run(physics, 10);
    RequireOk(physics.Teleport(body, {0, -0.1f, 0})); // 0.4 into the floor
    Run(physics, 5);
    const BodyState state = RequireValue(physics.GetBody(body));
    RequireNear(state.position.y, 0.3, 1e-3, "pushed back out on top of the floor");
    Require(state.grounded, "and standing on it");
}

} // namespace

int main(int argc, char** argv) {
    return hollow::test::RunAll("HollowPhysicsContactTests", argc, argv);
}
