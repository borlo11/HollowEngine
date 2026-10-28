// CPU import checks: these deliberately do not initialize a renderer or substitute missing exports.
#include "Engine/Assets/ImageLoader.h"
#include "Engine/Assets/ModelLoader.h"
#include "TestFiles.h"
#include "TestSupport.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <set>
using namespace hollow;
using namespace hollow::test;
namespace {
AssetPath Path(std::string_view path) { return RequireValue(AssetPath::Parse(path)); }
ModelData Load(const AssetResolver& resolver, std::string_view path, bool colors = true) {
    ModelLoadOptions options; options.importVertexColors = colors;
    return RequireValue(LoadModelData(resolver, Path(path), options));
}
void CheckExport(const ModelData& model) {
    Require(model.TriangleCount() > 0, model.source + ": nonempty validated geometry");
    Require(model.warnings.empty(),model.source + ": finalized authored exports must import without warnings");
    for (const auto& part : model.parts) {
        Require(part.materialIndex < model.materials.size(), "material index in range");
        Require(!model.materials[part.materialIndex].isDefault, model.source + ": no implicit fallback material");
        RequireEqual(part.mesh.indices.size() % 3, std::size_t{0}, "triangulated export");
        for (auto index : part.mesh.indices) Require(index < part.mesh.vertices.size(), "valid mesh index");
        for (const auto& v : part.mesh.vertices) {
            for (float x : v.position) Require(std::isfinite(x), "finite position");
            for (float x : v.uv) Require(std::isfinite(x), "finite UV");
            for (float x : v.color) Require(std::isfinite(x) && x >= 0 && x <= 1, "valid baked color");
            Require(HasUsableNormal(v), "authored geometry has a lighting normal");
        }
    }
}
}

HOLLOW_TEST(AuthoredImportPreservesColorUvAndMaterialAcrossHandednessConversion) {
    TempDirectory dir;
    dir.Write("fixture.mtl", "newmtl fp_oak_bark\nKd 0.5 0.4 0.3\nnewmtl fp_oak_leaves\nKd 0.2 0.8 0.1\n");
    dir.Write("fixture.obj", "mtllib fixture.mtl\n"
        "v 1 2 3 0.2 0.4 0.6\nv 2 2 3 0.3 0.5 0.7\nv 1 3 3 0.4 0.6 0.8\n"
        "vt 0.1 0.2\nvt 0.8 0.2\nvt 0.1 0.9\nvn 0 0 1\n"
        "o trunk\nusemtl fp_oak_bark\nf 1/1/1 2/2/1 3/3/1\n"
        "o crown\nusemtl fp_oak_leaves\nf 1/1/1 2/2/1 3/3/1\n");
    const auto resolver = RequireValue(AssetResolver::Create(dir.Path()));
    const auto colored = Load(resolver, "fixture.obj");
    Require(colored.warnings.empty(), "supported authored attributes import without warnings");
    RequireEqual(colored.parts.size(), std::size_t{2}, "material parts remain independently assignable");
    RequireEqual(colored.materials[colored.parts[0].materialIndex].name, std::string("fp_oak_bark"), "bark group identity");
    RequireEqual(colored.materials[colored.parts[1].materialIndex].name, std::string("fp_oak_leaves"), "leaf group identity");
    for (const auto& part : colored.parts) {
        const auto& vertices = part.mesh.vertices;
        const auto first = std::find_if(vertices.begin(), vertices.end(), [](const auto& v) {
            return v.position[0] == 1 && v.position[1] == 2;
        });
        Require(first != vertices.end(), "source vertex survives optimization");
        RequireNear(first->position[2], -3, 1e-6, "OBJ Z becomes engine negative Z");
        RequireNear(first->normal[2], -1, 1e-6, "normal follows handedness conversion");
        RequireNear(first->uv[0], .1, 1e-6, "U retained");
        RequireNear(first->uv[1], .8, 1e-6, "V flipped to texture row convention");
        RequireNear(first->color[0], .2, 1e-6, "baked red retained");
        RequireNear(first->color[1], .4, 1e-6, "baked green retained");
        RequireNear(first->color[2], .6, 1e-6, "baked blue retained");
        const auto& a = vertices[part.mesh.indices[0]].position;
        const auto& b = vertices[part.mesh.indices[1]].position;
        const auto& c = vertices[part.mesh.indices[2]].position;
        Require((b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0]) < 0,
            "triangle winding reverses with handedness");
    }
    const auto legacy = Load(resolver, "fixture.obj", false);
    Require(!legacy.warnings.empty(), "legacy ignored-color behavior remains explicit");
    for (const auto& part : legacy.parts) for (const auto& v : part.mesh.vertices)
        RequireEqual(v.color, (std::array<float, 4>{1,1,1,1}), "color opt-in does not change existing imports");
    RequireError(LoadModelData(resolver, Path("missing.obj")), ErrorCode::NotFound, "missing.obj");
    dir.Write("broken.obj", "v 0 0 0\nf 1 2 3\n");
    RequireError(LoadModelData(resolver, Path("broken.obj")), ErrorCode::CorruptData, "");
}

HOLLOW_TEST(GeneralStoreV3ExportsEveryNamedSurfaceWithoutFallbackMaterials) {
    const auto resolver = RequireValue(AssetResolver::Create(TestAssetsDirectory()));
    const auto model = Load(resolver, "Models/AshValley/general_store/general_store_v3.obj");
    CheckExport(model);
    const std::set<std::string> expected{"gs_brick", "gs_brick_dark", "gs_stone", "gs_paint_cream",
        "gs_paint_green", "gs_wood_floor", "gs_wood_shelf", "gs_metal_roof", "gs_metal_dark",
        "gs_glass", "gs_plaster", "gs_ceiling", "gs_goods", "gs_sign", "gs_concrete", "gs_canvas"};
    std::set<std::string> found;
    for (const auto& material : model.materials) found.insert(material.name);
    RequireEqual(found, expected, "all sixteen game material mappings have exported geometry");
    Require(model.bounds.min.z < 0 && model.bounds.max.z > 0, "building uses centered engine-space depth");
    Require(model.bounds.min.x < 0 && model.bounds.max.x > 0, "building uses centered width");
    Require(model.bounds.min.y >= -.4f && model.bounds.min.y <= .02f, "building base matches ground-level pivot");
}

HOLLOW_TEST(ForestPilotShipsTwoSilhouettesPerSpeciesWithThreeUsableLods) {
    const auto resolver = RequireValue(AssetResolver::Create(TestAssetsDirectory()));
    for (const std::string species : {"oak", "maple", "beech"}) {
        std::vector<std::array<float, 3>> firstSilhouette;
        for (const std::string variant : {"a", "b"}) {
            float nearHeight = 0;
            for (unsigned level = 0; level < 3; ++level) {
                const auto model = Load(resolver, "Models/AshValley/forest_pilot/" + species + "_" + variant
                    + "_lod" + std::to_string(level) + ".obj");
                CheckExport(model);
                std::set<std::string> names;
                const std::string prefix = "fp_" + species + "_";
                for (const auto& material : model.materials) {
                    Require(material.name == prefix + "bark" || material.name == prefix + "leaves"
                        || material.name == prefix + "impostor_" + variant, "every exported surface matches the library table");
                    names.insert(material.name);
                }
                Require(names.contains(prefix + (level < 2 ? "leaves" : "impostor_" + variant)), "LOD has its intended foliage surface");
                if (level < 2) Require(names.contains(prefix + "bark"), "near and middle tree include bark");
                RequireNear(model.bounds.min.y, 0, .05, "root remains at ground in every LOD");
                Require(model.bounds.max.y > 1, "authored tree has plausible positive height");
                if (level == 0) {
                    nearHeight = model.bounds.max.y;
                    std::vector<std::array<float, 3>> silhouette;
                    for (const auto& part : model.parts) for (const auto& v : part.mesh.vertices) silhouette.push_back(v.position);
                    std::sort(silhouette.begin(), silhouette.end());
                    if (variant == "a") firstSilhouette = std::move(silhouette);
                    else Require(silhouette != firstSilhouette, "a and b are geometrically distinct authored silhouettes");
                }
                else RequireNear(model.bounds.max.y, nearHeight, nearHeight * .08, "LOD keeps planned tree height");
            }
        }
    }
}

// Tools/Blender/convert_external_maple.py output (Acer_large_2 -> a, Acer_medium_2 -> b). The
// first conversion of this pack centred every axis on the bounding box, so the planned tree
// position landed mid-crown: half the tree was underground and the crown sat at eye level.
HOLLOW_TEST(ExternalMapleConversionIsRootedRegisteredAndWarningFree) {
    const auto resolver = RequireValue(AssetResolver::Create(TestAssetsDirectory()));
    std::vector<std::array<float, 3>> firstSilhouette;
    for (const std::string variant : {"a", "b"}) {
        float height = 0;
        for (unsigned level = 0; level < 3; ++level) {
            const auto model = Load(resolver, "Models/AshValley/external_maple_pilot/maple_" + variant
                + "_lod" + std::to_string(level) + ".obj");
            CheckExport(model);
            std::set<std::string> names;
            for (const auto& material : model.materials) {
                Require(material.name == "fp_maple_bark" || material.name == "fp_maple_leaves",
                    "external Maple uses only the converted authored material groups");
                names.insert(material.name);
            }
            Require(names.contains("fp_maple_leaves") && names.contains("fp_maple_bark"),
                "every external Maple LOD keeps its own bark and leaf-cluster meshes");
            RequireNear(model.bounds.min.y, 0, .05, model.source + ": trunk root at the model origin height");
            float rootX = 0, rootZ = 0;
            std::size_t rootVertices = 0;
            for (const auto& part : model.parts) {
                const bool bark = model.materials[part.materialIndex].name == "fp_maple_bark";
                for (const auto& v : part.mesh.vertices) {
                    // The GLB carries no COLOR_0: every vertex keeps the neutral import colour.
                    RequireEqual(v.color, (std::array<float, 4>{1, 1, 1, 1}), "pack has no vertex colours");
                    if (bark && v.position[1] < .25f) {
                        rootX += v.position[0]; rootZ += v.position[2]; ++rootVertices;
                    }
                }
            }
            Require(rootVertices >= 8, model.source + ": trunk root ring present");
            Require(std::hypot(rootX / rootVertices, rootZ / rootVertices) < .6f,
                model.source + ": trunk stands on the planned position (x,z origin)");
            if (level == 0) {
                height = model.bounds.max.y;
                Require(height > 10 && height < 30, "external Maple LOD0 has a plausible authored height in metres");
                std::vector<std::array<float, 3>> silhouette;
                for (const auto& part : model.parts) for (const auto& v : part.mesh.vertices) silhouette.push_back(v.position);
                std::sort(silhouette.begin(), silhouette.end());
                if (variant == "a") firstSilhouette = std::move(silhouette);
                else Require(silhouette != firstSilhouette, "a and b are geometrically distinct pack trees");
            } else {
                RequireNear(model.bounds.max.y, height, height * .03, "external Maple LOD keeps the authored height");
            }
        }
    }
}

// Tools/extract_external_maple_textures.py output: the GLB texture set the game binds by name.
HOLLOW_TEST(ExternalMapleTexturesAreDecodableAndTheLeafAtlasHasACutoutMask) {
    const auto root = TestAssetsDirectory() / "Textures" / "AshValley" / "ExternalMaple";
    for (const std::string name : {"maple_bark", "maple_bark_normal", "maple_leaves_normal"}) {
        const auto image = RequireValue(LoadImageFile(root / (name + ".png")));
        Require(image.width >= 512 && image.width == image.height, name + ": square texture of usable resolution");
    }
    const auto atlas = RequireValue(LoadImageFile(root / "maple_leaves.png"));
    std::size_t opaque = 0, clear = 0;
    for (std::size_t i = 3; i < atlas.pixels.size(); i += 4) {
        opaque += atlas.pixels[i] >= 128;
        clear += atlas.pixels[i] < 8;
    }
    const double texels = static_cast<double>(atlas.pixels.size() / 4);
    // Leaf silhouettes, not opaque cards: roughly a fifth of the atlas is leaf.
    Require(opaque / texels > .10 && opaque / texels < .45, "leaf atlas alpha is a real cutout mask");
    Require(clear / texels > .40, "leaf atlas has transparent background between the leaves");
    const auto normal = RequireValue(LoadImageFile(root / "maple_bark_normal.png"));
    double z = 0;
    for (std::size_t i = 2; i < normal.pixels.size(); i += 4) z += normal.pixels[i];
    Require(z / (normal.pixels.size() / 4) > 180, "bark normal map is tangent-space (blue-dominant), stored linear");
}
int main(int argc, char** argv) { return RunAll("HollowAuthoredContentTests", argc, argv); }
