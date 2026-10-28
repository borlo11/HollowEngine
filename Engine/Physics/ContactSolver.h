#pragma once

#include "Engine/Core/Result.h"
#include "Engine/Physics/BroadPhase.h"
#include "Engine/Physics/CollisionFilter.h"
#include "Engine/Physics/Contact.h"

#include <DirectXMath.h>

#include <cstddef>
#include <span>
#include <vector>

namespace hollow {

// The solver of Hollow Engine 0.13 on plain arrays of bodies and static boxes (no scene, no GPU, no global
// state, no randomness: the same inputs in the same order give the same bits). PhysicsWorld feeds it.
//
// HOW A STEP WORKS (StepBodies). Boxes do not rotate, so every contact normal is one of +-x, +-y, +-z.
//   1. ResolvePenetrations  boxes that overlap by more than kContactSkin on all three axes are pushed apart
//                           along the axis of least penetration (ties y, x, z); the correction is shared in
//                           proportion to the inverse masses, so a static or kinematic participant never moves,
//                           and a dynamic body is moved by a sweep against the static boxes, so that a
//                           correction can never carry it through one.
//   2. forces               the velocities before the step are remembered (they measure how hard a contact is
//                           hit, free of the speed gravity adds during the step); then v += g * gravityScale * dt
//                           for the dynamic bodies.
//   3. FindContacts         broad phase on the boxes swept by this step's motion, narrow phase per pair: a
//                           TOUCHING contact (boxes within kContactSkin of each other: resting contacts are
//                           found, there is no jitter band to tune) or, for pairs still apart, a SPECULATIVE
//                           contact when the swept boxes meet during the step (MakeSpeculativeContact).
//   4. velocity solve       warm start (the impulses the same pair of participants applied in the previous step
//                           are re-applied first, found by participant key), then `iterations` passes of
//                           sequential impulses over the contacts in canonical order. The normal row keeps the
//                           bodies from approaching faster than the gap allows (gap / dt; zero for touching
//                           contacts, so a resting stack is held up and a fast arrival stops exactly at contact);
//                           the friction row removes sliding inside a Coulomb cone (static coefficient to stick,
//                           dynamic coefficient to slide).
//   5. IntegrateBodies      all bodies move at the same time (so no body gets an advantage from its place in
//                           the list); each sweeps against the static boxes, which makes "no tunnelling through
//                           static boxes, at any speed" independent of the solve above: if a sweep is ever
//                           blocked, the velocity along that axis is cancelled (the 0.12 rule).
//   6. relax                the contacts are re-solved `relaxIterations` times with the gaps measured after the
//                           move, so that a body that arrived this step ends it at rest instead of with the
//                           speed that was needed to arrive (a landing step reports zero velocity).
//   7. restitution          once per step, a contact that was active and was approached faster than the
//                           restitution threshold (measured before the step's gravity) returns
//                           restitution * approach speed. Applied after the move, so the bounce starts next step.
//   8. FindContacts again   the touching contacts at the end of the step are published (with the impulses of the
//                           solve), and `grounded` is derived from them (UpdateGrounded).
//
// ORDER AND DETERMINISM. Every loop is bounded (iterations, passes, pairs) and every order is canonical:
// bodies in the order of the array, contacts by (body, bodies before statics, partner). The result of a step
// depends on that order, so identical simulations need the bodies in the same order in the array.
//
// WHAT IT GUARANTEES, AND WHAT NOT. A dynamic or kinematic body never ends a step inside a static box that it
// was not already inside (step 5), whatever its speed. Two dynamic bodies are kept apart by the solve, not by
// a sweep: with unconverged iterations (heavy stacks, large mass ratios) they can overlap by a small amount that
// the next step separates; a dynamic body squeezed between a kinematic body and a static one is not pushed through
// the static one, it ends up overlapping the kinematic one (counted in StepReport::unresolvedPairs). Supported mass
// ratio for a stack: 10 : 1 resting at the default iteration count (see the tests for what is measured).
//
// PRECISION. The contact skin is an absolute 1e-4. Far from the origin the float spacing exceeds it (above a few
// hundred units, a body can stop a few ulps short of a surface and not count as touching): keep the world
// within a few hundred units of the origin if resting contacts matter. A body can never accumulate speed from
// this (step 5 cancels blocked velocity, the solve clamps speeds to kMaxSolverSpeed).

inline constexpr int kMaxSolverIterations = 64;
inline constexpr int kMaxDepenetrationPassesLimit = 16;
inline constexpr float kMaxRestitutionThreshold = 100.0f;
// Speeds are clamped to this after the solve, so that an impulse between a heavy body and a very light
// one cannot launch the light one beyond what the physics system accepts as input.
inline constexpr float kMaxSolverSpeed = 1.0e4f;

struct SolverSettings {
    int iterations = 8;                    // velocity solver passes over the contacts, 1 .. kMaxSolverIterations
    int relaxIterations = 4;               // passes after the move, 1 .. kMaxSolverIterations
    int depenetrationPasses = 4;           // 1 .. kMaxDepenetrationPassesLimit
    // Approach speeds at or below this never bounce, 0 .. kMaxRestitutionThreshold. The speed is measured
    // before the step's gravity, so it also keeps a resting body from hopping when g * dt exceeds it.
    float restitutionThreshold = 1.0f;
};

// Returns the settings unchanged if valid, InvalidArgument (non-finite) or OutOfRange otherwise.
[[nodiscard]] Result<SolverSettings> ValidateSolverSettings(const SolverSettings& settings);

// Per-contact working values of the velocity solve (internal; public only so that the workspace can own
// the storage).
struct ContactRow {
    float inverseMassSum = 0.0f;           // inverse mass of a plus inverse mass of b (0 = nothing can move)
    float minSeparatingSpeed = 0.0f;       // the lowest separating speed allowed: -gap / dt, or 0 when touching
    float approachSpeed = 0.0f;            // speed of approach before the step's forces, >= 0
    float restitution = 0.0f;              // combined restitution of the pair
    float staticFriction = 0.0f;
    float dynamicFriction = 0.0f;
    float normalImpulse = 0.0f;            // accumulated, >= 0
    float tangentImpulse[2] = {0.0f, 0.0f};
    float normalSign = 1.0f;               // +1 or -1: the normal is normalSign along normalAxis
    int normalAxis = 0;
    int tangentAxis[2] = {0, 0};
};

// Scratch memory the solver reuses from step to step (so that a steady scene allocates nothing once the
// vectors have grown) and the contacts of the latest step.
struct SolverWorkspace {
    std::vector<Aabb> boxes;
    std::vector<CandidatePair> pairs;
    std::vector<DirectX::XMFLOAT3> forcelessVelocities;   // velocities before the step's forces
    std::vector<Contact> startContacts;
    // The contacts at the END of the latest StepBodies, in canonical order (a, bodies before statics, b), with
    // the impulses that the solve applied to the same pair during the step (0 if it was not touching).
    std::vector<Contact> contacts;
    std::vector<ContactRow> rows;
    std::vector<std::uint32_t> previousByKey;   // indices into `contacts`, sorted by (keyA, keyB)
};

struct StepReport {
    std::size_t candidatePairs = 0;        // pairs given to the narrow phase at the start of the step
    std::size_t contactsSolved = 0;        // contacts the velocity solve worked on (touching and speculative)
    std::size_t speculativeContacts = 0;   // of those, the ones still apart at the start of the step
    std::size_t unresolvedPairs = 0;       // pairs still overlapping by more than 1 cm (every axis) after step 1
    std::size_t sanitizedBodies = 0;       // bodies whose non-finite velocity was reset to zero
    std::size_t sweepBlocks = 0;           // axes on which the static-box sweep of step 5 had to stop a body
};

// Stage 1. Returns the number of pairs that still overlap by more than 1 cm on every axis after
// `maxPasses` passes (0 = everything is resolved to within a centimetre).
std::size_t ResolvePenetrations(std::span<SolverBody> bodies, const StaticSet& statics, int maxPasses,
    SolverWorkspace& workspace);

// Stages 3 and 8. Fills `out` (cleared first) with the contacts of the bodies at their current positions
// and returns the number of candidate pairs examined. With dt > 0 the broad phase sees the boxes swept by
// velocity * dt and pairs that are still apart get speculative contacts; with dt == 0 only touching contacts
// are made.
std::size_t FindContacts(std::span<const SolverBody> bodies, const StaticSet& statics, float dt,
    SolverWorkspace& workspace, std::vector<Contact>& out);

// Carries the impulses of `previous` (the contacts at the end of the last step) over to the touching
// contacts of this step that are the same pair of keyed participants with the same normal; the others start
// cold. Needs `workspace.previousByKey` as scratch.
void WarmStartContacts(std::span<Contact> contacts, std::span<const Contact> previous, SolverWorkspace& workspace);

// Stage 5. Moves every body by velocity * dt, sweeping against the static boxes only. Dynamic bodies lose the
// velocity of an axis on which they were stopped; kinematic bodies keep theirs. Returns the number of axes on
// which a sweep was stopped.
std::size_t IntegrateBodies(std::span<SolverBody> bodies, const StaticSet& statics, float dt);

// Stage 8 (second half): sets `grounded` on every body from `contacts`: a body is grounded when a contact
// with a normal along +-y puts something below it (a static box or another body). A wall (normal along x or z)
// never grounds, and neither does a ceiling.
void UpdateGrounded(std::span<SolverBody> bodies, std::span<const Contact> contacts) noexcept;

// All stages. `gravity` is in units per second squared and `dt` the step length in seconds (> 0).
// The settings must be valid (ValidateSolverSettings).
StepReport StepBodies(std::span<SolverBody> bodies, const StaticSet& statics, const DirectX::XMFLOAT3& gravity,
    float dt, const SolverSettings& settings, SolverWorkspace& workspace);

} // namespace hollow
