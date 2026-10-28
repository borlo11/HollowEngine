#pragma once

#include "Engine/Assets/MeshData.h"

namespace hollow::game::rural {

// Reusable, deterministic rural building pieces. Positions are in local space, with Y up.
// Each surface has a unit outward normal and position-based UVs, so adjacent wall courses
// keep the same texture scale. Meshes have restrained weathered-wood vertex tint.

// Closed gable: X/Z = [-.5,.5], eaves Y=0, ridge Y=.45, ridge along Z.
[[nodiscard]] MeshData MakeGabledRoof();

// Hollow timber shell: X/Z = [-.5,.5], Y=[0,1]. Front is -Z, wall thickness .035.
// Door: X=[-.30,-.10], Y=[0,.70]. Front window: X=[.12,.38], Y=[.42,.72].
// Both side windows: Z=[-.10,.18], Y=[.42,.72]. Door/windows are actual holes;
// trim lies inside the footprint. Includes floor, corner posts and upper wall beam.
[[nodiscard]] MeshData MakeCabinShell();

// Two posts and two rails. Length along X: [-.5,.5]; Y=[0,1]; Z=[-.065,.065].
[[nodiscard]] MeshData MakeFenceSegment();

// Planks span X; bridge length runs along Z. X/Z=[-.5,.5], deck top Y=0.
// Small gaps expose two support beams underneath; lowest point is Y=-.12.
[[nodiscard]] MeshData MakeBridgeDeck();

// Open front porch frame: X/Z=[-.5,.5], Y=[0,1]. Four posts, top beams,
// side balustrades and front/back entrances at X=[-.30,-.10], aligned with
// MakeCabinShell's doorway; no floor or roof.
[[nodiscard]] MeshData MakePorchFrame();

} // namespace hollow::game::rural
