#include "Game/ValleyLandscape.h"
#include "TestSupport.h"

#include <array>
#include <algorithm>
#include <cmath>

using namespace hollow;
using namespace hollow::test;

HOLLOW_TEST(ValleyLandscapeHasRealReliefAndPreservesThePlayableRoute) {
    RequireNear(game::landscape::TerrainHeight(0, 0), 0, .001, "outpost route level with physics");
    RequireNear(game::landscape::TerrainHeight(0, 64), 0, .001, "tower route level with physics");
    Require(game::landscape::TerrainHeight(0, 16) < -.8f, "creek is a cut into the terrain");
    Require(game::landscape::TerrainHeight(100, 30) > 5, "surrounding hills have meaningful elevation");
    Require(std::abs(game::landscape::TrailCenter(30)) < .6f, "trail leaves physical walkthrough unobstructed");
}

HOLLOW_TEST(ValleyLandscapeMeshesAreReadyForGpuAndHaveUpwardSurfaces) {
    for (auto factory : {game::landscape::MakeTerrain, game::landscape::MakeTrail,
            game::landscape::MakeCreek,game::landscape::MakeRiverBanks}) {
        const auto mesh = factory();
        RequireOk(ValidateMeshData(mesh));
        for (const auto& vertex : mesh.vertices) Require(HasUsableNormal(vertex), "usable lighting normals");
        for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
            const auto& a = mesh.vertices[mesh.indices[i]].position;
            const auto& b = mesh.vertices[mesh.indices[i + 1]].position;
            const auto& c = mesh.vertices[mesh.indices[i + 2]].position;
            const float up = (b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]);
            Require(up > 0, "winding faces the sky with back-face culling");
        }
    }
}

HOLLOW_TEST(RiverMeandersWithinTheExistingBedAndKeepsEveryBridgeAligned) {
    for (float x:{-34.0f,0.0f,34.0f}) {
        RequireNear(game::landscape::RiverCenter(x),16,1e-5,"three bridge centres remain unchanged");
        RequireNear(game::landscape::TerrainHeight(x,11.8f),0,1e-5,"south bridge approach stays at physical floor");
        RequireNear(game::landscape::TerrainHeight(x,20.2f),0,1e-5,"north bridge approach stays at physical floor");
    }
    for (int x=-60;x<=60;++x) {
        const float xx=static_cast<float>(x);
        const float center=game::landscape::RiverCenter(xx);
        const float half=game::landscape::RiverHalfWidth(xx);
        Require(std::abs(center-16)<=.181f,"inner meander remains subtle and compatible with floor boxes");
        Require(center-half>12.8f && center+half<19.2f,"water remains above physical bed footprint");
        Require(game::landscape::TerrainHeight(xx,center)<-.89f,"channel has real depth");
        RequireNear(game::landscape::TerrainHeight(xx,center+half),game::landscape::kRiverWaterLevel,.02f,
            "water edge meets the bank without an exposed submerged trench");
    }
    Require(std::abs(game::landscape::RiverCenter(300)-16)>4,"visual river bends outside the map");
    Require(game::landscape::RiverHalfWidth(300)>4,"distant channel widens naturally");
}

HOLLOW_TEST(RiverBanksMeetTheWaterlineWithoutChangingTheChannel) {
    const auto banks = game::landscape::MakeRiverBanks();
    constexpr std::size_t columns = 561;
    constexpr std::size_t across = 3;
    RequireEqual(banks.vertices.size(), columns * across * 2, "banks keep the two three-row strips");
    for (std::size_t side = 0; side < 2; ++side) {
        for (std::size_t column = 0; column < columns; ++column) {
            const auto& lip = banks.vertices[side * columns * across + column * across];
            const float x = -560.0f + static_cast<float>(column) * 2.0f;
            RequireNear(lip.position[0], x, 1e-5f, "bank lip follows the water sample");
            RequireNear(lip.position[2], game::landscape::RiverCenter(x)
                + (side == 0 ? -1.0f : 1.0f) * game::landscape::RiverHalfWidth(x),
                 1e-5f, "bank lip shares the water edge");
            RequireNear(lip.position[1], game::landscape::kRiverWaterLevel + .018f,
                 1e-5f, "bank lip remains at the waterline");

            const auto& middle = banks.vertices[side * columns * across + column * across + 1];
            const auto& outer = banks.vertices[side * columns * across + column * across + 2];
            const float center = game::landscape::RiverCenter(x);
            const float width = game::landscape::RiverHalfWidth(x);
            const auto lateral = [side, center, width](const auto& vertex) {
                const float signedDistance = side == 0 ? center - vertex.position[2]
                    : vertex.position[2] - center;
                return signedDistance - width;
            };
            Require(lateral(middle) >= -1e-6f,
                "middle bank row never folds back inside the wet channel");
            Require(lateral(outer) + 1e-6f >= lateral(middle),
                "bank rows progress monotonically outward");
        }
    }
    for (float x : {-34.0f, 0.0f, 34.0f}) {
        RequireNear(game::landscape::RiverCenter(x), 16, 1e-5f,
            "bank continuity does not move bridge centres");
    }
}

HOLLOW_TEST(CreekEdgesShareCoordinatesAndWetLipWithRiverBanks) {
    const auto creek = game::landscape::MakeCreek();
    const auto banks = game::landscape::MakeRiverBanks();
    constexpr std::size_t columns = 561;
    constexpr std::size_t creekAcross = 7;
    constexpr std::size_t bankAcross = 3;
    constexpr float coordinateTolerance = 1e-5f;
    constexpr float waterlineTolerance = 1e-5f;
    RequireEqual(creek.vertices.size(), columns * creekAcross,
        "creek uses seven vertices per column");
    RequireEqual(banks.vertices.size(), columns * bankAcross * 2,
        "banks use two three-row strips");
    for (std::size_t column = 0; column < columns; ++column) {
        for (std::size_t side = 0; side < 2; ++side) {
            const auto& edge = creek.vertices[column * creekAcross
                + (side == 0 ? 0 : creekAcross - 1)];
            const auto& lip = banks.vertices[side * columns * bankAcross
                + column * bankAcross];
            RequireNear(edge.position[0], lip.position[0], coordinateTolerance,
                "creek edge and wet lip share x");
            RequireNear(edge.position[2], lip.position[2], coordinateTolerance,
                "creek edge and wet lip share z");
            RequireNear(edge.position[1], lip.position[1], waterlineTolerance,
                "creek edge and wet lip share the exact waterline");
        }
    }
}

HOLLOW_TEST(CreekSurfaceUsesCrossFlowVariationInsteadOfLongitudinalStripes) {
    const auto creek = game::landscape::MakeCreek();
    constexpr std::size_t across = 7;
    constexpr std::size_t columns = 561;
    float minHeight = 100.0f, maxHeight = -100.0f;
    float minGreen = 100.0f, maxGreen = -100.0f;
    for (std::size_t column = 0; column < columns; ++column) {
        for (std::size_t row = 0; row < across; ++row) {
            const auto& vertex = creek.vertices[column * across + row];
            minHeight = std::min(minHeight, vertex.position[1]);
            maxHeight = std::max(maxHeight, vertex.position[1]);
            minGreen = std::min(minGreen, vertex.color[1]);
            maxGreen = std::max(maxGreen, vertex.color[1]);
        }
    }
    Require(maxHeight - minHeight > .025f, "water has measurable low-amplitude surface relief");
    Require(maxGreen - minGreen > .07f, "water shading varies beyond a single x-aligned tint");
    for (std::size_t column : {std::size_t{60}, std::size_t{240}, std::size_t{420}}) {
        const auto& leftInner = creek.vertices[column * across + 1];
        const auto& rightInner = creek.vertices[column * across + across - 2];
        Require(std::abs(leftInner.position[1] - rightInner.position[1]) > .001f,
            "the same longitudinal sample carries cross-flow wave variation inside the edges");
    }
}

HOLLOW_TEST(CreekSurfaceUsesMultiScaleFlowAndNonDegenerateCrossSections) {
    const auto creek = game::landscape::MakeCreek();
    constexpr std::size_t across = 7;
    float firstBand = 0.0f, secondBand = 0.0f;
    for (std::size_t column = 1; column < 560; ++column) {
        const auto& a = creek.vertices[(column - 1) * across + 3];
        const auto& b = creek.vertices[column * across + 3];
        firstBand += std::abs(b.position[1] - a.position[1]);
        if (column > 1) {
            const auto& p = creek.vertices[(column - 2) * across + 3];
            secondBand += std::abs((b.position[1] - a.position[1])
                - (a.position[1] - p.position[1]));
        }
    }
    Require(firstBand > .5f, "water carries visible longitudinal evolution");
    Require(secondBand > .35f, "water flow is not a single periodic band");
    for (std::size_t column : {std::size_t{80}, std::size_t{280}, std::size_t{480}}) {
        const auto& leftInner = creek.vertices[column * across + 1];
        const auto& rightInner = creek.vertices[column * across + across - 2];
        Require(std::abs(leftInner.position[1] - rightInner.position[1]) > .003f,
            "multi-scale flow remains visible across the creek interior");
    }
}

HOLLOW_TEST(TerrainPatchesCoverTheWholeValleyWithScalableSamplingAndClosedEdges) {
    const auto patches=game::landscape::TerrainPatches();
    RequireEqual(patches.size(),std::size_t{25},"scenery is partitioned for visibility culling");
    float minX=1e6f,maxX=-1e6f,minZ=1e6f,maxZ=-1e6f;
    std::size_t triangles=0;
    for (const auto& patch:patches) {
        minX=std::min(minX,patch.minX);maxX=std::max(maxX,patch.maxX);
        minZ=std::min(minZ,patch.minZ);maxZ=std::max(maxZ,patch.maxZ);
        const auto mesh=game::landscape::MakeTerrainPatch(patch);
        RequireOk(ValidateMeshData(mesh));triangles+=mesh.TriangleCount();
        for (const auto& v:mesh.vertices) Require(HasUsableNormal(v),"terrain grid and skirts have usable normals");
        Require(patch.step==2 || patch.step==4 || patch.step==8,"near and distant sampling are explicit");
        const auto bounds=ComputeBounds(mesh.vertices);
        RequireNear(bounds.min.x,patch.minX,1e-5,"patch lower x bound");
        RequireNear(bounds.max.z,patch.maxZ,1e-5,"patch upper z bound");
    }
    Require(maxX-minX>=1100 && maxZ-minZ>=1100,"scenery extends well beyond playable limits");
    Require(triangles<125000,"full visual valley stays within a bounded shared geometry budget");
    Require(game::landscape::TerrainHeight(-350,200)>60,"west remote ridge rises above near woodland");
    Require(game::landscape::TerrainHeight(320,240)>60,"east remote ridge frames the town");
}

HOLLOW_TEST(TerrainMaterialCoverageIsDeterministicAndUsesSeveralForestPatches) {
    const auto patches = game::landscape::TerrainPatches();
    std::size_t forest = 0, grass = 0, stone = 0;
    for (const auto& patch : patches) {
        const auto a = game::landscape::TerrainMaterial(patch);
        const auto b = game::landscape::TerrainMaterial(patch);
        Require(a == b, "terrain material classification is deterministic");
        if (a == game::landscape::TerrainMaterialKind::ForestLitter) ++forest;
        else if (a == game::landscape::TerrainMaterialKind::Stone) ++stone;
        else ++grass;
    }
    Require(forest >= 3, "forest material covers several actual terrain patches");
    Require(grass > 0 && stone > 0, "coverage retains grass and slope stone variation");
}

int main(int argc, char** argv) { return RunAll("HollowValleyLandscapeTests", argc, argv); }
