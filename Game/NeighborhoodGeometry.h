#pragma once

#include "Engine/Assets/MeshData.h"

namespace hollow::game::neighborhood {

// Hand-built residential additions. Coordinates are metric, Y up, matching
// ArchitectureGeometry: house front is -Z. Draw with the house yaw and origin,
// without rescaling. Every material bucket owns outward normals and metre UVs.
struct SideAnnex {
    MeshData timber;
    MeshData trim;
    MeshData roof;
    MeshData glazing;
    MeshData masonry;
    MeshData metal;
    // Solid, inaccessible enclosure, excluding decorative roof/eaves/gutters.
    // Translate/rotate this box along with the meshes before making a collider.
    MeshBounds solidBounds;
};

inline constexpr float kAnnexWidth = 1.55f;
inline constexpr float kAnnexDepth = 3.0f;
inline constexpr float kAnnexCenterZ = .30f;
inline constexpr float kAnnexWallHeight = 2.20f;

// A closed, windowed clapboard utility wing attached to local +X=W/2. It fits
// inside the existing 2.2m side garden reservation: furthest detail is 1.93m
// outside the original wall. The shell is 1.55x3m, centred at local Z=.30m.
// Three deterministic variants have distinct roof silhouettes: side lean-to,
// cross gable and rear-rising shed roof. Windows are holes with recessed panes;
// weatherboards are overlapping wedge-shaped courses, not an embossed cube.
// The original front porch, doorway and pedestrian approach remain unchanged.
// Supported house dimensions: W=8..40m, H=3.1..15m, D=6..40m, all finite.
[[nodiscard]] Result<SideAnnex> MakeSideAnnex(DirectX::XMFLOAT3 buildingSize,
    unsigned variation = 0);

} // namespace hollow::game::neighborhood
