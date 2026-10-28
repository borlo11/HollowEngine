#include "Engine/Physics/ContactSolver.h"

#include "Engine/Physics/BodySolver.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace hollow {
namespace {

using DirectX::XMFLOAT3;

float Get(const XMFLOAT3& v, int axis) noexcept {
    return axis == 0 ? v.x : (axis == 1 ? v.y : v.z);
}

float& Ref(XMFLOAT3& v, int axis) noexcept {
    return axis == 0 ? v.x : (axis == 1 ? v.y : v.z);
}

// Ties between axes go to y, then x, then z (the order of the 0.12 depenetration).
constexpr std::array<int, 3> kAxisPreference{1, 0, 2};
// Pairs that still overlap by more than this on every axis after the depenetration passes are reported as unresolved.
// Smaller overlaps (a heavy stack sinks into itself by a millimetre or so) are the velocity solve's business.
constexpr float kUnresolvedOverlap = 0.01f;

bool PenetratesBeyondSkin(const Aabb& a, const Aabb& b) noexcept {
    return Penetration(a, b, 0) > kContactSkin && Penetration(a, b, 1) > kContactSkin
        && Penetration(a, b, 2) > kContactSkin;
}

void SnapshotBoxes(std::span<const SolverBody> bodies, std::vector<Aabb>& boxes) {
    boxes.resize(bodies.size());
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        boxes[i] = bodies[i].box;
    }
}

// Moves a dynamic body along one axis, but never into or through a static box.
void MoveClearOfStatics(Aabb& box, int axis, float delta, std::span<const Aabb> statics) noexcept {
    XMFLOAT3 displacement{0.0f, 0.0f, 0.0f};
    Ref(displacement, axis) = delta;
    static_cast<void>(SweepMove(box, displacement, statics));
}

// Canonical contact order: by a, then bodies before statics, then by b.
bool Before(const Contact& x, const Contact& y) noexcept {
    if (x.a != y.a) {
        return x.a < y.a;
    }
    if (x.bIsStatic != y.bIsStatic) {
        return !x.bIsStatic;
    }
    return x.b < y.b;
}

bool SamePair(const Contact& x, const Contact& y) noexcept {
    return x.a == y.a && x.b == y.b && x.bIsStatic == y.bIsStatic;
}

// --- The velocity solve ----------------------------------------------------------------------------

// Fixed values of every row, from the contacts, the participants and the velocities before the step's forces.
void PrepareRows(std::span<const SolverBody> bodies, const StaticSet& statics, std::span<const Contact> contacts,
        float dt, SolverWorkspace& workspace) {
    workspace.rows.assign(contacts.size(), ContactRow{});
    const XMFLOAT3 noVelocity{};
    for (std::size_t i = 0; i < contacts.size(); ++i) {
        const Contact& contact = contacts[i];
        ContactRow& row = workspace.rows[i];
        const SolverBody& a = bodies[contact.a];
        const PhysicsMaterial& materialB = contact.bIsStatic ? statics.materials[contact.b] : bodies[contact.b].material;
        const float inverseMassB = contact.bIsStatic ? 0.0f : bodies[contact.b].inverseMass;
        if ((contact.bIsStatic && !statics.sensors.empty() && statics.sensors[contact.b])
                || (!contact.bIsStatic && bodies[contact.b].sensor) || bodies[contact.a].sensor) {
            row.inverseMassSum = 0.0f;
        }

        row.normalAxis = contact.normal.x != 0.0f ? 0 : (contact.normal.y != 0.0f ? 1 : 2);
        row.normalSign = Get(contact.normal, row.normalAxis) > 0.0f ? 1.0f : -1.0f;
        row.tangentAxis[0] = (row.normalAxis + 1) % 3;
        row.tangentAxis[1] = (row.normalAxis + 2) % 3;
        row.inverseMassSum = a.inverseMass + inverseMassB;

        const PhysicsMaterial combined = CombineMaterials(a.material, materialB);
        row.staticFriction = combined.staticFriction;
        row.dynamicFriction = combined.dynamicFriction;
        row.restitution = combined.restitution;
        // A gap lets the pair close by gap / dt this step and no more; touching bodies may not approach at all.
        row.minSeparatingSpeed = contact.speculative ? contact.penetration / dt : 0.0f;

        const XMFLOAT3& before = workspace.forcelessVelocities[contact.a];
        const XMFLOAT3& beforeB = contact.bIsStatic ? noVelocity : workspace.forcelessVelocities[contact.b];
        const float separatingBefore = row.normalSign * (Get(beforeB, row.normalAxis) - Get(before, row.normalAxis));
        row.approachSpeed = std::max(-separatingBefore, 0.0f);
    }
}

// Re-applies the impulses a contact carries (zero = none) as if the solve had just produced them.
void WarmStartRows(std::span<SolverBody> bodies, std::span<const Contact> contacts, SolverWorkspace& workspace) {
    for (std::size_t i = 0; i < contacts.size(); ++i) {
        const Contact& contact = contacts[i];
        ContactRow& row = workspace.rows[i];
        if (!(row.inverseMassSum > 0.0f)
                || (contact.normalImpulse <= 0.0f && contact.tangentImpulse[0] == 0.0f && contact.tangentImpulse[1] == 0.0f)) {
            continue;
        }
        XMFLOAT3 staticVelocity{};
        XMFLOAT3& velocityA = bodies[contact.a].velocity;
        XMFLOAT3& velocityB = contact.bIsStatic ? staticVelocity : bodies[contact.b].velocity;
        const float inverseMassA = bodies[contact.a].inverseMass;
        const float inverseMassB = contact.bIsStatic ? 0.0f : bodies[contact.b].inverseMass;
        row.normalImpulse = std::max(contact.normalImpulse, 0.0f);
        row.tangentImpulse[0] = contact.tangentImpulse[0];
        row.tangentImpulse[1] = contact.tangentImpulse[1];
        Ref(velocityA, row.normalAxis) -= row.normalSign * row.normalImpulse * inverseMassA;
        Ref(velocityB, row.normalAxis) += row.normalSign * row.normalImpulse * inverseMassB;
        for (int t = 0; t < 2; ++t) {
            Ref(velocityA, row.tangentAxis[t]) -= row.tangentImpulse[t] * inverseMassA;
            Ref(velocityB, row.tangentAxis[t]) += row.tangentImpulse[t] * inverseMassB;
        }
    }
}

// One sequential-impulse update of one contact: the normal row, then the friction row.
void SolveRow(const Contact& contact, ContactRow& row, std::span<SolverBody> bodies) noexcept {
    XMFLOAT3 staticVelocity{};
    XMFLOAT3& velocityA = bodies[contact.a].velocity;
    XMFLOAT3& velocityB = contact.bIsStatic ? staticVelocity : bodies[contact.b].velocity;
    const float inverseMassA = bodies[contact.a].inverseMass;
    const float inverseMassB = contact.bIsStatic ? 0.0f : bodies[contact.b].inverseMass;
    const int normalAxis = row.normalAxis;
    const float sign = row.normalSign;

    // Normal row: bring the separating speed up to the lowest allowed one, without ever pulling the bodies
    // together (the accumulated impulse stays >= 0). When the partner cannot move, the velocity is set to
    // the target directly, so that a resting body ends at exactly zero speed instead of at rounding noise.
    const float separating = sign * (Get(velocityB, normalAxis) - Get(velocityA, normalAxis));
    const float wanted = row.normalImpulse + (row.minSeparatingSpeed - separating) / row.inverseMassSum;
    const bool pulled = wanted < 0.0f;
    const float accumulated = pulled ? 0.0f : wanted;
    const float change = accumulated - row.normalImpulse;
    row.normalImpulse = accumulated;
    if (!pulled && inverseMassB == 0.0f) {
        Ref(velocityA, normalAxis) = Get(velocityB, normalAxis) - sign * row.minSeparatingSpeed;
    } else if (!pulled && inverseMassA == 0.0f) {
        Ref(velocityB, normalAxis) = Get(velocityA, normalAxis) + sign * row.minSeparatingSpeed;
    } else {
        Ref(velocityA, normalAxis) -= sign * change * inverseMassA;
        Ref(velocityB, normalAxis) += sign * change * inverseMassB;
    }

    // Friction row, in the plane of the two tangent axes: the impulse that would stop the relative sliding,
    // kept inside the cone |jt| <= staticFriction * jn (sticking) or, beyond it, cut to dynamicFriction * jn
    // (sliding; never more than what stops the slide, because dynamic <= static).
    const int axis0 = row.tangentAxis[0];
    const int axis1 = row.tangentAxis[1];
    const float slide0 = Get(velocityB, axis0) - Get(velocityA, axis0);
    const float slide1 = Get(velocityB, axis1) - Get(velocityA, axis1);
    float wanted0 = row.tangentImpulse[0] - slide0 / row.inverseMassSum;
    float wanted1 = row.tangentImpulse[1] - slide1 / row.inverseMassSum;
    const float magnitude = std::sqrt(wanted0 * wanted0 + wanted1 * wanted1);
    bool sticking = true;
    if (magnitude > row.staticFriction * row.normalImpulse) {
        const float limit = row.dynamicFriction * row.normalImpulse;
        const float scale = limit / magnitude;
        wanted0 *= scale;
        wanted1 *= scale;
        sticking = false;
    }
    const float delta0 = wanted0 - row.tangentImpulse[0];
    const float delta1 = wanted1 - row.tangentImpulse[1];
    row.tangentImpulse[0] = wanted0;
    row.tangentImpulse[1] = wanted1;
    if (sticking && inverseMassB == 0.0f) {
        Ref(velocityA, axis0) = Get(velocityB, axis0);
        Ref(velocityA, axis1) = Get(velocityB, axis1);
    } else if (sticking && inverseMassA == 0.0f) {
        Ref(velocityB, axis0) = Get(velocityA, axis0);
        Ref(velocityB, axis1) = Get(velocityA, axis1);
    } else {
        Ref(velocityA, axis0) -= delta0 * inverseMassA;
        Ref(velocityA, axis1) -= delta1 * inverseMassA;
        Ref(velocityB, axis0) += delta0 * inverseMassB;
        Ref(velocityB, axis1) += delta1 * inverseMassB;
    }
}

void IterateRows(std::span<SolverBody> bodies, std::span<const Contact> contacts, int iterations,
        SolverWorkspace& workspace) noexcept {
    for (int iteration = 0; iteration < iterations; ++iteration) {
        for (std::size_t i = 0; i < contacts.size(); ++i) {
            ContactRow& row = workspace.rows[i];
            if (row.inverseMassSum > 0.0f) {
                SolveRow(contacts[i], row, bodies);
            }
        }
    }
}

// After the move: measure the gaps again and solve again. A pair that has slid apart sideways during the move (a body
// that hit a wall face and slid past the wall's end in the same step) is solved like any other: it did collide,
// and its speed into the surface has to go, as it does in the 0.12 sweep.
void RelaxRows(std::span<SolverBody> bodies, const StaticSet& statics, std::span<const Contact> contacts, float dt,
        int iterations, SolverWorkspace& workspace) noexcept {
    for (std::size_t i = 0; i < contacts.size(); ++i) {
        const Contact& contact = contacts[i];
        ContactRow& row = workspace.rows[i];
        const Aabb& boxA = bodies[contact.a].box;
        const Aabb& boxB = contact.bIsStatic ? statics.boxes[contact.b] : bodies[contact.b].box;
        // A gap of no more than the skin is touching, as everywhere else: no approach allowed, so that a body
        // that has just arrived ends the step at exactly zero speed along the normal.
        const float gap = -Penetration(boxA, boxB, row.normalAxis);
        row.minSeparatingSpeed = gap > kContactSkin ? -gap / dt : 0.0f;
    }
    IterateRows(bodies, contacts, iterations, workspace);
}

// A contact that was active this step and was approached faster than the threshold gives back
// restitution * the approach speed (once; the bounce starts with the next step).
void ApplyRestitution(std::span<SolverBody> bodies, std::span<const Contact> contacts, float threshold,
        SolverWorkspace& workspace) noexcept {
    for (std::size_t i = 0; i < contacts.size(); ++i) {
        const Contact& contact = contacts[i];
        const ContactRow& row = workspace.rows[i];
        if (!(row.inverseMassSum > 0.0f) || !(row.normalImpulse > 0.0f)
                || !(row.approachSpeed > threshold) || !(row.restitution > 0.0f)) {
            continue;
        }
        XMFLOAT3 staticVelocity{};
        XMFLOAT3& velocityA = bodies[contact.a].velocity;
        XMFLOAT3& velocityB = contact.bIsStatic ? staticVelocity : bodies[contact.b].velocity;
        const float inverseMassA = bodies[contact.a].inverseMass;
        const float inverseMassB = contact.bIsStatic ? 0.0f : bodies[contact.b].inverseMass;
        const float target = row.restitution * row.approachSpeed;
        const float separating = row.normalSign * (Get(velocityB, row.normalAxis) - Get(velocityA, row.normalAxis));
        if (separating >= target) {
            continue;
        }
        const float impulse = (target - separating) / row.inverseMassSum;
        Ref(velocityA, row.normalAxis) -= row.normalSign * impulse * inverseMassA;
        Ref(velocityB, row.normalAxis) += row.normalSign * impulse * inverseMassB;
    }
}

// Defence in depth: nothing the solver does may leave a non-finite or absurd speed behind.
std::size_t SanitizeVelocities(std::span<SolverBody> bodies) noexcept {
    std::size_t sanitized = 0;
    for (SolverBody& body : bodies) {
        bool reset = false;
        for (int axis = 0; axis < 3; ++axis) {
            float& component = Ref(body.velocity, axis);
            if (!std::isfinite(component)) {
                component = 0.0f;
                reset = true;
            }
            component = std::clamp(component, -kMaxSolverSpeed, kMaxSolverSpeed);
        }
        if (reset) {
            ++sanitized;
        }
    }
    return sanitized;
}

} // namespace

Result<SolverSettings> ValidateSolverSettings(const SolverSettings& settings) {
    if (settings.iterations < 1 || settings.iterations > kMaxSolverIterations) {
        return MakeError(ErrorCode::OutOfRange, "The solver iteration count must be within [1, "
            + std::to_string(kMaxSolverIterations) + "].");
    }
    if (settings.relaxIterations < 1 || settings.relaxIterations > kMaxSolverIterations) {
        return MakeError(ErrorCode::OutOfRange, "The relax iteration count must be within [1, "
            + std::to_string(kMaxSolverIterations) + "].");
    }
    if (settings.depenetrationPasses < 1 || settings.depenetrationPasses > kMaxDepenetrationPassesLimit) {
        return MakeError(ErrorCode::OutOfRange, "The depenetration pass count must be within [1, "
            + std::to_string(kMaxDepenetrationPassesLimit) + "].");
    }
    if (!std::isfinite(settings.restitutionThreshold)) {
        return MakeError(ErrorCode::InvalidArgument, "The restitution threshold must be finite.");
    }
    if (settings.restitutionThreshold < 0.0f || settings.restitutionThreshold > kMaxRestitutionThreshold) {
        return MakeError(ErrorCode::OutOfRange, "The restitution threshold must be within [0, "
            + std::to_string(static_cast<int>(kMaxRestitutionThreshold)) + "] units per second.");
    }
    return settings;
}

// --- Stage 1 ------------------------------------------------------------------------------------

std::size_t ResolvePenetrations(std::span<SolverBody> bodies, const StaticSet& statics, int maxPasses,
        SolverWorkspace& workspace) {
    for (int pass = 0; pass < maxPasses; ++pass) {
        SnapshotBoxes(bodies, workspace.boxes);
        CollectCandidatePairsBruteForce(workspace.boxes, statics.boxes, 0.0f, workspace.pairs);
        bool moved = false;
        for (const CandidatePair& pair : workspace.pairs) {
            Aabb& a = bodies[pair.a].box;
            const Aabb& b = pair.bIsStatic ? statics.boxes[pair.b] : bodies[pair.b].box;
            const CollisionFilter filterB = pair.bIsStatic
                ? (statics.filters.empty() ? CollisionFilter{} : statics.filters[pair.b]) : bodies[pair.b].filter;
            if (!CollisionFiltersAllow(bodies[pair.a].filter, filterB) || !PenetratesBeyondSkin(a, b)) {
                continue;
            }
            const float inverseMassA = bodies[pair.a].inverseMass;
            const float inverseMassB = pair.bIsStatic ? 0.0f : bodies[pair.b].inverseMass;
            const float total = inverseMassA + inverseMassB;
            if (!(total > 0.0f)) {
                continue; // nothing here can be moved (two kinematic bodies, or a kinematic one on a static box)
            }
            int axis = kAxisPreference[0];
            float depth = Penetration(a, b, axis);
            for (std::size_t i = 1; i < kAxisPreference.size(); ++i) {
                const float candidate = Penetration(a, b, kAxisPreference[i]);
                if (candidate < depth) {
                    axis = kAxisPreference[i];
                    depth = candidate;
                }
            }
            const float sign = Get(b.center, axis) >= Get(a.center, axis) ? 1.0f : -1.0f;
            if (inverseMassA > 0.0f) {
                MoveClearOfStatics(a, axis, -sign * depth * (inverseMassA / total), statics.boxes);
            }
            if (!pair.bIsStatic && inverseMassB > 0.0f) {
                MoveClearOfStatics(bodies[pair.b].box, axis, sign * depth * (inverseMassB / total), statics.boxes);
            }
            // A share that a static box kept a body from taking is not passed on to the other body: lifting a
            // body that the velocity solve is still holding up would put energy into a resting stack (measured:
            // a five-box stack at four iterations then bounces forever). What stays overlapped is the business
            // of the velocity solve, which never lets it grow.
            moved = true;
        }
        if (!moved) {
            break;
        }
    }

    SnapshotBoxes(bodies, workspace.boxes);
    CollectCandidatePairsBruteForce(workspace.boxes, statics.boxes, 0.0f, workspace.pairs);
    std::size_t remaining = 0;
    for (const CandidatePair& pair : workspace.pairs) {
        const Aabb& a = bodies[pair.a].box;
        const Aabb& b = pair.bIsStatic ? statics.boxes[pair.b] : bodies[pair.b].box;
        const float total = bodies[pair.a].inverseMass + (pair.bIsStatic ? 0.0f : bodies[pair.b].inverseMass);
        if (total > 0.0f && Penetration(a, b, 0) > kUnresolvedOverlap && Penetration(a, b, 1) > kUnresolvedOverlap
                && Penetration(a, b, 2) > kUnresolvedOverlap) {
            ++remaining;
        }
    }
    return remaining;
}

// --- Stages 3 and 8 -----------------------------------------------------------------------------

std::size_t FindContacts(std::span<const SolverBody> bodies, const StaticSet& statics, float dt,
        SolverWorkspace& workspace, std::vector<Contact>& out) {
    workspace.boxes.resize(bodies.size());
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        workspace.boxes[i] = dt > 0.0f
            ? SweptBox(bodies[i].box, {bodies[i].velocity.x * dt, bodies[i].velocity.y * dt, bodies[i].velocity.z * dt})
            : bodies[i].box;
    }
    CollectCandidatePairsBruteForce(workspace.boxes, statics.boxes, kContactSkin, workspace.pairs);
    out.clear();
    const XMFLOAT3 noVelocity{};
    for (const CandidatePair& pair : workspace.pairs) {
        const Aabb& a = bodies[pair.a].box;
        const Aabb& b = pair.bIsStatic ? statics.boxes[pair.b] : bodies[pair.b].box;
        const CollisionFilter filterB = pair.bIsStatic
            ? (statics.filters.empty() ? CollisionFilter{} : statics.filters[pair.b]) : bodies[pair.b].filter;
        if (!CollisionFiltersAllow(bodies[pair.a].filter, filterB)) continue;
        Contact contact;
        bool found = MakeContact(a, b, contact);
        if (!found && dt > 0.0f) {
            const XMFLOAT3& velocityA = bodies[pair.a].velocity;
            const XMFLOAT3& velocityB = pair.bIsStatic ? noVelocity : bodies[pair.b].velocity;
            const XMFLOAT3 relative{(velocityB.x - velocityA.x) * dt, (velocityB.y - velocityA.y) * dt,
                                    (velocityB.z - velocityA.z) * dt};
            found = MakeSpeculativeContact(a, b, relative, contact);
        }
        if (!found) {
            continue;
        }
        contact.a = pair.a;
        contact.b = pair.b;
        contact.bIsStatic = pair.bIsStatic;
        contact.keyA = bodies[pair.a].key;
        contact.keyB = pair.bIsStatic ? (pair.b < statics.keys.size() ? statics.keys[pair.b] : 0)
                                       : bodies[pair.b].key;
        contact.normalImpulse = 0.0f;
        contact.tangentImpulse[0] = 0.0f;
        contact.tangentImpulse[1] = 0.0f;
        out.push_back(contact);
    }
    return workspace.pairs.size();
}

void WarmStartContacts(std::span<Contact> contacts, std::span<const Contact> previous, SolverWorkspace& workspace) {
    workspace.previousByKey.clear();
    for (std::uint32_t i = 0; i < previous.size(); ++i) {
        if (previous[i].keyA != 0 && previous[i].keyB != 0) {
            workspace.previousByKey.push_back(i);
        }
    }
    std::sort(workspace.previousByKey.begin(), workspace.previousByKey.end(), [&](std::uint32_t x, std::uint32_t y) {
        if (previous[x].keyA != previous[y].keyA) {
            return previous[x].keyA < previous[y].keyA;
        }
        return previous[x].keyB < previous[y].keyB;
    });
    for (Contact& contact : contacts) {
        if (contact.speculative || contact.keyA == 0 || contact.keyB == 0) {
            continue;
        }
        const auto it = std::lower_bound(workspace.previousByKey.begin(), workspace.previousByKey.end(), contact,
            [&](std::uint32_t index, const Contact& wanted) {
                if (previous[index].keyA != wanted.keyA) {
                    return previous[index].keyA < wanted.keyA;
                }
                return previous[index].keyB < wanted.keyB;
            });
        if (it == workspace.previousByKey.end()) {
            continue;
        }
        const Contact& before = previous[*it];
        if (before.keyA != contact.keyA || before.keyB != contact.keyB) {
            continue;
        }
        if (before.normal.x != contact.normal.x || before.normal.y != contact.normal.y || before.normal.z != contact.normal.z) {
            continue; // the pair now touches on another face: a different contact
        }
        contact.normalImpulse = before.normalImpulse;
        contact.tangentImpulse[0] = before.tangentImpulse[0];
        contact.tangentImpulse[1] = before.tangentImpulse[1];
    }
}

// --- Stage 5 ------------------------------------------------------------------------------------

std::size_t IntegrateBodies(std::span<SolverBody> bodies, const StaticSet& statics, float dt) {
    std::size_t blocks = 0;
    for (SolverBody& body : bodies) {
        const XMFLOAT3 displacement{body.velocity.x * dt, body.velocity.y * dt, body.velocity.z * dt};
        const SweepResult swept = SweepMove(body.box, displacement, statics.boxes);
        for (int axis = 0; axis < 3; ++axis) {
            if (swept.blocked[static_cast<std::size_t>(axis)]) {
                ++blocks;
                if (!body.kinematic) {
                    Ref(body.velocity, axis) = 0.0f;
                }
            }
        }
    }
    return blocks;
}

// --- Stage 8 ------------------------------------------------------------------------------------

void UpdateGrounded(std::span<SolverBody> bodies, std::span<const Contact> contacts) noexcept {
    for (SolverBody& body : bodies) {
        body.grounded = false;
    }
    for (const Contact& contact : contacts) {
        if (contact.normal.y > 0.0f) {
            // b sits above a: it stands on a (a static box above a body is a ceiling: nobody is grounded).
            if (!contact.bIsStatic) {
                bodies[contact.b].grounded = true;
            }
        } else if (contact.normal.y < 0.0f) {
            bodies[contact.a].grounded = true;
        }
    }
}

// --- All stages ---------------------------------------------------------------------------------

StepReport StepBodies(std::span<SolverBody> bodies, const StaticSet& statics, const XMFLOAT3& gravity, float dt,
        const SolverSettings& settings, SolverWorkspace& workspace) {
    StepReport report;
    // Velocities are caller-owned state. Repair them before constructing swept boxes or integrating, so a
    // NaN/Infinity can never reach AABB arithmetic and poison a position before the defence-in-depth pass.
    report.sanitizedBodies += SanitizeVelocities(bodies);
    report.unresolvedPairs = ResolvePenetrations(bodies, statics, settings.depenetrationPasses, workspace);

    workspace.forcelessVelocities.resize(bodies.size());
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        workspace.forcelessVelocities[i] = bodies[i].velocity;
        if (!bodies[i].kinematic) {
            bodies[i].velocity.x += gravity.x * bodies[i].gravityScale * dt;
            bodies[i].velocity.y += gravity.y * bodies[i].gravityScale * dt;
            bodies[i].velocity.z += gravity.z * bodies[i].gravityScale * dt;
        }
    }

    report.candidatePairs = FindContacts(bodies, statics, dt, workspace, workspace.startContacts);
    report.contactsSolved = workspace.startContacts.size();
    for (const Contact& contact : workspace.startContacts) {
        if (contact.speculative) {
            ++report.speculativeContacts;
        }
    }
    WarmStartContacts(workspace.startContacts, workspace.contacts, workspace);
    PrepareRows(bodies, statics, workspace.startContacts, dt, workspace);
    WarmStartRows(bodies, workspace.startContacts, workspace);
    IterateRows(bodies, workspace.startContacts, settings.iterations, workspace);
    report.sanitizedBodies += SanitizeVelocities(bodies);

    report.sweepBlocks = IntegrateBodies(bodies, statics, dt);

    RelaxRows(bodies, statics, workspace.startContacts, dt, settings.relaxIterations, workspace);
    // What the solve applied to each contact is what the next step starts from.
    for (std::size_t i = 0; i < workspace.startContacts.size(); ++i) {
        workspace.startContacts[i].normalImpulse = workspace.rows[i].normalImpulse;
        workspace.startContacts[i].tangentImpulse[0] = workspace.rows[i].tangentImpulse[0];
        workspace.startContacts[i].tangentImpulse[1] = workspace.rows[i].tangentImpulse[1];
    }
    ApplyRestitution(bodies, workspace.startContacts, settings.restitutionThreshold, workspace);
    report.sanitizedBodies += SanitizeVelocities(bodies);

    FindContacts(bodies, statics, 0.0f, workspace, workspace.contacts);
    // Hand the impulses of the solve to the touching contacts of the end of the step (both lists are in
    // canonical order); a pair that only became touching during the step starts cold next step.
    std::size_t start = 0;
    for (Contact& contact : workspace.contacts) {
        while (start < workspace.startContacts.size() && Before(workspace.startContacts[start], contact)) {
            ++start;
        }
        if (start < workspace.startContacts.size() && SamePair(workspace.startContacts[start], contact)
                && !workspace.startContacts[start].speculative) {
            contact.normalImpulse = workspace.startContacts[start].normalImpulse;
            contact.tangentImpulse[0] = workspace.startContacts[start].tangentImpulse[0];
            contact.tangentImpulse[1] = workspace.startContacts[start].tangentImpulse[1];
        }
    }
    UpdateGrounded(bodies, workspace.contacts);
    return report;
}

} // namespace hollow
