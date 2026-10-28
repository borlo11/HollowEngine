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

// The identity the solver matches contacts by across steps: unique per live entity (index and generation),
// never zero because live generations start at 1.
[[nodiscard]] std::uint64_t EntityKey(EntityId id) noexcept {
    return (static_cast<std::uint64_t>(id.generation) << 32) | id.index;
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
    if (auto solver = ValidateSolverSettings(settings.solver); !solver) {
        throw std::invalid_argument(solver.GetError().message);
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
    const std::size_t before = statics_.size() + bodies_.size();
    statics_.erase(std::remove_if(statics_.begin(), statics_.end(), dead), statics_.end());
    bodies_.erase(std::remove_if(bodies_.begin(), bodies_.end(), dead), bodies_.end());
    if (statics_.size() + bodies_.size() != before) {
        contacts_.clear(); // they may name entities that are gone
        orderStale_ = true;
    }
}

// The processing order is the order the components were added (see PhysicsWorld.h, ORDER).
void PhysicsWorld::RefreshOrder() {
    if (!orderStale_) {
        return;
    }
    const auto fill = [](auto& order, const auto& records) {
        order.resize(records.size());
        for (std::uint32_t i = 0; i < records.size(); ++i) {
            order[i] = i;
        }
        std::sort(order.begin(), order.end(), [&records](std::uint32_t x, std::uint32_t y) {
            return records[x].sequence < records[y].sequence;
        });
    };
    fill(staticOrder_, statics_);
    fill(bodyOrder_, bodies_);
    orderStale_ = false;
}

Result<void> PhysicsWorld::CheckNewComponent(EntityId id, const Aabb& local) {
    if (advancing_) {
        return MakeError(ErrorCode::InvalidArgument, "Physics components cannot be added during Advance.");
    }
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

Result<void> PhysicsWorld::AddStaticCollider(EntityId id, const Aabb& local, const PhysicsMaterial& material) {
    if (auto check = CheckNewComponent(id, local); !check) {
        return check;
    }
    if (auto valid = ValidateMaterial(material); !valid) {
        return valid.GetError();
    }
    InsertSorted(statics_, StaticRecord{id, local, true, material, CollisionFilter{}, false, nextSequence_++});
    orderStale_ = true;
    return {};
}

Result<void> PhysicsWorld::AddDynamicBody(EntityId id, const Aabb& local, const DynamicBodyDesc& body) {
    if (auto check = CheckNewComponent(id, local); !check) {
        return check;
    }
    // NaN fails the first comparison and infinity the second, so no separate finiteness test is needed.
    if (!(body.mass >= kMinBodyMass) || body.mass > kMaxBodyMass) {
        return MakeError(ErrorCode::InvalidArgument, "A dynamic body needs a finite mass in [1e-6, "
            + std::to_string(static_cast<long long>(kMaxBodyMass)) + "] kg.");
    }
    if (!std::isfinite(body.gravityScale) || std::abs(body.gravityScale) > kMaxGravityScale) {
        return MakeError(ErrorCode::InvalidArgument, "The gravity scale must be finite and within +/- "
            + std::to_string(static_cast<int>(kMaxGravityScale)) + ".");
    }
    if (auto velocity = ValidateVelocity(body.velocity); !velocity) {
        return velocity;
    }
    if (auto material = ValidateMaterial(body.material); !material) {
        return material.GetError();
    }
    if (body.type != BodyType::Dynamic && body.type != BodyType::Kinematic) {
        return MakeError(ErrorCode::InvalidArgument, "Unknown body type.");
    }
    auto parent = scene_.Parent(id);
    if (!parent) {
        return parent.GetError();
    }
    if (!parent.Value().IsNull()) {
        return MakeError(ErrorCode::InvalidArgument,
            "A physics body must be a root entity: the physics system owns its position in world space.");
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
    record.type = body.type;
    record.material = body.material;
    record.filter = body.filter;
    record.sensor = body.sensor;
    record.position = transform.Value().position;
    record.previousPosition = record.position;
    record.velocity = body.velocity;
    record.sequence = nextSequence_++;
    InsertSorted(bodies_, std::move(record));
    orderStale_ = true;
    return {};
}

Result<void> PhysicsWorld::Remove(EntityId id) {
    if (advancing_) {
        return MakeError(ErrorCode::InvalidArgument, "Physics components cannot be removed during Advance.");
    }
    Prune();
    if (!scene_.IsAlive(id)) {
        return MakeError(ErrorCode::NotFound, "Entity (index " + std::to_string(id.index)
            + ", generation " + std::to_string(id.generation) + ") is stale or null.");
    }
    if (StaticRecord* collider = FindExact(statics_, id)) {
        statics_.erase(statics_.begin() + (collider - statics_.data()));
        orderStale_ = true;
        contacts_.clear();
        return {};
    }
    if (BodyRecord* body = FindExact(bodies_, id)) {
        bodies_.erase(bodies_.begin() + (body - bodies_.data()));
        orderStale_ = true;
        contacts_.clear();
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
        return MakeError(ErrorCode::NotFound, "The entity is not a live dynamic body (dynamic or kinematic).");
    }
    BodyState state;
    state.position = body->position;
    state.previousPosition = body->previousPosition;
    state.velocity = body->velocity;
    state.grounded = body->grounded;
    state.active = body->active;
    state.mass = body->mass;
    state.type = body->type;
    state.material = body->material;
    state.filter = body->filter;
    state.sensor = body->sensor;
    return state;
}

Result<void> PhysicsWorld::SetVelocity(EntityId id, const XMFLOAT3& velocity) {
    BodyRecord* body = FindBody(id);
    if (body == nullptr) {
        return MakeError(ErrorCode::NotFound, "The entity is not a live dynamic body (dynamic or kinematic).");
    }
    if (auto valid = ValidateVelocity(velocity); !valid) {
        return valid;
    }
    body->velocity = velocity;
    return {};
}

Result<void> PhysicsWorld::SetCollisionFilter(EntityId id, CollisionFilter filter) {
    if (filter.category == 0) return MakeError(ErrorCode::InvalidArgument, "A collision category must not be zero.");
    if (BodyRecord* body = FindBody(id)) {
        body->filter = filter;
        return {};
    }
    if (StaticRecord* collider = FindStatic(id)) {
        collider->filter = filter;
        return {};
    }
    return MakeError(ErrorCode::NotFound, "The entity has no live physics component.");
}

Result<void> PhysicsWorld::ApplyImpulse(EntityId id, const XMFLOAT3& impulse) {
    BodyRecord* body = FindBody(id);
    if (body == nullptr) {
        return MakeError(ErrorCode::NotFound, "The entity is not a live dynamic body (dynamic or kinematic).");
    }
    if (!Finite(impulse)) {
        return MakeError(ErrorCode::InvalidArgument, "An impulse must be finite.");
    }
    if (body->type == BodyType::Kinematic) {
        return MakeError(ErrorCode::InvalidArgument,
            "A kinematic body has infinite mass: an impulse cannot change its velocity (set the velocity instead).");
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
        return MakeError(ErrorCode::NotFound, "The entity is not a live dynamic body (dynamic or kinematic).");
    }
    if (auto moved = scene_.SetPosition(id, position); !moved) { // validates the position
        return moved;
    }
    body->position = position;
    body->previousPosition = position; // a jump, not a movement: nothing to interpolate
    return {};
}

Result<XMFLOAT3> PhysicsWorld::InterpolatedPosition(EntityId id, double alpha) const {
    const BodyRecord* body = FindBody(id);
    if (body == nullptr) {
        return MakeError(ErrorCode::NotFound, "The entity is not a live dynamic body (dynamic or kinematic).");
    }
    if (!std::isfinite(alpha) || alpha < 0.0 || alpha > 1.0) {
        return MakeError(ErrorCode::InvalidArgument, "Interpolation alpha must be finite and within [0, 1].");
    }
    const float t = static_cast<float>(alpha);
    return XMFLOAT3{
        body->previousPosition.x + (body->position.x - body->previousPosition.x) * t,
        body->previousPosition.y + (body->position.y - body->previousPosition.y) * t,
        body->previousPosition.z + (body->position.z - body->previousPosition.z) * t};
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

Result<AdvanceReport> PhysicsWorld::Advance(double frameSeconds, const PreStepCallback& beforeStep) {
    if (advancing_) {
        return MakeError(ErrorCode::InvalidArgument, "Advance cannot be called from inside the pre-step callback.");
    }
    auto plan = stepper_.Accumulate(frameSeconds);
    if (!plan) {
        return plan.GetError();
    }
    struct AdvanceScope {
        bool& flag;
        explicit AdvanceScope(bool& value) noexcept : flag(value) { flag = true; }
        ~AdvanceScope() { flag = false; }
    } scope(advancing_);
    Prune();
    AdvanceReport report;
    if (plan.Value().steps > 0) {
        RefreshOrder();
        CollectStaticBoxes();
        for (int step = 0; step < plan.Value().steps; ++step) {
            if (beforeStep) {
                beforeStep(settings_.fixedStepSeconds);
            }
            const StepReport stepped = StepOnce();
            report.candidatePairs += stepped.candidatePairs;
            report.contactsSolved += stepped.contactsSolved;
            report.speculativeContacts += stepped.speculativeContacts;
        }
        stats_.steps += static_cast<std::uint64_t>(plan.Value().steps);
    }
    if (plan.Value().discardedSeconds > 0.0) {
        ++stats_.framesWithDiscard;
        stats_.discardedSeconds += plan.Value().discardedSeconds;
    }
    report.steps = plan.Value().steps;
    report.discardedSeconds = plan.Value().discardedSeconds;
    report.alpha = stepper_.Alpha();
    return report;
}

void PhysicsWorld::CollectStaticBoxes() {
    staticBoxes_.clear();
    staticMaterials_.clear();
    staticEntities_.clear();
    staticKeys_.clear();
    staticFilters_.clear();
    staticSensors_.clear();
    for (const std::uint32_t index : staticOrder_) {
        const StaticRecord& collider = statics_[index];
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
            staticMaterials_.push_back(collider.material);
            staticEntities_.push_back(collider.id);
            staticKeys_.push_back(EntityKey(collider.id));
            staticFilters_.push_back(collider.filter);
            staticSensors_.push_back(static_cast<std::uint8_t>(collider.sensor));
        }
    }
}

// One fixed step. Gathers the participating bodies (the active ones, in the order they were added), hands
// them and the static boxes to the contact solver (ContactSolver.h describes the stages), writes the
// results back to the body records and the positions into the scene, and publishes the contacts.
StepReport PhysicsWorld::StepOnce() {
    const float dt = static_cast<float>(settings_.fixedStepSeconds);
    RefreshOrder(); // components added or removed by the pre-step callback
    stepBodies_.clear();
    stepRecords_.clear();
    stepCentres_.clear();
    for (const std::uint32_t index : bodyOrder_) {
        BodyRecord& body = bodies_[index];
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

        SolverBody participant;
        participant.box = WorldAabb(body.local, world);
        if (!BoxIsFinite(participant.box) || !(participant.box.halfExtents.x > 0.0f)
                || !(participant.box.halfExtents.y > 0.0f) || !(participant.box.halfExtents.z > 0.0f)) {
            body.active = false;
            ++stats_.disabledBodies;
            continue;
        }
        participant.velocity = body.velocity;
        participant.kinematic = body.type == BodyType::Kinematic;
        participant.inverseMass = participant.kinematic ? 0.0f : 1.0f / body.mass;
        participant.gravityScale = body.gravityScale;
        participant.material = body.material;
        participant.filter = body.filter;
        participant.sensor = body.sensor;
        participant.key = EntityKey(body.id);
        stepCentres_.push_back(participant.box.center);
        stepBodies_.push_back(participant);
        stepRecords_.push_back(&body);
    }

    StepReport report;
    contacts_.clear();
    sensorContacts_.clear();
    if (stepBodies_.empty()) {
        return report;
    }
    const StaticSet statics{staticBoxes_, staticMaterials_, staticKeys_, staticFilters_, staticSensors_};
    report = StepBodies(stepBodies_, statics, settings_.gravity, dt, settings_.solver, workspace_);
    stats_.unresolvedPenetrations += report.unresolvedPairs;
    stats_.candidatePairs += report.candidatePairs;
    stats_.contactsSolved += report.contactsSolved;
    stats_.speculativeContacts += report.speculativeContacts;
    stats_.sweepBlocks += report.sweepBlocks;
    stats_.sanitizedBodies += report.sanitizedBodies;

    for (std::size_t i = 0; i < stepBodies_.size(); ++i) {
        BodyRecord& body = *stepRecords_[i];
        const SolverBody& result = stepBodies_[i];
        body.previousPosition = body.position;
        body.position.x += result.box.center.x - stepCentres_[i].x;
        body.position.y += result.box.center.y - stepCentres_[i].y;
        body.position.z += result.box.center.z - stepCentres_[i].z;
        body.velocity = result.velocity;
        body.grounded = result.grounded;
        if (auto written = scene_.SetPosition(body.id, body.position); !written) {
            // The body left the range the scene accepts (for instance after falling for hours into
            // an endless void): restore the last scene position before disabling it.
            if (auto current = scene_.GetTransform(body.id); current) {
                body.position = current.Value().position;
                body.previousPosition = body.position;
            }
            body.velocity = {};
            body.active = false;
            ++stats_.disabledBodies;
        }
    }

    contacts_.reserve(workspace_.contacts.size());
    for (const Contact& contact : workspace_.contacts) {
        ContactInfo info;
        info.a = stepRecords_[contact.a]->id;
        info.b = contact.bIsStatic ? staticEntities_[contact.b] : stepRecords_[contact.b]->id;
        info.bIsStatic = contact.bIsStatic;
        info.normal = contact.normal;
        info.point = contact.point;
        info.penetration = contact.penetration;
        info.normalImpulse = contact.normalImpulse;
        if ((contact.bIsStatic && !staticSensors_.empty() && staticSensors_[contact.b])
                || (!contact.bIsStatic && stepBodies_[contact.b].sensor) || stepBodies_[contact.a].sensor) {
            sensorContacts_.push_back(info);
        } else {
            contacts_.push_back(info);
        }
    }
    return report;
}

} // namespace hollow
