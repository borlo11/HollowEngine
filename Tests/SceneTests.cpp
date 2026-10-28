// Scene, entity and transform tests (0.11). CPU only: the scene stores render handles without ever
// dereferencing them, so these tests use stand-in handles and need no window, device or GPU.
// The pixel-level check of the generated render list lives in SceneRenderTests.cpp.

#include "Engine/World/Scene.h"
#include "Engine/World/SceneSnapshot.h"
#include "Engine/World/Transform.h"

#include "TestSupport.h"

#include <DirectXMath.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <numbers>
#include <type_traits>
#include <utility>
#include <vector>

namespace hollow {

// Test-only window into the scene's slot table (see Scene::SceneTestAccess).
struct SceneTestAccess {
    static EntityId ForceGeneration(Scene& scene, EntityId id, std::uint32_t generation) {
        scene.slots_[id.index].generation = generation;
        return EntityId{id.index, generation};
    }
    static std::size_t SlotCount(const Scene& scene) { return scene.slots_.size(); }
};

} // namespace hollow

namespace {

using namespace hollow;
using namespace hollow::test;
using DirectX::XMFLOAT3;
using DirectX::XMFLOAT4X4;

// Stand-in handles. The scene only copies and compares them; it never touches the object they
// point to, so a handle that owns an int and *claims* to point at a Mesh/Material is enough. Two
// handles are the same mesh exactly when their get() pointers are equal.
MeshHandle FakeMesh() {
    auto owner = std::make_shared<int>(0);
    return MeshHandle(owner, reinterpret_cast<const Mesh*>(owner.get()));
}

MaterialHandle FakeMaterial() {
    auto owner = std::make_shared<int>(0);
    return MaterialHandle(owner, reinterpret_cast<const Material*>(owner.get()));
}

EntityId MakeEntity(Scene& scene, const Transform& transform = {}, EntityId parent = {},
        MeshHandle mesh = {}, MaterialHandle material = {}) {
    EntityDesc description;
    description.transform = transform;
    description.parent = parent;
    description.mesh = std::move(mesh);
    description.material = std::move(material);
    return RequireValue(scene.Create(description));
}

Transform At(float x, float y, float z) {
    Transform transform;
    transform.position = {x, y, z};
    return transform;
}

XMFLOAT3 Translation(const XMFLOAT4X4& matrix) {
    return {matrix._41, matrix._42, matrix._43};
}

void RequirePoint(const XMFLOAT3& actual, const XMFLOAT3& expected, double tolerance,
        std::string_view label, std::source_location location = std::source_location::current()) {
    RequireNear(actual.x, expected.x, tolerance, std::string(label) + " x", location);
    RequireNear(actual.y, expected.y, tolerance, std::string(label) + " y", location);
    RequireNear(actual.z, expected.z, tolerance, std::string(label) + " z", location);
}

XMFLOAT3 TransformPoint(const XMFLOAT4X4& matrix, XMFLOAT3 point) {
    using namespace DirectX;
    XMFLOAT3 result;
    XMStoreFloat3(&result, XMVector3TransformCoord(XMLoadFloat3(&point), XMLoadFloat4x4(&matrix)));
    return result;
}

XMFLOAT4X4 WorldOf(Scene& scene, EntityId id) {
    return RequireValue(scene.WorldMatrix(id));
}

// --- Transform ------------------------------------------------------------------------------------

HOLLOW_TEST(TransformDefaultsAreTheIdentity) {
    const Transform transform;
    const XMFLOAT4X4 matrix = [&] {
        XMFLOAT4X4 result;
        DirectX::XMStoreFloat4x4(&result, LocalMatrix(transform));
        return result;
    }();
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            RequireNear(matrix.m[row][column], row == column ? 1.0 : 0.0, 1e-6, "identity entry");
        }
    }
    const Transform normalized = RequireValue(NormalizeTransform(transform));
    RequireNear(normalized.rotation.w, 1.0, 0.0, "identity quaternion survives normalization");
}

HOLLOW_TEST(LocalMatrixScalesThenRotatesThenTranslates) {
    // (1,0,0): scale x2 -> (2,0,0); a quarter turn around +Y sends +X to -Z -> (0,0,-2); move -> (1,2,1).
    Transform transform;
    transform.position = {1.0f, 2.0f, 3.0f};
    transform.rotation = RotationAroundY(std::numbers::pi_v<float> * 0.5f);
    transform.scale = {2.0f, 1.0f, 1.0f};
    XMFLOAT4X4 matrix;
    DirectX::XMStoreFloat4x4(&matrix, LocalMatrix(transform));
    RequirePoint(TransformPoint(matrix, {1.0f, 0.0f, 0.0f}), {1.0f, 2.0f, 1.0f}, 1e-5, "scale, rotate, translate");
    // The scale acts in the object's own axes: rotating first and scaling afterwards would give
    // (0,0,-1) here, not (0,0,-2).
    RequirePoint(TransformPoint(matrix, {0.0f, 0.0f, 0.0f}), {1.0f, 2.0f, 3.0f}, 1e-6, "origin lands on the position");
}

HOLLOW_TEST(RotationAroundYMatchesTheRotationMatrix) {
    for (const float angle : {0.0f, 0.3f, -1.2f, 2.5f, std::numbers::pi_v<float>}) {
        Transform transform;
        transform.rotation = RotationAroundY(angle);
        XMFLOAT4X4 fromTransform;
        DirectX::XMStoreFloat4x4(&fromTransform, LocalMatrix(transform));
        XMFLOAT4X4 expected;
        DirectX::XMStoreFloat4x4(&expected, DirectX::XMMatrixRotationY(angle));
        for (int row = 0; row < 4; ++row) {
            for (int column = 0; column < 4; ++column) {
                RequireNear(fromTransform.m[row][column], expected.m[row][column], 1e-6, "rotation entry");
            }
        }
    }
}

HOLLOW_TEST(NormalizeTransformScalesTheQuaternionToUnitLength) {
    Transform transform;
    transform.rotation = {0.0f, 0.0f, 0.0f, 2.0f};
    Transform normalized = RequireValue(NormalizeTransform(transform));
    RequireNear(normalized.rotation.w, 1.0, 1e-7, "w");
    transform.rotation = {0.0f, 3.0f, 0.0f, 4.0f};
    normalized = RequireValue(NormalizeTransform(transform));
    RequireNear(normalized.rotation.y, 0.6, 1e-6, "y");
    RequireNear(normalized.rotation.w, 0.8, 1e-6, "w");
    // Huge but finite components must not overflow the length computation.
    transform.rotation = {1.0e30f, 0.0f, 0.0f, 1.0e30f};
    normalized = RequireValue(NormalizeTransform(transform));
    RequireNear(normalized.rotation.x, std::sqrt(0.5), 1e-6, "x of a huge quaternion");
}

HOLLOW_TEST(NormalizeTransformRejectsInvalidValues) {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    const auto expectInvalid = [](Transform transform, std::string_view needle) {
        RequireError(NormalizeTransform(transform), ErrorCode::InvalidArgument, needle);
    };
    const auto expectRange = [](Transform transform, std::string_view needle) {
        RequireError(NormalizeTransform(transform), ErrorCode::OutOfRange, needle);
    };
    Transform t;
    t.position = {nan, 0.0f, 0.0f};
    expectInvalid(t, "position must be finite");
    t = {};
    t.position = {0.0f, inf, 0.0f};
    expectInvalid(t, "position must be finite");
    t = {};
    t.position = {0.0f, 0.0f, kMaxTransformCoordinate * 2.0f};
    expectRange(t, "position must stay within");
    t = {};
    t.position = {-kMaxTransformCoordinate * 2.0f, 0.0f, 0.0f};
    expectRange(t, "position must stay within");

    t = {};
    t.rotation = {0.0f, 0.0f, 0.0f, 0.0f};
    expectInvalid(t, "non-zero quaternion");
    t.rotation = {0.0f, nan, 0.0f, 1.0f};
    expectInvalid(t, "rotation must be finite");
    t.rotation = {inf, 0.0f, 0.0f, 1.0f};
    expectInvalid(t, "rotation must be finite");
    // Pure noise: tiny components that would normalize to garbage.
    t.rotation = {1e-8f, 0.0f, 0.0f, 1e-8f};
    expectInvalid(t, "non-zero quaternion");

    t = {};
    t.scale = {0.0f, 1.0f, 1.0f};
    expectRange(t, "scale components");
    t.scale = {1.0f, -1.0f, 1.0f};
    expectRange(t, "negative (mirroring) scale is not supported");
    t.scale = {1.0f, 1.0f, nan};
    expectInvalid(t, "scale must be finite");
    t.scale = {inf, 1.0f, 1.0f};
    expectInvalid(t, "scale must be finite");
    t.scale = {1.0f, kMaxTransformScale * 2.0f, 1.0f};
    expectRange(t, "scale components");
    t.scale = {kMinTransformScale * 0.5f, 1.0f, 1.0f};
    expectRange(t, "scale components");

    // Every component of every vector is checked, not just the first one.
    for (int axis = 0; axis < 3; ++axis) {
        const auto axisOf = [axis](XMFLOAT3& v) -> float& { return axis == 0 ? v.x : (axis == 1 ? v.y : v.z); };
        for (const float bad : {nan, inf, -inf}) {
            t = {};
            axisOf(t.position) = bad;
            expectInvalid(t, "position must be finite");
            t = {};
            axisOf(t.scale) = bad;
            expectInvalid(t, "scale must be finite");
        }
        for (const float far : {kMaxTransformCoordinate * 2.0f, -kMaxTransformCoordinate * 2.0f}) {
            t = {};
            axisOf(t.position) = far;
            expectRange(t, "position must stay within");
        }
        for (const float badScale : {0.0f, -1.0f, kMinTransformScale * 0.5f, kMaxTransformScale * 2.0f}) {
            t = {};
            axisOf(t.scale) = badScale;
            expectRange(t, "scale components");
        }
        t = {};
        axisOf(t.position) = kMaxTransformCoordinate;
        axisOf(t.scale) = kMaxTransformScale;
        RequireValue(NormalizeTransform(t));
        axisOf(t.position) = -kMaxTransformCoordinate;
        axisOf(t.scale) = kMinTransformScale;
        RequireValue(NormalizeTransform(t));
    }
    for (int component = 0; component < 4; ++component) {
        for (const float bad : {nan, inf, -inf}) {
            t = {};
            float* parts[4] = {&t.rotation.x, &t.rotation.y, &t.rotation.z, &t.rotation.w};
            *parts[component] = bad;
            expectInvalid(t, "rotation must be finite");
        }
    }

    // The limits themselves are valid.
    t = {};
    t.scale = {kMinTransformScale, kMaxTransformScale, 1.0f};
    t.position = {kMaxTransformCoordinate, -kMaxTransformCoordinate, 0.0f};
    RequireValue(NormalizeTransform(t));
}

HOLLOW_TEST(IsFiniteDetectsEveryEntry) {
    XMFLOAT4X4 matrix;
    DirectX::XMStoreFloat4x4(&matrix, DirectX::XMMatrixIdentity());
    Require(IsFinite(matrix), "identity is finite");
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            XMFLOAT4X4 broken = matrix;
            broken.m[row][column] = std::numeric_limits<float>::infinity();
            Require(!IsFinite(broken), "an infinity anywhere is detected");
            broken.m[row][column] = std::numeric_limits<float>::quiet_NaN();
            Require(!IsFinite(broken), "a NaN anywhere is detected");
        }
    }
}

// --- Entities and ids -----------------------------------------------------------------------------

HOLLOW_TEST(IdsAreValueTypes) {
    static_assert(!std::is_copy_constructible_v<Scene> && !std::is_move_constructible_v<Scene>,
        "a scene hands out ids, never pointers, and is neither copied nor moved");
    const EntityId null;
    Require(null.IsNull() && kNullEntity.IsNull() && null == kNullEntity, "default id is the null id");
    Require(!(EntityId{3, 1} == EntityId{3, 2}), "generation is part of the identity");
    Require(!(EntityId{3, 1} == EntityId{4, 1}), "index is part of the identity");
    Require(!EntityId{0, 1}.IsNull(), "index 0 with generation 1 is a real entity");
}

HOLLOW_TEST(CreateAndDestroyEntities) {
    Scene scene;
    RequireEqual(scene.Count(), std::size_t{0}, "an empty scene");
    const EntityId a = MakeEntity(scene);
    const EntityId b = MakeEntity(scene, At(1.0f, 2.0f, 3.0f));
    Require(a != b, "distinct ids");
    Require(!a.IsNull() && !b.IsNull(), "live ids are never null");
    RequireEqual(scene.Count(), std::size_t{2}, "two entities");
    Require(scene.IsAlive(a) && scene.IsAlive(b), "both alive");

    RequireOk(scene.Destroy(a));
    RequireEqual(scene.Count(), std::size_t{1}, "one entity left");
    Require(!scene.IsAlive(a) && scene.IsAlive(b), "only the destroyed one is gone");
    RequirePoint(RequireValue(scene.GetTransform(b)).position, {1.0f, 2.0f, 3.0f}, 0.0, "the survivor is untouched");
}

HOLLOW_TEST(DestroyedIdsAreRejectedByEveryOperation) {
    Scene scene;
    const EntityId live = MakeEntity(scene);
    const EntityId gone = MakeEntity(scene);
    RequireOk(scene.Destroy(gone));

    const std::string_view stale = "stale";
    RequireError(scene.Destroy(gone), ErrorCode::NotFound, stale);
    RequireError(scene.GetTransform(gone), ErrorCode::NotFound, stale);
    RequireError(scene.SetTransform(gone, {}), ErrorCode::NotFound, stale);
    RequireError(scene.SetPosition(gone, {}), ErrorCode::NotFound, stale);
    RequireError(scene.WorldMatrix(gone), ErrorCode::NotFound, stale);
    RequireError(scene.SetParent(gone, live), ErrorCode::NotFound, stale);
    RequireError(scene.SetParent(live, gone), ErrorCode::NotFound, stale);
    RequireError(scene.Parent(gone), ErrorCode::NotFound, stale);
    RequireError(scene.SetActive(gone, false), ErrorCode::NotFound, stale);
    RequireError(scene.IsActive(gone), ErrorCode::NotFound, stale);
    RequireError(scene.IsActiveInHierarchy(gone), ErrorCode::NotFound, stale);
    RequireError(scene.SetRender(gone, FakeMesh()), ErrorCode::NotFound, stale);
    RequireError(scene.SetMaterial(gone, FakeMaterial()), ErrorCode::NotFound, stale);
    EntityDesc withStaleParent;
    withStaleParent.parent = gone;
    RequireError(scene.Create(withStaleParent), ErrorCode::NotFound, stale);
    RequireEqual(scene.Count(), std::size_t{1}, "the rejected calls changed nothing");
    Require(scene.IsAlive(live), "the live entity is untouched");
}

HOLLOW_TEST(NullAndUnknownIdsAreRejected) {
    Scene scene;
    const EntityId live = MakeEntity(scene);
    Require(!scene.IsAlive(kNullEntity), "null id is never alive");
    RequireError(scene.Destroy(kNullEntity), ErrorCode::NotFound, "null entity id");
    RequireError(scene.GetTransform(EntityId{0, 0}), ErrorCode::NotFound, "null entity id");
    Require(!scene.IsAlive(EntityId{500, 1}), "an index past the slot table is not alive");
    RequireError(scene.GetTransform(EntityId{500, 1}), ErrorCode::NotFound, "stale");
    Require(!scene.IsAlive(EntityId{live.index, live.generation + 1}), "a wrong generation is not alive");
    Require(scene.IsAlive(live), "the real id still is");
}

HOLLOW_TEST(RecycledSlotsDoNotRevive_StaleIds) {
    Scene scene;
    const EntityId first = MakeEntity(scene, At(1.0f, 0.0f, 0.0f));
    RequireOk(scene.Destroy(first));
    const EntityId second = MakeEntity(scene, At(2.0f, 0.0f, 0.0f));
    RequireEqual(second.index, first.index, "the freed slot is reused");
    Require(second.generation != first.generation, "with a new generation");
    Require(!scene.IsAlive(first), "the old id stays dead");
    RequireError(scene.SetPosition(first, {9.0f, 9.0f, 9.0f}), ErrorCode::NotFound, "stale");
    RequireError(scene.Destroy(first), ErrorCode::NotFound, "stale");
    Require(scene.IsAlive(second), "the new entity survived the stale calls");
    RequirePoint(RequireValue(scene.GetTransform(second)).position, {2.0f, 0.0f, 0.0f}, 0.0,
        "and was not modified by them");
}

HOLLOW_TEST(SlotsAreRetiredInsteadOfWrappingTheGeneration) {
    Scene scene;
    EntityId a = MakeEntity(scene);
    a = SceneTestAccess::ForceGeneration(scene, a, std::numeric_limits<std::uint32_t>::max() - 1);
    RequireOk(scene.Destroy(a));
    const EntityId b = MakeEntity(scene); // generation max: the last one this slot can issue
    RequireEqual(b.index, a.index, "the slot is reused once more");
    RequireEqual(b.generation, std::numeric_limits<std::uint32_t>::max(), "at the highest generation");
    RequireOk(scene.Destroy(b));
    const EntityId c = MakeEntity(scene);
    Require(c.index != a.index, "an exhausted slot is never reused");
    Require(!scene.IsAlive(a) && !scene.IsAlive(b), "neither old id came back to life");
    RequireEqual(SceneTestAccess::SlotCount(scene), std::size_t{2}, "a fresh slot was added");
}

HOLLOW_TEST(EntityLimitIsEnforced) {
    RequireThrows<std::invalid_argument>([] { Scene tooBig(Scene::kMaxEntities + 1); },
        "reserving more than the limit is rejected");
    Scene scene(Scene::kMaxEntities);
    EntityId last;
    for (std::size_t i = 0; i < Scene::kMaxEntities; ++i) {
        last = MakeEntity(scene);
    }
    RequireEqual(scene.Count(), Scene::kMaxEntities, "the scene is full");
    RequireError(scene.Create(), ErrorCode::ResourceLimit, "at most");
    RequireOk(scene.Destroy(last));
    MakeEntity(scene); // room again
    RequireError(scene.Create(), ErrorCode::ResourceLimit, "at most");
    RequireEqual(scene.Count(), Scene::kMaxEntities, "still exactly full");
}

HOLLOW_TEST(DestroyingEntitiesReleasesTheirRenderHandles) {
    Scene scene;
    const MeshHandle mesh = FakeMesh();
    const MaterialHandle material = FakeMaterial();
    const EntityId parent = MakeEntity(scene, {}, {}, mesh, material);
    const EntityId child = MakeEntity(scene, {}, parent, mesh, material);
    RequireEqual(mesh.use_count(), 3L, "the test and two entities hold the mesh");
    RequireEqual(material.use_count(), 3L, "and the material");
    RequireOk(scene.Destroy(child));
    RequireEqual(mesh.use_count(), 2L, "a destroyed entity lets go of its mesh");
    RequireEqual(material.use_count(), 2L, "and of its material");
    RequireOk(scene.Destroy(parent));
    RequireEqual(mesh.use_count(), 1L, "destroying the parent releases the whole subtree");
    RequireEqual(material.use_count(), 1L, "including materials");
    // The recycled slot starts clean: no stale render data from its previous owner.
    const EntityId fresh = MakeEntity(scene);
    RequireEqual(scene.BuildRenderItems().size(), std::size_t{0}, "a new entity in a reused slot draws nothing");
    RequireEqual(mesh.use_count(), 1L, "and holds nothing");
    static_cast<void>(fresh);
}

HOLLOW_TEST(InvalidDescriptionsCreateNothing) {
    Scene scene;
    EntityDesc description;
    description.transform.scale = {0.0f, 1.0f, 1.0f};
    RequireError(scene.Create(description), ErrorCode::OutOfRange, "scale");
    description.transform = {};
    description.transform.position = {std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f};
    RequireError(scene.Create(description), ErrorCode::InvalidArgument, "position");
    RequireEqual(scene.Count(), std::size_t{0}, "nothing was created");
    RequireEqual(SceneTestAccess::SlotCount(scene), std::size_t{0}, "and no slot was allocated");
}

// --- Transforms -----------------------------------------------------------------------------------

HOLLOW_TEST(SetTransformValidatesAndNormalizes) {
    Scene scene;
    const EntityId id = MakeEntity(scene);
    Transform transform;
    transform.position = {1.0f, 2.0f, 3.0f};
    transform.rotation = {0.0f, 0.0f, 0.0f, 5.0f};
    transform.scale = {1.0f, 2.0f, 3.0f};
    RequireOk(scene.SetTransform(id, transform));
    const Transform stored = RequireValue(scene.GetTransform(id));
    RequireNear(stored.rotation.w, 1.0, 1e-7, "stored rotation is unit length");
    RequirePoint(stored.scale, {1.0f, 2.0f, 3.0f}, 0.0, "scale");

    Transform bad = transform;
    bad.scale.y = -2.0f;
    RequireError(scene.SetTransform(id, bad), ErrorCode::OutOfRange, "negative");
    RequirePoint(RequireValue(scene.GetTransform(id)).scale, {1.0f, 2.0f, 3.0f}, 0.0, "a rejected update changes nothing");

    RequireError(scene.SetPosition(id, {std::numeric_limits<float>::infinity(), 0.0f, 0.0f}),
        ErrorCode::InvalidArgument, "position");
    RequirePoint(RequireValue(scene.GetTransform(id)).position, {1.0f, 2.0f, 3.0f}, 0.0, "position unchanged");
    RequireOk(scene.SetPosition(id, {4.0f, 5.0f, 6.0f}));
    const Transform moved = RequireValue(scene.GetTransform(id));
    RequirePoint(moved.position, {4.0f, 5.0f, 6.0f}, 0.0, "SetPosition");
    RequirePoint(moved.scale, {1.0f, 2.0f, 3.0f}, 0.0, "SetPosition keeps the scale");
    RequireNear(moved.rotation.w, 1.0, 1e-7, "and the rotation");
}

HOLLOW_TEST(WorldMatrixOfARootIsItsLocalMatrix) {
    Scene scene;
    Transform transform;
    transform.position = {1.0f, 2.0f, 3.0f};
    transform.rotation = RotationAroundY(0.7f);
    transform.scale = {2.0f, 3.0f, 4.0f};
    const EntityId id = MakeEntity(scene, transform);
    XMFLOAT4X4 expected;
    DirectX::XMStoreFloat4x4(&expected, LocalMatrix(RequireValue(NormalizeTransform(transform))));
    const XMFLOAT4X4 world = WorldOf(scene, id);
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            RequireNear(world.m[row][column], expected.m[row][column], 1e-6, "world entry");
        }
    }
}

HOLLOW_TEST(ChildWorldIsLocalTimesParentWorld) {
    Scene scene;
    Transform parentTransform = At(10.0f, 0.0f, 0.0f);
    parentTransform.scale = {2.0f, 2.0f, 2.0f};
    const EntityId parent = MakeEntity(scene, parentTransform);
    const EntityId child = MakeEntity(scene, At(1.0f, 0.0f, 0.0f), parent);
    // The child's own offset is scaled by the parent: 1 * 2 + 10.
    RequirePoint(Translation(WorldOf(scene, child)), {12.0f, 0.0f, 0.0f}, 1e-6, "scaled offset");
    // The local transform is still what was set.
    RequirePoint(RequireValue(scene.GetTransform(child)).position, {1.0f, 0.0f, 0.0f}, 0.0, "local position");

    // Moving the parent moves the child with it.
    RequireOk(scene.SetPosition(parent, {0.0f, 5.0f, 0.0f}));
    RequirePoint(Translation(WorldOf(scene, child)), {2.0f, 5.0f, 0.0f}, 1e-6, "follows the parent");
}

HOLLOW_TEST(ParentRotationCarriesTheChildAround) {
    Scene scene;
    Transform parentTransform;
    parentTransform.rotation = RotationAroundY(std::numbers::pi_v<float> * 0.5f);
    const EntityId parent = MakeEntity(scene, parentTransform);
    const EntityId child = MakeEntity(scene, At(1.0f, 0.0f, 0.0f), parent);
    // A quarter turn around +Y sends +X to -Z.
    RequirePoint(Translation(WorldOf(scene, child)), {0.0f, 0.0f, -1.0f}, 1e-6, "rotated offset");
}

HOLLOW_TEST(ThreeLevelsCompose) {
    Scene scene;
    Transform grandparent = At(1.0f, 0.0f, 0.0f);
    grandparent.scale = {2.0f, 2.0f, 2.0f};
    Transform parent = At(0.0f, 1.0f, 0.0f);
    parent.scale = {3.0f, 3.0f, 3.0f};
    const EntityId a = MakeEntity(scene, grandparent);
    const EntityId b = MakeEntity(scene, parent, a);
    const EntityId c = MakeEntity(scene, At(0.0f, 0.0f, 1.0f), b);
    // c: (0,0,1) -> *3 + (0,1,0) = (0,1,3) -> *2 + (1,0,0) = (1,2,6).
    RequirePoint(Translation(WorldOf(scene, c)), {1.0f, 2.0f, 6.0f}, 1e-5, "grandchild origin");
    RequirePoint(TransformPoint(WorldOf(scene, c), {1.0f, 0.0f, 0.0f}), {7.0f, 2.0f, 6.0f}, 1e-5, "grandchild point");
}

HOLLOW_TEST(NonUniformScaleIsPreservedInTheWorldMatrix) {
    Scene scene;
    Transform transform = At(1.0f, 2.0f, 3.0f);
    transform.scale = {1.0f, 2.0f, 4.0f};
    const EntityId id = MakeEntity(scene, transform);
    const XMFLOAT4X4 world = WorldOf(scene, id);
    RequirePoint(TransformPoint(world, {1.0f, 1.0f, 1.0f}), {2.0f, 4.0f, 7.0f}, 1e-6, "scaled axes");

    // Non-uniform parent scale with a rotated child: the matrix keeps the shear instead of
    // pretending it is a rotation (the renderer's inverse-transpose normal matrix handles it).
    Transform parentTransform;
    parentTransform.scale = {2.0f, 1.0f, 1.0f};
    const EntityId parent = MakeEntity(scene, parentTransform);
    Transform childTransform;
    childTransform.rotation = RotationAroundY(std::numbers::pi_v<float> * 0.5f);
    const EntityId child = MakeEntity(scene, childTransform, parent);
    // (1,0,0): child rotation -> (0,0,-1); parent scale leaves z alone -> (0,0,-1).
    RequirePoint(TransformPoint(WorldOf(scene, child), {1.0f, 0.0f, 0.0f}), {0.0f, 0.0f, -1.0f}, 1e-6, "rotate then scale");
    // (0,0,1): rotation -> (1,0,0); parent scale x2 -> (2,0,0).
    RequirePoint(TransformPoint(WorldOf(scene, child), {0.0f, 0.0f, 1.0f}), {2.0f, 0.0f, 0.0f}, 1e-6, "sheared axis");
}

// --- Hierarchy ------------------------------------------------------------------------------------

HOLLOW_TEST(ParentsAreReportedAndCanBeChanged) {
    Scene scene;
    const EntityId a = MakeEntity(scene);
    const EntityId b = MakeEntity(scene);
    const EntityId c = MakeEntity(scene, At(1.0f, 0.0f, 0.0f), a);
    Require(RequireValue(scene.Parent(a)).IsNull(), "a root has the null parent");
    Require(RequireValue(scene.Parent(c)) == a, "created under a");
    RequireOk(scene.SetParent(c, b));
    Require(RequireValue(scene.Parent(c)) == b, "moved under b");
    RequireOk(scene.SetParent(c, kNullEntity));
    Require(RequireValue(scene.Parent(c)).IsNull(), "back to a root");
    RequireOk(scene.SetParent(c, kNullEntity));
    Require(RequireValue(scene.Parent(c)).IsNull(), "setting the same (null) parent again is a no-op");
    RequireOk(scene.SetParent(c, a));
    RequireOk(scene.SetParent(c, a));
    Require(RequireValue(scene.Parent(c)) == a, "same parent again is a no-op");
}

HOLLOW_TEST(SceneQueriesReturnStableFilteredIds) {
    Scene scene;
    EntityDesc first;
    first.name = "hero";
    first.tag = "player";
    first.layer = 1u << 2;
    const EntityId a = RequireValue(scene.Create(first));
    EntityDesc second = first;
    second.name = "enemy";
    second.tag = "npc";
    second.layer = 1u << 3;
    const EntityId b = RequireValue(scene.Create(second));
    RequireOk(scene.SetActive(b, false));
    const auto players = scene.QueryEntities(Scene::Query{1u << 2, "player", "hero", true});
    RequireEqual(players.size(), std::size_t{1}, "one matching active entity");
    Require(players[0] == a, "query returns the expected stable id");
    const auto all = scene.QueryEntities(Scene::Query{});
    RequireEqual(all.size(), std::size_t{2}, "unfiltered query returns all live entities");
    Require(RequireValue(scene.Name(a)) == "hero" && RequireValue(scene.Tag(a)) == "player"
        && RequireValue(scene.Layer(a)) == (1u << 2), "metadata is readable");
}

HOLLOW_TEST(WorldMatrixCacheTracksLocalAndAncestorChanges) {
    Scene scene;
    const EntityId parent = MakeEntity(scene, At(10.0f, 0.0f, 0.0f));
    const EntityId child = MakeEntity(scene, At(1.0f, 2.0f, 3.0f), parent);
    const XMFLOAT4X4 first = WorldOf(scene, child);
    const XMFLOAT4X4 again = WorldOf(scene, child);
    RequirePoint(Translation(first), {11.0f, 2.0f, 3.0f}, 1e-6, "cached world initially composes correctly");
    RequirePoint(Translation(again), {11.0f, 2.0f, 3.0f}, 1e-6, "repeated cached query is stable");
    RequireOk(scene.SetPosition(parent, {20.0f, 0.0f, 0.0f}));
    RequirePoint(Translation(WorldOf(scene, child)), {21.0f, 2.0f, 3.0f}, 1e-6,
        "ancestor changes invalidate descendants");
    RequireOk(scene.SetPosition(child, {4.0f, 5.0f, 6.0f}));
    RequirePoint(Translation(WorldOf(scene, child)), {24.0f, 5.0f, 6.0f}, 1e-6,
        "local changes invalidate the entity");
}

HOLLOW_TEST(ReparentingKeepsTheLocalTransform) {
    Scene scene;
    const EntityId a = MakeEntity(scene, At(10.0f, 0.0f, 0.0f));
    const EntityId child = MakeEntity(scene, At(1.0f, 2.0f, 3.0f));
    RequirePoint(Translation(WorldOf(scene, child)), {1.0f, 2.0f, 3.0f}, 0.0, "root world");
    RequireOk(scene.SetParent(child, a));
    RequirePoint(RequireValue(scene.GetTransform(child)).position, {1.0f, 2.0f, 3.0f}, 0.0, "local unchanged");
    RequirePoint(Translation(WorldOf(scene, child)), {11.0f, 2.0f, 3.0f}, 1e-6, "world follows the new parent");
}

HOLLOW_TEST(SelfParentingAndCyclesAreRejected) {
    Scene scene;
    const EntityId a = MakeEntity(scene);
    const EntityId b = MakeEntity(scene, {}, a);
    const EntityId c = MakeEntity(scene, {}, b);
    RequireError(scene.SetParent(a, a), ErrorCode::InvalidArgument, "own parent");
    RequireError(scene.SetParent(a, b), ErrorCode::InvalidArgument, "cycle");
    RequireError(scene.SetParent(a, c), ErrorCode::InvalidArgument, "cycle");
    RequireError(scene.SetParent(b, c), ErrorCode::InvalidArgument, "cycle");
    Require(RequireValue(scene.Parent(a)).IsNull() && RequireValue(scene.Parent(b)) == a
        && RequireValue(scene.Parent(c)) == b, "the rejected calls left the tree as it was");
    // The tree is still fully functional afterwards.
    RequireOk(scene.Destroy(a));
    RequireEqual(scene.Count(), std::size_t{0}, "the whole chain is destroyed");
}

HOLLOW_TEST(HierarchyDepthIsLimited) {
    Scene scene;
    std::vector<EntityId> chain;
    chain.push_back(MakeEntity(scene));
    for (std::size_t level = 1; level <= Scene::kMaxHierarchyDepth; ++level) {
        chain.push_back(MakeEntity(scene, {}, chain.back()));
    }
    RequireEqual(chain.size(), Scene::kMaxHierarchyDepth + 1, "root plus the maximum number of levels");
    EntityDesc tooDeep;
    tooDeep.parent = chain.back();
    RequireError(scene.Create(tooDeep), ErrorCode::OutOfRange, "levels");

    // Re-parenting is checked against the whole subtree that moves with the entity.
    const EntityId top = MakeEntity(scene);
    const EntityId middle = MakeEntity(scene, {}, top);
    const EntityId leaf = MakeEntity(scene, {}, middle);
    RequireError(scene.SetParent(top, chain.back()), ErrorCode::OutOfRange, "levels");    // top + 2 levels
    RequireError(scene.SetParent(middle, chain.back()), ErrorCode::OutOfRange, "levels"); // middle + 1 level
    RequireError(scene.SetParent(middle, chain[Scene::kMaxHierarchyDepth - 1]), ErrorCode::OutOfRange, "levels");
    Require(RequireValue(scene.Parent(middle)) == top, "rejected calls leave the tree alone");
    RequireOk(scene.SetParent(middle, chain[Scene::kMaxHierarchyDepth - 2])); // exactly at the limit
    RequireOk(scene.SetParent(leaf, chain[Scene::kMaxHierarchyDepth - 1]));   // a leaf fits one level deeper
    Require(RequireValue(scene.Parent(leaf)) == chain[Scene::kMaxHierarchyDepth - 1], "the leaf moved");
}

HOLLOW_TEST(DestroyingAParentDestroysTheSubtree) {
    Scene scene;
    const EntityId parent = MakeEntity(scene);
    const EntityId child = MakeEntity(scene, {}, parent);
    const EntityId grandchild = MakeEntity(scene, {}, child);
    const EntityId bystander = MakeEntity(scene);
    RequireEqual(scene.Count(), std::size_t{4}, "four entities");
    RequireOk(scene.Destroy(parent));
    RequireEqual(scene.Count(), std::size_t{1}, "only the bystander is left");
    Require(!scene.IsAlive(parent) && !scene.IsAlive(child) && !scene.IsAlive(grandchild),
        "the whole subtree is gone");
    Require(scene.IsAlive(bystander), "unrelated entities survive");
    RequireError(scene.WorldMatrix(grandchild), ErrorCode::NotFound, "stale");
}

HOLLOW_TEST(DestroyingAChildUnlinksItFromItsParent) {
    Scene scene;
    const EntityId parent = MakeEntity(scene);
    const EntityId c1 = MakeEntity(scene, {}, parent);
    const EntityId c2 = MakeEntity(scene, {}, parent);
    const EntityId c3 = MakeEntity(scene, {}, parent);
    RequireOk(scene.Destroy(c2)); // middle of the sibling list
    RequireOk(scene.Destroy(c1)); // head
    const EntityId c4 = MakeEntity(scene, {}, parent);
    RequireOk(scene.Destroy(c4)); // tail, after reusing slots
    RequireEqual(scene.Count(), std::size_t{2}, "parent and c3");
    RequireOk(scene.Destroy(parent));
    RequireEqual(scene.Count(), std::size_t{0}, "the rest of the family goes with the parent");
    Require(!scene.IsAlive(c3), "c3 was still linked and was destroyed with its parent");
}

HOLLOW_TEST(SiblingListStaysIntactWhateverTheRemovalOrder) {
    // Every order of removing four siblings, then the parent: nothing may be left behind.
    std::vector<int> order{0, 1, 2, 3};
    do {
        Scene scene;
        const EntityId parent = MakeEntity(scene);
        std::vector<EntityId> children;
        for (int i = 0; i < 4; ++i) {
            children.push_back(MakeEntity(scene, At(static_cast<float>(i), 0.0f, 0.0f), parent));
        }
        for (int i = 0; i < 4; ++i) {
            RequireOk(scene.Destroy(children[static_cast<std::size_t>(order[static_cast<std::size_t>(i)])]));
            // The survivors are still children of the parent, in their original order.
            std::vector<EntityId> alive;
            for (const EntityId child : children) {
                if (scene.IsAlive(child)) {
                    alive.push_back(child);
                    Require(RequireValue(scene.Parent(child)) == parent, "survivor keeps its parent");
                }
            }
            RequireEqual(alive.size(), static_cast<std::size_t>(3 - i), "survivor count");
        }
        RequireOk(scene.Destroy(parent));
        RequireEqual(scene.Count(), std::size_t{0}, "nothing left");
        // Re-adding children after the churn builds a clean list.
        const EntityId again = MakeEntity(scene);
        const EntityId a = MakeEntity(scene, {}, again);
        const EntityId b = MakeEntity(scene, {}, again);
        RequireOk(scene.Destroy(a));
        RequireOk(scene.Destroy(again));
        Require(!scene.IsAlive(b), "the second child went with its parent");
    } while (std::next_permutation(order.begin(), order.end()));
}

HOLLOW_TEST(SiblingOrderSurvivesRemovalInTheMiddle) {
    Scene scene;
    const EntityId parent = MakeEntity(scene);
    const EntityId c1 = MakeEntity(scene, {}, parent);
    const EntityId c2 = MakeEntity(scene, {}, parent);
    const EntityId c3 = MakeEntity(scene, {}, parent);
    const EntityId c4 = MakeEntity(scene, {}, parent);
    RequireOk(scene.Destroy(c2));
    RequireOk(scene.Destroy(c3)); // its predecessor link must point at c1, not at nothing
    RequireOk(scene.Destroy(parent));
    Require(!scene.IsAlive(c1) && !scene.IsAlive(c4), "both remaining children were found through the parent");
    RequireEqual(scene.Count(), std::size_t{0}, "nothing orphaned");
}

HOLLOW_TEST(ReparentedSubtreeIsDestroyedWithItsNewParent) {
    Scene scene;
    const EntityId a = MakeEntity(scene);
    const EntityId b = MakeEntity(scene);
    const EntityId child = MakeEntity(scene, {}, a);
    const EntityId grandchild = MakeEntity(scene, {}, child);
    RequireOk(scene.SetParent(child, b));
    RequireOk(scene.Destroy(a));
    Require(scene.IsAlive(child) && scene.IsAlive(grandchild), "a no longer owns the subtree");
    RequireOk(scene.Destroy(b));
    Require(!scene.IsAlive(child) && !scene.IsAlive(grandchild), "b does");
    RequireEqual(scene.Count(), std::size_t{0}, "nothing left");
}

// --- Activation -----------------------------------------------------------------------------------

HOLLOW_TEST(ActivationPropagatesDownTheHierarchy) {
    Scene scene;
    const EntityId parent = MakeEntity(scene);
    const EntityId child = MakeEntity(scene, {}, parent);
    Require(RequireValue(scene.IsActive(child)) && RequireValue(scene.IsActiveInHierarchy(child)), "active by default");
    RequireOk(scene.SetActive(parent, false));
    Require(RequireValue(scene.IsActive(child)), "the child's own flag is untouched");
    Require(!RequireValue(scene.IsActiveInHierarchy(child)), "but it is inactive in the hierarchy");
    Require(!RequireValue(scene.IsActiveInHierarchy(parent)), "the parent too");
    RequireOk(scene.SetActive(parent, true));
    Require(RequireValue(scene.IsActiveInHierarchy(child)), "reactivating the parent brings the child back");

    EntityDesc inactive;
    inactive.active = false;
    const EntityId hidden = RequireValue(scene.Create(inactive));
    Require(!RequireValue(scene.IsActive(hidden)), "created inactive");
}

HOLLOW_TEST(ForEachActiveVisitsActiveEntitiesInSlotOrder) {
    Scene scene;
    const EntityId a = MakeEntity(scene);
    const EntityId b = MakeEntity(scene);
    const EntityId c = MakeEntity(scene, {}, b);
    const EntityId d = MakeEntity(scene);
    RequireOk(scene.SetActive(b, false)); // hides b and its child c
    std::vector<EntityId> visited;
    scene.ForEachActive([&](EntityId id) { visited.push_back(id); });
    RequireEqual(visited, std::vector<EntityId>{a, d}, "inactive entities and their descendants are skipped");

    RequireOk(scene.SetActive(b, true));
    visited.clear();
    scene.ForEachActive([&](EntityId id) { visited.push_back(id); });
    RequireEqual(visited, std::vector<EntityId>{a, b, c, d}, "all in slot order");

    // Slots are reused, so slot order is not creation order.
    RequireOk(scene.Destroy(a));
    const EntityId e = MakeEntity(scene);
    RequireEqual(e.index, a.index, "e took a's slot");
    visited.clear();
    scene.ForEachActive([&](EntityId id) { visited.push_back(id); });
    RequireEqual(visited, std::vector<EntityId>{e, b, c, d}, "e is visited first");
}

HOLLOW_TEST(StructureCannotChangeWhileIterating) {
    Scene scene;
    const EntityId a = MakeEntity(scene);
    const EntityId b = MakeEntity(scene);
    int visits = 0;
    scene.ForEachActive([&](EntityId id) {
        ++visits;
        RequireError(scene.Create(), ErrorCode::InvalidArgument, "iterated");
        RequireError(scene.Destroy(id), ErrorCode::InvalidArgument, "iterated");
        RequireError(scene.SetParent(a, b), ErrorCode::InvalidArgument, "iterated");
        // Everything that does not change the structure is allowed.
        RequireOk(scene.SetPosition(id, {1.0f, 0.0f, 0.0f}));
        RequireOk(scene.SetActive(b, true));
        RequireOk(scene.SetRender(id, FakeMesh()));
    });
    RequireEqual(visits, 2, "both entities were visited");
    RequireEqual(scene.Count(), std::size_t{2}, "the failed calls changed nothing");

    // A visitor that throws must not leave the scene locked.
    RequireThrows<std::runtime_error>([&] { scene.ForEachActive([](EntityId) { throw std::runtime_error("visitor failure"); }); },
        "the visitor's exception propagates");
    RequireOk(scene.Destroy(a));
    // Nested iteration restores the outer state.
    scene.ForEachActive([&](EntityId) {
        scene.ForEachActive([](EntityId) {});
        RequireError(scene.Create(), ErrorCode::InvalidArgument, "iterated");
    });
    MakeEntity(scene);
}

// --- Render list ----------------------------------------------------------------------------------

HOLLOW_TEST(RenderListHoldsOneItemPerDrawableEntity) {
    Scene scene;
    const MeshHandle mesh = FakeMesh();
    const MaterialHandle material = FakeMaterial();
    MakeEntity(scene);                                              // no mesh: a pure transform node
    const EntityId drawn = MakeEntity(scene, At(1.0f, 2.0f, 3.0f), {}, mesh, material);
    const EntityId noMaterial = MakeEntity(scene, At(4.0f, 0.0f, 0.0f), {}, mesh);
    EntityDesc hiddenDescription;
    hiddenDescription.mesh = mesh;
    hiddenDescription.active = false;
    RequireValue(scene.Create(hiddenDescription));
    static_cast<void>(drawn);
    static_cast<void>(noMaterial);

    const auto items = scene.BuildRenderItems();
    RequireEqual(items.size(), std::size_t{2}, "the node and the inactive entity are not drawn");
    Require(items[0].mesh == mesh && items[0].material == material, "mesh and material handles");
    RequirePoint(Translation(items[0].world), {1.0f, 2.0f, 3.0f}, 0.0, "world position");
    Require(items[1].mesh == mesh && !items[1].material, "a null material stays null");
    RequireEqual(scene.SkippedItemCount(), std::size_t{0}, "nothing skipped");
}

HOLLOW_TEST(RenderItemsUseTheCompositeWorldMatrix) {
    Scene scene;
    Transform parentTransform = At(10.0f, 0.0f, 0.0f);
    parentTransform.scale = {2.0f, 2.0f, 2.0f};
    const EntityId parent = MakeEntity(scene, parentTransform);
    MakeEntity(scene, At(1.0f, 0.0f, 0.0f), parent, FakeMesh());
    const auto items = scene.BuildRenderItems();
    RequireEqual(items.size(), std::size_t{1}, "only the child has a mesh");
    RequirePoint(Translation(items[0].world), {12.0f, 0.0f, 0.0f}, 1e-6, "child world position");
    RequirePoint(TransformPoint(items[0].world, {1.0f, 1.0f, 1.0f}), {14.0f, 2.0f, 2.0f}, 1e-6, "child world scale");
}

HOLLOW_TEST(EntitiesShareMeshesAndKeepTheirOwnMaterials) {
    Scene scene;
    const MeshHandle cube = FakeMesh();
    const MeshHandle other = FakeMesh();
    const MaterialHandle red = FakeMaterial();
    const MaterialHandle blue = FakeMaterial();
    MakeEntity(scene, At(0.0f, 0.0f, 0.0f), {}, cube, red);
    MakeEntity(scene, At(1.0f, 0.0f, 0.0f), {}, cube, blue);
    MakeEntity(scene, At(2.0f, 0.0f, 0.0f), {}, cube, red);
    MakeEntity(scene, At(3.0f, 0.0f, 0.0f), {}, other, red);
    const auto items = scene.BuildRenderItems();
    RequireEqual(items.size(), std::size_t{4}, "four items");
    Require(items[0].mesh == cube && items[1].mesh == cube && items[2].mesh == cube, "three entities share one mesh");
    Require(items[3].mesh == other, "a different mesh");
    Require(items[0].material == red && items[1].material == blue && items[2].material == red,
        "the same mesh carries different materials");
    // A shared mesh handle does not copy the mesh: one object, several owners.
    RequireEqual(cube.use_count(), static_cast<long>(3 + 3 + 1), "three entities, three render items and the local handle");
    Require(items[0].world._41 == 0.0f && items[1].world._41 == 1.0f && items[2].world._41 == 2.0f,
        "each entity keeps its own transform");
}

HOLLOW_TEST(RenderDataCanBeChangedAndRemoved) {
    Scene scene;
    const MeshHandle first = FakeMesh();
    const MeshHandle second = FakeMesh();
    const MaterialHandle material = FakeMaterial();
    const EntityId id = MakeEntity(scene, {}, {}, first);
    RequireEqual(scene.BuildRenderItems().size(), std::size_t{1}, "drawn");

    RequireOk(scene.SetMaterial(id, material));
    Require(scene.BuildRenderItems()[0].material == material, "material replaced");
    RequireOk(scene.SetRender(id, second, {}));
    {
        const auto items = scene.BuildRenderItems();
        Require(items[0].mesh == second && !items[0].material, "mesh replaced, material cleared by SetRender");
    }
    RequireOk(scene.SetRender(id, second, material));
    RequireOk(scene.SetRender(id, second, material));
    RequireEqual(material.use_count(), 2L, "the entity and the test hold the material");
    RequireOk(scene.SetRender(id, {}, material));
    RequireEqual(scene.BuildRenderItems().size(), std::size_t{0}, "a null mesh removes the render data");
    RequireEqual(material.use_count(), 1L, "and the entity keeps no material for a mesh it does not have");
    RequireError(scene.SetMaterial(id, material), ErrorCode::InvalidArgument, "no mesh");
    RequireOk(scene.SetRender(id, first));
    RequireEqual(scene.BuildRenderItems().size(), std::size_t{1}, "and it can be added again");
    Require(!scene.BuildRenderItems()[0].material, "without the old material");

    EntityDesc materialOnly;
    materialOnly.material = material;
    const EntityId stray = RequireValue(scene.Create(materialOnly));
    RequireEqual(material.use_count(), 2L, "a material given without a mesh is not retained by the entity");
    RequireError(scene.SetMaterial(stray, material), ErrorCode::InvalidArgument, "no mesh");
    RequireEqual(scene.BuildRenderItems().size(), std::size_t{1}, "a material without a mesh draws nothing");
}

HOLLOW_TEST(RenderListFollowsUpdatesAndRemovals) {
    Scene scene;
    const MeshHandle mesh = FakeMesh();
    const EntityId a = MakeEntity(scene, At(1.0f, 0.0f, 0.0f), {}, mesh);
    const EntityId b = MakeEntity(scene, At(2.0f, 0.0f, 0.0f), {}, mesh);
    const EntityId c = MakeEntity(scene, At(3.0f, 0.0f, 0.0f), {}, mesh);
    RequireEqual(scene.BuildRenderItems().size(), std::size_t{3}, "three drawn");

    RequireOk(scene.SetPosition(b, {20.0f, 0.0f, 0.0f}));
    RequireOk(scene.Destroy(a));
    RequireOk(scene.SetActive(c, false));
    {
        const auto items = scene.BuildRenderItems();
        RequireEqual(items.size(), std::size_t{1}, "a destroyed and a deactivated entity are gone");
        RequirePoint(Translation(items[0].world), {20.0f, 0.0f, 0.0f}, 0.0, "the moved entity shows its new position");
    }
    RequireOk(scene.SetActive(c, true));
    const EntityId d = MakeEntity(scene, At(5.0f, 0.0f, 0.0f), {}, mesh);
    static_cast<void>(d);
    RequireEqual(scene.BuildRenderItems().size(), std::size_t{3}, "reactivated and added entities appear");
}

HOLLOW_TEST(RenderListStorageIsReusedBetweenFrames) {
    Scene scene(8);
    std::vector<EntityId> ids;
    const MeshHandle mesh = FakeMesh();
    for (int i = 0; i < 8; ++i) {
        ids.push_back(MakeEntity(scene, At(static_cast<float>(i), 0.0f, 0.0f), {}, mesh));
    }
    const std::size_t capacity = scene.RenderListCapacity();
    Require(capacity >= 8, "the constructor reserved room for eight items");
    const RenderItem* storage = scene.BuildRenderItems().data();
    for (int frame = 0; frame < 100; ++frame) {
        RequireOk(scene.SetPosition(ids[static_cast<std::size_t>(frame % 8)], {static_cast<float>(frame), 0.0f, 0.0f}));
        const auto items = scene.BuildRenderItems();
        RequireEqual(items.size(), std::size_t{8}, "all drawn");
        Require(items.data() == storage, "the list is rewritten in place");
    }
    RequireEqual(scene.RenderListCapacity(), capacity, "no growth while the entity count is stable");

    // Churn below the high-water mark does not grow it either.
    for (int round = 0; round < 20; ++round) {
        RequireOk(scene.Destroy(ids[3]));
        ids[3] = MakeEntity(scene, At(0.0f, 0.0f, 0.0f), {}, mesh);
        RequireEqual(scene.BuildRenderItems().size(), std::size_t{8}, "still eight");
    }
    RequireEqual(scene.RenderListCapacity(), capacity, "destroy + create reuses the storage");

    // Growth is geometric and only when the count exceeds every earlier one.
    for (int i = 0; i < 9; ++i) {
        MakeEntity(scene, {}, {}, mesh);
    }
    RequireEqual(scene.BuildRenderItems().size(), std::size_t{17}, "seventeen drawn");
    const std::size_t grown = scene.RenderListCapacity();
    Require(grown >= 17, "the list grew to hold them");
    for (int frame = 0; frame < 10; ++frame) {
        static_cast<void>(scene.BuildRenderItems());
    }
    RequireEqual(scene.RenderListCapacity(), grown, "and then stays put");
}

HOLLOW_TEST(NonFiniteWorldMatricesAreSkippedAndCounted) {
    Scene scene;
    const MeshHandle mesh = FakeMesh();
    Transform huge;
    huge.scale = {kMaxTransformScale, kMaxTransformScale, kMaxTransformScale};
    EntityId parent = MakeEntity(scene, huge);
    for (int level = 0; level < 9; ++level) {
        parent = MakeEntity(scene, huge, parent);
    }
    // Ten stacked 1e4 scales are 1e40: beyond float range.
    const EntityId deep = MakeEntity(scene, {}, parent, mesh);
    const EntityId deepToo = MakeEntity(scene, {}, parent, mesh);
    const EntityId fine = MakeEntity(scene, At(1.0f, 0.0f, 0.0f), {}, mesh);
    Require(!IsFinite(WorldOf(scene, deep)), "the stacked matrix overflowed");
    const auto items = scene.BuildRenderItems();
    RequireEqual(items.size(), std::size_t{1}, "only the finite item is listed");
    RequireEqual(scene.SkippedItemCount(), std::size_t{2}, "the other two are counted");
    RequirePoint(Translation(items[0].world), {1.0f, 0.0f, 0.0f}, 0.0, "the finite one is the right one");
    static_cast<void>(fine);
    RequireOk(scene.Destroy(deep));
    static_cast<void>(scene.BuildRenderItems());
    RequireEqual(scene.SkippedItemCount(), std::size_t{1}, "the counter describes the latest build only");
    RequireOk(scene.Destroy(deepToo));
    static_cast<void>(scene.BuildRenderItems());
    RequireEqual(scene.SkippedItemCount(), std::size_t{0}, "and drops back to zero");
}

// --- Models ---------------------------------------------------------------------------------------

ModelHandle MakeModel(std::size_t parts) {
    std::vector<ModelPart> list;
    for (std::size_t i = 0; i < parts; ++i) {
        ModelPart part;
        part.name = "part" + std::to_string(i);
        part.mesh = FakeMesh();
        part.material = FakeMaterial();
        part.bounds = MeshBounds{{-1.0f, 0.0f, -1.0f}, {1.0f, 2.0f, 1.0f}};
        list.push_back(std::move(part));
    }
    return RequireValue(Model::Create("(test model)", std::move(list)));
}

HOLLOW_TEST(ModelBecomesARootWithOneChildPerPart) {
    Scene scene;
    const ModelHandle model = MakeModel(3);
    Transform placement = At(5.0f, 0.0f, 5.0f);
    placement.rotation = RotationAroundY(std::numbers::pi_v<float> * 0.5f);
    const EntityId root = RequireValue(scene.CreateModel(*model, placement));
    RequireEqual(scene.Count(), std::size_t{4}, "the root and three parts");
    Require(RequireValue(scene.Parent(root)).IsNull(), "the root has no parent");

    auto items = scene.BuildRenderItems();
    RequireEqual(items.size(), std::size_t{3}, "one item per part, none for the root");
    for (std::size_t i = 0; i < 3; ++i) {
        Require(items[i].mesh == model->Parts()[i].mesh && items[i].material == model->Parts()[i].material,
            "each part keeps its own mesh and material");
        RequirePoint(Translation(items[i].world), {5.0f, 0.0f, 5.0f}, 1e-6, "all parts share the model's placement");
    }
    RequirePoint(TransformPoint(items[0].world, {1.0f, 0.0f, 0.0f}), {5.0f, 0.0f, 4.0f}, 1e-5, "and its rotation");

    RequireOk(scene.SetPosition(root, {0.0f, 1.0f, 0.0f}));
    items = scene.BuildRenderItems();
    RequirePoint(Translation(items[2].world), {0.0f, 1.0f, 0.0f}, 1e-6, "moving the root moves every part");
    RequireOk(scene.SetActive(root, false));
    RequireEqual(scene.BuildRenderItems().size(), std::size_t{0}, "deactivating the root hides the model");
    RequireOk(scene.SetActive(root, true));
    RequireOk(scene.Destroy(root));
    RequireEqual(scene.Count(), std::size_t{0}, "destroying the root removes the model");
}

HOLLOW_TEST(ModelCreationIsAllOrNothing) {
    Scene scene;
    const ModelHandle model = MakeModel(2);
    const EntityId stale = MakeEntity(scene);
    RequireOk(scene.Destroy(stale));
    RequireError(scene.CreateModel(*model, {}, stale), ErrorCode::NotFound, "stale");
    RequireEqual(scene.Count(), std::size_t{0}, "a stale parent creates nothing");

    RequireError(scene.CreateModel(*model, At(0.0f, 0.0f, std::numeric_limits<float>::quiet_NaN())),
        ErrorCode::InvalidArgument, "position");
    RequireEqual(scene.Count(), std::size_t{0}, "an invalid placement creates nothing");

    // Parent at depth 31: the model's root fits (32), its parts would be at 33 -> everything is rolled back.
    EntityId chain = MakeEntity(scene);
    for (std::size_t level = 1; level < Scene::kMaxHierarchyDepth; ++level) {
        chain = MakeEntity(scene, {}, chain); // ends at depth 31
    }
    const std::size_t before = scene.Count();
    RequireError(scene.CreateModel(*model, {}, chain), ErrorCode::OutOfRange, "levels");
    RequireEqual(scene.Count(), before, "the root was rolled back with the parts");

    // And a model under a valid parent works.
    const EntityId parent = MakeEntity(scene, At(10.0f, 0.0f, 0.0f));
    const EntityId root = RequireValue(scene.CreateModel(*model, At(1.0f, 0.0f, 0.0f), parent));
    RequirePoint(Translation(WorldOf(scene, root)), {11.0f, 0.0f, 0.0f}, 1e-6, "model under a parent");
}

HOLLOW_TEST(ModelDoesNotFitInAFullScene) {
    Scene scene(Scene::kMaxEntities);
    for (std::size_t i = 0; i < Scene::kMaxEntities - 2; ++i) {
        MakeEntity(scene);
    }
    const ModelHandle model = MakeModel(2); // needs three slots, two are free
    RequireError(scene.CreateModel(*model), ErrorCode::ResourceLimit, "does not fit");
    RequireEqual(scene.Count(), Scene::kMaxEntities - 2, "nothing was created");
    const ModelHandle small = MakeModel(1); // exactly fits
    RequireValue(scene.CreateModel(*small));
    RequireEqual(scene.Count(), Scene::kMaxEntities, "now full");
}

HOLLOW_TEST(LegacyFrustumBuildRetainsOpaqueMeshHandlesForRendererVisibility) {
    Scene scene;
    const auto mesh = FakeMesh();
    EntityDesc visible;
    visible.mesh = mesh;
    visible.transform.position = {0, 0, 0};
    const EntityId a = RequireValue(scene.Create(visible));
    EntityDesc far = visible;
    far.transform.position = {100, 0, 0};
    const EntityId b = RequireValue(scene.Create(far));
    (void)a;
    const DirectX::XMMATRIX projection = DirectX::XMMatrixPerspectiveFovLH(DirectX::XM_PI / 2.0f, 1.0f, 0.1f, 10.0f);
    const auto items = scene.BuildRenderItems(projection);
    RequireEqual(items.size(), std::size_t{2}, "without actual mesh bounds the scene cannot safely discard either handle");
    RequireNear(items[1].world._41,100,.001,"renderer receives the actual offset world transform");
    RequireEqual(scene.Count(), std::size_t{2}, "visibility never destroys entities");
    Require(scene.IsAlive(b), "candidate entity remains alive");
}

HOLLOW_TEST(SceneSnapshotRoundTripsAndInstantiatesFreshIds) {
    Scene source;
    EntityDesc rootDesc;
    rootDesc.transform.position = {1, 2, 3};
    const EntityId root = RequireValue(source.Create(rootDesc));
    EntityDesc childDesc;
    childDesc.parent = root;
    childDesc.transform.position = {4, 0, 0};
    childDesc.active = false;
    const EntityId child = RequireValue(source.Create(childDesc));
    const SceneSnapshot snapshot = RequireValue(SceneSnapshot::FromScene(source));
    const std::string text = RequireValue(snapshot.Save());
    const SceneSnapshot parsed = RequireValue(SceneSnapshot::Parse(text));
    Scene target;
    const auto first = RequireValue(parsed.Instantiate(target));
    const auto second = RequireValue(parsed.Instantiate(target));
    RequireEqual(first.size(), std::size_t{2}, "two nodes instantiate");
    RequireEqual(second.size(), std::size_t{2}, "prefab can instantiate twice");
    Require(first[0] != second[0] && first[1] != second[1], "instantiation creates fresh entity ids");
    Require(RequireValue(target.Parent(first[1])) == first[0], "child parent is remapped");
    Require(!RequireValue(target.IsActive(first[1])), "active state is preserved");
    Require(RequireValue(source.Parent(child)) == root, "source hierarchy remains intact");
}

HOLLOW_TEST(SceneSnapshotRejectsMalformedParentReferences) {
    RequireError(SceneSnapshot::Parse("HOLLOW_SCENE 1\n1\n0 1 0 0 0 0 0 0 1 1 1 1\n"),
        ErrorCode::CorruptData, "parent");
}

// --- Model-based consistency check ----------------------------------------------------------------

// Drives the scene with thousands of pseudo-random operations next to a deliberately naive
// reference model and compares every answer. Catches broken free lists, sibling links and
// generations that hand-written cases tend to miss.
HOLLOW_TEST(RandomOperationsAgreeWithAReferenceModel) {
    struct Reference {
        EntityId id;
        std::size_t parent = std::numeric_limits<std::size_t>::max(); // position in `all`
        bool alive = false;
        bool active = true;
    };
    constexpr std::size_t kNoParent = std::numeric_limits<std::size_t>::max();

    Scene scene;
    const MeshHandle mesh = FakeMesh();
    std::vector<Reference> all;
    std::uint32_t seed = 12345;
    const auto next = [&seed](std::uint32_t bound) {
        seed = seed * 1664525u + 1013904223u;
        return (seed >> 8) % bound;
    };
    const auto depthOf = [&](std::size_t node) {
        std::size_t depth = 0;
        for (std::size_t p = all[node].parent; p != kNoParent; p = all[p].parent) {
            ++depth;
        }
        return depth;
    };
    const auto isDescendant = [&](std::size_t node, std::size_t ancestor) { // node below ancestor, or equal
        for (std::size_t p = node; p != kNoParent; p = all[p].parent) {
            if (p == ancestor) {
                return true;
            }
        }
        return false;
    };
    const auto heightOf = [&](std::size_t node) {
        std::size_t height = 0;
        for (std::size_t other = 0; other < all.size(); ++other) {
            if (all[other].alive && isDescendant(other, node)) {
                height = std::max(height, depthOf(other) - depthOf(node));
            }
        }
        return height;
    };
    const auto activeInHierarchy = [&](std::size_t node) {
        for (std::size_t p = node; p != kNoParent; p = all[p].parent) {
            if (!all[p].active) {
                return false;
            }
        }
        return true;
    };
    const auto pick = [&]() { return all.empty() ? kNoParent : static_cast<std::size_t>(next(static_cast<std::uint32_t>(all.size()))); };

    for (int step = 0; step < 4000; ++step) {
        const std::uint32_t operation = next(10);
        if (operation < 4) { // create, under a random live parent half of the time
            std::size_t parent = kNoParent;
            const std::uint32_t choice = next(4);
            if (choice == 0) {
                parent = pick();
            } else if (choice == 1 && !all.empty()) { // a few popular parents grow long sibling lists
                parent = static_cast<std::size_t>(next(static_cast<std::uint32_t>(std::min<std::size_t>(all.size(), 6))));
            }
            EntityDesc description;
            description.mesh = mesh;
            if (parent != kNoParent) {
                description.parent = all[parent].id; // possibly stale: that is part of the test
            }
            const bool parentUsable = parent == kNoParent || all[parent].alive;
            const bool shallowEnough = parent == kNoParent || !all[parent].alive || depthOf(parent) + 1 <= Scene::kMaxHierarchyDepth;
            auto result = scene.Create(description);
            RequireEqual(result.HasValue(), parentUsable && shallowEnough, "Create agrees with the reference");
            if (result) {
                all.push_back(Reference{result.Value(), parent, true, true});
            }
        } else if (operation < 6) { // destroy (live or stale)
            const std::size_t node = pick();
            if (node == kNoParent) {
                continue;
            }
            auto result = scene.Destroy(all[node].id);
            RequireEqual(result.HasValue(), all[node].alive, "Destroy agrees with the reference");
            if (result) {
                for (std::size_t other = 0; other < all.size(); ++other) {
                    if (all[other].alive && isDescendant(other, node)) {
                        all[other].alive = false;
                    }
                }
            }
        } else if (operation < 8) { // re-parent
            const std::size_t node = pick();
            if (node == kNoParent) {
                continue;
            }
            std::size_t parent = kNoParent;
            if (next(4) != 0) {
                parent = pick();
            }
            const EntityId parentId = parent == kNoParent ? kNullEntity : all[parent].id;
            bool expected = all[node].alive && (parent == kNoParent || all[parent].alive);
            if (expected && parent != kNoParent && isDescendant(parent, node)) {
                expected = false; // itself or a descendant
            }
            const bool unchanged = expected && all[node].parent == parent;
            if (expected && !unchanged) {
                const std::size_t rootDepth = parent == kNoParent ? 0 : depthOf(parent) + 1;
                if (rootDepth + heightOf(node) > Scene::kMaxHierarchyDepth) {
                    expected = false;
                }
            }
            auto result = scene.SetParent(all[node].id, parentId);
            RequireEqual(result.HasValue(), expected, "SetParent agrees with the reference");
            if (result && !unchanged) {
                all[node].parent = parent;
            }
        } else { // toggle activation
            const std::size_t node = pick();
            if (node == kNoParent) {
                continue;
            }
            const bool active = next(3) != 0;
            auto result = scene.SetActive(all[node].id, active);
            RequireEqual(result.HasValue(), all[node].alive, "SetActive agrees with the reference");
            if (result) {
                all[node].active = active;
            }
        }

        if (step % 50 == 0) {
            std::size_t alive = 0;
            std::size_t drawn = 0;
            for (std::size_t node = 0; node < all.size(); ++node) {
                const Reference& ref = all[node];
                RequireEqual(scene.IsAlive(ref.id), ref.alive, "IsAlive agrees");
                if (!ref.alive) {
                    continue;
                }
                ++alive;
                if (activeInHierarchy(node)) {
                    ++drawn;
                }
                const EntityId parentId = RequireValue(scene.Parent(ref.id));
                if (ref.parent == kNoParent) {
                    Require(parentId.IsNull(), "root agrees");
                } else {
                    Require(parentId == all[ref.parent].id, "parent agrees");
                }
                RequireEqual(RequireValue(scene.IsActiveInHierarchy(ref.id)), activeInHierarchy(node),
                    "hierarchical activity agrees");
            }
            RequireEqual(scene.Count(), alive, "Count agrees");
            RequireEqual(scene.BuildRenderItems().size(), drawn, "render list size agrees");
            std::size_t visited = 0;
            scene.ForEachActive([&](EntityId) { ++visited; });
            RequireEqual(visited, drawn, "iteration agrees");
        }
    }
    Require(all.size() > 200, "the run created a meaningful number of entities");
}

} // namespace

int main(int argc, char** argv) {
    return hollow::test::RunAll("HollowSceneTests", argc, argv);
}
