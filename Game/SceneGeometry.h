#pragma once

#include "Engine/Renderer/ColoredVertex.h"

#include <array>
#include <cstdint>

namespace hollow::game {

inline constexpr std::array<ColoredVertex, 4> GroundVertices{{
    {{-50.0f, 0.0f, -50.0f}, {0.24f, 0.48f, 0.24f, 1.0f}},
    {{-50.0f, 0.0f,  50.0f}, {0.24f, 0.48f, 0.24f, 1.0f}},
    {{ 50.0f, 0.0f,  50.0f}, {0.24f, 0.48f, 0.24f, 1.0f}},
    {{ 50.0f, 0.0f, -50.0f}, {0.24f, 0.48f, 0.24f, 1.0f}}
}};

inline constexpr std::array<std::uint32_t, 6> GroundIndices{{0, 1, 2, 0, 2, 3}};

} // namespace hollow::game
