#pragma once

#include "Engine/Assets/MeshData.h"

namespace hollow::game::town {

// Re-map a mesh's UVs for its intended object scale, in meters per texture tile.
// The mesh positions, normals, colors and indices remain untouched. Projection
// uses the dominant transformed normal, retaining outward-facing UV orientation.
// Negative scales are supported; scales must be finite and nonzero, and the
// tile size finite and positive. Invalid input leaves the entire mesh untouched.
[[nodiscard]] Result<void> ApplyMetreUvs(MeshData& mesh, DirectX::XMFLOAT3 scale,
    float tileMetres = 1.0f);

// Reusable contemporary Appalachian main-street pieces, Y up and front -Z.
// Hard surfaces carry outward unit normals and continuous object-space UVs.

// Hollow commercial shell: X/Z=[-.5,.5], Y=[0,1], .03 wall thickness.
// Centered open door X=[-.085,.085], Y=[0,.72]. Broad display windows:
// X=[-.43,-.13] / [.13,.43], Y=[.22,.70]. Includes floor, raised parapet
// courses, window reveals and understated masonry relief; actual openings.
[[nodiscard]] MeshData MakeStorefrontShell();

// Recessed window panes and mullions matching MakeStorefrontShell. Leaves
// the entrance open. Separate mesh allows a dedicated glass material.
[[nodiscard]] MeshData MakeStorefrontGlazing();

// Sloping, scalloped commercial awning: X/Z=[-.5,.5], Y=[0,.22].
// Building attachment is +Z at Y=.22; front valance is -Z at Y=0.
// Alternate canvas stripes are vertex tints; use with a plain canvas texture.
[[nodiscard]] MeshData MakeShopAwning();

// Small-town steel lamp in meters. Base Y=0, height=5.25, front-facing
// curved arm and downlight at Z=-.92. X bounds ±.28, Z=[-1.20,.22].
[[nodiscard]] MeshData MakeStreetLamp();

} // namespace hollow::game::town
