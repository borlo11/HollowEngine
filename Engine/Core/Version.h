#pragma once

#include <string_view>

namespace hollow {

// Single source of truth for the human-readable engine version (window title, logs).
// Keep in sync with project(HollowEngine VERSION 1.1.0) in the root CMakeLists.txt.
// Historical display convention is major + two-digit minor, not SemVer notation.
inline constexpr int kEngineMajor = 1;
inline constexpr int kEngineMinor = 1;
inline constexpr std::string_view kEngineName = "Hollow Engine";
inline constexpr std::string_view kEngineVersion = "1.01";

} // namespace hollow
