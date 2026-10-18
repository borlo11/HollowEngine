#pragma once

#include "Engine/Renderer/ColoredVertex.h"

#include <array>
#include <cstdint>

namespace hollow::game {

// Each face lists its corners top-left, top-right, bottom-right, bottom-left as seen from outside
// (clockwise = front face), so one UV set maps the texture upright and unmirrored on every face.
// The vertex colors are a light per-face tint (30 % of the original face colors blended into
// white); they multiply the albedo texture, so every face stays recognizable while a texture
// such as the crate remains clearly readable. The four vertices of a face share one normal, the
// outward unit normal of that face, so the cube keeps hard edges when lit (vertices are not shared
// between faces).
inline constexpr std::array<ColoredVertex, 24> CubeVertices{{
    // Front (-Z).
    {{-0.75f,  0.75f, -0.75f}, {1.00f, 0.88f, 0.75f, 1.0f}, {0.0f, 0.0f}, {0.0f,  0.0f, -1.0f}},
    {{ 0.75f,  0.75f, -0.75f}, {1.00f, 0.88f, 0.75f, 1.0f}, {1.0f, 0.0f}, {0.0f,  0.0f, -1.0f}},
    {{ 0.75f, -0.75f, -0.75f}, {1.00f, 0.88f, 0.75f, 1.0f}, {1.0f, 1.0f}, {0.0f,  0.0f, -1.0f}},
    {{-0.75f, -0.75f, -0.75f}, {1.00f, 0.88f, 0.75f, 1.0f}, {0.0f, 1.0f}, {0.0f,  0.0f, -1.0f}},
    // Back (+Z).
    {{ 0.75f,  0.75f,  0.75f}, {0.75f, 0.91f, 0.97f, 1.0f}, {0.0f, 0.0f}, {0.0f,  0.0f,  1.0f}},
    {{-0.75f,  0.75f,  0.75f}, {0.75f, 0.91f, 0.97f, 1.0f}, {1.0f, 0.0f}, {0.0f,  0.0f,  1.0f}},
    {{-0.75f, -0.75f,  0.75f}, {0.75f, 0.91f, 0.97f, 1.0f}, {1.0f, 1.0f}, {0.0f,  0.0f,  1.0f}},
    {{ 0.75f, -0.75f,  0.75f}, {0.75f, 0.91f, 0.97f, 1.0f}, {0.0f, 1.0f}, {0.0f,  0.0f,  1.0f}},
    // Left (-X).
    {{-0.75f,  0.75f,  0.75f}, {0.95f, 0.78f, 0.76f, 1.0f}, {0.0f, 0.0f}, {-1.0f,  0.0f,  0.0f}},
    {{-0.75f,  0.75f, -0.75f}, {0.95f, 0.78f, 0.76f, 1.0f}, {1.0f, 0.0f}, {-1.0f,  0.0f,  0.0f}},
    {{-0.75f, -0.75f, -0.75f}, {0.95f, 0.78f, 0.76f, 1.0f}, {1.0f, 1.0f}, {-1.0f,  0.0f,  0.0f}},
    {{-0.75f, -0.75f,  0.75f}, {0.95f, 0.78f, 0.76f, 1.0f}, {0.0f, 1.0f}, {-1.0f,  0.0f,  0.0f}},
    // Right (+X).
    {{ 0.75f,  0.75f, -0.75f}, {0.78f, 0.91f, 0.80f, 1.0f}, {0.0f, 0.0f}, {1.0f,  0.0f,  0.0f}},
    {{ 0.75f,  0.75f,  0.75f}, {0.78f, 0.91f, 0.80f, 1.0f}, {1.0f, 0.0f}, {1.0f,  0.0f,  0.0f}},
    {{ 0.75f, -0.75f,  0.75f}, {0.78f, 0.91f, 0.80f, 1.0f}, {1.0f, 1.0f}, {1.0f,  0.0f,  0.0f}},
    {{ 0.75f, -0.75f, -0.75f}, {0.78f, 0.91f, 0.80f, 1.0f}, {0.0f, 1.0f}, {1.0f,  0.0f,  0.0f}},
    // Top (+Y).
    {{-0.75f,  0.75f,  0.75f}, {0.98f, 0.95f, 0.85f, 1.0f}, {0.0f, 0.0f}, {0.0f,  1.0f,  0.0f}},
    {{ 0.75f,  0.75f,  0.75f}, {0.98f, 0.95f, 0.85f, 1.0f}, {1.0f, 0.0f}, {0.0f,  1.0f,  0.0f}},
    {{ 0.75f,  0.75f, -0.75f}, {0.98f, 0.95f, 0.85f, 1.0f}, {1.0f, 1.0f}, {0.0f,  1.0f,  0.0f}},
    {{-0.75f,  0.75f, -0.75f}, {0.98f, 0.95f, 0.85f, 1.0f}, {0.0f, 1.0f}, {0.0f,  1.0f,  0.0f}},
    // Bottom (-Y).
    {{-0.75f, -0.75f, -0.75f}, {0.87f, 0.81f, 0.94f, 1.0f}, {0.0f, 0.0f}, {0.0f, -1.0f,  0.0f}},
    {{ 0.75f, -0.75f, -0.75f}, {0.87f, 0.81f, 0.94f, 1.0f}, {1.0f, 0.0f}, {0.0f, -1.0f,  0.0f}},
    {{ 0.75f, -0.75f,  0.75f}, {0.87f, 0.81f, 0.94f, 1.0f}, {1.0f, 1.0f}, {0.0f, -1.0f,  0.0f}},
    {{-0.75f, -0.75f,  0.75f}, {0.87f, 0.81f, 0.94f, 1.0f}, {0.0f, 1.0f}, {0.0f, -1.0f,  0.0f}}
}};

inline constexpr std::array<std::uint32_t, 36> CubeIndices{{
    0, 1, 2, 0, 2, 3,
    4, 5, 6, 4, 6, 7,
    8, 9, 10, 8, 10, 11,
    12, 13, 14, 12, 14, 15,
    16, 17, 18, 16, 18, 19,
    20, 21, 22, 20, 22, 23
}};

} // namespace hollow::game
