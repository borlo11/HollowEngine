#pragma once

#include "Engine/Physics/Aabb.h"
#include "Engine/Physics/CollisionFilter.h"
#include "Engine/Physics/PhysicsMaterial.h"

#include <DirectXMath.h>

#include <cstdint>
#include <span>

namespace hollow {

// One participant of the contact solver that can move: a dynamic body (finite inverse mass, pushed by
// impulses and corrections) or a kinematic one (inverse mass zero: moved by its own velocity, never pushed,
// it pushes the dynamic bodies it meets). The solver works on plain arrays of these and on a StaticSet,
// indexed by position, so that it needs no scene and no GPU and can be tested in isolation.
struct SolverBody {
    Aabb box;                                         // world box
    DirectX::XMFLOAT3 velocity{0.0f, 0.0f, 0.0f};
    // Identity of the participant across steps (0 = none). The solver uses it to recognise the same pair of
    // participants in two consecutive steps and carry the impulses over (warm starting); PhysicsWorld sets it
    // from the entity id. Participants with key 0 are never warm started.
    std::uint64_t key = 0;
    float inverseMass = 1.0f;                         // 0 for a kinematic body
    float gravityScale = 1.0f;                        // multiplies the world gravity (dynamic bodies only)
    PhysicsMaterial material;
    CollisionFilter filter;
    bool sensor = false;
    bool kinematic = false;
    bool grounded = false;                            // output: supported from below by a contact
};

// The immovable boxes (static colliders) as parallel, non-owning arrays: boxes[i] has materials[i].
// `keys`, when not empty, gives each box the identity described at SolverBody::key.
struct StaticSet {
    std::span<const Aabb> boxes;
    std::span<const PhysicsMaterial> materials;
    std::span<const std::uint64_t> keys{};
    std::span<const CollisionFilter> filters{};
    std::span<const std::uint8_t> sensors{};
};

// A contact between two participants: body `a` and either another body or a static box `b`.
//
// Boxes do not rotate, so the normal is always one of +-x, +-y, +-z: the axis along which the two boxes
// are closest to separating, pointing from a to b. There are two kinds:
//
//  * a TOUCHING contact (speculative == false): the boxes touch or overlap on that axis (the one of least
//    penetration; ties go to y, then x, then z - the same order as the 0.12 depenetration) with
//    penetration >= -kContactSkin, and overlap by more than kContactSkin on the other two axes. Touching along
//    an edge or at a corner only is no contact (the sweep ignores such touches too);
//  * a SPECULATIVE contact (speculative == true): the boxes are apart now but, moving with their current
//    velocities, would touch within the step (an exact swept-box test, see MakeSpeculativeContact). The
//    penetration is minus the gap along the normal. The solver uses it to let the pair close the gap and no
//    further, so that a fast arrival stops exactly at contact instead of overshooting.
//
// Only touching contacts are ever published or carried to the next step.
struct Contact {
    std::uint32_t a = 0;                              // index into the bodies
    std::uint32_t b = 0;                              // index into the bodies, or the statics if bIsStatic
    bool bIsStatic = false;
    bool speculative = false;
    DirectX::XMFLOAT3 normal{0.0f, 0.0f, 0.0f};       // unit vector from a to b, axis aligned
    DirectX::XMFLOAT3 point{0.0f, 0.0f, 0.0f};        // touching contacts: middle of the overlap on the contact plane
    float penetration = 0.0f;                         // along the normal; negative = the gap (or within the skin)
    // The identities of the two participants (see SolverBody::key; 0 when unkeyed).
    std::uint64_t keyA = 0;
    std::uint64_t keyB = 0;
    // The impulses of the velocity solve, accumulated over its iterations: the normal impulse (>= 0) and the
    // friction impulse along the two tangent axes (the two axes other than the normal's, in increasing order).
    // They are impulses of one step (mass * speed change), what held the pair apart and what dragged it
    // sideways during the step. On the contacts handed to the solver they are the warm start (zero for a cold
    // start); afterwards they are the solution, which the next step starts from when the same pair is still
    // touching.
    float normalImpulse = 0.0f;
    float tangentImpulse[2] = {0.0f, 0.0f};
};

// The narrow phase for boxes that touch: the contact between the boxes `a` (first) and `b` (second), if there
// is one. `out.a`, `out.b` and `out.bIsStatic` are left for the caller to fill in.
[[nodiscard]] bool MakeContact(const Aabb& a, const Aabb& b, Contact& out) noexcept;

// The narrow phase for boxes that are apart: `displacement` is how far b moves relative to a during the step
// (velocity of b minus velocity of a, times dt). Returns true, and fills the normal, the (negative)
// penetration and `speculative`, when the boxes would overlap at some moment of the step: the exact
// slab test of the relative motion, whose entry axis is the one that closes last (ties y, x, z). Pairs that
// overlap now (touching or not) and pairs that miss each other return false.
[[nodiscard]] bool MakeSpeculativeContact(const Aabb& a, const Aabb& b, const DirectX::XMFLOAT3& displacement,
    Contact& out) noexcept;

} // namespace hollow
