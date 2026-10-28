#include "Game/VegetationPlan.h"
#include "Game/ForestPilot.h"
#include "Game/TownPlan.h"
#include "Game/ValleyLandscape.h"
#include "TestSupport.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace { constexpr std::size_t kMaxTrees=1800,kMaxGroundCover=4000,kMaxClusters=1600; }

using namespace hollow;
using namespace hollow::test;

HOLLOW_TEST(VegetationPlanPreservesRoadsDoorsQuestRouteAndWater) {
    const auto plan=game::vegetation::BuildPlan();
    Require(plan.trees.size()>300 && plan.trees.size()<1800,"individual trees have bounded near and middle density");
    Require(plan.groundCover.size()>300 && plan.groundCover.size()<4000,"ground cover avoids excessive object count");
    std::array<bool,5> species{};
    for (const auto& tree:plan.trees) {
        Require(game::vegetation::IsPlantable(tree.position.x,tree.position.z,.65f),"tree trunk stays clear of circulation");
        Require(!game::town::IsSceneryReserved(tree.position.x,tree.position.z),"authored reservations remain clear");
        RequireNear(tree.position.y,game::landscape::TerrainHeight(tree.position.x,tree.position.z),1e-6,"tree is rooted on terrain");
        Require(tree.height>=6 && tree.height<20 && tree.widthScale>.75f && tree.widthScale<1.2f,"plausible controlled tree proportions");
        species[static_cast<unsigned>(tree.species)]=true;
    }
    for (bool present:species) Require(present,"all five local silhouette families appear");
    for (const auto& plant:plan.groundCover) {
        Require(game::vegetation::IsPlantable(plant.position.x,plant.position.z,.15f),"understory stays off roads and doors");
        RequireNear(plant.position.y,game::landscape::TerrainHeight(plant.position.x,plant.position.z),1e-6,"understory is rooted on terrain");
    }
    for (float z:{0.0f,16.0f,32.0f,48.0f,64.0f}) Require(!game::vegetation::IsPlantable(0,z),"original objective route remains open");
}

HOLLOW_TEST(VegetationClearanceUsesAuthoredRoutesBridgeAndEntrances) {
    for (const auto& road:game::town::Roads()) {
        const float x=(road.from.x+road.to.x)*.5f,z=(road.from.z+road.to.z)*.5f;
        Require(game::town::IsStreet(x,z),"route midpoint is an authored street");
        Require(!game::vegetation::IsPlantable(x,z,.65f),"route midpoint stays clear");
    }
    for (const auto& building:game::town::Buildings()) {
        const auto path=game::town::EntrancePath(building);
        const float x=(path.from.x+path.to.x)*.5f,z=(path.from.z+path.to.z)*.5f;
        Require(!game::vegetation::IsPlantable(x,z,.65f),"entrance path stays clear");
    }
    for (const float z:{12.75f,16.0f,19.25f})
        Require(!game::vegetation::IsPlantable(game::landscape::TrailCenter(z),z,.65f),"bridge approach stays clear");
}

HOLLOW_TEST(RemoteWoodlandUsesClusteredMassesBeyondThePlayableValley) {
    const auto plan=game::vegetation::BuildPlan();
    Require(plan.forestClusters.size()>350 && plan.forestClusters.size()<1600,"remote woodland uses a bounded number of batches");
    std::array<bool,4> quadrants{};
    for (const auto& cluster:plan.forestClusters) {
        const float x=cluster.position.x,z=cluster.position.z;
        Require(std::abs(x)>60 || z<-38 || z>118,"forest mass does not enter the playable area");
        RequireNear(cluster.position.y,game::landscape::TerrainHeight(x,z)-4.3f,1e-5,"remote mass overlaps ground instead of hovering");
        Require(cluster.variant<3,"small shared mesh variant set");
        quadrants[(x>0?1u:0u)+(z>40?2u:0u)]=true;
    }
    for (bool present:quadrants) Require(present,"remote woodland surrounds every valley quadrant");
}

HOLLOW_TEST(RemoteClusterScalesVaryWithoutChangingBudgetOrGrounding) {
    const auto a=game::vegetation::BuildPlan(1022),b=game::vegetation::BuildPlan(1022),c=game::vegetation::BuildPlan(1023);
    RequireEqual(a.forestClusters.size(),b.forestClusters.size(),"same seed repeats cluster budget");
    Require(a.forestClusters.size()>350 && a.forestClusters.size()<kMaxClusters,"seed variation stays within cluster budget");
    bool varied=false;
    for (std::size_t i=0;i<a.forestClusters.size();++i) {
        RequireEqual(a.forestClusters[i].position.x,b.forestClusters[i].position.x,"same seed repeats cluster x");
        RequireEqual(a.forestClusters[i].position.z,b.forestClusters[i].position.z,"same seed repeats cluster z");
        RequireNear(a.forestClusters[i].position.y,
            game::landscape::TerrainHeight(a.forestClusters[i].position.x,a.forestClusters[i].position.z)-4.3f,
            1e-5,"cluster remains grounded after silhouette scaling");
        if (a.forestClusters[i].scale.x!=a.forestClusters[i].scale.z) varied=true;
    }
    Require(varied,"remote cluster masses include deterministic anisotropic silhouettes");
}

HOLLOW_TEST(VegetationSeedsAreRepeatableAndActuallyChangePlacement) {
    const auto a=game::vegetation::BuildPlan(1022),b=game::vegetation::BuildPlan(1022),c=game::vegetation::BuildPlan(1023);
    RequireEqual(a.trees.size(),b.trees.size(),"same seed repeats tree count");
    RequireEqual(a.groundCover.size(),b.groundCover.size(),"same seed repeats ground cover count");
    for (std::size_t i=0;i<a.trees.size();++i) {
        RequireEqual(a.trees[i].position.x,b.trees[i].position.x,"seed repeats x exactly");
        RequireEqual(a.trees[i].position.z,b.trees[i].position.z,"seed repeats z exactly");
        RequireEqual(a.trees[i].species,b.trees[i].species,"seed repeats species exactly");
    }
    Require(!a.trees.empty() && !c.trees.empty(),"plans contain trees");
    std::size_t changed=0;
    for (std::size_t i=0;i<std::min(a.trees.size(),c.trees.size());++i) changed += a.trees[i].position.x!=c.trees[i].position.x || a.trees[i].position.z!=c.trees[i].position.z || a.trees[i].species!=c.trees[i].species;
    Require(changed>std::min(a.trees.size(),c.trees.size())/4,"different seeds vary many placements and species");
}

HOLLOW_TEST(OrganicPassKeepsTownFacingSightlinesOpen) {
    const auto plan=game::vegetation::BuildPlan();
    std::size_t diagonal=0, open=0, west=0, east=0;
    for (const auto& tree:plan.trees) {
        const float x=tree.position.x,z=tree.position.z;
        if (z>0 && z<100 && std::abs(x-(z-18.0f)*.075f)<7.5f) ++diagonal;
        if (z>35 && z<115 && std::abs(x+8.0f)<8.5f) ++open;
        if (x<0 && z>118) ++west; else if (x>0 && z>118) ++east;
    }
    Require(diagonal<plan.trees.size()/12,"river sightline is a real low-density band");
    Require(open<plan.trees.size()/10,"north town-facing opening remains readable");
    Require(west>0 && east>0,"woodland still transitions on both hillside sides");
}

HOLLOW_TEST(OrganicPassKeepsBudgetsAtOrBelowBaseline) {
    for (const auto seed:{0u,1022u,1023u}) { const auto plan=game::vegetation::BuildPlan(seed);
        Require(plan.trees.size()<kMaxTrees,"individual-tree budget remains bounded");
        Require(plan.groundCover.size()<kMaxGroundCover,"ground-cover budget remains bounded");
        Require(plan.forestClusters.size()<kMaxClusters,"cluster budget remains bounded"); }
}

// Realism pass V3 forest pilot: the grove takes 6-12 planned oak/maple/beech trees, both
// silhouettes of every species present, and never changes the plan itself.
HOLLOW_TEST(ForestPilotSelectsAMixedPlannedGroveAndLeavesThePlanUntouched) {
    const auto plan=game::vegetation::BuildPlan();
    const auto selected=game::forest_pilot::SelectPilotTrees(plan);
    Require(selected.size()>=6 && selected.size()<=12,"the pilot grove holds 6 to 12 authored trees");
    std::array<std::array<unsigned,2>,3> uses{};
    float previous=-1;
    std::vector<std::size_t> indices;
    for (const auto& pick:selected) {
        Require(pick.planIndex<plan.trees.size(),"a pick refers to a planned tree");
        const auto& tree=plan.trees[pick.planIndex];
        Require(tree.species==pick.species && game::forest_pilot::IsAuthoredSpecies(pick.species),"only oak, maple and beech are replaced");
        const float distance=std::hypot(tree.position.x-game::forest_pilot::kGrove.x,tree.position.z-game::forest_pilot::kGrove.z);
        Require(distance<=game::forest_pilot::kGrove.radius,"every pick lies inside the grove");
        Require(distance>=previous,"picks are ordered from the grove center outward");
        previous=distance;
        Require(pick.variant<2,"two authored silhouettes per species");
        ++uses[pick.species==game::nature::TreeSpecies::Oak?0:pick.species==game::nature::TreeSpecies::Maple?1:2][pick.variant];
        Require(std::find(indices.begin(),indices.end(),pick.planIndex)==indices.end(),"a tree is replaced once");
        indices.push_back(pick.planIndex);
    }
    for (const auto& species:uses) {
        Require(species[0]>0,"every authored species appears in the grove");
        Require(species[1]>0 || species[0]==1,"a second tree of a species uses the other silhouette");
    }
    // Deterministic, and the plan (positions, heights, yaw, variants) is exactly the default one.
    const auto again=game::forest_pilot::SelectPilotTrees(game::vegetation::BuildPlan());
    RequireEqual(again.size(),selected.size(),"selection is reproducible");
    for (std::size_t i=0;i<selected.size();++i) {
        RequireEqual(again[i].planIndex,selected[i].planIndex,"same trees in the same order");
        RequireEqual(again[i].variant,selected[i].variant,"same silhouettes");
    }
}

int main(int argc,char** argv) { return RunAll("HollowVegetationPlanTests",argc,argv); }
