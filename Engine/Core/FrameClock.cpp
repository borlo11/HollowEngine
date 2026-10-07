#include "Engine/Core/FrameClock.h"

namespace hollow {

void FrameClock::Reset() {
    previous_ = Clock::now();
}

double FrameClock::Tick() {
    const auto now = Clock::now();
    const double seconds = std::chrono::duration<double>(now - previous_).count();
    previous_ = now;
    return seconds;
}

} // namespace hollow
