#pragma once

#include "Engine/Assets/AssetResolver.h"
#include "Engine/Core/Result.h"

#include <filesystem>

namespace hollow {

// Directory containing the running executable (Windows only), independent of the working
// directory the process was started from.
[[nodiscard]] Result<std::filesystem::path> ExecutableDirectory();

// The asset root of a built game: "<executable directory>/Assets". CMake copies the repository's
// Assets/ folder there after every build, so the engine finds its content no matter where it is
// launched from or whether the build tree has been moved.
[[nodiscard]] Result<AssetResolver> LocateAssetRoot();

} // namespace hollow
