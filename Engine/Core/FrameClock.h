#pragma once

#include <chrono>

namespace hollow {

class FrameClock {
public:
    void Reset();
    [[nodiscard]] double Tick();

private:
    using Clock = std::chrono::steady_clock;
    Clock::time_point previous_ = Clock::now();
};

} // namespace hollow
