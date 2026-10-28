#pragma once

#include "Engine/Assets/MeshData.h"

namespace hollow::game::architecture {

enum class Profile {
    PorchHouse, RanchHouse, CraftsmanHouse, Retail, Diner, Garage, Municipal, CommunityHall
};

// Actual ridge height above the eaves for the corresponding base roof. The
// RuralGeometry gable is .45 units high: its Y draw scale is RoofRise/.45.
// The same value locates dormers, chimneys, gutters and civic roof landmarks.
[[nodiscard]] float RoofRise(DirectX::XMFLOAT3 buildingSize, Profile profile) noexcept;

// Material buckets permit a handful of render items per building. An unused
// bucket is empty and should not be uploaded. All coordinates and UVs are in
// actual meters: place at the building origin with scale (1,1,1) and its yaw.
// Front is -Z. trim=painted wood, timber=weathered wood, masonry=stone/brick,
// metal=steel, glazing=glass, roof=shingles/metal. Vertex tints add variation.
struct Details {
    MeshData trim;
    MeshData timber;
    MeshData masonry;
    MeshData metal;
    MeshData glazing;
    MeshData roof;
};

// Front porch deck span and front edge in building-local metres. Non-residential
// profiles return zeroes. Scenery uses this to keep raised beds off the deck.
struct PorchSpan { float minX, maxX, frontZ; };
[[nodiscard]] PorchSpan HousePorchSpan(DirectX::XMFLOAT3 buildingSize, Profile profile) noexcept;

// Fits the existing RuralGeometry/TownGeometry shell without changing any
// entrance or physics footprint. Residential doorway X=[-.30W,-.10W]; others
// X=[-.085W,.085W]. The central 1.25m approach is clear to a height of 2.15m.
// Porches are flush with the ground (+.022m deck), project at most 1.75m from
// the front wall, and have no stair risers. Roof ornaments may rise 2.2m above
// the existing ridge. Dimensions must be finite: W>=8m, H>=3.1m, D>=6m.
// variation is deterministic and changes details, never the entrance location.
[[nodiscard]] Result<Details> MakeDetails(DirectX::XMFLOAT3 buildingSize, Profile profile,
    unsigned variation = 0);

} // namespace hollow::game::architecture
