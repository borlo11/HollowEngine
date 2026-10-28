#pragma once

#include "Engine/Assets/MeshData.h"

#include <cstdint>

namespace hollow::game::nature {

// Small, deterministic CPU meshes shared by many environment instances. All surfaces use
// vertex colors, opaque triangles and the engine's outward winding; no image assets are needed.
// Trunk: rooted at y=0, height 1, base radius .075, branches within +/- .36 on x/z.
[[nodiscard]] MeshData MakeTrunk(std::uint32_t seed = 1);
// Broadleaf crown: centered at the origin, roughly unit x/z radii and .8 vertical radius.
[[nodiscard]] MeshData MakeCanopy(std::uint32_t seed = 1);
// Weathered boulder: centered at the origin, unit x/z radii and .6 vertical radius.
// A light neutral vertex tint preserves the luminance of a stone albedo texture.
[[nodiscard]] MeshData MakeRock(std::uint32_t seed = 1);
// Bent, tapered grass blades: rooted at y=0, up to 1 high, within +/- .6 on x/z.
[[nodiscard]] MeshData MakeGrassClump(std::uint32_t seed = 1);
// Closed distant ridge: x/z radii 1/.45, base y=0, crest below y=1. Suitable for large scales.
[[nodiscard]] MeshData MakeBackdropRidge(std::uint32_t seed = 1);

// Hand-shaped Appalachian woodland profiles. These are stylized silhouettes rather than
// botanical simulations. Both parts share a root at Y=0 and a complete-tree height of 1;
// place them at the same position with the same scale. Width is approximately .6 of height.
enum class TreeSpecies : std::uint8_t { Oak, Maple, Beech, Birch, Hemlock };
enum class VegetationLod : std::uint8_t { Near, Mid, Far };
[[nodiscard]] MeshData MakeTreeTrunk(TreeSpecies species, VegetationLod lod, std::uint32_t seed = 1);
// Near: oriented branch-spray cards, using Foliage/<species>.png with alpha cutout and
// two-sided material. Mid/Far: opaque crown lobes, using ordinary opaque foliage material.
[[nodiscard]] MeshData MakeTreeFoliage(TreeSpecies species, VegetationLod lod, std::uint32_t seed = 1);
// A rooted, open fern rosette with individual tapered leaflets, unit height, opaque geometry.
[[nodiscard]] MeshData MakeFern(std::uint32_t seed = 1);
// One shared opaque far-woodland patch, roughly 36x32 metres. Rounded individual crowns
// have different heights (8..15m); the caller partly buries the mass in distant terrain.
// 40 overlapping crowns form one low-cost draw/instance rather than individual far trees.
[[nodiscard]] MeshData MakeForestCluster(std::uint32_t seed = 1);

} // namespace hollow::game::nature
