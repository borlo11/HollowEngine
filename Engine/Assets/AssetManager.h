#pragma once

#include "Engine/Assets/AssetCache.h"
#include "Engine/Assets/AssetResolver.h"
#include "Engine/Core/Result.h"
#include "Engine/Renderer/Lighting.h"
#include "Engine/Renderer/Model.h"
#include "Engine/Renderer/RenderHandles.h"
#include "Engine/Renderer/TextureTypes.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <unordered_map>
#include <filesystem>
#include <vector>

namespace hollow {

class D3D11Renderer;
class Logger;

// What an OBJ/MTL file cannot say about a model's look. MTL highlight properties (Ks, Ns) are not
// imported, so the caller chooses one highlight for every material of the model; the default is
// matte. The options are part of the cache identity: the same file loaded with different options
// gives separate models (and separate GPU meshes).
struct ModelOptions {
    SpecularParams specular{};
    TextureSampling sampling{};
};

// Loads game content from the asset root and shares it: a texture requested twice (under any
// spelling of the same path) is decoded and uploaded once, a model likewise, and the GPU resource
// lives exactly as long as someone holds the handle. Main thread only; the renderer and logger
// must outlive it.
//
// Failure policy: LoadTexture/LoadModel return a Result that names the file and the failing step
// and never throw for bad data. Each distinct failure is also written to the log once.
// LoadTextureOrFallback/LoadModelOrFallback never fail for bad data: they return the engine's
// visible stand-in (a magenta/black checker texture, a checker-textured unit box) after reporting
// the error, so a broken asset is obvious on screen instead of invisible.
class AssetManager final {
public:
    // `resolver` is empty when no asset root could be located; every load then fails with
    // NotFound (and a message saying so) instead of searching elsewhere.
    AssetManager(Logger& logger, D3D11Renderer& renderer, std::optional<AssetResolver> resolver);

    AssetManager(const AssetManager&) = delete;
    AssetManager& operator=(const AssetManager&) = delete;
    AssetManager(AssetManager&&) = delete;
    AssetManager& operator=(AssetManager&&) = delete;

    [[nodiscard]] bool HasAssetRoot() const noexcept { return resolver_.has_value(); }
    [[nodiscard]] const AssetResolver* Resolver() const noexcept {
        return resolver_ ? &*resolver_ : nullptr;
    }

    [[nodiscard]] Result<TextureHandle> LoadTexture(std::string_view path,
        const TextureOptions& options = {});
    [[nodiscard]] TextureHandle LoadTextureOrFallback(std::string_view path,
        const TextureOptions& options = {});

    // Loads an OBJ model (and the MTL libraries and textures it references) and uploads it to the
    // GPU. The CPU data (LoadModelData) is read, parsed and validated completely before the first
    // Direct3D resource is created, so a bad file leaves no partial GPU state. Problems that do not
    // prevent rendering - unsupported properties, a missing material library or material, a texture
    // that fails to load (it is replaced by the fallback texture) - are logged as warnings.
    // Fails with InvalidArgument for invalid options, NotFound/IoError/Unsupported/CorruptData/
    // ResourceLimit for the file, DeviceError when Direct3D rejects a resource.
    [[nodiscard]] Result<ModelHandle> LoadModel(std::string_view path, const ModelOptions& options = {});
    [[nodiscard]] ModelHandle LoadModelOrFallback(std::string_view path, const ModelOptions& options = {});
    // The stand-in model: a unit box (1 x 1 x 1, base on y = 0, centered on x and z) with the
    // fallback texture. Created on first use; throws only if Direct3D cannot create it.
    [[nodiscard]] const ModelHandle& FallbackModel();

    // Textures and models currently alive and reachable through the caches.
    [[nodiscard]] std::size_t LiveTextureCount() const noexcept { return textures_.LiveCount(); }
    [[nodiscard]] std::size_t LiveModelCount() const noexcept { return models_.LiveCount(); }
    // Forgets cache entries whose assets have been released; returns how many.
    std::size_t PruneReleasedAssets() { return textures_.Prune() + models_.Prune(); }

    // Polls files loaded through this manager. Changed files are invalidated without touching
    // existing handles; callers can request the asset again and atomically replace scene handles.
    [[nodiscard]] std::size_t PollHotReload();
    [[nodiscard]] const std::vector<std::string>& LastReloadedAssets() const noexcept {
        return lastReloadedAssets_;
    }

private:
    [[nodiscard]] Error Report(const std::string& failureKey, Error error);

    Logger& logger_;
    D3D11Renderer& renderer_;
    std::optional<AssetResolver> resolver_;
    AssetCache<Texture> textures_;
    AssetCache<Model> models_;
    ModelHandle fallbackModel_;
    std::unordered_set<std::string> reportedFailures_;
    std::unordered_map<std::string, std::filesystem::file_time_type> watchedFiles_;
    std::vector<std::string> lastReloadedAssets_;
};

} // namespace hollow
