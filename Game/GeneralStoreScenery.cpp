#include "Game/AshValleyGame.h"
#include "Game/AuthoredModels.h"
#include "Game/TownPlan.h"

#include "Engine/Core/Logger.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

namespace hollow::game {
namespace {

// Blender source: ArtSource/AshValley/general_store_v3.blend (collection GeneralStore_V3), exported
// by Tools/Blender/general_store_v3.py. The earlier export (general_store.obj) is kept on disk but
// no longer used: its walls were 8.4 x 5.6 m under a 12 x 9 m roof, its storefront faced away from
// Main Street once ObjParser negated Z, and it sat 4.5 m behind the site's collision walls.
constexpr std::string_view kGeneralStoreModel = "Models/AshValley/general_store/general_store_v3.obj";
constexpr std::string_view kGeneralStoreTextures = "Textures/AshValley/GeneralStore/";

enum class Finish { Opaque, Glass, Cutout };

// One entry per MTL material name of the Blender file. Textures are original bakes from the same
// .blend (albedo sRGB, normal map linear, both tiling in metres through the authored UVs).
struct StoreSurface {
    std::string_view name;
    std::string_view texture;      // file stem below kGeneralStoreTextures, or a full path when it contains '/'
    DirectX::XMFLOAT4 tint;
    SpecularParams specular;
    float normalStrength;          // 0: no normal map is loaded
    Finish finish;
};

constexpr std::array<StoreSurface, 16> kStoreSurfaces{{
    {"gs_brick", "gs_brick", {1, 1, 1, 1}, {.05f, 16}, .85f, Finish::Opaque},
    {"gs_brick_dark", "gs_brick", {.72f, .70f, .70f, 1}, {.05f, 16}, .85f, Finish::Opaque},
    {"gs_stone", "gs_stone", {1, 1, 1, 1}, {.04f, 14}, .65f, Finish::Opaque},
    {"gs_paint_cream", "gs_paint", {.86f, .81f, .67f, 1}, {.10f, 26}, .18f, Finish::Opaque},
    {"gs_paint_green", "gs_paint", {.30f, .40f, .33f, 1}, {.14f, 30}, .18f, Finish::Opaque},
    {"gs_wood_floor", "gs_floor", {1, 1, 1, 1}, {.12f, 32}, .25f, Finish::Opaque},
    {"gs_wood_shelf", "gs_shelf", {1, 1, 1, 1}, {.08f, 22}, .25f, Finish::Opaque},
    {"gs_metal_roof", "gs_tin", {1, 1, 1, 1}, {.22f, 38}, .55f, Finish::Opaque},
    {"gs_metal_dark", "", {.16f, .17f, .17f, 1}, {.30f, 44}, 0, Finish::Opaque},
    {"gs_glass", "", {.60f, .67f, .66f, .14f}, {1.2f, 220}, 0, Finish::Glass},
    {"gs_plaster", "gs_plaster", {1, 1, 1, 1}, {.03f, 10}, .35f, Finish::Opaque},
    {"gs_ceiling", "gs_ceiling", {1, 1, 1, 1}, {.18f, 30}, .70f, Finish::Opaque},
    {"gs_goods", "gs_goods", {1, 1, 1, 1}, {.10f, 24}, .25f, Finish::Cutout},
    {"gs_sign", "Textures/AshValley/Signs/shop_0.png", {1, 1, 1, 1}, {.05f, 18}, 0, Finish::Opaque},
    {"gs_concrete", "gs_concrete", {1, 1, 1, 1}, {.03f, 12}, .55f, Finish::Opaque},
    {"gs_canvas", "gs_canvas", {1, 1, 1, 1}, {.03f, 10}, .45f, Finish::Opaque},
}};

std::string Format(float value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.2f", static_cast<double>(value));
    return buffer;
}

// The authored building must stand on the site: floor at ground level, walls reaching the site's
// sides and rear, the street front toward local -Z. Projections (cornice, sign, steps, awning)
// may extend a little beyond the walls. A model that does not fit is not placed at all.
std::string FootprintProblem(const MeshBounds& b, const town::BuildingSite& site) {
    const float halfWidth = site.size.x * .5f, halfDepth = site.size.z * .5f;
    if (b.min.y < -.40f || b.min.y > .02f) return "its base is at y=" + Format(b.min.y) + " instead of ground level";
    if (b.max.y < site.size.y * .9f || b.max.y > site.size.y * 1.7f)
        return "its height " + Format(b.max.y) + " m does not match the " + Format(site.size.y) + " m site";
    if (b.min.x > -halfWidth + .45f || b.max.x < halfWidth - .45f || b.min.x < -halfWidth - .7f || b.max.x > halfWidth + .7f)
        return "its width [" + Format(b.min.x) + ", " + Format(b.max.x) + "] does not fill the "
            + Format(site.size.x) + " m site";
    if (b.max.z < halfDepth - .45f || b.max.z > halfDepth + .6f)
        return "its rear wall ends at z=" + Format(b.max.z) + " instead of the site's " + Format(halfDepth);
    if (b.min.z > -halfDepth + .05f || b.min.z < -halfDepth - 2.6f)
        return "its street front reaches z=" + Format(b.min.z) + "; the storefront must face local -Z at "
            + Format(-halfDepth);
    return {};
}

} // namespace

bool AshValleyGame::PlaceAuthoredGeneralStore(std::size_t siteIndex) {
    const auto& site = town::Buildings()[siteIndex];
    generalStore_ = {};
    generalStore_.source = std::string(kGeneralStoreModel);
    const auto fallback = [&](std::string reason) {
        generalStore_.mode = GeneralStoreMode::ProceduralFallback;
        generalStore_.reason = std::move(reason);
        logger_.Warning("General Store: procedural facade in use - " + generalStore_.reason);
        return false;
    };
    if (content_.forceProceduralGeneralStore) {
        return fallback("offline QA override (ContentOptions::forceProceduralGeneralStore)");
    }

    auto& renderer = application_.Renderer();
    auto& assets = application_.Assets();
    std::string textureProblem;
    const auto load = [&](std::string_view stem, bool normal) -> TextureHandle {
        std::string path = stem.find('/') != std::string_view::npos ? std::string(stem)
            : std::string(kGeneralStoreTextures) + std::string(stem) + (normal ? "_normal.png" : ".png");
        auto texture = assets.LoadTexture(path, TextureOptions{normal ? ColorSpace::Linear : ColorSpace::Srgb, true});
        if (!texture) {
            if (textureProblem.empty()) textureProblem = texture.GetError().Describe();
            return {};
        }
        return texture.Value();
    };
    const auto table = [&](const ModelMaterial& imported) -> MaterialHandle {
        for (const auto& surface : kStoreSurfaces) {
            if (imported.name != surface.name) continue;
            TextureHandle albedo = surface.texture.empty() ? TextureHandle{} : load(surface.texture, false);
            TextureHandle normal = surface.normalStrength > 0 ? load(surface.texture, true) : TextureHandle{};
            SurfaceSettings settings;
            TextureSampling sampling{TextureFilter::Anisotropic, TextureAddress::Wrap};
            if (surface.finish == Finish::Glass) {
                settings.alphaBlend = true;
                settings.twoSided = true;
                settings.responseMode = 3;
                settings.responseStrength = .85f;
            } else if (surface.finish == Finish::Cutout) {
                settings.alphaCutoff = .5f;
                settings.twoSided = true;
            }
            if (surface.name == "gs_sign") sampling.address = TextureAddress::Clamp;
            return renderer.CreateMaterial(surface.tint, std::move(albedo), sampling, surface.specular,
                std::move(normal), surface.normalStrength, settings);
        }
        return {};
    };

    AuthoredModelReport report;
    auto model = LoadAuthoredModel(assets, renderer, kGeneralStoreModel, table, report);
    if (!model) return fallback("the model cannot be loaded: " + model.GetError().Describe());
    if (!textureProblem.empty()) return fallback("a surface texture is missing: " + textureProblem);
    if (!report.unmatchedMaterials.empty()) {
        std::string names;
        for (const auto& name : report.unmatchedMaterials) names += (names.empty() ? "" : ", ") + name;
        return fallback("materials without an engine surface: " + names);
    }
    if (const auto problem = FootprintProblem(report.bounds, site); !problem.empty()) {
        return fallback("the model does not fit its plan site: " + problem);
    }

    Transform placement;
    placement.position = site.position;
    placement.rotation = RotationAroundY(site.yaw);
    static_cast<void>(scene_.CreateModel(*model.Value(), placement).Value());
    generalStore_.mode = GeneralStoreMode::Authored;
    generalStore_.parts = report.parts;
    generalStore_.triangles = report.triangles;
    generalStore_.bounds = report.bounds;
    logger_.Info("General Store: authored Blender model " + generalStore_.source + " placed at its site ("
        + std::to_string(report.parts) + " parts, " + std::to_string(report.triangles) + " triangles, bounds x["
        + Format(report.bounds.min.x) + ", " + Format(report.bounds.max.x) + "] y[" + Format(report.bounds.min.y)
        + ", " + Format(report.bounds.max.y) + "] z[" + Format(report.bounds.min.z) + ", " + Format(report.bounds.max.z) + "]).");
    for (const auto& warning : report.importWarnings) {
        logger_.Warning("General Store model: " + warning);
    }
    return true;
}

} // namespace hollow::game
