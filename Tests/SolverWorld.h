#pragma once

// A small world for the contact solver tests: plain arrays of bodies and static boxes stepped with StepBodies
// (no scene, no GPU), and the helpers the scenarios share.

#include "Engine/Physics/BodySolver.h"
#include "Engine/Physics/Contact.h"
#include "Engine/Physics/ContactSolver.h"
#include "Engine/Physics/PhysicsMaterial.h"

#include <DirectXMath.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace solver_test {

using namespace hollow;
using DirectX::XMFLOAT3;

// The fixed step is 1/64 s (a power of two) so that times add up exactly.
inline constexpr float kDt = 1.0f / 64.0f;
inline constexpr double kDtD = 1.0 / 64.0;
inline constexpr XMFLOAT3 kNoGravity{0.0f, 0.0f, 0.0f};
inline constexpr XMFLOAT3 kGravity{0.0f, -9.81f, 0.0f};
inline constexpr float kNaNf = std::numeric_limits<float>::quiet_NaN();

inline Aabb Box(float cx, float cy, float cz, float hx, float hy, float hz) {
    return Aabb{{cx, cy, cz}, {hx, hy, hz}};
}

inline PhysicsMaterial Material(float staticFriction, float dynamicFriction, float restitution) {
    return PhysicsMaterial{staticFriction, dynamicFriction, restitution};
}

inline SolverBody Body(const Aabb& box, XMFLOAT3 velocity = {}, float mass = 1.0f, PhysicsMaterial material = {}) {
    SolverBody body;
    body.box = box;
    body.velocity = velocity;
    body.inverseMass = 1.0f / mass;
    body.material = material;
    return body;
}

inline SolverBody Kinematic(const Aabb& box, XMFLOAT3 velocity = {}, PhysicsMaterial material = {}) {
    SolverBody body;
    body.box = box;
    body.velocity = velocity;
    body.inverseMass = 0.0f;
    body.kinematic = true;
    body.material = material;
    return body;
}

struct World {
    std::vector<SolverBody> bodies;
    std::vector<Aabb> staticBoxes;
    std::vector<PhysicsMaterial> staticMaterials;
    std::vector<std::uint64_t> staticKeys;
    SolverWorkspace workspace;
    SolverSettings settings;
    XMFLOAT3 gravity = kGravity;
    StepReport last;

    std::size_t AddBody(SolverBody body) {
        body.key = bodies.size() + 1; // identities, so that persistent contacts are warm started
        bodies.push_back(body);
        return bodies.size() - 1;
    }
    std::size_t AddStatic(const Aabb& box, PhysicsMaterial material = {}) {
        staticBoxes.push_back(box);
        staticMaterials.push_back(material);
        staticKeys.push_back(1000000 + staticBoxes.size());
        return staticBoxes.size() - 1;
    }
    StaticSet Statics() const { return StaticSet{staticBoxes, staticMaterials, staticKeys}; }
    void Step(int count = 1) {
        for (int i = 0; i < count; ++i) {
            last = StepBodies(bodies, Statics(), gravity, kDt, settings, workspace);
        }
    }
    const SolverBody& operator[](std::size_t i) const { return bodies[i]; }
};

// The flat ground of most scenarios: top face at y = 0.
inline const Aabb kGround = Box(0, -0.5f, 0, 100, 0.5f, 100);

inline bool Penetrating(const Aabb& a, const Aabb& b) {
    return Penetration(a, b, 0) > kContactSkin && Penetration(a, b, 1) > kContactSkin && Penetration(a, b, 2) > kContactSkin;
}

inline float Component(const XMFLOAT3& v, int axis) {
    return axis == 0 ? v.x : (axis == 1 ? v.y : v.z);
}

inline double KineticEnergy(const World& world) {
    double energy = 0.0;
    for (const SolverBody& body : world.bodies) {
        if (body.inverseMass > 0.0f) {
            const double v2 = static_cast<double>(body.velocity.x) * body.velocity.x
                + static_cast<double>(body.velocity.y) * body.velocity.y
                + static_cast<double>(body.velocity.z) * body.velocity.z;
            energy += 0.5 * v2 / body.inverseMass;
        }
    }
    return energy;
}

inline XMFLOAT3 Momentum(const World& world) {
    double x = 0.0, y = 0.0, z = 0.0;
    for (const SolverBody& body : world.bodies) {
        if (body.inverseMass > 0.0f) {
            x += body.velocity.x / body.inverseMass;
            y += body.velocity.y / body.inverseMass;
            z += body.velocity.z / body.inverseMass;
        }
    }
    return {static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)};
}

// A deterministic generator for the property tests (the same LCG as the physics tests).
struct Lcg {
    std::uint32_t state;
    explicit Lcg(std::uint32_t seed) : state(seed * 2654435761u + 12345u) {}
    float Next() { // in [0, 1)
        state = state * 1664525u + 1013904223u;
        return static_cast<float>(state >> 8) / 16777216.0f;
    }
    float Range(float low, float high) { return low + (high - low) * Next(); }
    int Int(int low, int highInclusive) { return low + static_cast<int>(Next() * static_cast<float>(highInclusive - low + 1)); }
};

} // namespace solver_test
