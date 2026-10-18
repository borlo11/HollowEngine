#pragma once

#include "Engine/Assets/AssetCache.h"
#include "Engine/Assets/AssetResolver.h"
#include "Engine/Core/Result.h"
#include "Engine/Renderer/RenderHandles.h"
#include "Engine/Renderer/TextureTypes.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>

namespace hollow {

class D3D11Renderer;
class Logger;

// Loads game content from the asset root and shares it: a texture requested twice (under any
// spelling of the same path) is decoded and uploaded once, and the GPU resource lives exactly as
// long as someone holds the handle. Main thread only; the renderer and logger must outlive it.
//
// Failure policy: LoadTexture returns a Result that names the file and the failing step and
// never throws for bad data. Each distinct failure is also written to the log once.
// LoadTextureOrFallback never fails: it returns the renderer's visible "missing texture" image
// after reporting the error, so a broken asset is obvious on screen instead of invisible.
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

    // Textures currently alive and reachable through the cache.
    [[nodiscard]] std::size_t LiveTextureCount() const noexcept { return textures_.LiveCount(); }
    // Forgets cache entries whose textures have been released; returns how many.
    std::size_t PruneReleasedAssets() { return textures_.Prune(); }

private:
    [[nodiscard]] Error Report(const std::string& failureKey, Error error);

    Logger& logger_;
    D3D11Renderer& renderer_;
    std::optional<AssetResolver> resolver_;
    AssetCache<Texture> textures_;
    std::unordered_set<std::string> reportedFailures_;
};

} // namespace hollow
