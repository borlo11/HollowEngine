#pragma once

#include <string_view>

namespace hollow::game {

// Game releases are tracked independently from engine API and save-format versions.
// 1.02 refines the town's architecture, streetscape and exploration landmarks.
// The engine API and version-1 save format are unchanged; this remains a prototype.
inline constexpr std::string_view kAshValleyVersion = "1.02";
inline constexpr std::string_view kAshValleyVersionLabel = "1.02-dev";

} // namespace hollow::game
