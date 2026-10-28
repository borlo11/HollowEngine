#pragma once

#include "Engine/Core/Result.h"
#include "Engine/Physics/Aabb.h"
#include "Engine/Physics/CollisionFilter.h"
#include "Engine/Physics/ContactSolver.h"
#include "Engine/Physics/FixedStep.h"
#include "Engine/Physics/PhysicsMaterial.h"
#include "Engine/World/Scene.h"

#include <DirectXMath.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace hollow {

struct PhysicsSettings {
    // Length of one simulation step in seconds, 1 ms .. 100 ms.
    double fixedStepSeconds = 1.0 / 60.0;
    // Upper bound on the steps simulated in one Advance (1 .. FixedStepAccumulator::kMaxStepsLimit).
    // Time beyond that is discarded and reported (see FixedStepAccumulator).
    int maxStepsPerFrame = 5;
    // World acceleration in units per second squared (default: 9.81 m/s^2 downward). Every component
    // must be finite and within +/- 1000.
    DirectX::XMFLOAT3 gravity{0.0f, -9.81f, 0.0f};
    // The contact solver: velocity iterations, depenetration passes and the restitution threshold
    // (see ContactSolver.h). Every loop of a step is bounded by these.
    SolverSettings solver;
};

enum class BodyType {
    // Has a mass, falls under gravity, is pushed by contacts and pushes other dynamic bodies.
    Dynamic,
    // Moved only by the velocity the game sets (no gravity, never pushed): the kind of body a player
    // controller drives. It is stopped by static colliders but not by dynamic bodies, which it pushes
    // aside (a dynamic body squeezed between it and a wall cannot get out of the way: it ends up
    // overlapping, which is counted in PhysicsStats::unresolvedPairs).
    Kinematic,
};

// A body that moves under the physics system.
struct DynamicBodyDesc {
    // Mass in kilograms, finite and in [kMinBodyMass, kMaxBodyMass]; the inverse mass shares impulses and
    // positional corrections between bodies in contact, and ApplyImpulse changes the velocity by
    // impulse / mass. Validated for a kinematic body too, but unused there (its inverse mass is zero).
    // Only the ratio of the masses of two bodies in contact matters. The solver is accurate for ratios up
    // to about 1000 : 1 between two bodies and about 10 : 1 within a stack (see ContactSolver.h).
    float mass = 1.0f;
    DirectX::XMFLOAT3 velocity{0.0f, 0.0f, 0.0f};
    // Multiplies the world gravity for this body (0 = floats, 1 = normal, negative = rises),
    // finite and within +/- 100. Ignored for a kinematic body.
    float gravityScale = 1.0f;
    BodyType type = BodyType::Dynamic;
    // Friction and bounce (see PhysicsMaterial.h). The default has neither, as in 0.12.
    PhysicsMaterial material;
    CollisionFilter filter;
    bool sensor = false;
};

inline constexpr float kMinBodyMass = 1.0e-6f;
inline constexpr float kMaxBodyMass = 1.0e9f;
inline constexpr float kMaxBodySpeed = 1.0e4f;
inline constexpr float kMaxGravityScale = 100.0f;
inline constexpr float kMaxGravity = 1000.0f;

// Read-only view of a body.
struct BodyState {
    DirectX::XMFLOAT3 position{};   // the entity's position, as owned by the physics system
    // Where the body was before the latest simulated step (equal to `position` before the first step and
    // after Teleport): with AdvanceReport::alpha it gives the position to draw between two steps.
    DirectX::XMFLOAT3 previousPosition{};
    DirectX::XMFLOAT3 velocity{};
    // True when, at the end of the latest simulated step, the body stood on something: a contact whose
    // normal points up (a static collider or another body below it). A wall or a ceiling never makes a
    // body grounded. It means "touching a support", not "not moving": a body that rises off the ground more
    // slowly than about 0.006 units per second is still grounded, and so is the upper box of a falling pair.
    bool grounded = false;
    bool active = true;
    float mass = 1.0f;
    BodyType type = BodyType::Dynamic;
    PhysicsMaterial material;
    CollisionFilter filter;
    bool sensor = false;
};

// A contact of the latest simulated step (at the end of the step), for diagnostics and debug drawing.
struct ContactInfo {
    EntityId a;                              // a body
    EntityId b;                              // another body, or the entity of a static collider (bIsStatic)
    bool bIsStatic = false;
    DirectX::XMFLOAT3 normal{};              // unit vector from a to b, along +-x, +-y or +-z
    DirectX::XMFLOAT3 point{};               // middle of the overlap on the contact plane
    float penetration = 0.0f;                // along the normal; slightly negative = touching within the skin
    // The impulse (mass * speed change, for the whole step) that the solver applied to this pair along the
    // normal during the latest step; zero if the pair only started touching during the step. A body at rest
    // on the ground carries mass * gravity * step length.
    float normalImpulse = 0.0f;
};

struct AdvanceReport {
    int steps = 0;                       // fixed steps simulated by this call
    double discardedSeconds = 0.0;       // real time dropped because it exceeded the step limit
    double alpha = 0.0;                  // progress of the next, unsimulated step, in [0, 1)
    std::size_t candidatePairs = 0;      // broad-phase pairs given to the narrow phase, summed over the steps
    std::size_t contactsSolved = 0;      // contacts the velocity solve worked on, summed over the steps
    std::size_t speculativeContacts = 0; // of those, the pairs still apart that would meet within the step
};

struct PhysicsStats {
    std::uint64_t steps = 0;                    // fixed steps simulated since construction
    std::uint64_t framesWithDiscard = 0;        // Advance calls that had to drop time
    double discardedSeconds = 0.0;              // total time dropped
    // Pairs still overlapping by more than 1 cm on every axis after the depenetration passes of a step (a
    // body wedged between boxes that disagree, or squeezed by a kinematic body), summed over the steps.
    std::uint64_t unresolvedPenetrations = 0;
    std::uint64_t disabledBodies = 0;           // bodies switched off because their entity became invalid
    std::uint64_t candidatePairs = 0;           // broad-phase pairs examined, summed over all steps
    std::uint64_t contactsSolved = 0;           // contacts solved, summed over all steps
    std::uint64_t speculativeContacts = 0;      // of those, the pairs still apart at the start of the step
    std::uint64_t sweepBlocks = 0;              // body axes the sweep against static boxes had to stop
    std::uint64_t sanitizedBodies = 0;          // bodies whose non-finite velocity had to be reset
};

// Called by Advance before each fixed step with the length of the step in seconds: the place to give a
// kinematic body the velocity it should have during THAT step (SetVelocity), so that the input is consistent
// however many steps a frame runs. It may call SetVelocity, ApplyImpulse, Teleport, SetActive, GetBody,
// Contacts and Stats; it must not call Advance (InvalidArgument) and should not add or remove components.
using PreStepCallback = std::function<void(double stepSeconds)>;

// Collision and rigid-body simulation on top of a Scene (Hollow Engine 0.13).
//
// WHAT IT IS. A deterministic impulse solver: axis-aligned boxes only (AABB, no rotated boxes), no angular
// motion, no joints. Dynamic bodies collide with static colliders and with each other and with kinematic
// bodies, with mass (impulses are shared by inverse mass), restitution (bounce) and Coulomb friction
// (static and dynamic coefficients, see PhysicsMaterial.h); resting stacks stay put without jitter; a body
// cannot tunnel through a static box at any speed (a sweep against the static boxes backs the solver up).
// The default material has neither friction nor bounce, which is exactly what 0.12 did, with one
// difference by design: dynamic bodies now collide with each other. ContactSolver.h describes the step in
// detail, with its guarantees and limits; Aabb.h how the box of a rotated or scaled collider is derived;
// BodySolver.h the single-body solver of 0.12, which the tests keep as a reference.
//
// WHAT CHANGED SINCE 0.12, besides collisions between bodies: a landing step reports the final (zero)
// velocity as before, but a body that walks off a ledge starts to fall one step later than in 0.12 (the
// contact that held it up is solved at the start of the step); `grounded` is also true for a body resting
// on another body, and for a body that touches the ground without moving into it (gravity scale 0).
//
// COMPONENTS. Physics data is kept here, keyed by EntityId, not in the scene: the scene knows nothing
// about physics. An entity can be (a) a STATIC COLLIDER: a box attached to any entity, carried by that
// entity's world matrix (so it follows the entity if the game moves it - but it never pushes bodies;
// a body it moves into is simply pushed out again), or (b) a DYNAMIC BODY: a root entity (no parent)
// with a box, a mass, a velocity and a gravity scale. Not both.
//
// WHO OWNS THE TRANSFORM. For a dynamic body the physics system owns the POSITION: it keeps the
// authoritative position and writes it into the scene after every simulated step. The game must not
// move such an entity with Scene::SetPosition/SetTransform - the next simulated step overwrites the position
// (rotation and scale stay the game's: they are read from the scene every step to size the box).
// Use Teleport to place a body, SetVelocity or ApplyImpulse to move it.
//
// LIFETIME. The system refers to one Scene, which must outlive it. Components of entities that have
// been destroyed in the scene are removed automatically (at the next Advance, Add* or Prune call);
// an id that is stale or whose slot was reused by another entity never matches a component.
//
// WHEN IT RUNS. Call Advance(frameSeconds) once per frame with the real frame time, after the game
// logic and before the scene's render list is built. It simulates a whole number of fixed steps
// (FixedStepAccumulator). Once per call it collects the world boxes of the active static colliders (a
// static collider does not move while the steps of one call run); then, per step, it calls the pre-step
// callback, steps every active body and writes the positions back into the scene. A collider or body
// takes part only while its own flag AND its entity (and all the entity's ancestors) are active.
// Rendering reads the latest state (or interpolates with previousPosition and alpha); it does not depend
// on how many steps a frame ran.
//
// ORDER. Bodies (and static colliders) are processed in the order their components were added, not in the
// order of their entity indices, so that the same sequence of Add calls gives the same simulation whatever
// became of the scene's slots in between (a destroyed and recreated entity may get a lower index).
//
// Not thread-safe; main thread only.
class PhysicsWorld final {
public:
    // Throws std::invalid_argument for invalid settings.
    explicit PhysicsWorld(Scene& scene, const PhysicsSettings& settings = {});

    PhysicsWorld(const PhysicsWorld&) = delete;
    PhysicsWorld& operator=(const PhysicsWorld&) = delete;
    PhysicsWorld(PhysicsWorld&&) = delete;
    PhysicsWorld& operator=(PhysicsWorld&&) = delete;
    ~PhysicsWorld() = default;

    // `local` is the box in the entity's own space (centre offset and half-extents before the
    // entity's scale/rotation), validated with ValidateAabb. Fail with NotFound (stale entity),
    // InvalidArgument (already has a component, invalid box/mass/velocity/material, a dynamic body that
    // is not a root entity) or OutOfRange.
    [[nodiscard]] Result<void> AddStaticCollider(EntityId id, const Aabb& local, const PhysicsMaterial& material = {});
    [[nodiscard]] Result<void> AddDynamicBody(EntityId id, const Aabb& local, const DynamicBodyDesc& body = {});
    // Removes the component (the entity is not touched). NotFound if there is none.
    [[nodiscard]] Result<void> Remove(EntityId id);
    // True if the entity is alive and has a static collider or a dynamic body.
    [[nodiscard]] bool Contains(EntityId id) const noexcept;

    // Bodies only, dynamic or kinematic (NotFound for anything else).
    [[nodiscard]] Result<BodyState> GetBody(EntityId id) const;
    // |each component| <= kMaxBodySpeed and finite, else InvalidArgument.
    [[nodiscard]] Result<void> SetVelocity(EntityId id, const DirectX::XMFLOAT3& velocity);
    [[nodiscard]] Result<void> SetCollisionFilter(EntityId id, CollisionFilter filter);
    // velocity += impulse / mass (a one-off change of momentum, in kg * m/s). InvalidArgument for a
    // kinematic body, which has infinite mass: set its velocity instead.
    [[nodiscard]] Result<void> ApplyImpulse(EntityId id, const DirectX::XMFLOAT3& impulse);
    // Puts the body at `position` (validated like Transform positions) and writes it to the scene
    // right away. The velocity is kept; overlap with colliders at the new place is resolved by the
    // next step.
    [[nodiscard]] Result<void> Teleport(EntityId id, const DirectX::XMFLOAT3& position);
    // Presentation-only interpolation between the last two authoritative fixed-step positions.
    // `alpha` is normally AdvanceReport::alpha and must be finite in [0, 1]. It never changes the body.
    [[nodiscard]] Result<DirectX::XMFLOAT3> InterpolatedPosition(EntityId id, double alpha) const;
    // Switches a collider or body on or off without removing it. An inactive body keeps its state.
    [[nodiscard]] Result<void> SetActive(EntityId id, bool active);

    // See "WHEN IT RUNS". InvalidArgument/OutOfRange for a negative, non-finite or absurd time, with
    // nothing changed; InvalidArgument also when called from inside the callback.
    [[nodiscard]] Result<AdvanceReport> Advance(double frameSeconds, const PreStepCallback& beforeStep = {});
    // Drops the components of destroyed entities now. Advance and Add* do it themselves.
    void Prune();

    [[nodiscard]] std::size_t StaticColliderCount() const noexcept { return statics_.size(); }
    [[nodiscard]] std::size_t DynamicBodyCount() const noexcept { return bodies_.size(); }
    // The contacts at the end of the latest simulated step, in canonical order (by body, then bodies before
    // static colliders, then by partner). Valid until the next Advance; empty before the first step.
    [[nodiscard]] std::span<const ContactInfo> Contacts() const noexcept { return contacts_; }
    [[nodiscard]] std::span<const ContactInfo> SensorContacts() const noexcept { return sensorContacts_; }
    [[nodiscard]] const PhysicsStats& Stats() const noexcept { return stats_; }
    [[nodiscard]] const PhysicsSettings& Settings() const noexcept { return settings_; }

private:
    struct StaticRecord {
        EntityId id;
        Aabb local;
        bool active = true;
        PhysicsMaterial material;
    CollisionFilter filter;
    bool sensor = false;
    std::uint64_t sequence = 0;      // the order in which components were added
    };
    struct BodyRecord {
        EntityId id;
        Aabb local;
        bool active = true;
        float mass = 1.0f;
        float gravityScale = 1.0f;
        BodyType type = BodyType::Dynamic;
        PhysicsMaterial material;
        CollisionFilter filter;
        bool sensor = false;
        DirectX::XMFLOAT3 position{};
        DirectX::XMFLOAT3 previousPosition{};
        DirectX::XMFLOAT3 velocity{};
        bool grounded = false;
        std::uint64_t sequence = 0;
    };

    [[nodiscard]] StaticRecord* FindStatic(EntityId id) noexcept;
    [[nodiscard]] BodyRecord* FindBody(EntityId id) noexcept;
    [[nodiscard]] const BodyRecord* FindBody(EntityId id) const noexcept;
    [[nodiscard]] Result<void> CheckNewComponent(EntityId id, const Aabb& local);
    void CollectStaticBoxes();
    void RefreshOrder();
    StepReport StepOnce();

    Scene& scene_;
    PhysicsSettings settings_;
    FixedStepAccumulator stepper_;
    // Both sorted by entity index (at most one component per entity), which makes lookups cheap. The order
    // of processing is by `sequence`: staticOrder_ and bodyOrder_ hold indices into them, rebuilt when
    // components are added or removed.
    std::vector<StaticRecord> statics_;
    std::vector<BodyRecord> bodies_;
    std::vector<std::uint32_t> staticOrder_;
    std::vector<std::uint32_t> bodyOrder_;
    bool orderStale_ = true;
    std::uint64_t nextSequence_ = 1;
    bool advancing_ = false;
    // Scratch, rebuilt once per Advance: the active static boxes with their materials and entities.
    std::vector<Aabb> staticBoxes_;
    std::vector<PhysicsMaterial> staticMaterials_;
    std::vector<EntityId> staticEntities_;
    std::vector<std::uint64_t> staticKeys_;
    std::vector<CollisionFilter> staticFilters_;
    std::vector<std::uint8_t> staticSensors_;
    // Scratch, rebuilt every step: the participating bodies, in entity-index order.
    std::vector<SolverBody> stepBodies_;
    std::vector<BodyRecord*> stepRecords_;
    std::vector<DirectX::XMFLOAT3> stepCentres_;
    SolverWorkspace workspace_;
    std::vector<ContactInfo> contacts_;
    std::vector<ContactInfo> sensorContacts_;
    PhysicsStats stats_;
};

} // namespace hollow
