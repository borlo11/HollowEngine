#pragma once

#include "Engine/Assets/MeshData.h"

#include <cstdint>

namespace hollow::game::street {

enum class SignShape { Octagon, Rectangle };

struct SignMeshes {
    // Separate front surface for a clamp-sampled image. U goes left to right,
    // V top to bottom as viewed from -Z; the whole image spans the plate bounds.
    MeshData face;
    // Closed galvanized plate and round post, sharing a plain steel material.
    MeshData support;
};

// All dimensions are meters; Y up, front -Z. Post starts at ground Y=0.
// Face bounds X=+-width/2, Y=centreHeight+-height/2, Z=-.035.
// The octagon has actual clipped corners rather than transparent pixels.
[[nodiscard]] Result<SignMeshes> MakeRoadSign(SignShape shape,
    float width=.75f, float height=.75f, float centreHeight=2.15f);

// Fence runs along X, X=+-length/2, Y=[0,height], Z=[-.025,.065].
// Individual chamfered board tops, open slat gaps and two rear cross rails.
// Place separate fence sections around gates; this mesh does not close a gate.
[[nodiscard]] Result<MeshData> MakePicketFence(float length, float height=.95f);

// Eight-corner utility trench repair, X=+-width/2, Z=+-depth/2, Y=0.
// Top-facing surface; UVs use X/Z in meters. Seed varies only restrained corner
// cuts, preserving the requested bounds. Raise a little above the road in scene.
[[nodiscard]] Result<MeshData> MakeRoadRepairPatch(float width, float depth,
    std::uint32_t seed=1);

} // namespace hollow::game::street
