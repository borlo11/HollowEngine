#include "Engine/Assets/AssetManager.h"

#include "Engine/Assets/AssetPath.h"
#include "Engine/Assets/ImageLoader.h"
#include "Engine/Assets/MeshData.h"
#include "Engine/Assets/ModelLoader.h"
#include "Engine/Core/Logger.h"
#include "Engine/Renderer/D3D11Renderer.h"
#include "Engine/Renderer/LightingMath.h"

#include <bit>
#include <cstdint>
#include <exception>
#include <stdexcept>
#include <vector>

namespace hollow {
namespace {

std::string TextureCacheKey(const AssetPath& asset, const TextureOptions& options) {
    std::string key = asset.Key();
    key += options.colorSpace == ColorSpace::Srgb ? "|srgb" : "|linear";
    key += options.generateMips ? "|mips" : "|nomips";
    return key;
}

std::string ModelCacheKey(const AssetPath& asset, const ModelOptions& options) {
    // Everything that changes the GPU objects built from the file is part of the identity.
    std::string key = asset.Key();
    key += "|model|spec=";
    key += std::to_string(std::bit_cast<std::uint32_t>(options.specular.intensity));
    key += ',';
    key += std::to_string(std::bit_cast<std::uint32_t>(options.specular.shininess));
    key += "|filter=" + std::to_string(static_cast<unsigned>(options.sampling.filter));
    key += "|address=" + std::to_string(static_cast<unsigned>(options.sampling.address));
    return key;
}

Result<void> ValidateModelOptions(const ModelOptions& options) {
    if (static_cast<unsigned>(options.sampling.filter) > static_cast<unsigned>(TextureFilter::Anisotropic)
            || static_cast<unsigned>(options.sampling.address) > static_cast<unsigned>(TextureAddress::Clamp)) {
        return MakeError(ErrorCode::InvalidArgument, "Invalid model options: the texture sampling mode is out of range.");
    }
    if (auto specular = ValidateSpecular(options.specular); !specular) {
        return MakeError(ErrorCode::InvalidArgument, "Invalid model options: " + specular.GetError().message);
    }
    return {};
}

} // namespace

AssetManager::AssetManager(Logger& logger, D3D11Renderer& renderer,
        std::optional<AssetResolver> resolver)
    : logger_(logger), renderer_(renderer), resolver_(std::move(resolver)) {}

Error AssetManager::Report(const std::string& failureKey, Error error) {
    // Log each distinct failure once; callers that retry every frame must not flood the log.
    if (reportedFailures_.insert(failureKey).second) {
        logger_.Error("Asset load failed: " + error.Describe());
    }
    return error;
}

Result<TextureHandle> AssetManager::LoadTexture(std::string_view path,
        const TextureOptions& options) {
    auto parsed = AssetPath::Parse(path);
    if (!parsed) {
        return Report("invalid:" + std::string(path), parsed.GetError());
    }
    const AssetPath& asset = parsed.Value();
    const std::string key = TextureCacheKey(asset, options);

    if (TextureHandle cached = textures_.Find(key)) {
        return cached;
    }
    if (!resolver_) {
        return Report(key, MakeError(ErrorCode::NotFound, "Cannot load texture '" + asset.Display()
            + "': no asset root was found next to the executable."));
    }

    auto file = resolver_->ResolveFile(asset);
    if (!file) {
        return Report(key, file.GetError());
    }
    std::error_code timestampError;
    watchedFiles_[key] = std::filesystem::last_write_time(file.Value(), timestampError);
    auto image = LoadImageFile(file.Value());
    if (!image) {
        return Report(key, image.GetError());
    }

    TextureHandle texture;
    try {
        texture = renderer_.CreateTexture(image.Value(), options);
    } catch (const std::exception& error) {
        // The decoded image is valid, so this is a device-level failure (out of memory, device
        // lost). It is recoverable for the caller, who can fall back to another texture.
        return Report(key, MakeError(ErrorCode::DeviceError, "Cannot create the GPU texture for '"
            + asset.Display() + "': " + error.what()));
    }
    textures_.Store(key, texture);
    reportedFailures_.erase(key);
    logger_.Info("Texture loaded: " + asset.Display() + " (" + std::to_string(texture->Width())
        + " x " + std::to_string(texture->Height()) + ", "
        + std::to_string(texture->MipLevels()) + " mips).");
    return texture;
}

TextureHandle AssetManager::LoadTextureOrFallback(std::string_view path,
        const TextureOptions& options) {
    auto loaded = LoadTexture(path, options);
    if (loaded) {
        return std::move(loaded).Value();
    }
    return renderer_.FallbackTexture();
}

Result<ModelHandle> AssetManager::LoadModel(std::string_view path, const ModelOptions& options) {
    auto parsed = AssetPath::Parse(path);
    if (!parsed) {
        return Report("invalid:" + std::string(path), parsed.GetError());
    }
    const AssetPath& asset = parsed.Value();
    const std::string key = ModelCacheKey(asset, options);

    if (ModelHandle cached = models_.Find(key)) {
        return cached;
    }
    if (auto valid = ValidateModelOptions(options); !valid) {
        return Report(key, valid.GetError());
    }
    if (!resolver_) {
        return Report(key, MakeError(ErrorCode::NotFound, "Cannot load model '" + asset.Display()
            + "': no asset root was found next to the executable."));
    }

    // Stage 1, CPU only: read, parse, validate. Nothing has touched Direct3D when this fails.
    auto modelFile = resolver_->ResolveFile(asset);
    if (!modelFile) {
        return Report(key, modelFile.GetError());
    }
    std::error_code modelTimestampError;
    watchedFiles_[key] = std::filesystem::last_write_time(modelFile.Value(), modelTimestampError);
    auto loaded = LoadModelData(*resolver_, asset);
    if (!loaded) {
        return Report(key, loaded.GetError());
    }
    const ModelData& data = loaded.Value();

    // Stage 2, GPU: every resource is held by a handle, so a failure half way releases what was
    // created so far.
    std::vector<MaterialHandle> materials;
    std::vector<ModelPart> parts;
    try {
        materials.reserve(data.materials.size());
        for (const ModelMaterial& material : data.materials) {
            TextureHandle texture;
            if (!material.diffuseTexture.empty()) {
                auto loadedTexture = LoadTexture(material.diffuseTexture);
                if (loadedTexture) {
                    texture = std::move(loadedTexture).Value();
                } else {
                    // The load itself was logged (once) as an error; say what it means for this model.
                    texture = renderer_.FallbackTexture();
                    logger_.Warning("Model '" + asset.Display() + "': the texture '" + material.diffuseTexture
                        + "' of material '" + material.name + "' could not be loaded; the fallback texture is shown.");
                }
            }
            materials.push_back(renderer_.CreateMaterial(
                {material.diffuse[0], material.diffuse[1], material.diffuse[2], 1.0f},
                std::move(texture), options.sampling, options.specular));
        }
        parts.reserve(data.parts.size());
        for (const ModelPartData& part : data.parts) {
            parts.push_back(ModelPart{part.name, renderer_.CreateMesh(part.mesh), materials[part.materialIndex],
                part.bounds});
        }
    } catch (const std::invalid_argument& error) {
        // The CPU data was validated, so a rejected argument here is an engine bug, not bad input.
        return Report(key, MakeError(ErrorCode::Internal, "Cannot create the GPU resources for model '"
            + asset.Display() + "': " + error.what()));
    } catch (const std::exception& error) {
        return Report(key, MakeError(ErrorCode::DeviceError, "Cannot create the GPU resources for model '"
            + asset.Display() + "': " + error.what()));
    }

    auto model = Model::Create(asset.Display(), std::move(parts));
    if (!model) {
        return Report(key, model.GetError());
    }
    for (const std::string& warning : data.warnings) {
        logger_.Warning("Model '" + asset.Display() + "': " + warning);
    }
    models_.Store(key, model.Value());
    reportedFailures_.erase(key);
    logger_.Info("Model loaded: " + asset.Display() + " (" + std::to_string(data.parts.size()) + " "
        + (data.parts.size() == 1 ? "part, " : "parts, ") + std::to_string(data.VertexCount()) + " vertices, "
        + std::to_string(data.TriangleCount()) + " triangles, " + std::to_string(data.materials.size()) + " "
        + (data.materials.size() == 1 ? "material" : "materials") + ").");
    return std::move(model).Value();
}

ModelHandle AssetManager::LoadModelOrFallback(std::string_view path, const ModelOptions& options) {
    auto loaded = LoadModel(path, options);
    if (loaded) {
        return std::move(loaded).Value();
    }
    return FallbackModel();
}

std::size_t AssetManager::PollHotReload() {
    lastReloadedAssets_.clear();
    if (!resolver_) {
        return 0;
    }
    std::vector<std::string> changed;
    for (const auto& [key, previous] : watchedFiles_) {
        const std::size_t separator = key.find('|');
        const std::string assetKey = key.substr(0, separator);
        auto parsed = AssetPath::Parse(assetKey);
        if (!parsed) {
            continue;
        }
        auto file = resolver_->ResolveFile(parsed.Value());
        if (!file) {
            continue;
        }
        std::error_code error;
        const auto current = std::filesystem::last_write_time(file.Value(), error);
        if (!error && current != previous) {
            changed.push_back(key);
        }
    }
    for (const std::string& key : changed) {
        const std::size_t separator = key.find('|');
        const std::string assetKey = key.substr(0, separator);
        if (key.find("|model|") != std::string::npos) {
            models_.InvalidatePrefix(assetKey + "|model|");
        } else {
            textures_.InvalidatePrefix(assetKey);
        }
        watchedFiles_.erase(key);
        lastReloadedAssets_.push_back(assetKey);
    }
    return lastReloadedAssets_.size();
}

const ModelHandle& AssetManager::FallbackModel() {
    if (!fallbackModel_) {
        auto box = MakeBoxMeshData({-0.5f, 0.0f, -0.5f}, {0.5f, 1.0f, 0.5f});
        if (!box) {
            throw std::logic_error("The fallback model geometry is invalid: " + box.GetError().message);
        }
        std::vector<ModelPart> parts;
        parts.push_back(ModelPart{"fallback", renderer_.CreateMesh(box.Value()),
            renderer_.CreateMaterial({1.0f, 1.0f, 1.0f, 1.0f}, renderer_.FallbackTexture()),
            ComputeBounds(box.Value().vertices)});
        auto model = Model::Create("(fallback model)", std::move(parts));
        if (!model) {
            throw std::logic_error("The fallback model is invalid: " + model.GetError().message);
        }
        fallbackModel_ = std::move(model).Value();
    }
    return fallbackModel_;
}

} // namespace hollow
