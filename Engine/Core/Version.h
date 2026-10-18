#pragma once

#include <string_view>

namespace hollow {

// Single source of truth for the human-readable engine version (window title, logs).
// Keep in sync with project(HollowEngine VERSION 0.0.N) in the root CMakeLists.txt.
inline constexpr std::string_view kEngineName = "Hollow Engine";
inline constexpr std::string_view kEngineVersion = "0.08";

} // namespace hollow
