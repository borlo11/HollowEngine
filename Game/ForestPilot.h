#pragma once

#include "Game/NatureGeometry.h"
#include "Game/VegetationPlan.h"

#include <cstddef>
#include <string_view>
#include <vector>

namespace hollow::game::forest_pilot {

// Realism pass V3 forest pilot. A handful of planned trees in one grove receive Blender-authored
// oak, red maple and American beech models (two silhouettes each, three LODs). Selection only
// reads the deterministic vegetation plan: positions, terrain heights, heights, yaw, the clear
// road/bridge/door reservations and the trunk colliders all stay exactly as planned.
struct Grove {
    float x;
    float z;
    float radius;
    std::size_t maxTrees;
};

// Hillside woodland edge north of Riverbend House 7 and the Community Hall, where the planned
// oak/maple/beech mix rises from the valley floor (plan trees 33, 34, 483, 484, 507, 509, 521,
// 523, 524, 544 with the default seed). Seen from the town's north edge and the valley panorama.
inline constexpr Grove kGrove{-18.0f, 126.0f, 26.0f, 12};

struct PilotTree {
    std::size_t planIndex;       // index into vegetation::Plan::trees
    nature::TreeSpecies species; // Oak, Maple or Beech
    unsigned variant;            // authored silhouette 0 or 1
};

// Plan trees of the three authored species inside the grove, nearest to its center first (ties
// by plan order), at most grove.maxTrees. Variants alternate per species in that order so both
// silhouettes of a species appear before either repeats. Deterministic for a given plan.
[[nodiscard]] std::vector<PilotTree> SelectPilotTrees(const vegetation::Plan& plan, const Grove& grove = kGrove);

[[nodiscard]] bool IsAuthoredSpecies(nature::TreeSpecies species) noexcept;
// "oak", "maple" or "beech"; empty for the procedural-only species.
[[nodiscard]] std::string_view SpeciesName(nature::TreeSpecies species) noexcept;

} // namespace hollow::game::forest_pilot
