#include "Game/AshValleyGame.h"
#include "Game/AuthoredModels.h"
#include "Game/ForestPilot.h"

#include "Engine/Core/Logger.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace hollow::game {

// Blender sources: ArtSource/AshValley/forest_pilot_v3.blend, generated and exported by
// Tools/Blender/forest_pilot_v3.py. Per species and silhouette: three OBJ levels of detail whose
// MTL materials are fp_<species>_bark, fp_<species>_leaves (near/mid spray cards) and
// fp_<species>_impostor (far crossed cards). Textures are original renders/bakes of the same file.
AshValleyGame::AuthoredTreeLibrary AshValleyGame::LoadForestPilotLibrary() {
    AuthoredTreeLibrary library{};
    // This loader is also used by offline preview/retry paths.  Do not retain a
    // diagnostic from an earlier attempt when a subsequent load succeeds.
    forestPilot_.reason.clear();
    auto& renderer = application_.Renderer();
    auto& assets = application_.Assets();
    std::string problems;
    const auto note = [&](const std::string& problem) {
        problems += (problems.empty() ? "" : "; ") + problem;
    };
    const auto texture = [&](const std::string& stem, bool normal) -> TextureHandle {
        auto loaded = assets.LoadTexture("Textures/AshValley/ForestPilot/" + stem + (normal ? "_normal.png" : ".png"),
            TextureOptions{normal ? ColorSpace::Linear : ColorSpace::Srgb, true});
        if (!loaded) {
            note(loaded.GetError().Describe());
            return {};
        }
        return loaded.Value();
    };
    constexpr std::array<nature::TreeSpecies, 3> kSpecies{nature::TreeSpecies::Oak, nature::TreeSpecies::Maple,
        nature::TreeSpecies::Beech};
    for (std::size_t s = 0; s < kSpecies.size(); ++s) {
        const std::string species(forest_pilot::SpeciesName(kSpecies[s]));
        const auto barkAlbedo = texture(species + "_bark", false);
        const auto barkNormal = texture(species + "_bark", true);
        const auto leaves = texture(species + "_leaves", false);
        if (!barkAlbedo || !barkNormal || !leaves) continue;
        const auto bark = renderer.CreateMaterial({1, 1, 1, 1}, barkAlbedo, {}, {.04f, 12}, barkNormal, .95f);
        SurfaceSettings foliage;
        foliage.alphaCutoff = .45f;
        foliage.twoSided = true;
        foliage.responseMode = 4;
        foliage.responseStrength = .55f;
        const TextureSampling cardSampling{TextureFilter::Anisotropic, TextureAddress::Clamp};
        const auto leafMaterial = renderer.CreateMaterial({1, 1, 1, 1}, leaves, cardSampling, {.10f, 20}, {}, 1, foliage);
        for (unsigned variant = 0; variant < 2; ++variant) {
            const std::string stem = species + "_" + (variant == 0 ? "a" : "b");
            const auto impostor = texture(stem + "_impostor", false);
            if (!impostor) continue;
            const auto impostorMaterial = renderer.CreateMaterial({1, 1, 1, 1}, impostor, cardSampling, {.05f, 16}, {}, 1, foliage);
            AuthoredTreeLods lods;
            bool complete = true;
            for (unsigned level = 0; level < 3 && complete; ++level) {
                AuthoredModelReport report;
                const std::string path = "Models/AshValley/forest_pilot/" + stem + "_lod" + std::to_string(level) + ".obj";
                auto groups = LoadAuthoredPartGroups(assets, path,
                    {"fp_" + species + "_bark", "fp_" + species + "_leaves", "fp_" + species + "_impostor"}, report);
                if (!groups) {
                    note(groups.GetError().Describe());
                    complete = false;
                    break;
                }
                for (const auto& warning : report.importWarnings) {
                    logger_.Warning("Forest pilot model " + path + ": " + warning);
                }
                const auto& found = groups.Value();
                const auto& barkGroup = found[0];
                const bool cards = !found[1].mesh.indices.empty();
                const auto& foliageGroup = cards ? found[1] : found[2];
                if (foliageGroup.mesh.indices.empty() || (level < 2 && barkGroup.mesh.indices.empty())) {
                    note(path + ": bark or foliage parts are missing");
                    complete = false;
                    break;
                }
                if (!report.unmatchedMaterials.empty()) {
                    note(path + ": material '" + report.unmatchedMaterials.front() + "' is not a forest pilot surface");
                    complete = false;
                    break;
                }
                try {
                    if (!barkGroup.mesh.indices.empty()) {
                        lods.bark[level] = renderer.CreateMesh(barkGroup.mesh);
                        lods.barkMaterials[level] = bark;
                    }
                    lods.foliage[level] = renderer.CreateMesh(foliageGroup.mesh);
                    lods.foliageMaterials[level] = cards ? leafMaterial : impostorMaterial;
                } catch (const std::exception& error) {
                    note(path + ": " + error.what());
                    complete = false;
                    break;
                }
                if (level == 0) lods.height = report.bounds.max.y;
            }
            if (complete && !(lods.height > 1.0f)) {
                note(stem + ": implausible authored height");
                complete = false;
            }
            if (complete) library[s][variant] = std::move(lods);
        }
    }
    if (content_.enableExternalMaplePilot) LoadExternalMaple(library[1]);
    forestPilot_.reason = std::move(problems);
    return library;
}

// External Maple pilot: the Sketchfab "Maple trees pack (lowpoly, game ready, LODs)" by LOLIPOP,
// CC BY 4.0 (THIRD_PARTY_NOTICES.md). Tools/Blender/convert_external_maple.py exports Acer_large_1
// (maple_a) and Acer_medium_1 (maple_b) with their own LOD0..LOD2 meshes, trunk root at the
// origin; Tools/extract_external_maple_textures.py extracts the GLB's texture set, bound here by
// material name: bark albedo + normal map, and the leaf-cluster atlas whose alpha is the card
// cutout, with its normal map. The cluster cards carry geometric normals (not crown normals), so
// they use the ordinary two-sided foliage response instead of the authored-crown mode 4.
// A variant replaces the in-house maple only when all three LODs and every texture loaded.
void AshValleyGame::LoadExternalMaple(std::array<AuthoredTreeLods, 2>& maples) {
    auto& renderer = application_.Renderer();
    auto& assets = application_.Assets();
    externalMaplePilot_.variantsLoaded = 0;
    externalMaplePilot_.lodsLoaded = 0;
    std::string problems;
    const auto note = [&](const std::string& problem) {
        problems += (problems.empty() ? "" : "; ") + problem;
    };
    const auto texture = [&](const std::string& stem, ColorSpace space) -> TextureHandle {
        auto loaded = assets.LoadTexture("Textures/AshValley/ExternalMaple/" + stem + ".png", TextureOptions{space, true});
        if (!loaded) {
            note(loaded.GetError().Describe());
            return {};
        }
        return loaded.Value();
    };
    const auto barkAlbedo = texture("maple_bark", ColorSpace::Srgb);
    const auto barkNormal = texture("maple_bark_normal", ColorSpace::Linear);
    const auto leafAtlas = texture("maple_leaves", ColorSpace::Srgb);
    const auto leafNormal = texture("maple_leaves_normal", ColorSpace::Linear);
    if (barkAlbedo && barkNormal && leafAtlas && leafNormal) {
        const auto bark = renderer.CreateMaterial({1, 1, 1, 1}, barkAlbedo, {}, {.04f, 12}, barkNormal, .95f);
        SurfaceSettings foliage;
        foliage.alphaCutoff = .45f;
        foliage.twoSided = true;
        foliage.responseMode = 2;
        foliage.responseStrength = .35f;
        const TextureSampling atlasSampling{TextureFilter::Anisotropic, TextureAddress::Clamp};
        const auto leaves = renderer.CreateMaterial({1, 1, 1, 1}, leafAtlas, atlasSampling, {.10f, 20}, leafNormal, 1, foliage);
        for (unsigned variant = 0; variant < 2; ++variant) {
            AuthoredTreeLods external{};
            external.external = true;
            bool complete = true;
            const std::string stem = variant == 0 ? "maple_a" : "maple_b";
            for (unsigned level = 0; level < 3 && complete; ++level) {
                AuthoredModelReport report;
                const std::string path = "Models/AshValley/external_maple_pilot/" + stem + "_lod" + std::to_string(level) + ".obj";
                auto groups = LoadAuthoredPartGroups(assets, path, {"fp_maple_bark", "fp_maple_leaves"}, report);
                if (!groups) {
                    note(groups.GetError().Describe());
                    complete = false;
                    break;
                }
                for (const auto& warning : report.importWarnings) {
                    logger_.Warning("External Maple model " + path + ": " + warning);
                }
                const auto& found = groups.Value();
                if (found[0].mesh.indices.empty() || found[1].mesh.indices.empty()) {
                    note(path + ": bark or leaf group is missing");
                    complete = false;
                } else if (!report.unmatchedMaterials.empty()) {
                    note(path + ": material '" + report.unmatchedMaterials.front() + "' is not an External Maple surface");
                    complete = false;
                } else if (std::abs(report.bounds.min.y) > .05f) {
                    // The planned tree position is the trunk base on the terrain.
                    note(path + ": trunk root is not at the model origin (lowest point y=" + std::to_string(report.bounds.min.y) + ")");
                    complete = false;
                }
                if (!complete) break;
                try {
                    external.bark[level] = renderer.CreateMesh(found[0].mesh);
                    external.barkMaterials[level] = bark;
                    external.foliage[level] = renderer.CreateMesh(found[1].mesh);
                    external.foliageMaterials[level] = leaves;
                } catch (const std::exception& error) {
                    note(path + ": " + error.what());
                    complete = false;
                    break;
                }
                if (level == 0) external.height = report.bounds.max.y;
            }
            if (complete && !(external.height > 1.0f)) {
                note(stem + ": implausible authored height");
                complete = false;
            }
            if (complete) {
                maples[variant] = std::move(external);
                ++externalMaplePilot_.variantsLoaded;
                externalMaplePilot_.lodsLoaded += 3;
            }
        }
    }
    externalMaplePilot_.reason = std::move(problems);
}

} // namespace hollow::game
