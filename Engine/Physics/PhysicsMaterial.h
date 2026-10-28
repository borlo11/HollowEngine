#pragma once

#include "Engine/Core/Result.h"

namespace hollow {

// Surface properties of a collider or body (Hollow Engine 0.13).
//
//   staticFriction   Coulomb coefficient while the contact is sticking (no relative tangential motion
//                    remains after the impulse): the tangential impulse that would stop the sliding is
//                    applied as long as it does not exceed staticFriction * normalImpulse.
//   dynamicFriction  Coulomb coefficient while sliding: beyond that limit the tangential impulse is
//                    clamped to dynamicFriction * normalImpulse and opposes the sliding.
//   restitution      0 = perfectly inelastic, 1 = perfectly elastic: the share of the normal approach
//                    speed that is given back. Only applied above the world's restitution threshold
//                    (PhysicsSettings::restitutionThreshold), so resting contacts never bounce.
//
// Valid values: all finite, 0 <= dynamicFriction <= staticFriction <= kMaxFriction, 0 <= restitution <= 1.
// The default material has no friction and no bounce: that is what the 0.12 solver did, so everything that
// does not ask for a material behaves as before.
//
// Two surfaces in contact use CombineMaterials: friction coefficients combine as the geometric mean
// (a frictionless surface makes the contact frictionless, a rough one against a slippery one is in
// between) and restitution as the maximum (a bouncy ball bounces on a dead floor).
struct PhysicsMaterial {
    float staticFriction = 0.0f;
    float dynamicFriction = 0.0f;
    float restitution = 0.0f;
};

inline constexpr float kMaxFriction = 10.0f;

// Returns the material unchanged if valid, InvalidArgument (non-finite) or OutOfRange (limits) otherwise.
[[nodiscard]] Result<PhysicsMaterial> ValidateMaterial(const PhysicsMaterial& material);

// The material that governs a contact between two surfaces (see above).
[[nodiscard]] PhysicsMaterial CombineMaterials(const PhysicsMaterial& a, const PhysicsMaterial& b) noexcept;

} // namespace hollow
