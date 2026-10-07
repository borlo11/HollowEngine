#pragma once

#include <array>

namespace hollow {

struct ColoredVertex {
    std::array<float, 3> position;
    std::array<float, 4> color;
};

} // namespace hollow
