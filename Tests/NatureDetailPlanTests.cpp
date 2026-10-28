#include "Game/NatureDetailPlan.h"
#include "Game/VegetationPlan.h"
#include "TestSupport.h"

#include <cmath>

using namespace hollow::test;
using namespace hollow::game;

HOLLOW_TEST(NatureDetailPlanIsDeterministicAndProducesBoundedDetails) {
    const auto first = vegetation::BuildPlan();
    const auto second = vegetation::BuildPlan();
    const auto rocks = nature_detail::PlanRocks(first);
    const auto repeat = nature_detail::PlanRocks(second);
    RequireEqual(rocks.size(), repeat.size(), "rock plan count is deterministic");
    for (std::size_t i = 0; i < rocks.size(); ++i) {
        RequireNear(rocks[i].position.x, repeat[i].position.x, 0.0, "rock x positions are deterministic");
        RequireNear(rocks[i].position.y, repeat[i].position.y, 0.0, "rock y positions are deterministic");
        RequireNear(rocks[i].position.z, repeat[i].position.z, 0.0, "rock z positions are deterministic");
        Require(rocks[i].scale > 0.0f && rocks[i].variant < nature_detail::kRockVariants,
            "rock placement has valid authored bounds");
    }
    const auto floor = nature_detail::MakeForestFloor(first, 8);
    Require(!floor.empty(), "woodland plan produces forest floor tiles");
    for (const auto& tile : floor) {
        Require(!tile.mesh.indices.empty(), "floor tiles contain geometry");
        for (const auto& vertex : tile.mesh.vertices) {
            Require(std::isfinite(vertex.position[0]) && std::isfinite(vertex.position[1]) &&
                std::isfinite(vertex.position[2]), "floor vertices are finite");
            Require(vertex.color[3] >= 0.0f && vertex.color[3] <= 1.0f, "floor coverage is bounded");
        }
    }
}

HOLLOW_TEST(NatureDetailCoverageIsBounded) {
    const auto plan = vegetation::BuildPlan();
    for (const auto& plant : plan.groundCover) {
        const float coverage = nature_detail::ForestFloorCoverage(plan, plant.position.x, plant.position.z);
        Require(coverage >= 0.0f && coverage <= 1.0f, "forest floor coverage is bounded");
    }
}

int main(int argc, char** argv) {
    return RunAll("HollowNatureDetailPlanTests", argc, argv);
}
