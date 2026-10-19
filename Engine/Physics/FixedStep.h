#pragma once

#include "Engine/Core/Result.h"

namespace hollow {

// Turns variable frame times into a whole number of fixed simulation steps.
//
// Each frame the elapsed real time is added to an accumulator; as long as it holds at least one
// step, one step is granted and subtracted, up to `maxStepsPerFrame`. The elapsed time is added
// exactly as measured - it is never clamped or scaled - so the simulation advances by exactly the
// time the clock reported, in whole steps, with the fractional remainder carried to the next frame.
//
// Policy for the excess (frames longer than maxStepsPerFrame steps, after a stall or a debugger
// break): the whole steps that did not fit are DISCARDED, not carried over - the simulation falls
// behind real time instead of spiralling into ever longer catch-up frames - and the discarded
// duration is returned so that the caller can count and report it. The fractional remainder (less
// than one step) is kept. There is no loop whose length depends on the elapsed time: at most
// maxStepsPerFrame iterations run per call, whatever the input.
class FixedStepAccumulator {
public:
    static constexpr double kMinStepSeconds = 1.0e-3;
    static constexpr double kMaxStepSeconds = 0.1;
    static constexpr int kMaxStepsLimit = 100;
    static constexpr double kMaxElapsedSeconds = 1.0e9;

    // Throws std::invalid_argument for a step outside [kMinStepSeconds, kMaxStepSeconds] or a step
    // limit outside [1, kMaxStepsLimit].
    FixedStepAccumulator(double stepSeconds, int maxStepsPerFrame);

    struct Plan {
        int steps = 0;                    // whole fixed steps to simulate now
        double discardedSeconds = 0.0;    // time dropped because steps exceeded the per-frame limit
    };

    // Adds `elapsedSeconds` (finite, >= 0, <= kMaxElapsedSeconds, else InvalidArgument/OutOfRange with
    // the state untouched) and returns how many steps to run.
    [[nodiscard]] Result<Plan> Accumulate(double elapsedSeconds);

    [[nodiscard]] double StepSeconds() const noexcept { return stepSeconds_; }
    [[nodiscard]] int MaxStepsPerFrame() const noexcept { return maxSteps_; }
    // Time carried over to the next frame, always in [0, StepSeconds()).
    [[nodiscard]] double RemainderSeconds() const noexcept { return accumulator_; }
    // RemainderSeconds() / StepSeconds(): how far the next, not yet simulated step has progressed.
    // Rendering does not interpolate with it (see the physics notes in the README); it is exposed
    // for callers that want to.
    [[nodiscard]] double Alpha() const noexcept { return accumulator_ / stepSeconds_; }

private:
    double stepSeconds_;
    int maxSteps_;
    double accumulator_ = 0.0;
};

} // namespace hollow
