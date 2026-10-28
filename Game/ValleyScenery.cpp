#include "Game/AshValleyGame.h"
#include "Game/CubeGeometry.h"
#include "Game/NatureGeometry.h"
#include "Game/RuralGeometry.h"
#include "Game/ValleyLandscape.h"
#include "Game/TownPlan.h"
#include "Game/TownGeometry.h"
#include "Engine/Core/Logger.h"

#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <utility>

namespace hollow::game {
namespace {
void CheckScenery(const Result<void>& result) {
    if (!result) throw std::runtime_error(result.GetError().Describe());
}


}

EntityId AshValleyGame::Place(std::string name, MeshHandle mesh, MaterialHandle material,
                            DirectX::XMFLOAT3 position, DirectX::XMFLOAT3 scale, float yaw) {
    EntityDesc description;
    description.name = std::move(name);
    description.mesh = std::move(mesh);
    description.material = std::move(material);
    description.transform.position = position;
    description.transform.scale = scale;
    description.transform.rotation = RotationAroundY(yaw);
    return scene_.Create(description).Value();
}

void AshValleyGame::BuildValley() {
    auto& renderer = application_.Renderer();
    auto& assets = application_.Assets();
    cube_ = renderer.CreateMesh(renderer.CreateVertexBuffer(CubeVertices), renderer.CreateIndexBuffer(CubeIndices));
    const auto textured = [&](const char* name, DirectX::XMFLOAT4 color = {1, 1, 1, 1},
                              SpecularParams specular = {}, SurfaceSettings surface = {}) {
        const auto texture = assets.LoadTexture(std::string("Textures/AshValley/") + name);
        std::string normalName(name);
        normalName.replace(normalName.size()-4,4,"_normal.png");
        const auto normal = assets.LoadTexture(std::string("Textures/AshValley/")+normalName,
            TextureOptions{ColorSpace::Linear,true});
        if (!texture) throw std::runtime_error(texture.GetError().Describe());
        if (!normal) throw std::runtime_error(normal.GetError().Describe());
        return renderer.CreateMaterial(color, texture.Value(), TextureSampling{}, specular,normal.Value(),.5f,surface);
    };
    const auto grass = textured("ground.png");
    MaterialHandle professionalTerrain = grass;
    if (content_.enableProfessionalTerrain) {
        PbrSettings pbr{true, 0.0f, 0.90f, 1.0f};
        const auto albedo = assets.LoadTexture("Textures/AshValley/PolyHaven/leaves_forest_ground.png");
        const auto normal = assets.LoadTexture("Textures/AshValley/PolyHaven/leaves_forest_ground_normal.png",
            TextureOptions{ColorSpace::Linear, true});
        if (albedo && normal) {
            professionalTerrain = renderer.CreateMaterial({1,1,1,1}, albedo.Value(), {}, {}, normal.Value(), 1.0f, {}, pbr);
            logger_.Info("Professional terrain: ACTIVE (bounded forest-ground QA patch; PBR)");
        } else logger_.Warning("Professional terrain: FALLBACK (Poly Haven albedo/normal unavailable)");
    } else logger_.Info("Professional terrain: FALLBACK (opt-in disabled)");
    const auto trail = textured("trail.png");
    const auto wood = textured("timber.png");
    const auto bark = textured("bark.png");
    const auto roofing = textured("metal.png", {.91f, .94f, .93f, 1}, {.12f, 18});
    const auto rockMaterial = textured("stone.png", {.92f, .96f, .92f, 1});
    SurfaceSettings flowingWater;
    // The creek mesh carries the broad cross-flow breakup; this slower, diagonal motion keeps
    // the normal-map detail from locking back into parallel longitudinal streaks.
    flowingWater.uvVelocity={.0055f,.0045f};
    flowingWater.waterReflection=.78f;
    flowingWater.responseMode=1;
    flowingWater.responseStrength=.78f;
    flowingWater.waterBreakupAmount = content_.enableProfessionalWater ? .04f : 0.0f;
    const auto water = textured("water.png", {.64f, .80f, .78f, 1}, {.30f, 84},flowingWater);
    const auto metal = renderer.CreateMaterial({.34f, .39f, .38f, 1}, {}, {}, {.22f, 32});
    const auto amber = renderer.CreateMaterial({1.0f, .76f, .28f, 1}, {}, {}, {.35f, 24});
    const auto glass = renderer.CreateMaterial({.35f, .48f, .51f, 1}, {}, {}, {.7f, 90});

    const auto remoteGround=renderer.CreateMaterial({.49f,.54f,.42f,1});
    // Opt-in coverage uses the existing terrain tiles themselves. One tile gets one material:
    // there are no decals/overlays, so height, seams and depth precision remain unchanged.
    for (const auto& patch:landscape::TerrainPatches()) {
        MaterialHandle material = patch.step>=8 ? remoteGround : grass;
        if (content_.enableProfessionalTerrain && landscape::TerrainMaterial(patch)
                == landscape::TerrainMaterialKind::ForestLitter && professionalTerrain != grass)
            material = professionalTerrain;
        Place("layered Appalachian terrain patch",renderer.CreateMesh(landscape::MakeTerrainPatch(patch)),material);
    }
    if (content_.enableProfessionalTerrain)
        logger_.Info("Professional terrain: ACTIVE (deterministic multi-patch forest coverage; no overlays)");
    Place("irregular gravel and shale riverbanks",renderer.CreateMesh(landscape::MakeRiverBanks()),rockMaterial);
    Place("Route 19 service trail", renderer.CreateMesh(landscape::MakeTrail()), trail);
    Place("Hollow Creek water", renderer.CreateMesh(landscape::MakeCreek()), water);

    // The route remains supported by ordinary AABBs. The terrain outside the boundary is scenery.
    const auto collider = [&](const char* name, DirectX::XMFLOAT3 center, DirectX::XMFLOAT3 half) {
        EntityDesc description;
        description.name = name;
        description.transform.position = center;
        const auto id = scene_.Create(description).Value();
        CheckScenery(physics_.AddStaticCollider(id, {{0, 0, 0}, half}));
    };
    collider("near valley floor", {0, -.5f, -12.6f}, {60, .5f, 25.4f});
    collider("far valley floor", {0, -.5f, 68.6f}, {60, .5f, 49.4f});
    collider("creek bed", {0, -1.4f, 16}, {60, .5f, 3.2f});
    collider("bridge support", {0, -.25f, 16}, {2, .25f, 3.25f});
    for (float x : {town::kPlayableArea.minX,town::kPlayableArea.maxX}) collider("valley side boundary", {x, 2, 40}, {.1f, 5, 78});
    for (float z : {town::kPlayableArea.minZ,town::kPlayableArea.maxZ}) collider("valley end boundary", {0, 2, z}, {60, 5, .1f});

    const auto cabin = renderer.CreateMesh(rural::MakeCabinShell());
    const auto roof = renderer.CreateMesh(rural::MakeGabledRoof());
    const auto metricRoof=[&](DirectX::XMFLOAT3 scale) {
        auto data=rural::MakeGabledRoof();
        CheckScenery(town::ApplyMetreUvs(data,scale,2.4f));
        return renderer.CreateMesh(data);
    };
    const auto fence = renderer.CreateMesh(rural::MakeFenceSegment());
    const auto porch = renderer.CreateMesh(rural::MakePorchFrame());
    const auto bridge = renderer.CreateMesh(rural::MakeBridgeDeck());
    // Forest-service outpost: weatherboard walls, true openings, galvanized gable and a porch.
    Place("ranger outpost timber shell", cabin, wood, {6.0f, .02f, 1.8f}, {6.8f, 3.15f, 5.5f});
    Place("ranger outpost metal gable", metricRoof({7.4f,3.1f,6.1f}), roofing, {6.0f, 3.17f, 1.8f}, {7.4f, 3.1f, 6.1f});
    Place("ranger porch timber frame", porch, wood, {6.0f, 0, -1.8f}, {6.8f, 2.8f, 1.7f});
    Place("ranger porch canopy", roof, roofing, {6.0f, 2.82f, -1.7f}, {7.2f, 1.0f, 2.1f});
    collider("outpost back wall", {6, 1.5f, 4.5f}, {3.4f, 1.5f, .09f});
    collider("outpost right wall", {9.3f, 1.5f, 1.8f}, {.09f, 1.5f, 2.75f});
    collider("outpost left wall", {2.7f, 1.5f, 1.8f}, {.09f, 1.5f, 2.75f});
    collider("outpost front left of door", {3.28f, 1.5f, -.95f}, {.68f, 1.5f, .09f});
    collider("outpost front right of door", {7.36f, 1.5f, -.95f}, {2.04f, 1.5f, .09f});
    collider("outpost door lintel", {4.64f, 2.68f, -.95f}, {.68f, .47f, .09f});
    Box("outpost radio counter", {6, .52f, 3.8f}, {3.2f, 1.04f, .65f}, wood);
    Box("ranger radio", {5.7f, 1.16f, 3.65f}, {.45f, .28f, .23f}, metal, false);
    Box("radio antenna", {5.85f, 1.56f, 3.65f}, {.025f, .6f, .025f}, metal, false);
    Box("ranger front window glazing", {7.7f, 1.8f, -.94f}, {1.5f, .85f, .025f}, glass, false);

    const auto imported = assets.LoadModel("Models/AshValley/ranger_noticeboard.obj");
    if (!imported) throw std::runtime_error(imported.GetError().Describe());
    noticeboard_ = imported.Value();
    Transform signPlacement;
    signPlacement.position = {8.1f, 0, -3.45f};
    static_cast<void>(scene_.CreateModel(*noticeboard_, signPlacement).Value());
    collider("ranger noticeboard", {8.1f, 1.65f, -3.45f}, {1.3f, 1.0f, .18f});

    // Covered timber bridge with individual planks and rails; the water is below the deck.
    // The authored model is deliberately visual-only: all route, rail and creek-bed colliders
    // below remain the gameplay contract.  Keep the procedural deck/roof as a visible fallback,
    // but never create both representations when the OBJ loads successfully.
    const auto authoredBridge = assets.LoadModel("Models/AshValley/realistic_bridge/covered_bridge.obj");
     if (authoredBridge) {
        Transform bridgePlacement;
        bridgePlacement.position = {0, .015f, 16};
        static_cast<void>(scene_.CreateModel(*authoredBridge.Value(), bridgePlacement).Value());
     } else {
        // LoadModel reports the detailed failure through AssetManager's normal logger; retaining
        // this branch makes a missing/corrupt authored asset visible in logs without breaking the
        // playable valley or silently replacing the asset with an engine stand-in.
        Place("covered bridge planked deck [procedural fallback]", bridge, wood, {0, .015f, 16}, {4, 1, 6.5f});
         Place("covered bridge pitched roof [procedural fallback]", metricRoof({4.85f,2.15f,7.2f}), roofing,
             {0, 2.88f, 16}, {4.85f, 2.15f, 7.2f});
         // The fallback owns the complete visual bridge.  Authored OBJ loads must not
         // receive these duplicate visual supports/rails (their collision contract is
         // deliberately kept below, independent of the representation).
         for (float x : {-2.0f, 2.0f}) {
             for (float z : {13.3f, 16.0f, 18.7f}) Box("bridge timber post", {x, 1.42f, z}, {.16f, 2.84f, .16f}, wood);
             Place("bridge timber railing", fence, wood, {x, 0, 16}, {6.5f, 1.15f, 1}, 1.57079633f);
         }
     }
     // Gameplay rail colliders are representation-independent and remain present for
     // both authored and procedural bridges.
     for (float x : {-2.0f, 2.0f}) {
         collider("bridge rail collision", {x, .55f, 16}, {.12f, .55f, 3.25f});
     }

    Place("Miller weatherboard homestead", cabin, wood, {-6.9f, .03f, 33.8f}, {7.5f, 3.3f, 5.7f});
    Place("Miller homestead gabled roof", metricRoof({8.3f,3.8f,6.5f}), roofing, {-6.9f, 3.33f, 33.8f}, {8.3f, 3.8f, 6.5f});
    Place("Miller porch", porch, wood, {-6.9f, 0, 30.15f}, {7.6f, 2.8f, 1.7f});
    collider("homestead back wall", {-6.9f, 1.65f, 36.6f}, {3.75f, 1.65f, .10f});
    collider("homestead left wall", {-10.55f, 1.65f, 33.8f}, {.10f, 1.65f, 2.85f});
    collider("homestead right wall", {-3.25f, 1.65f, 33.8f}, {.10f, 1.65f, 2.85f});
    collider("homestead front left of door", {-9.90f, 1.65f, 30.95f}, {.75f, 1.65f, .10f});
    collider("homestead front right of door", {-5.40f, 1.65f, 30.95f}, {2.25f, 1.65f, .10f});
    collider("homestead door lintel", {-8.4f, 2.82f, 30.95f}, {.75f, .48f, .10f});
    Box("mailbox post", {-3.0f, .55f, 28}, {.12f, 1.1f, .12f}, wood);
    Box("roadside mailbox", {-3.0f, 1.15f, 28}, {.42f, .28f, .56f}, metal);
    for (int i = 0; i < 4; ++i) {
        Place("homestead fence", fence, wood, {-12.0f + static_cast<float>(i) * 2.3f, 0, 27.5f}, {2.3f, 1.05f, 1});
    }

    for (float x : {5.0f, 6.4f}) Box("Blackridge steel rail", {x, .08f, 48}, {.07f, .16f, 16}, metal,false);
    for (int i = 0; i < 19; ++i) {
        Box("weathered railway sleeper", {5.7f, .035f, 40.3f + static_cast<float>(i) * .85f}, {2.5f, .07f, .22f}, wood,false);
    }
    Box("distribution cabinet", {3.15f, .95f, 48}, {.85f, 1.9f, .55f}, metal);
    Box("cabinet amber indicator", {3.15f, 1.4f, 47.70f}, {.10f, .10f, .025f}, amber, false);
    // Utility poles and crossarms locate the contemporary rural setting.
    for (float z : {3.0f, 35.0f, 62.0f}) {
        Box("Route 19 utility pole", {10.5f, 4.7f, z}, {.20f, 9.4f, .20f}, bark);
        Box("utility crossarm", {10.5f, 8.5f, z}, {2.1f, .15f, .16f}, wood);
        for (float x : {9.65f, 11.35f}) Box("ceramic insulator", {x, 8.68f, z}, {.12f, .24f, .12f}, glass, false);
    }

    for (float x : {4.0f, 7.0f}) {
        for (float z : {63.0f, 66.0f}) Box("firewatch tower timber leg", {x, 3.1f, z}, {.25f, 6.2f, .25f}, wood);
        for (float y : {1.4f, 3.4f, 5.4f}) Box("tower horizontal bracing", {x, y, 64.5f}, {.16f, .16f, 3.25f}, wood);
    }
    Place("firewatch cabin timber shell", cabin, wood, {5.5f, 6.1f, 64.5f}, {4.2f, 2.4f, 4.2f});
    Place("firewatch cabin gabled roof", metricRoof({4.9f,2.3f,4.9f}), roofing, {5.5f, 8.5f, 64.5f}, {4.9f, 2.3f, 4.9f});
    Box("firewatch transmitter mast", {5.5f, 10.8f, 64.5f}, {.09f, 4.6f, .09f}, metal);
    Box("transmitter aerial", {5.5f, 12.0f, 64.5f}, {1.9f, .065f, .065f}, metal, false);

    BuildNature();

    for (std::size_t i = 0; i < markers_.size(); ++i) {
        const auto p = ashvalley::ValleyWorld::InteractionPosition(i);
        Box("trail objective supply box", {p[0], .24f, p[2]}, {.55f, .48f, .50f}, wood);
        Box("waypoint lantern support", {p[0], .77f, p[2]}, {.075f, .65f, .075f}, metal, false);
        markers_[i] = Box("objective amber lantern", {p[0], 1.15f, p[2]}, {.18f, .25f, .18f}, amber, false);
    }
    BuildTown();
    BuildTownDetails();
}

} // namespace hollow::game
