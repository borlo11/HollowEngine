#pragma once

#include "Engine/Assets/AssetPath.h"
#include "Engine/Core/Result.h"

#include <cstddef>
#include <filesystem>
#include <string>

namespace hollow {

// Maps validated AssetPath values onto files below one asset root directory. The root is fixed
// at construction, so lookups never depend on the process working directory.
class AssetResolver final {
public:
    // The root must exist and be a directory. It is made absolute once, here.
    [[nodiscard]] static Result<AssetResolver> Create(const std::filesystem::path& root);

    [[nodiscard]] const std::filesystem::path& Root() const noexcept { return root_; }
    // Location the asset would have, whether or not the file exists.
    [[nodiscard]] std::filesystem::path FilePath(const AssetPath& asset) const;
    // Location of an existing regular file, or a NotFound/IoError describing where it looked.
    [[nodiscard]] Result<std::filesystem::path> ResolveFile(const AssetPath& asset) const;
    // Whole-file text read (used for OBJ/MTL). Files larger than maxBytes are rejected.
    [[nodiscard]] Result<std::string> ReadTextFile(const AssetPath& asset, std::size_t maxBytes) const;

private:
    explicit AssetResolver(std::filesystem::path root) : root_(std::move(root)) {}

    std::filesystem::path root_;
};

} // namespace hollow
