#include "Game/NatureGeometry.h"

#include "TestSupport.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>

using namespace hollow;
using namespace hollow::test;

namespace {

using Vec = std::array<float, 3>;
using Factory = MeshData (*)(std::uint32_t);
constexpr std::array<Factory, 5> kFactories{game::nature::MakeTrunk, game::nature::MakeCanopy,
    game::nature::MakeRock, game::nature::MakeGrassClump, game::nature::MakeBackdropRidge};

Vec Sub(const Vec& a, const Vec& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec Cross(const Vec& a, const Vec& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
float Dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

void RequireHealthy(const MeshData& mesh) {
    Require(ValidateMeshData(mesh).HasValue(), "GPU upload accepts the mesh");
    for (const auto& vertex : mesh.vertices) {
        Require(HasUsableNormal(vertex), "every surface has a finite usable lighting normal");
        RequireNear(Dot(vertex.normal, vertex.normal), 1.0, 1e-4, "unit length normal");
        for (float channel : vertex.color) { Require(channel >= 0.0f && channel <= 1.0f, "bounded color"); }
        RequireEqual(vertex.color[3], 1.0f, "opaque rendering requires no alpha pipeline");
    }
    for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
        const auto& a = mesh.vertices[mesh.indices[i]];
        const auto& b = mesh.vertices[mesh.indices[i + 1]];
        const auto& c = mesh.vertices[mesh.indices[i + 2]];
        const Vec cross = Cross(Sub(b.position, a.position), Sub(c.position, a.position));
        const Vec normal{a.normal[0] + b.normal[0] + c.normal[0], a.normal[1] + b.normal[1] + c.normal[1],
            a.normal[2] + b.normal[2] + c.normal[2]};
        Require(Dot(cross, cross) > 1e-16f, "no zero-area triangles");
        Require(Dot(cross, normal) > 0.0f, "triangle winding agrees with outward lighting normals");
    }
}

bool Identical(const MeshData& a, const MeshData& b) {
    if (a.indices != b.indices || a.vertices.size() != b.vertices.size()) { return false; }
    for (std::size_t i = 0; i < a.vertices.size(); ++i) {
        if (a.vertices[i].position != b.vertices[i].position || a.vertices[i].normal != b.vertices[i].normal
            || a.vertices[i].uv != b.vertices[i].uv || a.vertices[i].color != b.vertices[i].color) { return false; }
    }
    return true;
}

} // namespace

HOLLOW_TEST(NatureMeshesAreFiniteNondegenerateAndWoundForBackfaceCulling) {
    for (const auto factory : kFactories) {
        for (std::uint32_t seed : {0u, 1u, 17u, 0xffffffffu}) { RequireHealthy(factory(seed)); }
    }
}

HOLLOW_TEST(NatureMeshesHaveStableSeededVariation) {
    for (const auto factory : kFactories) {
        Require(Identical(factory(741u), factory(741u)), "same seed reproduces the exact mesh");
        Require(!Identical(factory(741u), factory(742u)), "different seeds vary the environment");
    }
}

HOLLOW_TEST(EllipsoidUvSeamsPreserveLocalTextureIntervalsAndSmoothNormals) {
    for (const auto factory : {game::nature::MakeRock, game::nature::MakeCanopy, game::nature::MakeBackdropRidge}) {
        const auto mesh = factory(19u);
        std::size_t seamPairs = 0;
        for (const auto& vertex : mesh.vertices) {
            if (vertex.uv[0] != 0.0f || vertex.uv[1] <= 0.0f || vertex.uv[1] >= 1.0f) { continue; }
            const auto pair = std::find_if(mesh.vertices.begin(), mesh.vertices.end(), [&](const ColoredVertex& other) {
                return other.uv[0] == 1.0f && other.uv[1] == vertex.uv[1] && other.position == vertex.position;
            });
            Require(pair != mesh.vertices.end(), "every ring closes with a duplicate vertex at u=1");
            RequireEqual(pair->normal, vertex.normal, "seam normals remain continuous");
            RequireEqual(pair->color, vertex.color, "seam colors remain continuous");
            ++seamPairs;
        }
        Require(seamPairs >= 6, "all ellipsoid rings have a texture seam");
        std::size_t curvedTriangles = 0;
        for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
            const auto& a = mesh.vertices[mesh.indices[i]];
            const auto& b = mesh.vertices[mesh.indices[i + 1]];
            const auto& c = mesh.vertices[mesh.indices[i + 2]];
            // Leaf sprays intentionally use a complete albedo tile on each flat leaf face.
            if (a.normal == b.normal && b.normal == c.normal) { continue; }
            const float minU = std::min({a.uv[0], b.uv[0], c.uv[0]});
            const float maxU = std::max({a.uv[0], b.uv[0], c.uv[0]});
            Require(maxU - minU <= 1.0f / 12.0f + 1e-6f,
                "curved triangles, including pole fans, sample only their local texture interval");
            ++curvedTriangles;
        }
        Require(curvedTriangles >= 100, "test inspects the curved surfaces rather than just explicit leaf faces");
    }
}

HOLLOW_TEST(TrunkHasRootedBranchesAndConsistentScale) {
    const MeshData mesh = game::nature::MakeTrunk(9u);
    const auto bounds = ComputeBounds(mesh.vertices);
    RequireNear(bounds.min.y, 0.0, 0.001, "trunk root sits on terrain");
    RequireNear(bounds.max.y, 1.0, 0.001, "trunk height is normalized");
    Require(bounds.min.x < -0.12f && bounds.max.x > 0.12f, "branches reach both sides of the trunk");
    Require(bounds.min.x > -0.36f && bounds.max.x < 0.36f, "branch footprint is documented");
    Require(mesh.TriangleCount() > 500 && mesh.TriangleCount() < 1000, "branch detail remains instanceable");
}

HOLLOW_TEST(CanopyHasLeafSilhouetteAndModerateSharedMeshBudget) {
    const MeshData mesh = game::nature::MakeCanopy(29u);
    const auto bounds = ComputeBounds(mesh.vertices);
    Require(bounds.min.x < -0.8f && bounds.max.x > 0.8f, "crown spreads around the trunk");
    Require(bounds.min.z < -0.8f && bounds.max.z > 0.8f, "crown has depth in every orientation");
    Require(bounds.min.y > -0.85f && bounds.max.y < 0.95f, "crown fits the normalized scale");
    Require(mesh.TriangleCount() >= 4000 && mesh.TriangleCount() <= 5000, "lobes and opaque leaf sprays fit a shared mesh budget");
    std::size_t upperSurfaceCount = 0;
    for (const auto& vertex : mesh.vertices) {
        if (vertex.normal[1] > 0.12f && vertex.normal[1] < 0.92f) { ++upperSurfaceCount; }
    }
    Require(upperSurfaceCount > 300, "organic crown normals span sloped surfaces rather than cube faces");
}

HOLLOW_TEST(RockHasWeatheredProfileAndGrassStaysRooted) {
    const auto rock = game::nature::MakeRock(7u);
    const auto rockBounds = ComputeBounds(rock.vertices);
    RequireNear(rockBounds.min.y, -0.4, 1e-5, "boulder underside forms a flat seated base");
    Require(rockBounds.max.y > 0.45f && rockBounds.max.y < 0.75f, "boulder top is rounded and irregular");
    double rockTint = 0.0;
    for (const auto& vertex : rock.vertices) {
        rockTint += (vertex.color[0] + vertex.color[1] + vertex.color[2]) / 3.0;
    }
    rockTint /= static_cast<double>(rock.vertices.size());
    Require(rockTint > 0.78 && rockTint < 0.94, "stone texture is not darkened by a second dark rock albedo");
    const auto grass = game::nature::MakeGrassClump(7u);
    const auto grassBounds = ComputeBounds(grass.vertices);
    RequireNear(grassBounds.min.y, 0.0, 1e-6, "all blades begin above the terrain");
    Require(grassBounds.max.y > 0.8f && grassBounds.max.y <= 1.0f, "varied blade height respects unit scale");
    Require(grassBounds.min.x > -0.65f && grassBounds.max.x < 0.65f, "grass has a small footprint");
    RequireEqual(grass.TriangleCount(), std::size_t{114}, "nineteen bent, pointed blades have explicit reverse faces");
}

HOLLOW_TEST(BackdropRidgeHasFiniteSlopesAndNormalizedFootprint) {
    const auto ridge = game::nature::MakeBackdropRidge(31u);
    const auto bounds = ComputeBounds(ridge.vertices);
    RequireNear(bounds.min.x, -1.0, 1e-5, "ridge spans normalized width");
    RequireNear(bounds.max.x, 1.0, 1e-5, "ridge spans normalized width");
    RequireNear(bounds.min.y, 0.0, 1e-5, "ridge baseline can be placed below ground");
    Require(bounds.max.y > 0.45f && bounds.max.y < 1.0f, "crest remains within documented height");
}

HOLLOW_TEST(AppalachianTreeSpeciesShareRootSpaceAndRespectTheirLodBudgets) {
    for (auto species:{game::nature::TreeSpecies::Oak,game::nature::TreeSpecies::Maple,
            game::nature::TreeSpecies::Beech,game::nature::TreeSpecies::Birch,game::nature::TreeSpecies::Hemlock}) {
        std::array<std::size_t,3> triangles{};
        unsigned index=0;
        for (auto lod:{game::nature::VegetationLod::Near,game::nature::VegetationLod::Mid,game::nature::VegetationLod::Far}) {
            const auto trunk=game::nature::MakeTreeTrunk(species,lod,741);
            const auto crown=game::nature::MakeTreeFoliage(species,lod,741);
            RequireHealthy(trunk);RequireHealthy(crown);
            const auto root=ComputeBounds(trunk.vertices),leaves=ComputeBounds(crown.vertices);
            RequireNear(root.min.y,0,1e-6,"all trunk LODs share a rooted pivot");
            Require(root.max.y>.90f && root.max.y<1,"stem and crown share complete-tree coordinates");
            Require(leaves.min.y>=0 && leaves.max.y<=1.00001f,"crown fits complete tree height");
            Require(leaves.max.y>.85f && leaves.min.y<.70f,"crown intersects upper branching zone");
            triangles[index++]=trunk.TriangleCount()+crown.TriangleCount();
            if (lod==game::nature::VegetationLod::Near) Require(triangles[index-1]<1500,"near mesh pair budget");
            if (lod==game::nature::VegetationLod::Mid) Require(triangles[index-1]<450,"mid mesh pair budget");
            if (lod==game::nature::VegetationLod::Far) {
                Require(trunk.TriangleCount()<80 && crown.TriangleCount()<80,"far part budget");
            }
        }
        Require(triangles[0]>triangles[1] && triangles[1]>triangles[2],"detail falls at every LOD");
    }
}

HOLLOW_TEST(MidAndFarTreeSilhouettesVaryWithinStableLodBudgets) {
    for (const auto species : {game::nature::TreeSpecies::Oak, game::nature::TreeSpecies::Maple,
            game::nature::TreeSpecies::Beech, game::nature::TreeSpecies::Birch, game::nature::TreeSpecies::Hemlock}) {
        for (const auto lod : {game::nature::VegetationLod::Mid, game::nature::VegetationLod::Far}) {
            const auto first = game::nature::MakeTreeFoliage(species, lod, 741u);
            const auto repeat = game::nature::MakeTreeFoliage(species, lod, 741u);
            const auto changed = game::nature::MakeTreeFoliage(species, lod, 742u);
            Require(Identical(first, repeat), "same seed keeps the LOD silhouette deterministic");
            Require(!Identical(first, changed), "seed changes the LOD silhouette variation");
            RequireHealthy(first);
            Require(first.TriangleCount() < 450, "mid/far crown remains within the shared mesh budget");
            const auto bounds = ComputeBounds(first.vertices);
            Require(bounds.min.y >= 0.0f && bounds.max.y <= 1.00001f, "varied LOD crown remains normalized");
        }
    }
}

HOLLOW_TEST(TreeProfileVariationAndCutoutCardsHaveUsableUvAndNormals) {
    const auto oak=game::nature::MakeTreeFoliage(game::nature::TreeSpecies::Oak,game::nature::VegetationLod::Near,14);
    const auto maple=game::nature::MakeTreeFoliage(game::nature::TreeSpecies::Maple,game::nature::VegetationLod::Near,14);
    Require(!Identical(oak,maple),"species have distinct crown profiles");
    Require(Identical(oak,game::nature::MakeTreeFoliage(game::nature::TreeSpecies::Oak,game::nature::VegetationLod::Near,14)),
        "branch spray placement is deterministic");
    Require(!Identical(oak,game::nature::MakeTreeFoliage(game::nature::TreeSpecies::Oak,game::nature::VegetationLod::Near,15)),
        "seed changes branch spray layout");
    for (const auto& v:oak.vertices) {
        Require((v.uv[0]==0 || v.uv[0]==1) && (v.uv[1]==0 || v.uv[1]==1),"each card uses one complete spray image");
    }
    const auto broad=ComputeBounds(oak.vertices);
    const auto birch=ComputeBounds(game::nature::MakeTreeFoliage(game::nature::TreeSpecies::Birch,game::nature::VegetationLod::Near,14).vertices);
    Require(broad.max.x-broad.min.x>birch.max.x-birch.min.x,"birch has a narrower crown than oak");
}

HOLLOW_TEST(FernAndRemoteForestMassHaveRootedFiniteGeometry) {
    const auto fern=game::nature::MakeFern(21),forest=game::nature::MakeForestCluster(21);
    RequireHealthy(fern);RequireHealthy(forest);
    const auto f=ComputeBounds(fern.vertices),woods=ComputeBounds(forest.vertices);
    RequireNear(f.min.y,0,1e-6,"fern stems start on ground");
    Require(f.max.y>.60f && f.max.y<=1.001f,"fern stays within unit height");
    Require(f.max.x<1 && f.min.x>-1,"fern has a compact footprint");
    Require(forest.TriangleCount()<=800,"forty far crowns are one modest shared mesh");
    Require(woods.max.x-woods.min.x>25 && woods.max.z-woods.min.z>20,"forest mass covers a useful distant patch");
    Require(woods.max.y>11 && woods.max.y<17,"remote forest crowns have varied plausible heights");
}

int main(int argc, char** argv) {
    return hollow::test::RunAll("HollowNatureGeometryTests", argc, argv);
}
