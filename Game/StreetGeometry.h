#pragma once

#include "Engine/Assets/MeshData.h"

namespace hollow::game::street {

// Three independent, six-sided wires with 12 curved sections each, along +Z.
// Centerline endpoints: X=-.55/0/.55, Y=height, Z=0/length. Sag is a downward
// parabola with its minimum at the midpoint. Radius=.012m; tangential end
// sections can extend .012m beyond the centerline bounds. UVs follow cable
// circumference and arc length in meters. Length .25..500m; sag <=length/4.
[[nodiscard]] Result<MeshData> MakeUtilitySpan(float length, float height=8.4f, float sag=.65f);

// Beveled low kerb, X=[-.08,.08], Y=[0,.09], Z=[0,length]. The upper outside
// corners have real .025m chamfers. UVs use one tile per meter; length .1..500m.
[[nodiscard]] Result<MeshData> MakeKerb(float length);

struct RaisedBed {
    MeshData border;
    MeshData soil;
};

// Centered in X/Z, base Y=0. Border is weathered timber .055m thick with
// separate courses and corner posts; soil top is height-.06m and recessed
// at least .07m inside the outside dimensions. The cavity is not a solid box.
// Width/depth .30..20m; height .12..1.2m. Root supplies the desired collision.
[[nodiscard]] Result<RaisedBed> MakeRaisedBed(float width, float depth, float height=.45f);

} // namespace hollow::game::street
