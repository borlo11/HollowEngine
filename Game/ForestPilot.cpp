#include "Game/ForestPilot.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace hollow::game::forest_pilot {

bool IsAuthoredSpecies(nature::TreeSpecies species) noexcept {
    return species == nature::TreeSpecies::Oak || species == nature::TreeSpecies::Maple
        || species == nature::TreeSpecies::Beech;
}

std::string_view SpeciesName(nature::TreeSpecies species) noexcept {
    switch (species) {
    case nature::TreeSpecies::Oak: return "oak";
    case nature::TreeSpecies::Maple: return "maple";
    case nature::TreeSpecies::Beech: return "beech";
    default: return {};
    }
}

std::vector<PilotTree> SelectPilotTrees(const vegetation::Plan& plan, const Grove& grove) {
    struct Candidate {
        std::size_t index;
        float distance;
    };
    std::vector<Candidate> candidates;
    for (std::size_t i = 0; i < plan.trees.size(); ++i) {
        const auto& tree = plan.trees[i];
        if (!IsAuthoredSpecies(tree.species)) continue;
        const float distance = std::hypot(tree.position.x - grove.x, tree.position.z - grove.z);
        if (distance <= grove.radius) candidates.push_back({i, distance});
    }
    std::stable_sort(candidates.begin(), candidates.end(),
        [](const Candidate& a, const Candidate& b) { return a.distance < b.distance; });
    if (candidates.size() > grove.maxTrees) candidates.resize(grove.maxTrees);
    std::vector<PilotTree> selected;
    std::array<unsigned, 3> nextVariant{};
    for (const auto& candidate : candidates) {
        const auto species = plan.trees[candidate.index].species;
        const auto slot = species == nature::TreeSpecies::Oak ? 0u : species == nature::TreeSpecies::Maple ? 1u : 2u;
        selected.push_back({candidate.index, species, nextVariant[slot]++ % 2u});
    }
    return selected;
}

} // namespace hollow::game::forest_pilot
