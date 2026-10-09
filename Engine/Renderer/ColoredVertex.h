#pragma once

#include <array>

namespace hollow {

struct ColoredVertex {
    std::array<float, 3> position;
    std::array<float, 4> color;
    std::array<float, 2> uv{0.0f, 0.0f};
};

} // namespace hollow
