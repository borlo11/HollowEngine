#include "Game/AshValleyGame.h"
#include "Game/ForestPilot.h"
#include "Game/NatureGeometry.h"
#include "Game/NatureDetailPlan.h"
#include "Game/VegetationPlan.h"
#include "Game/ValleyLandscape.h"
#include "Game/TownPlan.h"
#include "Engine/Core/Logger.h"

#include <cmath>
#include <optional>
#include <stdexcept>
#include <vector>

namespace hollow::game {
namespace {
float Density(std::size_t ordinal) {
    const auto value=static_cast<std::uint32_t>(ordinal)*747796405u+2891336453u;
    return static_cast<float>((value^(value>>16))&65535u)/65536.0f;
}
}
void AshValleyGame::BuildNature() {
    professionalNature_ = {};
    auto& renderer=application_.Renderer();
    auto& assets=application_.Assets();
    const auto texture=[&](const std::string& name,ColorSpace color=ColorSpace::Srgb) {
        auto loaded=assets.LoadTexture("Textures/AshValley/"+name,TextureOptions{color,true});
        if (!loaded) throw std::runtime_error(loaded.GetError().Describe());
        return loaded.Value();
    };
    const auto bark=renderer.CreateMaterial({1,1,1,1},texture("bark.png"),{},{},texture("bark_normal.png",ColorSpace::Linear),.38f);
    const auto birch=renderer.CreateMaterial({1,1,1,1},texture("Foliage/birch_bark.png"));
    const auto rock=renderer.CreateMaterial({.92f,.94f,.88f,1},texture("stone.png"),{},{.03f,12},texture("stone_normal.png",ColorSpace::Linear),.48f);
    const auto plain=renderer.CreateMaterial();
    constexpr std::array<const char*,5> names{"oak","maple","beech","birch","hemlock"};
    using MeshLevels=std::array<MeshHandle,3>;
    std::array<std::array<MeshLevels,3>,5> trunks{},foliage{};
    std::array<std::array<MaterialHandle,3>,5> foliageMaterials{};
    for (std::size_t species=0;species<5;++species) {
        SurfaceSettings cutout;
        cutout.alphaCutoff=.36f;
        cutout.twoSided=true;
        cutout.responseMode=2;
        cutout.responseStrength=.35f;
        foliageMaterials[species][0]=renderer.CreateMaterial({1,1,1,1},texture(std::string("Foliage/")+names[species]+".png"),{},{},{},1,cutout);
        const DirectX::XMFLOAT4 tint=species==4?DirectX::XMFLOAT4{.37f,.47f,.41f,1}:
            species==1?DirectX::XMFLOAT4{.55f,.58f,.39f,1}:DirectX::XMFLOAT4{.49f,.56f,.40f,1};
        foliageMaterials[species][1]=foliageMaterials[species][2]=renderer.CreateMaterial(tint);
        for (unsigned variant=0;variant<3;++variant) for (unsigned level=0;level<3;++level) {
            trunks[species][variant][level]=renderer.CreateMesh(nature::MakeTreeTrunk(
                static_cast<nature::TreeSpecies>(species),static_cast<nature::VegetationLod>(level),1000+variant*197));
            foliage[species][variant][level]=renderer.CreateMesh(nature::MakeTreeFoliage(
                static_cast<nature::TreeSpecies>(species),static_cast<nature::VegetationLod>(level),2000+variant*257));
        }
    }
    const auto plan=vegetation::BuildPlan();
    ProfessionalNatureLibrary professional{};
    if (content_.disableProfessionalNature) {
        professionalNature_.mode = ProfessionalNatureMode::Disabled;
        professionalNature_.reason = "offline QA override (ContentOptions::disableProfessionalNature)";
    } else if (content_.enableProfessionalNature) {
        professional = LoadProfessionalNature();
        if (professional.loaded) professionalNature_.mode = ProfessionalNatureMode::Authored;
        else {
            professionalNature_.mode = ProfessionalNatureMode::Fallback;
            if (professionalNature_.reason.empty()) professionalNature_.reason = "Poly Haven nature library did not load";
            logger_.Warning("Professional nature: fallback - " + professionalNature_.reason);
        }
    } else {
        professionalNature_.mode = ProfessionalNatureMode::Disabled;
        professionalNature_.reason = "not enabled (ContentOptions::enableProfessionalNature is false)";
    }
    const bool professionalAuthored = professional.loaded && content_.enableProfessionalNature && !content_.disableProfessionalNature;
    if (professionalAuthored) {
        professionalNature_.mode = ProfessionalNatureMode::Authored;
        professionalNature_.reason.clear();
    }
    // Forest pilot (realism pass V3): Blender trees take over the meshes of a few planned trees in
    // one grove. Position, height, width, yaw and the collider below come from the same plan entry.
    std::vector<std::optional<forest_pilot::PilotTree>> pilotOf(plan.trees.size());
    AuthoredTreeLibrary authored{};
    externalMaplePilot_ = {};
    externalMaplePilot_.source = "Models/AshValley/external_maple_pilot/maple_[ab]_lod[0-2].obj";
    if (content_.disableForestPilot) {
        forestPilot_.reason="offline QA override (ContentOptions::disableForestPilot)";
        if (content_.enableExternalMaplePilot) {
            externalMaplePilot_.mode = ExternalMaplePilotMode::Fallback;
            externalMaplePilot_.reason = "the forest pilot grove is disabled, so no maple can use the external model";
            logger_.Warning("External Maple pilot: " + externalMaplePilot_.reason);
        }
    } else {
        const auto selected=forest_pilot::SelectPilotTrees(plan);
        forestPilot_.candidateTrees=selected.size();
        for (const auto& pick:selected) pilotOf[pick.planIndex]=pick;
        authored=LoadForestPilotLibrary();
        for (const auto& species:authored) for (const auto& variant:species) if (variant.height>0) ++forestPilot_.variantsLoaded;
        if (content_.enableExternalMaplePilot) {
            if (externalMaplePilot_.variantsLoaded == 2 && externalMaplePilot_.reason.empty()) {
                externalMaplePilot_.mode = ExternalMaplePilotMode::Authored;
            } else {
                externalMaplePilot_.mode = ExternalMaplePilotMode::Fallback;
                if (externalMaplePilot_.reason.empty()) externalMaplePilot_.reason = "an External Maple variant did not load";
                logger_.Warning("External Maple pilot: " + std::to_string(externalMaplePilot_.variantsLoaded)
                    + " of 2 converted variants loaded; the other grove maples keep the ForestPilot model - "
                    + externalMaplePilot_.reason);
            }
        }
    }
    for (std::size_t index=0;index<plan.trees.size();++index) {
        const auto& tree=plan.trees[index];
        const auto species=static_cast<std::size_t>(tree.species);
        const auto trunkMaterial=species==3?birch:bark;
        const DirectX::XMFLOAT3 scale{tree.height*tree.widthScale,tree.height,tree.height*tree.widthScale};
        const AuthoredTreeLods* replacement=nullptr;
        if (pilotOf[index]) {
            const auto slot=tree.species==nature::TreeSpecies::Oak?0u:tree.species==nature::TreeSpecies::Maple?1u:2u;
            const auto& candidate=authored[slot][pilotOf[index]->variant];
            if (candidate.height>0) replacement=&candidate;
        }
        if (replacement) {
            // Authored trees are modelled in metres; scale them to the planned height and width.
            const float s=tree.height/replacement->height;
            const DirectX::XMFLOAT3 authoredScale{s*tree.widthScale,s,s*tree.widthScale};
            AddEnvironmentLod(replacement->bark,replacement->barkMaterials,tree.position,authoredScale,tree.yaw,0,0,replacement->height);
            AddEnvironmentLod(replacement->foliage,replacement->foliageMaterials,tree.position,authoredScale,tree.yaw,0,0,replacement->height);
            ++forestPilot_.replacedTrees;
            if (replacement->external) ++externalMaplePilot_.replacedTrees;
        } else {
            AddEnvironmentLod(trunks[species][tree.variant],{trunkMaterial,trunkMaterial,trunkMaterial},tree.position,scale,tree.yaw);
            AddEnvironmentLod(foliage[species][tree.variant],foliageMaterials[species],tree.position,scale,tree.yaw);
        }
        if (tree.position.x>-59 && tree.position.x<59 && tree.position.z>-37 && tree.position.z<117) {
            EntityDesc solid;
            solid.name="rooted woodland trunk collision";
            solid.transform.position={tree.position.x,tree.position.y+2,tree.position.z};
            const auto id=scene_.Create(solid).Value();
            const auto result=physics_.AddStaticCollider(id,{{0,0,0},{.23f,2,.23f}});
            if (!result) throw std::runtime_error(result.GetError().Describe());
        }
    }
    const auto grass=renderer.CreateMesh(nature::MakeGrassClump(404));
    const auto fern=renderer.CreateMesh(nature::MakeFern(508));
    auto shrubData=nature::MakeTreeFoliage(nature::TreeSpecies::Beech,nature::VegetationLod::Mid,904);
    const auto shrubBounds=ComputeBounds(shrubData.vertices);
    for (auto& v:shrubData.vertices) v.position[1]-=shrubBounds.min.y;
    const auto shrub=renderer.CreateMesh(shrubData);
    const auto shrubMaterial=renderer.CreateMaterial({.45f,.52f,.36f,1});
    std::size_t ordinal=0;
    for (const auto& plant:plan.groundCover) {
        if (professionalAuthored && plant.kind==vegetation::GroundCoverKind::Fern) {
            const auto variant=static_cast<unsigned>(ordinal%professional.ferns.size());
            const float height=professional.fernHeights[variant] > 0 ? professional.fernHeights[variant] : 1.0f;
            AddEnvironmentLod(professional.ferns[variant], {professional.fern,professional.fern,professional.fern},
                plant.position, {plant.scale.x/height,plant.scale.y/height,plant.scale.z/height}, plant.yaw, 1, Density(++ordinal), height);
            ++professionalNature_.ferns;
            continue;
        }
        const auto mesh=plant.kind==vegetation::GroundCoverKind::Fern?fern:
            plant.kind==vegetation::GroundCoverKind::Shrub?shrub:grass;
        const auto material=plant.kind==vegetation::GroundCoverKind::Shrub?shrubMaterial:plain;
        AddEnvironmentLod({mesh,mesh,mesh},{material,material,material},plant.position,plant.scale,plant.yaw,1,Density(++ordinal));
    }
    if (professionalAuthored) {
        const auto rocks=nature_detail::PlanRocks(plan);
        for (const auto& placement:rocks) {
            const auto variant=placement.variant % professional.rocks.size();
            AddEnvironmentLod(professional.rocks[variant], {professional.rock,professional.rock,professional.rock},
                {placement.position.x, landscape::TerrainHeight(placement.position.x, placement.position.z), placement.position.z},
                {placement.scale,placement.scale,placement.scale}, placement.yaw, 1, Density(++ordinal));
            ++professionalNature_.rocks;
        }
        for (const auto& tile:nature_detail::MakeForestFloor(plan)) {
            if (tile.mesh.indices.empty()) continue;
            Place("authored forest floor litter", renderer.CreateMesh(tile.mesh), professional.litter, tile.center);
            ++professionalNature_.floorTiles;
            professionalNature_.floorTriangles += tile.mesh.indices.size()/3;
        }
    }
    std::array<MeshHandle,3> forest;
    for (unsigned i=0;i<3;++i) forest[i]=renderer.CreateMesh(nature::MakeForestCluster(704+i*113));
    // Professional nature deliberately changes only a small, deterministic panorama slice. It
    // reuses the same three LOD/culling-compatible mesh slots rather than multiplying objects.
    std::array<MeshHandle,3> professionalForest{};
    std::array<MaterialHandle,3> professionalForestMaterials{};
    if (professionalAuthored) {
        for (unsigned i=0;i<3;++i) {
            professionalForest[i]=renderer.CreateMesh(nature::MakeForestCluster(9001+i*271));
            const float tint=.92f+static_cast<float>(i)*.025f;
            professionalForestMaterials[i]=renderer.CreateMaterial({.40f*tint,.49f*tint,.36f*tint,1});
        }
    }
    std::size_t professionalClusterOrdinal=0;
    for (const auto& cluster:plan.forestClusters) {
        // The grove/panorama band is intentionally bounded and deterministic. Do not touch the
        // distant perimeter: this keeps the pass scalable and makes A/B captures meaningful.
        const bool panorama=professionalAuthored &&
            cluster.position.z>118.0f &&
            std::abs(cluster.position.x)<180.0f;
        const bool replace=panorama && professionalClusterOrdinal<professionalNature_.distantClusterBudget &&
            ((professionalClusterOrdinal*17u+cluster.variant*5u)%23u)<19u;
        if (panorama) ++professionalClusterOrdinal;
        if (replace) {
            const auto v=(cluster.variant+static_cast<unsigned>(professionalClusterOrdinal))%3u;
            AddEnvironmentLod({professionalForest[v],professionalForest[v],professionalForest[v]},
                {professionalForestMaterials[v],professionalForestMaterials[v],professionalForestMaterials[v]},
                cluster.position,cluster.scale,cluster.yaw,2,Density(++ordinal));
            ++professionalNature_.distantClusters;
        } else {
            const auto mesh=forest[cluster.variant];
            AddEnvironmentLod({mesh,mesh,mesh},{plain,plain,plain},cluster.position,cluster.scale,cluster.yaw,2,Density(++ordinal));
        }
    }
    std::array<MeshHandle,3> stones;
    for (unsigned i=0;i<3;++i) stones[i]=renderer.CreateMesh(nature::MakeRock(300+i));
    // Shale deposits follow the channel, interrupted at roads and protected approaches.
    for (unsigned i=0;i<96 && !professionalAuthored;++i) {
        const float x=-67+static_cast<float>(i/2)*2.8f;
        const float side=i%2==0?-1.0f:1.0f;
        const float z=landscape::RiverCenter(x)+side*(landscape::RiverHalfWidth(x)+.48f+.28f*std::sin(x*.42f));
        if (town::IsSceneryReserved(x,z)) continue;
        const float radius=.26f+Density(i)*.57f;
        Place("layered river shale deposit",stones[i%3],rock,{x,landscape::TerrainHeight(x,z)+.05f,z},
            {radius,radius*.57f,radius*1.35f},x*.37f);
    }
    // Distant silhouettes continue behind the tiled terrain. Broad overlapping ridges have
    // no gameplay collision and do not enlarge the authored town boundary.
    const auto ridgeMaterial=renderer.CreateMaterial({.87f,.94f,1,1});
    for (unsigned i=0;i<8;++i) {
        const float angle=static_cast<float>(i)*DirectX::XM_PIDIV4;
        const float x=std::sin(angle)*690,z=48+std::cos(angle)*690;
        Place("remote Appalachian ridge",renderer.CreateMesh(nature::MakeBackdropRidge(812+i)),ridgeMaterial,
            {x,12,z},{470,130+static_cast<float>(i%3)*17,280},angle);
    }
    if (forestPilot_.replacedTrees>0) {
        logger_.Info("Forest pilot: "+std::to_string(forestPilot_.replacedTrees)+" of "+std::to_string(forestPilot_.candidateTrees)
            +" planned oak/maple/beech trees in the grove use Blender models ("+std::to_string(forestPilot_.variantsLoaded)
            +" silhouettes loaded).");
    } else if (!content_.disableForestPilot) {
        logger_.Warning("Forest pilot: no authored tree placed - "+(forestPilot_.reason.empty()
            ?std::string("no candidate in the grove"):forestPilot_.reason));
    }
    if (!forestPilot_.reason.empty() && forestPilot_.replacedTrees>0) {
        logger_.Warning("Forest pilot: some authored silhouettes are unavailable - "+forestPilot_.reason);
    }
    if (externalMaplePilot_.mode==ExternalMaplePilotMode::Authored) {
        logger_.Info("External Maple pilot: "+std::to_string(externalMaplePilot_.replacedTrees)+" grove maples use the converted model ("
            +std::to_string(externalMaplePilot_.variantsLoaded)+" variants, "+std::to_string(externalMaplePilot_.lodsLoaded)+" LOD meshes).");
    }
    logger_.Info("Environment authored: "+std::to_string(plan.trees.size())+" individual trees, "
        +std::to_string(plan.forestClusters.size())+" distant woodland masses, "+std::to_string(plan.groundCover.size())+" ground-cover instances; three tree LODs.");
    if (content_.enableProfessionalNature && !content_.disableProfessionalNature) logger_.Info("Professional distant nature: "+std::to_string(professionalNature_.distantClusters)+"/"
        +std::to_string(professionalNature_.distantClusterBudget)+" bounded panorama clusters replaced; fallback perimeter retained.");
}
} // namespace hollow::game
