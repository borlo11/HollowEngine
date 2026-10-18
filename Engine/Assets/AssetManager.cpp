#include "Engine/Assets/AssetManager.h"

#include "Engine/Assets/AssetPath.h"
#include "Engine/Assets/ImageLoader.h"
#include "Engine/Core/Logger.h"
#include "Engine/Renderer/D3D11Renderer.h"

#include <exception>

namespace hollow {
namespace {

std::string TextureCacheKey(const AssetPath& asset, const TextureOptions& options) {
    std::string key = asset.Key();
    key += options.colorSpace == ColorSpace::Srgb ? "|srgb" : "|linear";
    key += options.generateMips ? "|mips" : "|nomips";
    return key;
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

} // namespace hollow
