#pragma once

#include "Engine/Renderer/ColoredVertex.h"

#include <array>
#include <cstdint>

namespace hollow::game {

// The ground is 100 x 100 units and its texture repeats every 4 units, so UVs run 0..25. The
// corners are listed bottom-left, top-left, top-right, bottom-right as seen from above with +Z
// pointing up the screen (clockwise = front face), and the UVs follow the same orientation. All
// four vertices carry the upward normal (0, 1, 0).
inline constexpr float GroundTextureRepeat = 25.0f;

inline constexpr std::array<ColoredVertex, 4> GroundVertices{{
    {{-50.0f, 0.0f, -50.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, {0.0f, GroundTextureRepeat}, {0.0f, 1.0f, 0.0f}},
    {{-50.0f, 0.0f,  50.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, {0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},
    {{ 50.0f, 0.0f,  50.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, {GroundTextureRepeat, 0.0f}, {0.0f, 1.0f, 0.0f}},
    {{ 50.0f, 0.0f, -50.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, {GroundTextureRepeat, GroundTextureRepeat}, {0.0f, 1.0f, 0.0f}}
}};

inline constexpr std::array<std::uint32_t, 6> GroundIndices{{0, 1, 2, 0, 2, 3}};

} // namespace hollow::game
