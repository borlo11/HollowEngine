#pragma once

#include "Engine/Assets/MeshData.h"
#include "Game/VegetationPlan.h"

#include <DirectXMath.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace hollow::game::nature_detail {

// Detail placement for the Poly Haven nature set (Fern 02, Rock Moss Set 01, Leaves Forest
// Ground, all CC0). Deterministic for a given vegetation plan; it only reads the plan, the
// landscape and the town reservations.

// Mossy boulders. Creek boulders sit on Hollow Creek's banks inside the playable valley (they
// receive colliders in the game); woodland boulders rest on the forest-pilot grove floor.
// Both avoid reserved ground (streets, doors, the trail corridor, the boundary band), tree
// trunks, each other and steep slopes.
enum class RockSetting : std::uint8_t { Creek, Woodland };
struct RockPlacement {
    DirectX::XMFLOAT3 position; // world position of the authored origin (the rock's ground contact)
    float scale;                // uniform scale of the authored rock (metres)
    float yaw;
    std::uint32_t variant;      // 0..kRockVariants-1 = rock01..rock06
    RockSetting setting;
};
inline constexpr std::uint32_t kRockVariants = 6;
// Half of the longest horizontal extent of the authored rocks (rock01, 3.37 m); placement
// clearances use it so every variant fits the reserved circle at any yaw.
inline constexpr float kRockHalfExtent = 1.7f;
[[nodiscard]] std::vector<RockPlacement> PlanRocks(const vegetation::Plan& plan);
// Horizontal radius a placed rock may occupy (any yaw).
[[nodiscard]] inline float RockRadius(const RockPlacement& rock) noexcept { return kRockHalfExtent * rock.scale; }
// True when (x, z) lies within `margin` metres of a planned rock's footprint circle.
[[nodiscard]] bool NearRock(const std::vector<RockPlacement>& rocks, float x, float z, float margin) noexcept;

// Leaf litter on woodland floors. The layer reuses the 2 m grid of the central terrain patch
// (the same vertices and diagonals as landscape::MakeTerrainPatch), lifted kFloorLift, so it
// runs parallel to the rendered terrain instead of cutting through it. Vertex alpha is the
// coverage: 1 under the crowns of Hillside/Woodland trees, fading to 0 a few metres beyond them,
// and 0 on reserved ground, near the creek and on steep shale shoulders. The litter texture
// carries its height map in alpha; with an alpha cutout the thinning edge keeps the highest
// leaves, so the boundary reads as scattered litter instead of a painted outline.
inline constexpr float kFloorLift = .04f;
[[nodiscard]] float ForestFloorCoverage(const vegetation::Plan& plan, float x, float z);
struct ForestFloorTile {
    MeshData mesh;
    DirectX::XMFLOAT3 center; // centre of the tile's vertex bounds
};
// Tiles of tileQuads x tileQuads grid quads; only quads with some coverage are emitted and
// empty tiles are omitted.
[[nodiscard]] std::vector<ForestFloorTile> MakeForestFloor(const vegetation::Plan& plan, std::uint32_t tileQuads = 16);

} // namespace hollow::game::nature_detail
