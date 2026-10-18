#include "Engine/Assets/AssetResolver.h"

#include <cstdint>
#include <fstream>
#include <iterator>
#include <system_error>

namespace hollow {

Result<AssetResolver> AssetResolver::Create(const std::filesystem::path& root) {
    if (root.empty()) {
        return MakeError(ErrorCode::InvalidArgument, "The asset root path is empty.");
    }
    std::error_code error;
    std::filesystem::path absolute = std::filesystem::absolute(root, error);
    if (error) {
        return MakeError(ErrorCode::IoError, "Cannot make the asset root '" + PathToUtf8(root)
            + "' absolute: " + error.message());
    }
    absolute = absolute.lexically_normal();
    // lexically_normal keeps a trailing separator ("dir/") which would only add noise to messages.
    if (!absolute.has_filename() && absolute.has_parent_path()) {
        absolute = absolute.parent_path();
    }
    const bool isDirectory = std::filesystem::is_directory(absolute, error);
    if (error || !isDirectory) {
        return MakeError(ErrorCode::NotFound, "The asset root '" + PathToUtf8(absolute)
            + "' does not exist or is not a directory.");
    }
    return AssetResolver(std::move(absolute));
}

std::filesystem::path AssetResolver::FilePath(const AssetPath& asset) const {
    return root_ / PathFromUtf8(asset.Display());
}

Result<std::filesystem::path> AssetResolver::ResolveFile(const AssetPath& asset) const {
    std::filesystem::path file = FilePath(asset);
    std::error_code error;
    const auto status = std::filesystem::status(file, error);
    if (error || !std::filesystem::exists(status)) {
        return MakeError(ErrorCode::NotFound, "Asset '" + asset.Display()
            + "' was not found (looked for '" + PathToUtf8(file) + "' below the asset root).");
    }
    if (!std::filesystem::is_regular_file(status)) {
        return MakeError(ErrorCode::InvalidArgument, "Asset '" + asset.Display()
            + "' is not a regular file ('" + PathToUtf8(file) + "').");
    }
    return file;
}

Result<std::string> AssetResolver::ReadTextFile(const AssetPath& asset, std::size_t maxBytes) const {
    auto resolved = ResolveFile(asset);
    if (!resolved) {
        return resolved.GetError();
    }
    const std::filesystem::path& file = resolved.Value();
    std::error_code error;
    const std::uintmax_t size = std::filesystem::file_size(file, error);
    if (error) {
        return MakeError(ErrorCode::IoError, "Cannot query the size of '" + PathToUtf8(file)
            + "': " + error.message());
    }
    if (size > maxBytes) {
        return MakeError(ErrorCode::ResourceLimit, "Asset '" + asset.Display() + "' is "
            + std::to_string(size) + " bytes, which exceeds the " + std::to_string(maxBytes)
            + " byte limit for text assets.");
    }
    std::ifstream stream(file, std::ios::binary);
    if (!stream) {
        return MakeError(ErrorCode::IoError, "Cannot open '" + PathToUtf8(file) + "' for reading.");
    }
    std::string contents(static_cast<std::size_t>(size), '\0');
    stream.read(contents.data(), static_cast<std::streamsize>(contents.size()));
    if (stream.gcount() != static_cast<std::streamsize>(contents.size())) {
        return MakeError(ErrorCode::IoError, "Short read from '" + PathToUtf8(file) + "'.");
    }
    return contents;
}

} // namespace hollow
