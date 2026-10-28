#pragma once

#include "Engine/Core/Result.h"
#include "Engine/Renderer/Model.h"
#include "Engine/Renderer/RenderHandles.h"
#include "Engine/Renderer/RenderItem.h"
#include "Engine/World/Transform.h"

#include <DirectXMath.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hollow {

// Stable handle of an entity: the slot index plus the generation the slot had when the entity was
// created. Destroying an entity bumps its slot's generation, so an id that outlives its entity can
// never address whatever entity reuses the slot later - every Scene call compares the generation
// and answers NotFound for a stale id. Generation 0 is never used by a live entity, which makes the
// default-constructed id the "null" id (also the parent of a root entity). An id is not tagged with
// the scene that issued it: handing it to another scene is a programming error that may address
// whatever entity lives in that slot there.
struct EntityId {
    std::uint32_t index = 0;
    std::uint32_t generation = 0;

    [[nodiscard]] constexpr bool IsNull() const noexcept { return generation == 0; }
    friend constexpr bool operator==(const EntityId&, const EntityId&) = default;
};

inline constexpr EntityId kNullEntity{};

// Creation parameters. Every field has a usable default, so `scene.Create()` is a root entity at the
// origin with nothing to draw.
struct EntityDesc {
    Transform transform{};
    std::uint32_t layer = 0;
    std::string tag;
    std::string name;
    // Optional render data. Meshes and materials are shared handles: many entities may use the same
    // mesh, and the same mesh may carry different materials. An entity without a mesh is not drawn
    // (a pure transform node, a parent, a collider-only object), and a material given without a
    // mesh is ignored. A null material draws with the renderer's default look (white, untextured,
    // matte).
    MeshHandle mesh;
    MaterialHandle material;
    EntityId parent{};
    bool active = true;
};

// The set of entities that make up the world, with a transform hierarchy and the render list that
// the renderer draws.
//
// Scope: a deliberately small container, not an ECS. An entity is a transform, an optional
// mesh + material pair, an "active" flag and its place in a parent/child tree. Later systems (the
// physics of 0.12) keep their own per-entity data keyed by EntityId and ask the scene for
// transforms; the scene knows nothing about them and nothing about Direct3D (it stores render
// handles only), so rendering, scene and physics have no circular dependency.
//
// Ownership and lifetime: the scene owns its entities and shares the mesh/material handles it was
// given. No call hands out a pointer or reference into the scene's storage - only ids and copies -
// so growing, destroying or reusing slots can never leave something dangling. The one exception is
// the span returned by BuildRenderItems, valid until the next call that modifies the scene.
//
// Errors: a stale, null or foreign id, an invalid transform, a hierarchy cycle and the like are
// reported through Result (NotFound / InvalidArgument / OutOfRange / ResourceLimit) and leave the
// scene unchanged. The scene is single-threaded.
//
// Hierarchy rules: SetParent keeps the child's LOCAL transform (it does not compensate to keep the
// world position); an entity cannot be its own parent or the parent of one of its ancestors; there
// are at most kMaxHierarchyDepth levels below a root; destroying an entity destroys its whole
// subtree; an entity is drawn and visited only if it and all its ancestors are active.
//
// Cost model: world matrices are cached per entity and invalidated recursively when a local transform
// or hierarchy link changes. A query composes at most kMaxHierarchyDepth + 1 matrices on a dirty chain;
// repeated queries of unchanged subtrees reuse the cached result.
class Scene final {
public:
    static constexpr std::size_t kMaxEntities = 1u << 20;
    static constexpr std::size_t kMaxHierarchyDepth = 32;

    // Reserves room for `reserveEntities` entities (slots and render list) so that creating up to
    // that many causes no reallocation. Throws std::invalid_argument above kMaxEntities.
    explicit Scene(std::size_t reserveEntities = 0);

    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;
    Scene(Scene&&) = delete;
    Scene& operator=(Scene&&) = delete;
    ~Scene() = default;

    // --- Entities -------------------------------------------------------------------------------

    // Fails with InvalidArgument for an invalid transform, NotFound for a stale parent,
    // OutOfRange when the parent would sit at the maximum depth, ResourceLimit at kMaxEntities.
    [[nodiscard]] Result<EntityId> Create(const EntityDesc& description = {});

    // Creates a root entity at `transform` (a child of `parent` when given) with one child entity
    // per model part, all with identity local transforms. Moving, deactivating or destroying the
    // returned root moves, hides or removes the whole model. All or nothing.
    [[nodiscard]] Result<EntityId> CreateModel(const Model& model, const Transform& transform = {},
        EntityId parent = {});

    // Destroys the entity and its descendants. Their ids become stale; their slots are reused.
    [[nodiscard]] Result<void> Destroy(EntityId id);

    [[nodiscard]] bool IsAlive(EntityId id) const noexcept;
    [[nodiscard]] Result<std::string> Name(EntityId id) const;
    [[nodiscard]] Result<std::string> Tag(EntityId id) const;
    [[nodiscard]] Result<std::uint32_t> Layer(EntityId id) const;
    struct Query {
        std::uint32_t layerMask = 0xFFFFFFFFu;
        std::string_view tag;
        std::string_view name;
        bool activeOnly = false;
    };
    [[nodiscard]] std::vector<EntityId> QueryEntities(const Query& query = {}) const;
    // Number of live entities.
    [[nodiscard]] std::size_t Count() const noexcept { return liveCount_; }

    // --- Transform ------------------------------------------------------------------------------

    [[nodiscard]] Result<Transform> GetTransform(EntityId id) const;
    // The rotation is normalized; nothing changes if the transform is invalid.
    [[nodiscard]] Result<void> SetTransform(EntityId id, const Transform& transform);
    [[nodiscard]] Result<void> SetPosition(EntityId id, const DirectX::XMFLOAT3& position);
    // World matrix (row-vector form) from the current local transforms of the entity and its
    // ancestors. May contain infinities if extreme scales are stacked; see BuildRenderItems.
    [[nodiscard]] Result<DirectX::XMFLOAT4X4> WorldMatrix(EntityId id) const;

    // --- Hierarchy ------------------------------------------------------------------------------

    // Makes `parent` the parent of `id`; a null parent makes it a root. Fails with
    // InvalidArgument for self-parenting or a cycle, OutOfRange beyond kMaxHierarchyDepth,
    // NotFound for a stale id. Setting the current parent again changes nothing.
    [[nodiscard]] Result<void> SetParent(EntityId id, EntityId parent);
    // The parent id, or the null id for a root.
    [[nodiscard]] Result<EntityId> Parent(EntityId id) const;

    // --- Activation -----------------------------------------------------------------------------

    [[nodiscard]] Result<void> SetActive(EntityId id, bool active);
    // The entity's own flag.
    [[nodiscard]] Result<bool> IsActive(EntityId id) const;
    // True only if the entity and every ancestor are active - the condition for being drawn.
    [[nodiscard]] Result<bool> IsActiveInHierarchy(EntityId id) const;

    // --- Rendering ------------------------------------------------------------------------------

    // Sets (or, with a null mesh, removes) the mesh and material of the entity.
    [[nodiscard]] Result<void> SetRender(EntityId id, MeshHandle mesh, MaterialHandle material = {});
    [[nodiscard]] Result<void> SetMaterial(EntityId id, MaterialHandle material);

    // Rebuilds the render list: one item per entity that is active in its hierarchy and has a mesh,
    // in slot order (not creation order - slots are reused), with the current world matrix. The
    // list lives in the scene and is rewritten in place; its storage only grows when the number of
    // live entities exceeds every earlier one (RenderListCapacity), never per frame.
    // An item whose world matrix is not finite (extreme scales stacked down a deep hierarchy) is
    // left out and counted in SkippedItemCount. The span is valid until the scene is modified
    // or BuildRenderItems is called again.
    [[nodiscard]] std::span<const RenderItem> BuildRenderItems();
    // Legacy overload: conservatively builds all items. Scene keeps opaque mesh handles; the
    // renderer performs opt-in bounds-aware culling independently for color and shadow passes.
    [[nodiscard]] std::span<const RenderItem> BuildRenderItems(const DirectX::XMMATRIX& viewProjection);
    [[nodiscard]] std::size_t RenderListCapacity() const noexcept { return renderItems_.capacity(); }
    // Items left out by the most recent BuildRenderItems because their world matrix was not finite.
    [[nodiscard]] std::size_t SkippedItemCount() const noexcept { return skippedItems_; }

    // Calls `visitor(EntityId)` for every entity that is active in its hierarchy, in slot order.
    // The visitor may read and change transforms, activation and render data; creating, destroying
    // or re-parenting entities while iterating fails with InvalidArgument (their calls return an
    // error), so the iteration can never visit a recycled slot.
    template <typename Visitor>
    void ForEachAll(Visitor&& visitor) const {
        for (std::uint32_t index = 0; index < slots_.size(); ++index) {
            const Slot& slot = slots_[index];
            if (slot.alive) visitor(EntityId{index, slot.generation});
        }
    }

    template <typename Visitor>
    void ForEachActive(Visitor&& visitor) {
        const IterationGuard guard(*this);
        for (std::uint32_t index = 0; index < slots_.size(); ++index) {
            const Slot& slot = slots_[index];
            if (slot.alive && ActiveInHierarchy(index)) {
                visitor(EntityId{index, slot.generation});
            }
        }
    }

private:
    friend struct SceneTestAccess;

    static constexpr std::uint32_t kNone = 0xFFFFFFFFu;

    struct Slot {
        std::uint32_t generation = 1;
        bool alive = false;
        bool active = true;
        std::uint32_t layer = 0;
        std::string tag;
        std::string name;
        Transform transform{};
        MeshHandle mesh;
        MaterialHandle material;
        std::uint32_t parent = kNone;
        std::uint32_t firstChild = kNone;
        std::uint32_t lastChild = kNone;
        std::uint32_t prevSibling = kNone;
        std::uint32_t nextSibling = kNone;
        std::uint32_t nextFree = kNone;
        mutable DirectX::XMFLOAT4X4 worldMatrix{
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f};
        mutable bool worldDirty = true;
    };

    class IterationGuard {
    public:
        explicit IterationGuard(Scene& scene) noexcept : scene_(scene), outer_(scene.iterating_) {
            scene_.iterating_ = true;
        }
        ~IterationGuard() { scene_.iterating_ = outer_; }
        IterationGuard(const IterationGuard&) = delete;
        IterationGuard& operator=(const IterationGuard&) = delete;
    private:
        Scene& scene_;
        bool outer_;
    };

    // Index of the live entity `id` names, or an error.
    [[nodiscard]] Result<std::uint32_t> Resolve(EntityId id) const;
    [[nodiscard]] Result<void> RequireStructureChangeAllowed() const;
    [[nodiscard]] bool ActiveInHierarchy(std::uint32_t index) const noexcept;
    [[nodiscard]] DirectX::XMFLOAT4X4 ComposeWorld(std::uint32_t index) const noexcept;
    void MarkWorldDirty(std::uint32_t index) noexcept;
    [[nodiscard]] std::size_t DepthOf(std::uint32_t index) const noexcept;
    // Number of levels below `index` (0 for a leaf).
    [[nodiscard]] std::size_t HeightOf(std::uint32_t index) const;
    [[nodiscard]] std::uint32_t AcquireSlot();
    void Link(std::uint32_t index, std::uint32_t parent) noexcept;
    void Unlink(std::uint32_t index) noexcept;
    void Release(std::uint32_t index) noexcept;

    std::vector<Slot> slots_;
    std::uint32_t freeHead_ = kNone;
    std::size_t liveCount_ = 0;
    std::vector<RenderItem> renderItems_;
    std::size_t skippedItems_ = 0;
    bool iterating_ = false;
};

} // namespace hollow
