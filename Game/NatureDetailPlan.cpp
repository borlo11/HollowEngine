#include "Game/NatureDetailPlan.h"

#include "Game/ForestPilot.h"
#include "Game/TownPlan.h"
#include "Game/ValleyLandscape.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace hollow::game::nature_detail {
namespace {

float Smooth(float low, float high, float value) noexcept {
    const float t = std::clamp((value - low) / (high - low), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Deterministic per-candidate values in [0, 1).
float Hash(std::uint32_t index, std::uint32_t channel) noexcept {
    std::uint32_t value = index * 747796405u + channel * 2891336453u + 1442695041u;
    value = ((value >> ((value >> 28u) + 4u)) ^ value) * 277803737u;
    value = (value >> 22u) ^ value;
    return static_cast<float>(value & 0xFFFFFFu) / 16777216.0f;
}

bool InsidePlayable(float x, float z, float inset) noexcept {
    return x > town::kPlayableArea.minX + inset && x < town::kPlayableArea.maxX - inset
        && z > town::kPlayableArea.minZ + inset && z < town::kPlayableArea.maxZ - inset;
}

// Reserved ground within `radius`: the centre and eight points on the circle.
bool ReservedAround(float x, float z, float radius) noexcept {
    if (town::IsSceneryReserved(x, z)) return true;
    for (unsigned i = 0; i < 8; ++i) {
        const float angle = static_cast<float>(i) * 0.785398163f;
        if (town::IsSceneryReserved(x + radius * std::cos(angle), z + radius * std::sin(angle))) return true;
    }
    return false;
}

bool ClearOfTrees(const vegetation::Plan& plan, float x, float z, float clearance) noexcept {
    return std::none_of(plan.trees.begin(), plan.trees.end(), [&](const vegetation::TreePlacement& tree) {
        return std::hypot(tree.position.x - x, tree.position.z - z) < clearance;
    });
}

// The rock origin is its ground contact; the authored base reaches 0.41-0.66 m below it (times
// the scale). On a slope the origin follows the lower part of the footprint so the high side
// stays buried and the low side does not float.
float GroundHeight(float x, float z, float radius) noexcept {
    float low = landscape::TerrainHeight(x, z), high = low;
    for (const auto& [dx, dz] : std::array<std::array<float, 2>, 4>{{{radius, 0}, {-radius, 0}, {0, radius}, {0, -radius}}}) {
        const float h = landscape::TerrainHeight(x + dx, z + dz);
        low = std::min(low, h);
        high = std::max(high, h);
    }
    return low + .3f * (high - low) - .04f;
}

bool TryPlace(const vegetation::Plan& plan, std::vector<RockPlacement>& rocks, RockPlacement candidate,
        float treeClearance) {
    const float radius = RockRadius(candidate);
    const float x = candidate.position.x, z = candidate.position.z;
    if (!std::isfinite(x) || !std::isfinite(z)) return false;
    if (ReservedAround(x, z, radius + .6f)) return false;
    if (landscape::TerrainSlope(x, z) > .62f) return false;
    if (!ClearOfTrees(plan, x, z, radius + treeClearance)) return false;
    if (NearRock(rocks, x, z, radius + 1.2f)) return false;
    candidate.position.y = GroundHeight(x, z, radius * .7f);
    rocks.push_back(candidate);
    return true;
}

// Litter only under the canopy of woodland trees (the town's lawns and gardens stay grass).
bool LitterTree(const vegetation::TreePlacement& tree) noexcept {
    return tree.biome == vegetation::Biome::Hillside || tree.biome == vegetation::Biome::Woodland;
}

// Within 2.5 m of the playable boundary IsSceneryReserved keeps a clear band for the boundary
// itself; litter is not an obstacle, so there only streets, buildings and the trail count.
bool LitterReserved(float x, float z) noexcept {
    const auto& area = town::kPlayableArea;
    const bool band = x > area.minX - 2.5f && x < area.maxX + 2.5f && z > area.minZ - 2.5f && z < area.maxZ + 2.5f
        && (std::abs(x - area.minX) < 2.5f || std::abs(x - area.maxX) < 2.5f
            || std::abs(z - area.minZ) < 2.5f || std::abs(z - area.maxZ) < 2.5f);
    if (!band) return town::IsSceneryReserved(x, z);
    return town::IsStreet(x, z, 1.0f) || town::IsBuildingFootprint(x, z, 1.5f) || (std::abs(x) < 4.5f && z > -16 && z < 78);
}

float Coverage(const std::vector<const vegetation::TreePlacement*>& trees, float x, float z) {
    float cover = 0;
    for (const auto* tree : trees) {
        const float crown = std::clamp(.32f * tree->height * tree->widthScale, 2.5f, 6.0f);
        const float distance = std::hypot(tree->position.x - x, tree->position.z - z);
        if (distance < crown + 4.5f) cover = std::max(cover, 1.0f - Smooth(crown, crown + 4.5f, distance));
    }
    if (cover <= 0) return 0;
    // Broad variation so the litter is not one even carpet; never below 0.7 under a crown.
    cover *= .85f + .15f * std::sin(x * .21f + z * .13f) * std::cos(z * .17f - x * .07f);
    cover *= 1.0f - Smooth(.75f, 1.1f, landscape::TerrainSlope(x, z));
    const float river = std::abs(z - landscape::RiverCenter(x)) - landscape::RiverHalfWidth(x);
    cover *= Smooth(1.0f, 3.0f, river);
    if (LitterReserved(x, z)) cover = 0;
    return std::clamp(cover, 0.0f, 1.0f);
}

std::vector<const vegetation::TreePlacement*> LitterTrees(const vegetation::Plan& plan, float minX, float maxX,
        float minZ, float maxZ) {
    std::vector<const vegetation::TreePlacement*> trees;
    for (const auto& tree : plan.trees) {
        if (!LitterTree(tree)) continue;
        if (tree.position.x < minX - 12 || tree.position.x > maxX + 12 || tree.position.z < minZ - 12
                || tree.position.z > maxZ + 12) continue;
        trees.push_back(&tree);
    }
    return trees;
}

const landscape::TerrainPatch& CentralPatch() {
    for (const auto& patch : landscape::TerrainPatches()) {
        if (patch.minX < 0 && patch.maxX > 0 && patch.minZ < 0 && patch.maxZ > 0) return patch;
    }
    throw std::logic_error("no central terrain patch contains the town");
}

} // namespace

bool NearRock(const std::vector<RockPlacement>& rocks, float x, float z, float margin) noexcept {
    return std::any_of(rocks.begin(), rocks.end(), [&](const RockPlacement& rock) {
        return std::hypot(rock.position.x - x, rock.position.z - z) < RockRadius(rock) + margin;
    });
}

std::vector<RockPlacement> PlanRocks(const vegetation::Plan& plan) {
    std::vector<RockPlacement> rocks;
    // Hollow Creek: boulders at the water's edge, alternating banks along the in-town reach.
    constexpr std::uint32_t kCreekCandidates = 16, kCreekRocks = 8;
    std::uint32_t creek = 0;
    for (std::uint32_t i = 0; i < kCreekCandidates && creek < kCreekRocks; ++i) {
        const float x = -54.0f + 7.2f * static_cast<float>(i) + 2.4f * (Hash(i, 1) - .5f);
        const float side = i % 2 == 0 ? -1.0f : 1.0f;
        RockPlacement rock{};
        rock.scale = .40f + .22f * Hash(i, 2);
        rock.yaw = 6.2831853f * Hash(i, 3);
        rock.variant = (i * 5u + 1u) % kRockVariants;
        rock.setting = RockSetting::Creek;
        // Centre on the bank, from just below the shoulder to the water line.
        const float offset = landscape::RiverHalfWidth(x) - .2f + .8f * Hash(i, 4);
        rock.position = {x, 0, landscape::RiverCenter(x) + side * offset};
        if (!InsidePlayable(rock.position.x, rock.position.z, 3.0f)) continue;
        if (TryPlace(plan, rocks, rock, 1.2f)) ++creek;
    }
    // Forest-pilot grove floor: golden-angle spiral of candidates between the planned trees.
    constexpr std::uint32_t kGroveCandidates = 40, kGroveRocks = 6;
    const auto& grove = forest_pilot::kGrove;
    std::uint32_t woodland = 0;
    for (std::uint32_t i = 0; i < kGroveCandidates && woodland < kGroveRocks; ++i) {
        const float radius = 5.0f + (grove.radius - 3.0f) * std::sqrt((static_cast<float>(i) + .5f) / kGroveCandidates);
        const float angle = 2.39996323f * static_cast<float>(i) + .7f;
        RockPlacement rock{};
        rock.scale = .52f + .3f * Hash(100 + i, 2);
        rock.yaw = 6.2831853f * Hash(100 + i, 3);
        rock.variant = (i * 7u + 3u) % kRockVariants;
        rock.setting = RockSetting::Woodland;
        rock.position = {grove.x + radius * std::cos(angle), 0, grove.z + radius * std::sin(angle)};
        if (TryPlace(plan, rocks, rock, 2.2f)) ++woodland;
    }
    return rocks;
}

float ForestFloorCoverage(const vegetation::Plan& plan, float x, float z) {
    return Coverage(LitterTrees(plan, x, x, z, z), x, z);
}

std::vector<ForestFloorTile> MakeForestFloor(const vegetation::Plan& plan, std::uint32_t tileQuads) {
    if (tileQuads == 0) throw std::invalid_argument("forest floor tiles need at least one quad");
    const auto& patch = CentralPatch();
    // Identical sampling to landscape::MakeTerrainPatch, so each vertex is a terrain vertex.
    const auto columns = static_cast<std::uint32_t>(std::ceil((patch.maxX - patch.minX) / patch.step)) + 1;
    const auto rows = static_cast<std::uint32_t>(std::ceil((patch.maxZ - patch.minZ) / patch.step)) + 1;
    const auto gridX = [&](std::uint32_t column) {
        return patch.minX + (patch.maxX - patch.minX) * static_cast<float>(column) / static_cast<float>(columns - 1);
    };
    const auto gridZ = [&](std::uint32_t row) {
        return patch.minZ + (patch.maxZ - patch.minZ) * static_cast<float>(row) / static_cast<float>(rows - 1);
    };
    const auto trees = LitterTrees(plan, patch.minX, patch.maxX, patch.minZ, patch.maxZ);
    std::vector<float> cover(static_cast<std::size_t>(columns) * rows);
    for (std::uint32_t row = 0; row < rows; ++row) {
        for (std::uint32_t column = 0; column < columns; ++column) {
            cover[static_cast<std::size_t>(row) * columns + column] = Coverage(trees, gridX(column), gridZ(row));
        }
    }
    const auto normal = [](float x, float z) {
        constexpr float sample = .15f;
        const float dx = (landscape::TerrainHeight(x + sample, z) - landscape::TerrainHeight(x - sample, z)) / (2 * sample);
        const float dz = (landscape::TerrainHeight(x, z + sample) - landscape::TerrainHeight(x, z - sample)) / (2 * sample);
        const float inverse = 1.0f / std::sqrt(dx * dx + 1.0f + dz * dz);
        return std::array<float, 3>{-dx * inverse, inverse, -dz * inverse};
    };
    std::vector<ForestFloorTile> tiles;
    for (std::uint32_t tileRow = 0; tileRow + 1 < rows; tileRow += tileQuads) {
        for (std::uint32_t tileColumn = 0; tileColumn + 1 < columns; tileColumn += tileQuads) {
            ForestFloorTile tile;
            std::vector<std::uint32_t> remap;
            const std::uint32_t rowEnd = std::min(tileRow + tileQuads, rows - 1);
            const std::uint32_t columnEnd = std::min(tileColumn + tileQuads, columns - 1);
            const std::uint32_t width = columnEnd - tileColumn + 1;
            remap.assign(static_cast<std::size_t>(rowEnd - tileRow + 1) * width, ~0u);
            const auto vertex = [&](std::uint32_t row, std::uint32_t column) {
                auto& slot = remap[static_cast<std::size_t>(row - tileRow) * width + (column - tileColumn)];
                if (slot == ~0u) {
                    const float x = gridX(column), z = gridZ(row);
                    // The same broad tone as the terrain's vertex colour keeps the lighting continuous.
                    const float tone = .88f + .04f * std::sin(x * .11f + z * .037f) + .035f * std::cos(z * .08f - x * .019f);
                    slot = static_cast<std::uint32_t>(tile.mesh.vertices.size());
                    tile.mesh.vertices.emplace_back(std::array<float, 3>{x, landscape::TerrainHeight(x, z) + kFloorLift, z},
                        std::array<float, 4>{tone, tone, tone, cover[static_cast<std::size_t>(row) * columns + column]},
                        std::array<float, 2>{x / 2.2f, z / 2.2f}, normal(x, z));
                }
                return slot;
            };
            for (std::uint32_t row = tileRow; row < rowEnd; ++row) {
                for (std::uint32_t column = tileColumn; column < columnEnd; ++column) {
                    const std::size_t a = static_cast<std::size_t>(row) * columns + column;
                    if (cover[a] <= 0 && cover[a + 1] <= 0 && cover[a + columns] <= 0 && cover[a + columns + 1] <= 0) continue;
                    // landscape::MakeTerrainPatch's triangles: (a, a+columns, a+columns+1), (a, a+columns+1, a+1).
                    const auto v00 = vertex(row, column), v01 = vertex(row + 1, column);
                    const auto v11 = vertex(row + 1, column + 1), v10 = vertex(row, column + 1);
                    tile.mesh.indices.insert(tile.mesh.indices.end(), {v00, v01, v11, v00, v11, v10});
                }
            }
            if (tile.mesh.indices.empty()) continue;
            const auto bounds = ComputeBounds(tile.mesh.vertices);
            tile.center = {(bounds.min.x + bounds.max.x) * .5f, (bounds.min.y + bounds.max.y) * .5f,
                (bounds.min.z + bounds.max.z) * .5f};
            tiles.push_back(std::move(tile));
        }
    }
    return tiles;
}

} // namespace hollow::game::nature_detail
