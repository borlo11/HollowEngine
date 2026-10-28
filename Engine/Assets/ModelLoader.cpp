#include "Engine/Assets/ModelLoader.h"
#include "Engine/Assets/MeshOptimizer.h"

#include <algorithm>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace hollow {
namespace {

// Upper bound for the warnings of one model (OBJ + libraries + the loader's own). The parsers cap
// their own lists; this keeps the union bounded when a file declares many broken libraries.
constexpr std::size_t kMaxModelWarnings = 256;
constexpr std::size_t kMaxNamedParts = 3;

class WarningSink final {
public:
    explicit WarningSink(std::vector<std::string>& target) : target_(target) {}

    void Add(std::string message) {
        if (target_.size() < kMaxModelWarnings) {
            target_.push_back(std::move(message));
        } else {
            ++suppressed_;
        }
    }

    void Finish() {
        if (suppressed_ > 0) {
            target_.push_back(std::to_string(suppressed_) + " further " + (suppressed_ == 1 ? "warning was" : "warnings were")
                + " suppressed.");
        }
    }

private:
    std::vector<std::string>& target_;
    std::size_t suppressed_ = 0;
};

struct LoadedLibrary {
    AssetPath path;
    MtlLibrary library;
};

struct MaterialUse {
    std::size_t parts = 0;
    std::vector<std::string> samples; // names of the first few parts
};

[[nodiscard]] std::string PartLabel(const std::string& name) {
    return name.empty() ? std::string("(unnamed)") : name;
}

[[nodiscard]] Error Wrap(const std::string& source, const Error& inner) {
    return MakeError(inner.code, "Cannot load model '" + source + "': " + inner.message);
}

[[nodiscard]] std::string DeclaredLibraries(const std::vector<std::string>& names) {
    if (names.empty()) {
        return "the OBJ declares no material library";
    }
    std::string text = "declared: ";
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (i != 0) {
            text += ", ";
        }
        text += names[i];
    }
    return text;
}

} // namespace

std::size_t ModelData::VertexCount() const noexcept {
    std::size_t count = 0;
    for (const ModelPartData& part : parts) {
        count += part.mesh.vertices.size();
    }
    return count;
}

std::size_t ModelData::TriangleCount() const noexcept {
    std::size_t count = 0;
    for (const ModelPartData& part : parts) {
        count += part.mesh.TriangleCount();
    }
    return count;
}

Result<ModelData> LoadModelData(const AssetResolver& resolver, const AssetPath& objFile,
        const ModelLoadOptions& options) {
    const std::string source = objFile.Display();
    if (objFile.Extension() != ".obj") {
        return MakeError(ErrorCode::Unsupported, "Cannot load model '" + source
            + "': only Wavefront OBJ models (.obj) are supported.");
    }

    ModelData model;
    model.source = source;
    WarningSink warnings(model.warnings);

    ObjModel obj;
    {
        auto text = resolver.ReadTextFile(objFile, options.maxObjBytes);
        if (!text) {
            return Wrap(source, text.GetError());
        }
        auto parsed = ParseObj(text.Value(), ObjOptions{options.obj, options.importVertexColors});
        if (!parsed) {
            return Wrap(source, parsed.GetError());
        }
        obj = std::move(parsed).Value();
    }
    for (std::string& warning : obj.warnings) {
        warnings.Add(std::move(warning));
    }
    model.stats = obj.stats;

    // Material libraries, in declaration order. A library that cannot be used costs its materials
    // (the parts fall back to the default) but never the model.
    std::vector<LoadedLibrary> libraries;
    for (const std::string& name : obj.materialLibraries) {
        auto path = objFile.Sibling(name);
        if (!path) {
            warnings.Add("Material library '" + name + "' is not a valid asset path (" + path.GetError().message
                + "); it was ignored.");
            continue;
        }
        auto text = resolver.ReadTextFile(path.Value(), options.maxMtlBytes);
        if (!text) {
            warnings.Add("Material library '" + path.Value().Display() + "' could not be read ("
                + text.GetError().Describe() + "); its materials are unavailable.");
            continue;
        }
        auto parsed = ParseMtl(text.Value(), options.mtl);
        if (!parsed) {
            warnings.Add("Material library '" + path.Value().Display() + "' is invalid (" + parsed.GetError().message
                + "); its materials are unavailable.");
            continue;
        }
        for (std::string& warning : parsed.Value().warnings) {
            warnings.Add(path.Value().Display() + ": " + std::move(warning));
        }
        libraries.push_back(LoadedLibrary{std::move(path).Value(), std::move(parsed).Value()});
    }

    // First definition of every material name across the libraries.
    struct Definition {
        std::size_t library = 0;
        std::size_t material = 0;
    };
    std::unordered_map<std::string, Definition> definitions;
    for (std::size_t l = 0; l < libraries.size(); ++l) {
        for (std::size_t m = 0; m < libraries[l].library.materials.size(); ++m) {
            definitions.try_emplace(libraries[l].library.materials[m].name, Definition{l, m});
        }
    }

    std::unordered_map<std::string, std::size_t> usedByName; // MTL name -> index in model.materials
    std::optional<std::size_t> defaultIndex;
    std::vector<std::pair<std::string, MaterialUse>> missing; // in order of first use
    const auto defaultMaterial = [&]() -> std::size_t {
        if (!defaultIndex) {
            ModelMaterial material;
            material.name = "default";
            material.isDefault = true;
            model.materials.push_back(std::move(material));
            defaultIndex = model.materials.size() - 1;
        }
        return *defaultIndex;
    };

    for (ObjPart& objPart : obj.parts) {
        if (auto valid = ValidateMeshData(objPart.mesh); !valid) {
            // The parser only produces valid meshes, so this is a bug here and not bad input.
            return MakeError(ErrorCode::Internal, "Model '" + source + "', part '" + PartLabel(objPart.name)
                + "' failed validation after parsing: " + valid.GetError().message);
        }

        ModelPartData part;
        part.name = objPart.name;
        if (options.optimizeMeshes) {
            auto optimized = OptimizeMeshData(objPart.mesh);
            if (!optimized) {
                return Wrap(source, optimized.GetError());
            }
            objPart.mesh = std::move(optimized).Value();
        }
        part.bounds = ComputeBounds(objPart.mesh.vertices);
        part.mesh = std::move(objPart.mesh);

        if (objPart.materialName.empty()) {
            part.materialIndex = defaultMaterial();
        } else if (const auto used = usedByName.find(objPart.materialName); used != usedByName.end()) {
            part.materialIndex = used->second;
        } else if (const auto definition = definitions.find(objPart.materialName); definition != definitions.end()) {
            const LoadedLibrary& library = libraries[definition->second.library];
            const MtlMaterial& source_material = library.library.materials[definition->second.material];
            ModelMaterial material;
            material.name = source_material.name;
            material.diffuse = source_material.diffuse;
            if (!source_material.diffuseTexture.empty()) {
                auto texture = library.path.Sibling(source_material.diffuseTexture);
                if (texture) {
                    material.diffuseTexture = texture.Value().Display();
                } else {
                    warnings.Add("Texture '" + source_material.diffuseTexture + "' of material '" + material.name
                        + "' in '" + library.path.Display() + "' is not a valid asset path ("
                        + texture.GetError().message + "); the material has no texture.");
                }
            }
            model.materials.push_back(std::move(material));
            usedByName.emplace(objPart.materialName, model.materials.size() - 1);
            part.materialIndex = model.materials.size() - 1;
        } else {
            auto entry = std::find_if(missing.begin(), missing.end(),
                [&](const auto& candidate) { return candidate.first == objPart.materialName; });
            if (entry == missing.end()) {
                missing.emplace_back(objPart.materialName, MaterialUse{});
                entry = missing.end() - 1;
            }
            ++entry->second.parts;
            if (entry->second.samples.size() < kMaxNamedParts) {
                entry->second.samples.push_back(PartLabel(objPart.name));
            }
            part.materialIndex = defaultMaterial();
        }
        model.parts.push_back(std::move(part));
    }

    for (const auto& [name, use] : missing) {
        std::string parts;
        for (std::size_t i = 0; i < use.samples.size(); ++i) {
            parts += (i == 0 ? "'" : ", '") + use.samples[i] + "'";
        }
        if (use.parts > use.samples.size()) {
            parts += " and " + std::to_string(use.parts - use.samples.size()) + " more";
        }
        warnings.Add("Material '" + name + "' (used by " + parts + ") is not defined in any loaded material library ("
            + DeclaredLibraries(obj.materialLibraries) + "); the default material is used.");
    }
    warnings.Finish();

    model.bounds = model.parts.front().bounds;
    for (std::size_t i = 1; i < model.parts.size(); ++i) {
        model.bounds = Union(model.bounds, model.parts[i].bounds);
    }
    return model;
}

} // namespace hollow
