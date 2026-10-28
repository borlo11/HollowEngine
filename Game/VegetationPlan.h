#pragma once

#include "Game/NatureGeometry.h"

#include <DirectXMath.h>

#include <cstdint>
#include <vector>

namespace hollow::game::vegetation {

enum class Biome : std::uint8_t { Garden, Riparian, Woodland, Hillside };
enum class GroundCoverKind : std::uint8_t { Grass, Fern, Shrub, Reed };
struct TreePlacement {
    nature::TreeSpecies species;
    DirectX::XMFLOAT3 position;
    float height;
    float widthScale;
    float yaw;
    Biome biome;
    std::uint32_t variant;
};
struct GroundCoverPlacement {
    DirectX::XMFLOAT3 position;
    DirectX::XMFLOAT3 scale;
    float yaw;
    GroundCoverKind kind;
};
struct ForestClusterPlacement {
    DirectX::XMFLOAT3 position;
    DirectX::XMFLOAT3 scale;
    float yaw;
    std::uint32_t variant;
};
struct Plan {
    std::vector<TreePlacement> trees;
    std::vector<GroundCoverPlacement> groundCover;
    std::vector<ForestClusterPlacement> forestClusters;
};

// Fixed woodland clearings, garden margins and damp river bands guide this deterministic
// sampler. Roads, doors, narrative route and playable boundary margins always stay clear.
// Detail tree meshes share one root and height: scale = {height*widthScale,height,height*widthScale}.
// Remote clusters deliberately start several metres inside the ground so their mass joins
// distant slopes; they are non-colliding visual scenery beyond the playable area.
[[nodiscard]] Plan BuildPlan(std::uint32_t seed = 0x41534856u);
[[nodiscard]] bool IsPlantable(float x,float z,float clearance = 0) noexcept;

} // namespace hollow::game::vegetation
