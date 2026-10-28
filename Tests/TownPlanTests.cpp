#include "Game/TownPlan.h"
#include "TestSupport.h"

#include <cmath>

using namespace hollow;
using namespace hollow::test;

HOLLOW_TEST(TownPlanExpandsPlayableAreaAndKeepsPriorSavesValid) {
    const auto bounds = game::town::kPlayableArea;
    Require((bounds.maxX-bounds.minX)*(bounds.maxZ-bounds.minZ) > 18000, "town covers more than five times the original area");
    Require(game::town::IsPlayablePose({17.6f,.9f,74.6f}), "old boundary save remains valid");
    Require(game::town::IsPlayablePose({59.6f,.9f,117.6f}), "new physical boundary is loadable");
    Require(!game::town::IsPlayablePose({60,.9f,0}), "wall center is outside the player area");
    Require(game::town::Buildings().size() >= 25, "real named town building sites");
}

HOLLOW_TEST(TownPlanRoadsConnectDistrictsWithoutCrossingNewBuildings) {
    for (const auto& road : game::town::Roads()) {
        for (int sample=0; sample<=200; ++sample) {
            const float t = static_cast<float>(sample)/200.0f;
            const float x = road.from.x+(road.to.x-road.from.x)*t;
            const float z = road.from.z+(road.to.z-road.from.z)*t;
            Require(!game::town::IsBuildingFootprint(x,z,road.width*.5f), "new building footprints leave the street corridor open");
            Require(game::town::IsSceneryReserved(x,z), "vegetation cannot obstruct the town streets");
        }
    }
    Require(game::town::DistrictName(-34,73).find("Riverbend")!=std::string_view::npos,"west neighborhood named");
    Require(game::town::DistrictName(34,73).find("Cedar Lane")!=std::string_view::npos,"east neighborhood named");
}

int main(int argc,char** argv) { return RunAll("HollowTownPlanTests",argc,argv); }
