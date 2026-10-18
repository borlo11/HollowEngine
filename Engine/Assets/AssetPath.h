#pragma once

#include "Engine/Core/Result.h"

#include <filesystem>
#include <string>
#include <string_view>

namespace hollow {

// A validated, normalized path *relative to the asset root* (for example "Textures/Brick.PNG").
//
// Normalization rules (documented in README.md):
//  * '\' and '/' are both separators; the stored form always uses '/'.
//  * Empty segments and "." segments are removed; ".." removes the previous segment.
//  * A path may never leave the asset root: absolute paths ("/x", "C:/x", "\\server\share"),
//    drive/stream colons, leading ".." and paths that normalize to nothing are rejected.
//  * Control characters, the Windows-reserved characters < > " | ? * and segments that end with
//    '.' or ' ' (which Windows silently strips, so they would alias other files) are rejected.
//  * The cache Key() is the same path folded to lower-case ASCII, so "Textures/A.png" and
//    "textures\.\a.PNG" name the same asset. Non-ASCII characters are not case-folded.
class AssetPath final {
public:
    [[nodiscard]] static Result<AssetPath> Parse(std::string_view text);

    // Original-case normalized path, used to open the file and in messages.
    [[nodiscard]] const std::string& Display() const noexcept { return display_; }
    // Lower-case ASCII normalized path, used as the cache identity.
    [[nodiscard]] const std::string& Key() const noexcept { return key_; }
    // Lower-case extension including the dot ("" when the file name has none).
    [[nodiscard]] std::string Extension() const;
    // Directory part ("" for a top-level file), without a trailing '/'.
    [[nodiscard]] std::string Directory() const;
    // Resolves `reference` relative to this asset's directory (used by MTL texture references).
    // The result is validated like any other asset path and cannot escape the root.
    [[nodiscard]] Result<AssetPath> Sibling(std::string_view reference) const;

    [[nodiscard]] friend bool operator==(const AssetPath& a, const AssetPath& b) noexcept {
        return a.key_ == b.key_;
    }

private:
    AssetPath(std::string display, std::string key)
        : display_(std::move(display)), key_(std::move(key)) {}

    std::string display_;
    std::string key_;
};

// UTF-8 <-> std::filesystem::path without going through the ANSI code page.
[[nodiscard]] std::filesystem::path PathFromUtf8(std::string_view utf8);
[[nodiscard]] std::string PathToUtf8(const std::filesystem::path& path);

} // namespace hollow
