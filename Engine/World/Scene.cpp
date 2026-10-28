#include "Engine/World/Scene.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

namespace hollow {
namespace {

[[nodiscard]] std::string Describe(EntityId id) {
    return "(index " + std::to_string(id.index) + ", generation " + std::to_string(id.generation) + ")";
}

} // namespace

Scene::Scene(std::size_t reserveEntities) {
    if (reserveEntities > kMaxEntities) {
        throw std::invalid_argument("A scene holds at most " + std::to_string(kMaxEntities) + " entities.");
    }
    slots_.reserve(reserveEntities);
    renderItems_.reserve(reserveEntities);
}

// --- Lookup helpers -----------------------------------------------------------------------------

Result<std::uint32_t> Scene::Resolve(EntityId id) const {
    if (id.IsNull()) {
        return MakeError(ErrorCode::NotFound, "The null entity id does not name an entity.");
    }
    if (id.index >= slots_.size() || !slots_[id.index].alive
            || slots_[id.index].generation != id.generation) {
        return MakeError(ErrorCode::NotFound,
            "Entity id " + Describe(id) + " is stale or does not belong to this scene.");
    }
    return id.index;
}

Result<void> Scene::RequireStructureChangeAllowed() const {
    if (iterating_) {
        return MakeError(ErrorCode::InvalidArgument,
            "Entities cannot be created, destroyed or re-parented while the scene is being iterated.");
    }
    return {};
}

bool Scene::IsAlive(EntityId id) const noexcept {
    return !id.IsNull() && id.index < slots_.size() && slots_[id.index].alive
        && slots_[id.index].generation == id.generation;
}

Result<std::string> Scene::Name(EntityId id) const {
    auto index = Resolve(id);
    if (!index) return index.GetError();
    return slots_[index.Value()].name;
}

Result<std::string> Scene::Tag(EntityId id) const {
    auto index = Resolve(id);
    if (!index) return index.GetError();
    return slots_[index.Value()].tag;
}

Result<std::uint32_t> Scene::Layer(EntityId id) const {
    auto index = Resolve(id);
    if (!index) return index.GetError();
    return slots_[index.Value()].layer;
}

std::vector<EntityId> Scene::QueryEntities(const Query& query) const {
    std::vector<EntityId> result;
    result.reserve(liveCount_);
    for (std::uint32_t index = 0; index < slots_.size(); ++index) {
        const Slot& slot = slots_[index];
        if (!slot.alive || (slot.layer & query.layerMask) == 0
                || (!query.tag.empty() && slot.tag != query.tag)
                || (!query.name.empty() && slot.name != query.name)
                || (query.activeOnly && !ActiveInHierarchy(index))) {
            continue;
        }
        result.push_back(EntityId{index, slot.generation});
    }
    return result;
}

bool Scene::ActiveInHierarchy(std::uint32_t index) const noexcept {
    for (std::uint32_t i = index; i != kNone; i = slots_[i].parent) {
        if (!slots_[i].active) {
            return false;
        }
    }
    return true;
}

void Scene::MarkWorldDirty(std::uint32_t index) noexcept {
    slots_[index].worldDirty = true;
    for (std::uint32_t child = slots_[index].firstChild; child != kNone; child = slots_[child].nextSibling) {
        MarkWorldDirty(child);
    }
}

DirectX::XMFLOAT4X4 Scene::ComposeWorld(std::uint32_t index) const noexcept {
    using namespace DirectX;
    Slot& slot = const_cast<Slot&>(slots_[index]);
    if (!slot.worldDirty) {
        return slot.worldMatrix;
    }
    XMMATRIX world = LocalMatrix(slot.transform);
    if (slot.parent != kNone) {
        const XMFLOAT4X4 parentWorld = ComposeWorld(slot.parent);
        world = world * XMLoadFloat4x4(&parentWorld);
    }
    XMStoreFloat4x4(&slot.worldMatrix, world);
    slot.worldDirty = false;
    return slot.worldMatrix;
}

std::size_t Scene::DepthOf(std::uint32_t index) const noexcept {
    std::size_t depth = 0;
    for (std::uint32_t p = slots_[index].parent; p != kNone; p = slots_[p].parent) {
        ++depth;
    }
    return depth;
}

std::size_t Scene::HeightOf(std::uint32_t index) const {
    // Breadth-first over the subtree; `levels` runs parallel to `queue`.
    std::vector<std::uint32_t> queue{index};
    std::vector<std::size_t> levels{0};
    std::size_t height = 0;
    for (std::size_t i = 0; i < queue.size(); ++i) {
        height = std::max(height, levels[i]);
        for (std::uint32_t child = slots_[queue[i]].firstChild; child != kNone;
                child = slots_[child].nextSibling) {
            queue.push_back(child);
            levels.push_back(levels[i] + 1);
        }
    }
    return height;
}

// --- Slot and tree maintenance ------------------------------------------------------------------

std::uint32_t Scene::AcquireSlot() {
    if (freeHead_ != kNone) {
        const std::uint32_t index = freeHead_;
        freeHead_ = slots_[index].nextFree;
        slots_[index].nextFree = kNone;
        return index;
    }
    slots_.emplace_back();
    return static_cast<std::uint32_t>(slots_.size() - 1);
}

void Scene::Link(std::uint32_t index, std::uint32_t parent) noexcept {
    Slot& child = slots_[index];
    Slot& owner = slots_[parent];
    child.parent = parent;
    child.prevSibling = owner.lastChild;
    child.nextSibling = kNone;
    if (owner.lastChild != kNone) {
        slots_[owner.lastChild].nextSibling = index;
    } else {
        owner.firstChild = index;
    }
    owner.lastChild = index;
}

void Scene::Unlink(std::uint32_t index) noexcept {
    Slot& child = slots_[index];
    if (child.parent == kNone) {
        return;
    }
    Slot& owner = slots_[child.parent];
    if (child.prevSibling != kNone) {
        slots_[child.prevSibling].nextSibling = child.nextSibling;
    } else {
        owner.firstChild = child.nextSibling;
    }
    if (child.nextSibling != kNone) {
        slots_[child.nextSibling].prevSibling = child.prevSibling;
    } else {
        owner.lastChild = child.prevSibling;
    }
    child.parent = kNone;
    child.prevSibling = kNone;
    child.nextSibling = kNone;
}

void Scene::Release(std::uint32_t index) noexcept {
    Slot& slot = slots_[index];
    slot.alive = false;
    slot.active = true;
    slot.layer = 0;
    slot.tag.clear();
    slot.name.clear();
    slot.transform = Transform{};
    slot.worldMatrix = DirectX::XMFLOAT4X4{
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f};
    slot.worldDirty = true;
    slot.mesh.reset();
    slot.material.reset();
    slot.parent = kNone;
    slot.firstChild = kNone;
    slot.lastChild = kNone;
    slot.prevSibling = kNone;
    slot.nextSibling = kNone;
    --liveCount_;
    // Every id issued for this slot carries the old generation, so bumping it retires them all. A
    // slot whose generation would wrap is retired for good instead of recycled: after 2^32 - 1
    // reuses a wrapped counter could make a very old id valid again.
    if (slot.generation == std::numeric_limits<std::uint32_t>::max()) {
        return;
    }
    ++slot.generation;
    slot.nextFree = freeHead_;
    freeHead_ = index;
}

// --- Entities -----------------------------------------------------------------------------------

Result<EntityId> Scene::Create(const EntityDesc& description) {
    if (auto allowed = RequireStructureChangeAllowed(); !allowed) {
        return allowed.GetError();
    }
    auto transform = NormalizeTransform(description.transform);
    if (!transform) {
        return transform.GetError();
    }
    std::uint32_t parentIndex = kNone;
    if (!description.parent.IsNull()) {
        auto parent = Resolve(description.parent);
        if (!parent) {
            return parent.GetError();
        }
        parentIndex = parent.Value();
        if (DepthOf(parentIndex) + 1 > kMaxHierarchyDepth) {
            return MakeError(ErrorCode::OutOfRange, "The hierarchy is limited to "
                + std::to_string(kMaxHierarchyDepth) + " levels below a root.");
        }
    }
    if (liveCount_ >= kMaxEntities) {
        return MakeError(ErrorCode::ResourceLimit,
            "A scene holds at most " + std::to_string(kMaxEntities) + " entities.");
    }

    // Nothing above changed the scene; AcquireSlot is the only step that can throw (allocation).
    const std::uint32_t index = AcquireSlot();
    Slot& slot = slots_[index];
    slot.alive = true;
    slot.active = description.active;
    slot.layer = description.layer;
    slot.tag = description.tag;
    slot.name = description.name;
    slot.transform = transform.Value();
    slot.worldDirty = true;
    slot.mesh = description.mesh;
    slot.material = description.mesh ? description.material : MaterialHandle{};
    if (parentIndex != kNone) {
        Link(index, parentIndex);
    }
    ++liveCount_;
    return EntityId{index, slot.generation};
}

Result<EntityId> Scene::CreateModel(const Model& model, const Transform& transform, EntityId parent) {
    if (auto allowed = RequireStructureChangeAllowed(); !allowed) {
        return allowed.GetError();
    }
    const auto parts = model.Parts();
    if (liveCount_ + 1 + parts.size() > kMaxEntities) {
        return MakeError(ErrorCode::ResourceLimit,
            "Model '" + model.Source() + "' does not fit: a scene holds at most "
            + std::to_string(kMaxEntities) + " entities.");
    }
    EntityDesc rootDescription;
    rootDescription.transform = transform;
    rootDescription.parent = parent;
    auto root = Create(rootDescription);
    if (!root) {
        return root;
    }
    for (const ModelPart& part : parts) {
        EntityDesc childDescription;
        childDescription.mesh = part.mesh;
        childDescription.material = part.material;
        childDescription.parent = root.Value();
        if (auto child = Create(childDescription); !child) {
            // All or nothing: a half-built model must not stay in the scene.
            static_cast<void>(Destroy(root.Value()));
            return child;
        }
    }
    return root;
}

Result<void> Scene::Destroy(EntityId id) {
    if (auto allowed = RequireStructureChangeAllowed(); !allowed) {
        return allowed;
    }
    auto resolved = Resolve(id);
    if (!resolved) {
        return resolved.GetError();
    }
    const std::uint32_t root = resolved.Value();

    // Collect first (the only step that can throw), then change the scene.
    std::vector<std::uint32_t> doomed{root};
    for (std::size_t i = 0; i < doomed.size(); ++i) {
        for (std::uint32_t child = slots_[doomed[i]].firstChild; child != kNone;
                child = slots_[child].nextSibling) {
            doomed.push_back(child);
        }
    }
    Unlink(root);
    for (auto it = doomed.rbegin(); it != doomed.rend(); ++it) {
        Release(*it);
    }
    return {};
}

// --- Transform ----------------------------------------------------------------------------------

Result<Transform> Scene::GetTransform(EntityId id) const {
    auto index = Resolve(id);
    if (!index) {
        return index.GetError();
    }
    return slots_[index.Value()].transform;
}

Result<void> Scene::SetTransform(EntityId id, const Transform& transform) {
    auto index = Resolve(id);
    if (!index) {
        return index.GetError();
    }
    auto normalized = NormalizeTransform(transform);
    if (!normalized) {
        return normalized.GetError();
    }
    slots_[index.Value()].transform = normalized.Value();
    MarkWorldDirty(index.Value());
    return {};
}

Result<void> Scene::SetPosition(EntityId id, const DirectX::XMFLOAT3& position) {
    auto index = Resolve(id);
    if (!index) {
        return index.GetError();
    }
    Transform updated = slots_[index.Value()].transform;
    updated.position = position;
    auto normalized = NormalizeTransform(updated);
    if (!normalized) {
        return normalized.GetError();
    }
    slots_[index.Value()].transform = normalized.Value();
    MarkWorldDirty(index.Value());
    return {};
}

Result<DirectX::XMFLOAT4X4> Scene::WorldMatrix(EntityId id) const {
    auto index = Resolve(id);
    if (!index) {
        return index.GetError();
    }
    return ComposeWorld(index.Value());
}

// --- Hierarchy ----------------------------------------------------------------------------------

Result<void> Scene::SetParent(EntityId id, EntityId parent) {
    if (auto allowed = RequireStructureChangeAllowed(); !allowed) {
        return allowed;
    }
    auto child = Resolve(id);
    if (!child) {
        return child.GetError();
    }
    const std::uint32_t childIndex = child.Value();
    std::uint32_t parentIndex = kNone;
    if (!parent.IsNull()) {
        auto resolvedParent = Resolve(parent);
        if (!resolvedParent) {
            return resolvedParent.GetError();
        }
        parentIndex = resolvedParent.Value();
    }
    if (parentIndex == childIndex) {
        return MakeError(ErrorCode::InvalidArgument, "An entity cannot be its own parent.");
    }
    for (std::uint32_t ancestor = parentIndex; ancestor != kNone; ancestor = slots_[ancestor].parent) {
        if (ancestor == childIndex) {
            return MakeError(ErrorCode::InvalidArgument,
                "Parenting entity " + Describe(id) + " there would create a cycle: the new parent is "
                "one of its descendants.");
        }
    }
    if (slots_[childIndex].parent == parentIndex) {
        return {};
    }
    const std::size_t rootDepth = parentIndex == kNone ? 0 : DepthOf(parentIndex) + 1;
    if (rootDepth + HeightOf(childIndex) > kMaxHierarchyDepth) {
        return MakeError(ErrorCode::OutOfRange, "The hierarchy is limited to "
            + std::to_string(kMaxHierarchyDepth) + " levels below a root.");
    }
    Unlink(childIndex);
    if (parentIndex != kNone) {
        Link(childIndex, parentIndex);
    }
    MarkWorldDirty(childIndex);
    return {};
}

Result<EntityId> Scene::Parent(EntityId id) const {
    auto index = Resolve(id);
    if (!index) {
        return index.GetError();
    }
    const std::uint32_t parent = slots_[index.Value()].parent;
    if (parent == kNone) {
        return kNullEntity;
    }
    return EntityId{parent, slots_[parent].generation};
}

// --- Activation ---------------------------------------------------------------------------------

Result<void> Scene::SetActive(EntityId id, bool active) {
    auto index = Resolve(id);
    if (!index) {
        return index.GetError();
    }
    slots_[index.Value()].active = active;
    return {};
}

Result<bool> Scene::IsActive(EntityId id) const {
    auto index = Resolve(id);
    if (!index) {
        return index.GetError();
    }
    return slots_[index.Value()].active;
}

Result<bool> Scene::IsActiveInHierarchy(EntityId id) const {
    auto index = Resolve(id);
    if (!index) {
        return index.GetError();
    }
    return ActiveInHierarchy(index.Value());
}

// --- Rendering ----------------------------------------------------------------------------------

Result<void> Scene::SetRender(EntityId id, MeshHandle mesh, MaterialHandle material) {
    auto index = Resolve(id);
    if (!index) {
        return index.GetError();
    }
    Slot& slot = slots_[index.Value()];
    slot.material = mesh ? std::move(material) : MaterialHandle{};
    slot.mesh = std::move(mesh);
    return {};
}

Result<void> Scene::SetMaterial(EntityId id, MaterialHandle material) {
    auto index = Resolve(id);
    if (!index) {
        return index.GetError();
    }
    Slot& slot = slots_[index.Value()];
    if (!slot.mesh) {
        return MakeError(ErrorCode::InvalidArgument,
            "Entity " + Describe(id) + " has no mesh, so a material would never be drawn.");
    }
    slot.material = std::move(material);
    return {};
}

std::span<const RenderItem> Scene::BuildRenderItems() {
    renderItems_.clear();
    if (renderItems_.capacity() < liveCount_) {
        renderItems_.reserve(std::max(liveCount_, renderItems_.capacity() * 2));
    }
    skippedItems_ = 0;
    for (std::uint32_t index = 0; index < slots_.size(); ++index) {
        const Slot& slot = slots_[index];
        if (!slot.alive || !slot.mesh || !ActiveInHierarchy(index)) {
            continue;
        }
        const DirectX::XMFLOAT4X4 world = ComposeWorld(index);
        if (!IsFinite(world)) {
            ++skippedItems_;
            continue;
        }
        renderItems_.push_back(RenderItem{slot.mesh, world, slot.material});
    }
    return renderItems_;
}

std::span<const RenderItem> Scene::BuildRenderItems(const DirectX::XMMATRIX& viewProjection) {
    // The scene deliberately treats mesh handles as opaque. Guessing a radius from entity scale
    // cannot bound an arbitrary mesh, and camera-only filtering loses off-screen shadow casters.
    // Keep this legacy overload conservative; the renderer now filters its color/shadow lists
    // independently with the actual immutable mesh bounds.
    (void)viewProjection;
    return BuildRenderItems();
}

} // namespace hollow
