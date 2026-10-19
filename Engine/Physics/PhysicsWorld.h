#pragma once

#include "Engine/Core/Result.h"
#include "Engine/Physics/Aabb.h"
#include "Engine/Physics/FixedStep.h"
#include "Engine/World/Scene.h"

#include <DirectXMath.h>

#include <cstddef>
#include <cstdint>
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
};

// A body that moves under the physics system.
struct DynamicBodyDesc {
    // Mass in kilograms, finite and in (0, kMaxBodyMass]. Bodies collide only with immovable
    // colliders in this version, so mass has exactly one effect: ApplyImpulse changes the velocity by
    // impulse / mass.
    float mass = 1.0f;
    DirectX::XMFLOAT3 velocity{0.0f, 0.0f, 0.0f};
    // Multiplies the world gravity for this body (0 = floats, 1 = normal, negative = rises),
    // finite and within +/- 100.
    float gravityScale = 1.0f;
};

inline constexpr float kMaxBodyMass = 1.0e9f;
inline constexpr float kMaxBodySpeed = 1.0e4f;
inline constexpr float kMaxGravityScale = 100.0f;
inline constexpr float kMaxGravity = 1000.0f;

// Read-only view of a dynamic body.
struct BodyState {
    DirectX::XMFLOAT3 position{};   // the entity's position, as owned by the physics system
    DirectX::XMFLOAT3 velocity{};
    bool grounded = false;          // was blocked moving down in the latest simulated step
    bool active = true;
    float mass = 1.0f;
};

struct AdvanceReport {
    int steps = 0;                       // fixed steps simulated by this call
    double discardedSeconds = 0.0;       // real time dropped because it exceeded the step limit
    double alpha = 0.0;                  // progress of the next, unsimulated step, in [0, 1)
};

struct PhysicsStats {
    std::uint64_t steps = 0;                    // fixed steps simulated since construction
    std::uint64_t framesWithDiscard = 0;        // Advance calls that had to drop time
    double discardedSeconds = 0.0;              // total time dropped
    std::uint64_t unresolvedPenetrations = 0;   // body-steps that ended wedged (see BodySolver.h)
    std::uint64_t disabledBodies = 0;           // bodies switched off because their entity became invalid
};

// Collision and rigid-body simulation on top of a Scene (Hollow Engine 0.12).
//
// WHAT IT IS. A minimal, deterministic solver: axis-aligned boxes only (AABB, no rotated boxes);
// dynamic bodies collide with static colliders, never with each other; no friction, no bounce, no
// angular motion, no joints, no continuous collision beyond the per-axis sweep that stops a body at
// the nearest static box (so no tunnelling through static boxes). See BodySolver.h for the exact
// algorithm and its limits, and Aabb.h for how the box of a rotated or scaled collider is derived.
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
// static collider does not move while the steps of one call run); then, per step, it steps every
// active dynamic body in entity-index order and writes its position back into the scene. A collider
// or body takes part only while its own flag AND its entity (and all the entity's ancestors) are
// active. Rendering reads the latest state; it does not depend on how many steps a frame ran and
// does not interpolate between steps.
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
    // InvalidArgument (already has a component, invalid box/mass/velocity, a dynamic body that is not
    // a root entity) or OutOfRange.
    [[nodiscard]] Result<void> AddStaticCollider(EntityId id, const Aabb& local);
    [[nodiscard]] Result<void> AddDynamicBody(EntityId id, const Aabb& local, const DynamicBodyDesc& body = {});
    // Removes the component (the entity is not touched). NotFound if there is none.
    [[nodiscard]] Result<void> Remove(EntityId id);
    // True if the entity is alive and has a static collider or a dynamic body.
    [[nodiscard]] bool Contains(EntityId id) const noexcept;

    // Dynamic bodies only (NotFound for anything else).
    [[nodiscard]] Result<BodyState> GetBody(EntityId id) const;
    // |each component| <= kMaxBodySpeed and finite, else InvalidArgument.
    [[nodiscard]] Result<void> SetVelocity(EntityId id, const DirectX::XMFLOAT3& velocity);
    // velocity += impulse / mass (a one-off change of momentum, in kg * m/s).
    [[nodiscard]] Result<void> ApplyImpulse(EntityId id, const DirectX::XMFLOAT3& impulse);
    // Puts the body at `position` (validated like Transform positions) and writes it to the scene
    // right away. The velocity is kept; overlap with colliders at the new place is resolved by the
    // next step.
    [[nodiscard]] Result<void> Teleport(EntityId id, const DirectX::XMFLOAT3& position);
    // Switches a collider or body on or off without removing it. An inactive body keeps its state.
    [[nodiscard]] Result<void> SetActive(EntityId id, bool active);

    // See "WHEN IT RUNS". InvalidArgument/OutOfRange for a negative, non-finite or absurd time, with
    // nothing changed.
    [[nodiscard]] Result<AdvanceReport> Advance(double frameSeconds);
    // Drops the components of destroyed entities now. Advance and Add* do it themselves.
    void Prune();

    [[nodiscard]] std::size_t StaticColliderCount() const noexcept { return statics_.size(); }
    [[nodiscard]] std::size_t DynamicBodyCount() const noexcept { return bodies_.size(); }
    [[nodiscard]] const PhysicsStats& Stats() const noexcept { return stats_; }
    [[nodiscard]] const PhysicsSettings& Settings() const noexcept { return settings_; }

private:
    struct StaticRecord {
        EntityId id;
        Aabb local;
        bool active = true;
    };
    struct BodyRecord {
        EntityId id;
        Aabb local;
        bool active = true;
        float mass = 1.0f;
        float gravityScale = 1.0f;
        DirectX::XMFLOAT3 position{};
        DirectX::XMFLOAT3 velocity{};
        bool grounded = false;
    };

    [[nodiscard]] StaticRecord* FindStatic(EntityId id) noexcept;
    [[nodiscard]] BodyRecord* FindBody(EntityId id) noexcept;
    [[nodiscard]] const BodyRecord* FindBody(EntityId id) const noexcept;
    [[nodiscard]] Result<void> CheckNewComponent(EntityId id, const Aabb& local);
    void CollectStaticBoxes();
    void StepOnce();

    Scene& scene_;
    PhysicsSettings settings_;
    FixedStepAccumulator stepper_;
    // Both sorted by entity index (at most one component per entity), which fixes the iteration order.
    std::vector<StaticRecord> statics_;
    std::vector<BodyRecord> bodies_;
    std::vector<Aabb> staticBoxes_;   // scratch, rebuilt once per Advance
    PhysicsStats stats_;
};

} // namespace hollow
