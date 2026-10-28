#pragma once
#include <cstdint>
namespace hollow {
struct CollisionFilter {
    std::uint32_t category = 1u;
    std::uint32_t mask = 0xFFFFFFFFu;
};
}
