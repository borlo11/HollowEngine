#include "Game/AuthoredModels.h"

#include "Engine/Assets/AssetPath.h"

#include <exception>
#include <stdexcept>
#include <utility>

namespace hollow::game {
namespace {

Result<ModelData> ReadModel(AssetManager& assets, std::string_view path, AuthoredModelReport& report) {
    report = {};
    report.source = std::string(path);
    const AssetResolver* resolver = assets.Resolver();
    if (resolver == nullptr) {
        return MakeError(ErrorCode::InvalidArgument, "Cannot load authored model '" + std::string(path)
            + "': no asset root was found next to the executable.");
    }
    auto parsed = AssetPath::Parse(path);
    if (!parsed) return parsed.GetError();
    // Authored exports carry baked occlusion and weathering in their vertex colors.
    ModelLoadOptions options;
    options.importVertexColors = true;
    auto loaded = LoadModelData(*resolver, parsed.Value(), options);
    if (!loaded) return loaded.GetError();
    ModelData data = std::move(loaded).Value();
    report.parts = data.parts.size();
    report.triangles = data.TriangleCount();
    report.vertices = data.VertexCount();
    report.bounds = data.bounds;
    report.importWarnings = data.warnings;
    for (const auto& material : data.materials) report.materials.push_back(material.name);
    return data;
}

} // namespace

Result<ModelHandle> LoadAuthoredModel(AssetManager& assets, D3D11Renderer& renderer,
        std::string_view path, const AuthoredMaterialTable& table, AuthoredModelReport& report) {
    auto loaded = ReadModel(assets, path, report);
    if (!loaded) return loaded.GetError();
    const ModelData& data = loaded.Value();
    std::vector<MaterialHandle> materials;
    std::vector<ModelPart> parts;
    try {
        materials.reserve(data.materials.size());
        for (const ModelMaterial& material : data.materials) {
            MaterialHandle chosen = table ? table(material) : MaterialHandle{};
            if (!chosen) {
                report.unmatchedMaterials.push_back(material.name);
                chosen = renderer.CreateMaterial({material.diffuse[0], material.diffuse[1], material.diffuse[2], 1.0f});
            }
            materials.push_back(std::move(chosen));
        }
        parts.reserve(data.parts.size());
        for (const ModelPartData& part : data.parts) {
            parts.push_back(ModelPart{part.name, renderer.CreateMesh(part.mesh), materials[part.materialIndex], part.bounds});
        }
    } catch (const std::exception& error) {
        return MakeError(ErrorCode::DeviceError, "Cannot create the GPU resources for authored model '"
            + std::string(path) + "': " + error.what());
    }
    return Model::Create(std::string(path), std::move(parts));
}

Result<std::vector<AuthoredPartGroup>> LoadAuthoredPartGroups(AssetManager& assets,
        std::string_view path, const std::vector<std::string>& materialPrefixes, AuthoredModelReport& report) {
    auto loaded = ReadModel(assets, path, report);
    if (!loaded) return loaded.GetError();
    const ModelData& data = loaded.Value();
    std::vector<AuthoredPartGroup> groups(materialPrefixes.size());
    std::vector<bool> used(data.materials.size(), false);
    for (const ModelPartData& part : data.parts) {
        const std::string& name = data.materials[part.materialIndex].name;
        for (std::size_t group = 0; group < materialPrefixes.size(); ++group) {
            if (name.rfind(materialPrefixes[group], 0) != 0) continue;
            auto& target = groups[group];
            if (target.material.empty()) target.material = name;
            const auto base = static_cast<std::uint32_t>(target.mesh.vertices.size());
            target.mesh.vertices.insert(target.mesh.vertices.end(), part.mesh.vertices.begin(), part.mesh.vertices.end());
            for (const auto index : part.mesh.indices) target.mesh.indices.push_back(base + index);
            used[part.materialIndex] = true;
            break;
        }
    }
    for (std::size_t i = 0; i < data.materials.size(); ++i) {
        if (!used[i]) report.unmatchedMaterials.push_back(data.materials[i].name);
    }
    return groups;
}

} // namespace hollow::game
