#pragma once

// The physics part of the demo scene (0.12) as data, shared by the game and by the physics tests so
// that the tests exercise exactly the world the player sees.
//
// Every entry is an entity of the scene. `visual` says which mesh and material the game gives it;
// `physics` says whether it takes part in collision at all:
//   * Static   - a collider that bodies cannot enter (the ground, the crate, a platform);
//   * Dynamic  - a body that falls and slides under the physics system's control;
//   * None     - drawn but with NO collider. This is the demonstration of the difference between
//                collision and mere graphic interpenetration: the ghost platform looks exactly like the
//                solid one, but a body dropped on it sinks into it and ends on the ground below.
//
// The world is an ordinary Scene: the spinning cube and the obelisk of the earlier milestones are
// visual only (a rotating cube would need an oriented box, which this engine does not have) and are
// not listed here.

#include "Engine/Physics/Aabb.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/World/Scene.h"

#include <DirectXMath.h>

#include <array>
#include <cstddef>
#include <utility>

namespace hollow::game::demo {

enum class Visual { Ground, Crate, SolidPlatform, GhostPlatform, Body };
enum class Role { None, Static, Dynamic };

struct Part {
    const char* name;
    Visual visual;
    DirectX::XMFLOAT3 position;
    DirectX::XMFLOAT3 scale;
    Role role;
    // The collider in the entity's own space (before its scale). The unit cube mesh has half-extents
    // 0.75 on every axis (Game/CubeGeometry.h), so a collider that matches a cube is {0.75, 0.75, 0.75}.
    Aabb collider;
    // Starting velocity of a Dynamic part, restored every time the demo restarts.
    DirectX::XMFLOAT3 velocity;
};

inline constexpr float kCubeHalfExtent = 0.75f;
inline constexpr Aabb kCubeCollider{{0.0f, 0.0f, 0.0f}, {kCubeHalfExtent, kCubeHalfExtent, kCubeHalfExtent}};
// The ground mesh is a 100 x 100 plane at y = 0; its collider is a 1 m thick slab below it, so the
// top face is exactly the visible surface.
inline constexpr Aabb kGroundCollider{{0.0f, -0.5f, 0.0f}, {50.0f, 0.5f, 50.0f}};

// A platform is the cube squashed to 0.3 m high and 1.8 m wide; a falling body is the cube at 0.4
// scale (0.6 m wide, half-extent 0.3).
inline constexpr DirectX::XMFLOAT3 kPlatformScale{1.2f, 0.2f, 1.2f};
inline constexpr DirectX::XMFLOAT3 kBodyScale{0.4f, 0.4f, 0.4f};
inline constexpr float kBodyHalfExtent = kCubeHalfExtent * 0.4f;     // 0.3
inline constexpr float kPlatformTop = 0.3f;                           // 0.15 centre + 0.15 half height
inline constexpr float kCrateTop = 1.5f;

// The demo repeats: every kRestartSeconds the dynamic parts are put back at their start and fall again.
inline constexpr double kRestartSeconds = 8.0;

inline constexpr std::size_t kPartCount = 9;

inline constexpr std::array<Part, kPartCount> kParts{{
    {"ground", Visual::Ground, {0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, Role::Static, kGroundCollider, {0, 0, 0}},
    {"centre crate", Visual::Crate, {0.0f, 0.75f, 0.0f}, {1.0f, 1.0f, 1.0f}, Role::Static, kCubeCollider, {0, 0, 0}},
    {"solid platform", Visual::SolidPlatform, {-2.2f, 0.15f, 1.0f}, kPlatformScale, Role::Static, kCubeCollider, {0, 0, 0}},
    // Same size and place on the other side, but no collider: graphics only.
    {"ghost platform", Visual::GhostPlatform, {2.2f, 0.15f, 1.0f}, kPlatformScale, Role::None, kCubeCollider, {0, 0, 0}},
    // Dropped from above: onto the crate, onto the solid platform, onto the ghost platform and onto the ground.
    {"body on the crate", Visual::Body, {0.2f, 6.0f, 0.1f}, kBodyScale, Role::Dynamic, kCubeCollider, {0, 0, 0}},
    {"body on the solid platform", Visual::Body, {-2.2f, 5.0f, 1.0f}, kBodyScale, Role::Dynamic, kCubeCollider, {0, 0, 0}},
    {"body over the ghost platform", Visual::Body, {2.2f, 5.0f, 1.0f}, kBodyScale, Role::Dynamic, kCubeCollider, {0, 0, 0}},
    {"body on the ground", Visual::Body, {0.0f, 7.0f, -2.0f}, kBodyScale, Role::Dynamic, kCubeCollider, {0, 0, 0}},
    // Sliding along the ground at 2 m/s into the side of the solid platform (it starts in front of it).
    {"slider into the platform", Visual::Body, {-1.6f, 0.3f, -2.0f}, kBodyScale, Role::Dynamic, kCubeCollider, {0.0f, 0.0f, 2.0f}},
}};

// Where each dynamic part ends up (the tolerances are kContactSkin, see BodySolver.h): the y of a
// resting body is the surface it lands on plus kBodyHalfExtent.
inline constexpr float kRestOnCrate = kCrateTop + kBodyHalfExtent;          // 1.8
inline constexpr float kRestOnPlatform = kPlatformTop + kBodyHalfExtent;     // 0.6
inline constexpr float kRestOnGround = kBodyHalfExtent;                      // 0.3
// A slider moving +z stops against the platform's near face at z = 1.0 - 0.9 = 0.1, i.e. 0.3 short of it.
inline constexpr float kSliderStopZ = 0.1f - kBodyHalfExtent;                // -0.2

// Registers the physics component the part asks for on its (already created) entity.
[[nodiscard]] inline Result<void> AttachPhysics(PhysicsWorld& physics, EntityId entity, const Part& part) {
    switch (part.role) {
    case Role::None:
        return {};
    case Role::Static:
        return physics.AddStaticCollider(entity, part.collider);
    case Role::Dynamic: {
        DynamicBodyDesc body;
        body.velocity = part.velocity;
        return physics.AddDynamicBody(entity, part.collider, body);
    }
    }
    return MakeError(ErrorCode::InvalidArgument, "Unknown demo part role.");
}

// Puts a Dynamic part back at its start, with its starting velocity.
[[nodiscard]] inline Result<void> RestartBody(PhysicsWorld& physics, EntityId entity, const Part& part) {
    if (auto moved = physics.Teleport(entity, part.position); !moved) {
        return moved;
    }
    return physics.SetVelocity(entity, part.velocity);
}

// Creates the entity of a part (transform only; the game adds the render data) and attaches its
// physics. Used by the tests; the game does the same steps with a mesh and material added.
[[nodiscard]] inline Result<EntityId> SpawnPart(Scene& scene, PhysicsWorld& physics, const Part& part,
        MeshHandle mesh = {}, MaterialHandle material = {}) {
    EntityDesc description;
    description.transform.position = part.position;
    description.transform.scale = part.scale;
    description.mesh = std::move(mesh);
    description.material = std::move(material);
    auto entity = scene.Create(description);
    if (!entity) {
        return entity;
    }
    if (auto attached = AttachPhysics(physics, entity.Value(), part); !attached) {
        return attached.GetError();
    }
    return entity;
}

} // namespace hollow::game::demo
