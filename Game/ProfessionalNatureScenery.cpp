#include "Game/AshValleyGame.h"
#include "Game/AuthoredModels.h"
#include "Game/NatureDetailPlan.h"
#include "Engine/Core/Logger.h"

#include <exception>
#include <string>

namespace hollow::game {

static_assert(nature_detail::kRockVariants == 6, "ProfessionalNatureLibrary holds the six Rock Moss Set 01 rocks");

// Poly Haven sources (CC0): Fern 02, Rock Moss Set 01 and Leaves Forest Ground, converted by
// Tools/Blender/convert_polyhaven_nature.py and Tools/prepare_polyhaven_textures.py (see
// Assets/Models/AshValley/polyhaven_nature/README.md). Each OBJ has one material, pv_fern_02 or
// pv_rock_moss_set_01; the texture set is bound here by that name. Normal maps keep Poly Haven's
// OpenGL convention, which is the engine's.
AshValleyGame::ProfessionalNatureLibrary AshValleyGame::LoadProfessionalNature() {
    ProfessionalNatureLibrary library{};
    auto& renderer = application_.Renderer();
    auto& assets = application_.Assets();
    std::string problems;
    const auto note = [&](const std::string& problem) {
        problems += (problems.empty() ? "" : "; ") + problem;
    };
    const auto texture = [&](const std::string& name, ColorSpace space) -> TextureHandle {
        auto loaded = assets.LoadTexture("Textures/AshValley/PolyHaven/" + name, TextureOptions{space, true});
        if (!loaded) {
            note(loaded.GetError().Describe());
            return {};
        }
        return loaded.Value();
    };
    const auto fernAlbedo = texture("fern_02.png", ColorSpace::Srgb);
    const auto fernNormal = texture("fern_02_normal.png", ColorSpace::Linear);
    const auto rockAlbedo = texture("rock_moss_set_01.png", ColorSpace::Srgb);
    const auto rockNormal = texture("rock_moss_set_01_normal.png", ColorSpace::Linear);
    const auto litterAlbedo = texture("leaves_forest_ground.png", ColorSpace::Srgb);
    const auto litterNormal = texture("leaves_forest_ground_normal.png", ColorSpace::Linear);
    if (!problems.empty()) {
        professionalNature_.reason = std::move(problems);
        return library;
    }
    try {
        SurfaceSettings frond;
        frond.alphaCutoff = .45f;
        frond.twoSided = true;
        frond.responseMode = 2;
        frond.responseStrength = .35f;
        const TextureSampling atlas{TextureFilter::Anisotropic, TextureAddress::Clamp};
        library.fern = renderer.CreateMaterial({1, 1, 1, 1}, fernAlbedo, atlas, {.08f, 16}, fernNormal, 1, frond);
        library.rock = renderer.CreateMaterial({1, 1, 1, 1}, rockAlbedo, {TextureFilter::Anisotropic, TextureAddress::Wrap},
            {.05f, 10}, rockNormal, 1);
        // Vertex alpha (coverage) times the litter height in the texture alpha; see NatureDetailPlan.h.
        SurfaceSettings litter;
        litter.alphaCutoff = .2f;
        library.litter = renderer.CreateMaterial({1, 1, 1, 1}, litterAlbedo, {TextureFilter::Anisotropic, TextureAddress::Wrap},
            {.03f, 8}, litterNormal, .8f, litter);
    } catch (const std::exception& error) {
        professionalNature_.reason = std::string("Cannot create the Poly Haven nature materials: ") + error.what();
        return library;
    }
    const auto load = [&](const std::string& stem, const std::string& material, std::array<MeshHandle, 3>& lods,
            MeshBounds& bounds) {
        for (unsigned level = 0; level < 3; ++level) {
            AuthoredModelReport report;
            const std::string path = "Models/AshValley/polyhaven_nature/" + stem + "_lod" + std::to_string(level) + ".obj";
            auto groups = LoadAuthoredPartGroups(assets, path, {material}, report);
            if (!groups) {
                note(groups.GetError().Describe());
                return false;
            }
            for (const auto& warning : report.importWarnings) logger_.Warning("Poly Haven model " + path + ": " + warning);
            if (groups.Value()[0].mesh.indices.empty() || !report.unmatchedMaterials.empty()) {
                note(path + ": expected only the " + material + " surface");
                return false;
            }
            try {
                lods[level] = renderer.CreateMesh(groups.Value()[0].mesh);
            } catch (const std::exception& error) {
                note(path + ": " + error.what());
                return false;
            }
            if (level == 0) bounds = report.bounds;
        }
        return true;
    };
    bool complete = true;
    for (unsigned variant = 0; variant < 4 && complete; ++variant) {
        MeshBounds bounds;
        complete = load(std::string("fern_02_") + static_cast<char>('a' + variant), "pv_fern_02", library.ferns[variant], bounds);
        library.fernHeights[variant] = bounds.max.y;
    }
    for (unsigned variant = 0; variant < 6 && complete; ++variant) {
        complete = load("rock_moss_rock0" + std::to_string(variant + 1), "pv_rock_moss_set_01", library.rocks[variant],
            library.rockBounds[variant]);
    }
    library.loaded = complete && problems.empty();
    professionalNature_.reason = std::move(problems);
    return library;
}

} // namespace hollow::game
