#include "Engine/Physics/FixedStep.h"

#include <cmath>
#include <stdexcept>
#include <string>

namespace hollow {

FixedStepAccumulator::FixedStepAccumulator(double stepSeconds, int maxStepsPerFrame)
    : stepSeconds_(stepSeconds), maxSteps_(maxStepsPerFrame) {
    if (!(stepSeconds >= kMinStepSeconds && stepSeconds <= kMaxStepSeconds)) { // false for NaN
        throw std::invalid_argument("The fixed physics step must be between 1 ms and 100 ms.");
    }
    if (maxStepsPerFrame < 1 || maxStepsPerFrame > kMaxStepsLimit) {
        throw std::invalid_argument("The physics step limit per frame must be between 1 and "
            + std::to_string(kMaxStepsLimit) + ".");
    }
}

Result<FixedStepAccumulator::Plan> FixedStepAccumulator::Accumulate(double elapsedSeconds) {
    if (!std::isfinite(elapsedSeconds) || elapsedSeconds < 0.0) {
        return MakeError(ErrorCode::InvalidArgument, "Elapsed time must be finite and not negative.");
    }
    if (elapsedSeconds > kMaxElapsedSeconds) {
        return MakeError(ErrorCode::OutOfRange, "Elapsed time is implausibly large.");
    }

    accumulator_ += elapsedSeconds;
    Plan plan;
    while (plan.steps < maxSteps_ && accumulator_ >= stepSeconds_) {
        accumulator_ -= stepSeconds_;
        ++plan.steps;
    }
    if (accumulator_ >= stepSeconds_) {
        const double remainder = std::fmod(accumulator_, stepSeconds_);
        plan.discardedSeconds = accumulator_ - remainder;
        accumulator_ = remainder;
    }
    return plan;
}

} // namespace hollow
