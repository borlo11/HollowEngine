#include "Game/TownDetailPlan.h"
#include "Game/TownPlan.h"
#include "Game/NeighborhoodGeometry.h"
#include "TestSupport.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <string_view>

using namespace hollow;
using namespace hollow::test;

namespace {
DirectX::XMFLOAT3 RotateAt(DirectX::XMFLOAT3 local,DirectX::XMFLOAT3 origin,float yaw) {
    const float sine=std::sin(yaw),cosine=std::cos(yaw);
    return {origin.x+cosine*local.x+sine*local.z,origin.y+local.y,
        origin.z-sine*local.x+cosine*local.z};
}
float PathDistance(DirectX::XMFLOAT3 point,const game::town::RoadSegment& path) {
    const float dx=path.to.x-path.from.x,dz=path.to.z-path.from.z;
    const float denominator=dx*dx+dz*dz;
    const float along=denominator>.00001f
        ?std::clamp(((point.x-path.from.x)*dx+(point.z-path.from.z)*dz)/denominator,0.0f,1.0f):0;
    return std::hypot(point.x-path.from.x-along*dx,point.z-path.from.z-along*dz);
}
void ClearAllDoorPaths(DirectX::XMFLOAT3 point,float radius) {
    for (const auto& building:game::town::Buildings()) {
        const auto path=game::town::EntrancePath(building);
        Require(PathDistance(point,path)>path.width*.5f+radius,
            std::string("detail leaves the entrance approach of ")+std::string(building.name));
    }
}
}

HOLLOW_TEST(TownDetails_RetainFiveAuthoredAnnexesInsideTheExistingSideReservations) {
    const auto buildings=game::town::Buildings();
    const auto annexes=game::town_detail::Annexes();
    RequireEqual(annexes.size(),std::size_t{5},"five deliberately selected house silhouettes");
    constexpr std::array<std::size_t,5> expected{6,12,17,20,24};
    for (std::size_t index=0;index<annexes.size();++index) {
        const auto& placement=annexes[index];
        RequireEqual(placement.buildingIndex,expected[index],"authored house remains selected");
        Require(placement.buildingIndex<buildings.size(),"house exists in original town layout");
        const auto& house=buildings[placement.buildingIndex];
        Require(house.kind==game::town::BuildingKind::House,"utility wings belong to houses");
        Require(placement.variant<3,"only available complete annex silhouettes are selected");
        const auto geometry=game::neighborhood::MakeSideAnnex(house.size,placement.variant);
        Require(geometry.HasValue(),"selected host dimensions produce a complete annex");
        const auto& bounds=geometry.Value().solidBounds;
        for (float x:{bounds.min.x,bounds.max.x}) for (float z:{bounds.min.z,bounds.max.z}) {
            Require(x<=house.size.x*.5f+2.2f,"annex body fits existing side garden reservation");
            const auto world=RotateAt({x,0,z},house.position,house.yaw);
            Require(game::town::IsSceneryReserved(world.x,world.z),"annex cannot overlap procedurally placed trees");
            Require(!game::town::IsStreet(world.x,world.z,1.7f),"annex stays clear of street and sidewalk corridors");
            ClearAllDoorPaths(world,.30f);
        }
    }
}

HOLLOW_TEST(TownDetails_KeepAsphaltRepairsOnExistingRoadsAndAwayFromRiverWater) {
    const auto repairs=game::town_detail::Repairs();
    RequireEqual(repairs.size(),std::size_t{6},"six localized service repairs");
    for (std::size_t index=0;index<repairs.size();++index) {
        const auto& repair=repairs[index];
        Require(repair.width>0 && repair.depth>0,"repair extent is positive");
        for (float x:{-repair.width*.5f,repair.width*.5f})
            for (float z:{-repair.depth*.5f,repair.depth*.5f}) {
                const auto corner=RotateAt({x,0,z},repair.position,repair.yaw);
                Require(game::town::IsStreet(corner.x,corner.z),"repair corners remain within an actual carriageway");
                Require(std::abs(corner.z-16)>3.3f,"repair does not create asphalt on open water");
                Require(!game::town::IsBuildingFootprint(corner.x,corner.z),"repair does not cross a building");
            }
        for (std::size_t other=index+1;other<repairs.size();++other)
            Require(repair.seed!=repairs[other].seed,"each authored repair has a distinct reproducible pattern");
    }
}

HOLLOW_TEST(TownDetails_PositionSignsAtReadableHeightsWithoutBlockingDoorways) {
    const auto signs=game::town_detail::Signs();
    RequireEqual(signs.size(),std::size_t{8},"limited purposeful street signage");
    unsigned stops=0,speedLimits=0;
    for (const auto& sign:signs) {
        Require(sign.texture!=nullptr && std::string_view(sign.texture).size()>0,"sign references a real named texture");
        for (float value:{sign.position.x,sign.position.y,sign.position.z,sign.yaw,
                sign.width,sign.height,sign.centreHeight})
            Require(std::isfinite(value),"sign transforms are finite");
        Require(sign.width>0 && sign.height>0,"sign has positive physical dimensions");
        Require(sign.centreHeight-sign.height*.5f>=1.8f,"panels clear pedestrian head height");
        Require(!game::town::IsBuildingFootprint(sign.position.x,sign.position.z,.15f),"street pole is outside building walls");
        Require(!game::town::IsStreet(sign.position.x,sign.position.z),"street pole is outside moving traffic lanes");
        ClearAllDoorPaths(sign.position,.12f);
        if (std::string_view(sign.texture)=="stop") {
            Require(sign.octagon,"stop signs have the recognizable octagonal silhouette");
            ++stops;
        }
        if (std::string_view(sign.texture)=="speed_limit_25") ++speedLimits;
    }
    RequireEqual(stops,2u,"two controlled neighborhood exits");
    RequireEqual(speedLimits,2u,"both directions of Main Street have the speed limit");
    const auto& riverwalk=signs.back();
    const auto board=game::town_detail::kTownMapPosition;
    Require(riverwalk.position.x+riverwalk.width*.5f<board.x-1.45f,
        "Riverwalk panel does not overlap the existing Blender map board roof");
}

HOLLOW_TEST(TownDetails_SideFencesAvoidEveryEntranceStreetAndCrossStreetSidewalk) {
    const auto fences=game::town_detail::Fences();
    RequireEqual(fences.size(),std::size_t{5},"five curated garden boundaries");
    for (const auto& fence:fences) {
        Require(fence.length>0 && fence.length<12,"domestic fence uses the house garden scale");
        for (int sample=0;sample<=40;++sample) {
            const float along=-fence.length*.5f+fence.length*static_cast<float>(sample)/40;
            const auto point=RotateAt({along,0,0},fence.position,fence.yaw);
            Require(!game::town::IsStreet(point.x,point.z,1.7f),"fence leaves carriageways and complete sidewalks open");
            Require(!game::town::IsBuildingFootprint(point.x,point.z,.15f),"fence does not run through a building");
            Require(game::town::IsSceneryReserved(point.x,point.z),"reserved garden corridor prevents tree/fence intersections");
            ClearAllDoorPaths(point,.20f);
        }
    }
}

HOLLOW_TEST(TownMapInteraction_RequiresFiniteNearbyBodyPoseOnThePublicFrontSide) {
    const auto board=game::town_detail::kTownMapPosition;
    Require(game::town_detail::CanReadTownMap({board.x,.9f,board.z-1.5f}),"normal player can read the map");
    Require(game::town_detail::CanReadTownMap({board.x,.9f,board.z-2.79f}),"near end of interaction range works");
    Require(!game::town_detail::CanReadTownMap({board.x,.9f,board.z-2.81f}),"outside interaction range is rejected");
    Require(!game::town_detail::CanReadTownMap({board.x,.9f,board.z+.5f}),"back side of the board is not interactive");
    Require(!game::town_detail::CanReadTownMap({board.x,.9f,board.z-.1f}),"plane clearance prevents interacting from inside the board");
    Require(!game::town_detail::CanReadTownMap({board.x,4,board.z-1.0f}),"3D range prevents interacting from the roof");
    for (std::size_t axis=0;axis<3;++axis) {
        std::array<float,3> pose{board.x,.9f,board.z-1};
        pose[axis]=std::numeric_limits<float>::quiet_NaN();
        Require(!game::town_detail::CanReadTownMap(pose),"NaN pose cannot activate a point of interest");
        pose[axis]=std::numeric_limits<float>::infinity();
        Require(!game::town_detail::CanReadTownMap(pose),"infinite pose cannot activate a point of interest");
    }
}

int main(int argc,char** argv) { return RunAll("HollowTownDetailPlanTests",argc,argv); }
