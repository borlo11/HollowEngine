#include "Engine/Assets/AssetLocator.h"

#include <windows.h>

#include <string>

namespace hollow {

Result<std::filesystem::path> ExecutableDirectory() {
    std::wstring buffer(260, L'\0');
    for (int attempt = 0; attempt < 8; ++attempt) {
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(),
            static_cast<DWORD>(buffer.size()));
        if (length == 0) {
            return MakeError(ErrorCode::IoError, "GetModuleFileNameW failed (Win32 error "
                + std::to_string(GetLastError()) + ").");
        }
        if (length < buffer.size()) {
            buffer.resize(length);
            return std::filesystem::path(buffer).parent_path();
        }
        // Truncated: the path is longer than the buffer. Grow and retry.
        buffer.resize(buffer.size() * 2);
    }
    return MakeError(ErrorCode::IoError, "The executable path is too long to read.");
}

Result<AssetResolver> LocateAssetRoot() {
    auto directory = ExecutableDirectory();
    if (!directory) {
        return directory.GetError();
    }
    return AssetResolver::Create(directory.Value() / "Assets");
}

} // namespace hollow
