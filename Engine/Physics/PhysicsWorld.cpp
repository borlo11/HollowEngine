#include "Engine/Physics/PhysicsWorld.h"

#include "Engine/Physics/BodySolver.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>

namespace hollow {
namespace {

using DirectX::XMFLOAT3;

[[nodiscard]] bool Finite(const XMFLOAT3& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

[[nodiscard]] bool WithinMagnitude(const XMFLOAT3& v, float limit) noexcept {
    return std::abs(v.x) <= limit && std::abs(v.y) <= limit && std::abs(v.z) <= limit;
}

[[nodiscard]] Result<void> ValidateVelocity(const XMFLOAT3& velocity) {
    if (!Finite(velocity)) {
        return MakeError(ErrorCode::InvalidArgument, "A velocity must be finite.");
    }
    if (!WithinMagnitude(velocity, kMaxBodySpeed)) {
        return MakeError(ErrorCode::OutOfRange, "A velocity component must stay within +/- "
            + std::to_string(static_cast<long long>(kMaxBodySpeed)) + " units per second.");
    }
    return {};
}

[[nodiscard]] bool BoxIsFinite(const Aabb& box) noexcept {
    return Finite(box.center) && Finite(box.halfExtents);
}

// The record of exactly this entity (same index AND generation), or null. Records are sorted by index.
template <typename Records>
auto* FindExact(Records& records, EntityId id) noexcept {
    const auto it = std::lower_bound(records.begin(), records.end(), id.index,
        [](const auto& record, std::uint32_t index) { return record.id.index < index; });
    using Pointer = decltype(&*it);
    return it != records.end() && it->id == id ? &*it : Pointer{nullptr};
}

template <typename Record>
bool HasIndex(const std::vector<Record>& records, std::uint32_t index) noexcept {
    const auto it = std::lower_bound(records.begin(), records.end(), index,
        [](const Record& record, std::uint32_t value) { return record.id.index < value; });
    return it != records.end() && it->id.index == index;
}

template <typename Record>
void InsertSorted(std::vector<Record>& records, Record record) {
    const auto it = std::lower_bound(records.begin(), records.end(), record.id.index,
        [](const Record& existing, std::uint32_t index) { return existing.id.index < index; });
    records.insert(it, std::move(record));
}

} // namespace

PhysicsWorld::PhysicsWorld(Scene& scene, const PhysicsSettings& settings)
    : scene_(scene), settings_(settings), stepper_(settings.fixedStepSeconds, settings.maxStepsPerFrame) {
    if (!Finite(settings.gravity) || !WithinMagnitude(settings.gravity, kMaxGravity)) {
        throw std::invalid_argument("Gravity must be finite, each component within +/- "
            + std::to_string(static_cast<int>(kMaxGravity)) + ".");
    }
}

// --- Registry -----------------------------------------------------------------------------------

PhysicsWorld::StaticRecord* PhysicsWorld::FindStatic(EntityId id) noexcept {
    return scene_.IsAlive(id) ? FindExact(statics_, id) : nullptr;
}

PhysicsWorld::BodyRecord* PhysicsWorld::FindBody(EntityId id) noexcept {
    return scene_.IsAlive(id) ? FindExact(bodies_, id) : nullptr;
}

const PhysicsWorld::BodyRecord* PhysicsWorld::FindBody(EntityId id) const noexcept {
    return scene_.IsAlive(id) ? FindExact(bodies_, id) : nullptr;
}

void PhysicsWorld::Prune() {
    const auto dead = [this](const auto& record) { return !scene_.IsAlive(record.id); };
    statics_.erase(std::remove_if(statics_.begin(), statics_.end(), dead), statics_.end());
    bodies_.erase(std::remove_if(bodies_.begin(), bodies_.end(), dead), bodies_.end());
}

Result<void> PhysicsWorld::CheckNewComponent(EntityId id, const Aabb& local) {
    Prune();
    if (!scene_.IsAlive(id)) {
        return MakeError(ErrorCode::NotFound, "Entity (index " + std::to_string(id.index)
            + ", generation " + std::to_string(id.generation) + ") is stale or null.");
    }
    if (HasIndex(statics_, id.index) || HasIndex(bodies_, id.index)) {
        return MakeError(ErrorCode::InvalidArgument, "The entity already has a physics component.");
    }
    if (auto box = ValidateAabb(local); !box) {
        return box.GetError();
    }
    return {};
}

Result<void> PhysicsWorld::AddStaticCollider(EntityId id, const Aabb& local) {
    if (auto check = CheckNewComponent(id, local); !check) {
        return check;
    }
    InsertSorted(statics_, StaticRecord{id, local, true});
    return {};
}

Result<void> PhysicsWorld::AddDynamicBody(EntityId id, const Aabb& local, const DynamicBodyDesc& body) {
    if (auto check = CheckNewComponent(id, local); !check) {
        return check;
    }
    // NaN fails the first comparison and infinity the second, so no separate finiteness test is needed.
    if (!(body.mass > 0.0f) || body.mass > kMaxBodyMass) {
        return MakeError(ErrorCode::InvalidArgument, "A dynamic body needs a finite mass in (0, "
            + std::to_string(static_cast<long long>(kMaxBodyMass)) + "] kg.");
    }
    if (!std::isfinite(body.gravityScale) || std::abs(body.gravityScale) > kMaxGravityScale) {
        return MakeError(ErrorCode::InvalidArgument, "The gravity scale must be finite and within +/- "
            + std::to_string(static_cast<int>(kMaxGravityScale)) + ".");
    }
    if (auto velocity = ValidateVelocity(body.velocity); !velocity) {
        return velocity;
    }
    auto parent = scene_.Parent(id);
    if (!parent) {
        return parent.GetError();
    }
    if (!parent.Value().IsNull()) {
        return MakeError(ErrorCode::InvalidArgument,
            "A dynamic body must be a root entity: the physics system owns its position in world space.");
    }
    auto transform = scene_.GetTransform(id);
    if (!transform) {
        return transform.GetError();
    }
    BodyRecord record;
    record.id = id;
    record.local = local;
    record.mass = body.mass;
    record.gravityScale = body.gravityScale;
    record.position = transform.Value().position;
    record.velocity = body.velocity;
    InsertSorted(bodies_, std::move(record));
    return {};
}

Result<void> PhysicsWorld::Remove(EntityId id) {
    Prune();
    if (!scene_.IsAlive(id)) {
        return MakeError(ErrorCode::NotFound, "Entity (index " + std::to_string(id.index)
            + ", generation " + std::to_string(id.generation) + ") is stale or null.");
    }
    if (StaticRecord* collider = FindExact(statics_, id)) {
        statics_.erase(statics_.begin() + (collider - statics_.data()));
        return {};
    }
    if (BodyRecord* body = FindExact(bodies_, id)) {
        bodies_.erase(bodies_.begin() + (body - bodies_.data()));
        return {};
    }
    return MakeError(ErrorCode::NotFound, "The entity has no physics component.");
}

bool PhysicsWorld::Contains(EntityId id) const noexcept {
    if (!scene_.IsAlive(id)) {
        return false;
    }
    return FindExact(statics_, id) != nullptr || FindExact(bodies_, id) != nullptr;
}

// --- Bodies -------------------------------------------------------------------------------------

Result<BodyState> PhysicsWorld::GetBody(EntityId id) const {
    const BodyRecord* body = FindBody(id);
    if (body == nullptr) {
        return MakeError(ErrorCode::NotFound, "The entity is not a live dynamic body.");
    }
    BodyState state;
    state.position = body->position;
    state.velocity = body->velocity;
    state.grounded = body->grounded;
    state.active = body->active;
    state.mass = body->mass;
    return state;
}

Result<void> PhysicsWorld::SetVelocity(EntityId id, const XMFLOAT3& velocity) {
    BodyRecord* body = FindBody(id);
    if (body == nullptr) {
        return MakeError(ErrorCode::NotFound, "The entity is not a live dynamic body.");
    }
    if (auto valid = ValidateVelocity(velocity); !valid) {
        return valid;
    }
    body->velocity = velocity;
    return {};
}

Result<void> PhysicsWorld::ApplyImpulse(EntityId id, const XMFLOAT3& impulse) {
    BodyRecord* body = FindBody(id);
    if (body == nullptr) {
        return MakeError(ErrorCode::NotFound, "The entity is not a live dynamic body.");
    }
    if (!Finite(impulse)) {
        return MakeError(ErrorCode::InvalidArgument, "An impulse must be finite.");
    }
    const XMFLOAT3 changed{body->velocity.x + impulse.x / body->mass, body->velocity.y + impulse.y / body->mass,
                           body->velocity.z + impulse.z / body->mass};
    if (auto valid = ValidateVelocity(changed); !valid) {
        return valid;
    }
    body->velocity = changed;
    return {};
}

Result<void> PhysicsWorld::Teleport(EntityId id, const XMFLOAT3& position) {
    BodyRecord* body = FindBody(id);
    if (body == nullptr) {
        return MakeError(ErrorCode::NotFound, "The entity is not a live dynamic body.");
    }
    if (auto moved = scene_.SetPosition(id, position); !moved) { // validates the position
        return moved;
    }
    body->position = position;
    return {};
}

Result<void> PhysicsWorld::SetActive(EntityId id, bool active) {
    if (BodyRecord* body = FindBody(id)) {
        body->active = active;
        return {};
    }
    if (StaticRecord* collider = FindStatic(id)) {
        collider->active = active;
        return {};
    }
    return MakeError(ErrorCode::NotFound, "The entity has no live physics component.");
}

// --- Simulation ---------------------------------------------------------------------------------

Result<AdvanceReport> PhysicsWorld::Advance(double frameSeconds) {
    auto plan = stepper_.Accumulate(frameSeconds);
    if (!plan) {
        return plan.GetError();
    }
    Prune();
    if (plan.Value().steps > 0) {
        CollectStaticBoxes();
        for (int step = 0; step < plan.Value().steps; ++step) {
            StepOnce();
        }
        stats_.steps += static_cast<std::uint64_t>(plan.Value().steps);
    }
    if (plan.Value().discardedSeconds > 0.0) {
        ++stats_.framesWithDiscard;
        stats_.discardedSeconds += plan.Value().discardedSeconds;
    }
    AdvanceReport report;
    report.steps = plan.Value().steps;
    report.discardedSeconds = plan.Value().discardedSeconds;
    report.alpha = stepper_.Alpha();
    return report;
}

void PhysicsWorld::CollectStaticBoxes() {
    staticBoxes_.clear();
    for (const StaticRecord& collider : statics_) {
        if (!collider.active) {
            continue;
        }
        const auto active = scene_.IsActiveInHierarchy(collider.id);
        const auto world = scene_.WorldMatrix(collider.id);
        if (!active || !active.Value() || !world || !IsFinite(world.Value())) {
            continue;
        }
        const Aabb box = WorldAabb(collider.local, world.Value());
        if (BoxIsFinite(box)) {
            staticBoxes_.push_back(box);
        }
    }
}

void PhysicsWorld::StepOnce() {
    const float dt = static_cast<float>(settings_.fixedStepSeconds);
    for (BodyRecord& body : bodies_) {
        if (!body.active) {
            continue;
        }
        const auto activeInHierarchy = scene_.IsActiveInHierarchy(body.id);
        if (!activeInHierarchy || !activeInHierarchy.Value()) {
            continue;
        }
        const auto parent = scene_.Parent(body.id);
        auto transform = scene_.GetTransform(body.id);
        if (!parent || !parent.Value().IsNull() || !transform) {
            // The entity was re-parented under another (the body must stay a root): switch it off
            // rather than guess where it belongs.
            body.active = false;
            ++stats_.disabledBodies;
            continue;
        }

        // Rotation and scale come from the scene (they size the box); the position is the body's own.
        Transform placed = transform.Value();
        placed.position = body.position;
        DirectX::XMFLOAT4X4 world;
        DirectX::XMStoreFloat4x4(&world, LocalMatrix(placed));

        BodyMotion motion;
        motion.box = WorldAabb(body.local, world);
        motion.velocity = body.velocity;
        const XMFLOAT3 before = motion.box.center;
        const XMFLOAT3 acceleration{settings_.gravity.x * body.gravityScale,
            settings_.gravity.y * body.gravityScale, settings_.gravity.z * body.gravityScale};
        StepBody(motion, staticBoxes_, acceleration, dt);

        body.position.x += motion.box.center.x - before.x;
        body.position.y += motion.box.center.y - before.y;
        body.position.z += motion.box.center.z - before.z;
        body.velocity = motion.velocity;
        body.grounded = motion.grounded;
        if (motion.unresolved) {
            ++stats_.unresolvedPenetrations;
        }
        if (auto written = scene_.SetPosition(body.id, body.position); !written) {
            // The body left the range the scene accepts (for instance after falling for hours into
            // an endless void): freeze it where the scene last had it.
            body.active = false;
            ++stats_.disabledBodies;
        }
    }
}

} // namespace hollow
