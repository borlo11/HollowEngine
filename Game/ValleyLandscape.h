#pragma once

#include "Engine/Assets/MeshData.h"

#include <span>

namespace hollow::game::landscape {

// Deterministic scenery mesh; gameplay still uses ordinary box colliders on the central route.
// The outer hills are scenery beyond the existing playable boundary, not a physics heightfield.
[[nodiscard]] float TerrainHeight(float x, float z) noexcept;
[[nodiscard]] float TerrainSlope(float x, float z) noexcept;
[[nodiscard]] float TrailCenter(float z) noexcept;
// The inner channel stays inside the existing physical bed. Away from the playable area
// it meanders through the visual valley; all three bridges retain their original alignment.
[[nodiscard]] float RiverCenter(float x) noexcept;
[[nodiscard]] float RiverHalfWidth(float x) noexcept;
inline constexpr float kRiverWaterLevel = -.53f;
struct TerrainPatch { float minX, maxX, minZ, maxZ, step; };
enum class TerrainMaterialKind { Grass, ForestLitter, Stone };
// 25 patches cover 1120x1120 metres. Near patches sample more densely; short skirts hide
// differing edge tessellation. They are scenery, not additional walkable physics terrain.
[[nodiscard]] std::span<const TerrainPatch> TerrainPatches() noexcept;
// Deterministic, render-only biome classification. It never changes TerrainHeight or physics.
[[nodiscard]] TerrainMaterialKind TerrainMaterial(const TerrainPatch& patch) noexcept;
[[nodiscard]] MeshData MakeTerrainPatch(const TerrainPatch& patch);
[[nodiscard]] MeshData MakeTerrain();
[[nodiscard]] MeshData MakeTrail();
[[nodiscard]] MeshData MakeCreek();
// Textured gravel/shale shoulders, following the actual channel at each sample.
[[nodiscard]] MeshData MakeRiverBanks();

} // namespace hollow::game::landscape
