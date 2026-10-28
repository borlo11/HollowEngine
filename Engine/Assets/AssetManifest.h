#pragma once
#include "Engine/Core/Result.h"
#include <filesystem>
#include <string>
#include <vector>
namespace hollow {
struct AssetManifestEntry { std::string path; std::string type; std::vector<std::string> dependencies; };
class AssetManifest final {
public:
    static Result<AssetManifest> Parse(std::string_view text);
    Result<void> Add(AssetManifestEntry entry);
    [[nodiscard]] const AssetManifestEntry* Find(std::string_view path) const noexcept;
    [[nodiscard]] Result<std::string> Save() const;
private: std::vector<AssetManifestEntry> entries_;
};
}
