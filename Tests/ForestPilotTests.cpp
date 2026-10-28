#include "Game/ForestPilot.h"
#include "Game/TownPlan.h"
#include "Game/ValleyLandscape.h"
#include "TestSupport.h"
#include <array>
#include <cmath>
using namespace hollow;
using namespace hollow::test;
namespace fp = hollow::game::forest_pilot;
namespace veg = hollow::game::vegetation;
using Species = game::nature::TreeSpecies;

HOLLOW_TEST(PilotPreservesEveryDefaultPlacementAndReservation) {
    auto plan = veg::BuildPlan();
    const auto before = plan;
    RequireEqual(plan.trees.size(), std::size_t{847}, "V3 preserves the baseline tree population");
    const auto selected = fp::SelectPilotTrees(plan);
    const auto again = fp::SelectPilotTrees(plan);
    Require(selected.size() >= 10 && selected.size() <= 12, "bounded mixed pilot grove");
    RequireEqual(selected.size(), again.size(), "repeatable selection size");
    for (std::size_t i = 0; i < selected.size(); ++i) {
        RequireEqual(selected[i].planIndex, again[i].planIndex, "repeatable plan index");
        RequireEqual(selected[i].species, again[i].species, "repeatable species");
        RequireEqual(selected[i].variant, again[i].variant, "repeatable authored variant");
    }
    RequireEqual(plan.trees.size(), before.trees.size(), "selection does not insert or remove trees");
    for (std::size_t i = 0; i < plan.trees.size(); ++i) {
        const auto& a = plan.trees[i]; const auto& b = before.trees[i];
        RequireEqual(a.position.x, b.position.x, "preserved x");
        RequireEqual(a.position.y, b.position.y, "preserved terrain elevation");
        RequireEqual(a.position.z, b.position.z, "preserved z");
        RequireEqual(a.height, b.height, "preserved height");
        RequireEqual(a.widthScale, b.widthScale, "preserved width");
        RequireEqual(a.yaw, b.yaw, "preserved yaw");
        RequireEqual(a.species, b.species, "preserved species");
        RequireEqual(a.biome, b.biome, "preserved biome");
        RequireEqual(a.variant, b.variant, "preserved procedural fallback variant");
        Require(veg::IsPlantable(a.position.x, a.position.z, .65f), "trunk remains clear of circulation");
        Require(!game::town::IsSceneryReserved(a.position.x, a.position.z), "authored reservations remain clear");
        RequireNear(a.position.y, game::landscape::TerrainHeight(a.position.x, a.position.z), 1e-6, "grounded placement");
    }
}

HOLLOW_TEST(PilotDistanceTiesBoundaryAndCapHaveStableSemantics) {
    veg::Plan plan;
    const auto add = [&](Species s, float x, float z) {
        plan.trees.push_back({s, {x, 99, z}, 10, 1, .7f, veg::Biome::Woodland, 2});
    };
    add(Species::Oak, 3, 4); // Exactly on the radius.
    add(Species::Maple, -3, 4); // Equal distance, later plan index.
    add(Species::Beech, 0, 1);
    add(Species::Birch, 0, 0); // Closer, but never authored.
    add(Species::Oak, 0, 5.01f);
    const auto picks = fp::SelectPilotTrees(plan, {0, 0, 5, 3});
    RequireEqual(picks.size(), std::size_t{3}, "inclusive boundary and species filter");
    RequireEqual(picks[0].planIndex, std::size_t{2}, "nearest eligible tree first");
    RequireEqual(picks[1].planIndex, std::size_t{0}, "distance tie preserves plan order");
    RequireEqual(picks[2].planIndex, std::size_t{1}, "boundary tree included");
    const auto capped = fp::SelectPilotTrees(plan, {0, 0, 5, 2});
    RequireEqual(capped.size(), std::size_t{2}, "cap limits replacement count");
    RequireEqual(capped[1].planIndex, std::size_t{0}, "cap retains closest stable prefix");
    Require(fp::SelectPilotTrees(plan, {0, 0, 5, 0}).empty(), "zero budget selects nothing");
    Require(fp::SelectPilotTrees(veg::Plan{}).empty(), "empty plan is supported");
}

HOLLOW_TEST(PilotAlternatesVariantsIndependentlyForEverySpecies) {
    veg::Plan plan;
    for (unsigned repetition = 0; repetition < 3; ++repetition)
        for (const auto species : {Species::Oak, Species::Maple, Species::Beech})
            plan.trees.push_back({species, {float(plan.trees.size()), 0, 0}, 10, 1, 0, veg::Biome::Woodland, 2});
    const auto picks = fp::SelectPilotTrees(plan, {0, 0, 20, 20});
    RequireEqual(picks.size(), std::size_t{9}, "all eligible fixture trees selected");
    for (std::size_t i = 0; i < picks.size(); ++i) {
        RequireEqual(picks[i].variant, unsigned((i / 3) % 2), "each species alternates a,b,a independently");
        RequireEqual(picks[i].species, plan.trees[i].species, "selection keeps species identity");
    }
    RequireEqual(fp::SpeciesName(Species::Oak), std::string_view("oak"), "oak export stem");
    RequireEqual(fp::SpeciesName(Species::Maple), std::string_view("maple"), "maple export stem");
    RequireEqual(fp::SpeciesName(Species::Beech), std::string_view("beech"), "beech export stem");
    Require(fp::SpeciesName(Species::Birch).empty(), "procedural species has no authored path");
}
int main(int argc, char** argv) { return RunAll("HollowForestPilotTests", argc, argv); }
