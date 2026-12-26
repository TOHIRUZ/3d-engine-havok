#pragma once

#include <algorithm>

namespace engine {

// Turns variable frame times into whole simulation steps of equal length.
class FixedTimestep {
public:
    explicit FixedTimestep(double step, int maxStepsPerFrame = 8) : step_(step), maxSteps_(maxStepsPerFrame) {}

    // Returns how many steps to simulate now. Time beyond maxStepsPerFrame is dropped, so a
    // long stall slows the simulation down instead of making the next frames slower still.
    int advance(double frameTime) {
        accumulator_ += std::max(frameTime, 0.0);
        // The tolerance keeps rounding from postponing a step that is due.
        int steps = static_cast<int>(std::min(accumulator_ / step_ + 1e-6, maxSteps_ + 1.0));
        if (steps > maxSteps_) {
            steps = maxSteps_;
            accumulator_ = 0.0;
        } else {
            accumulator_ = std::max(accumulator_ - steps * step_, 0.0);
        }
        return steps;
    }

    // Position between the last two steps, 0 to 1, for interpolated rendering.
    float alpha() const { return static_cast<float>(std::min(accumulator_ / step_, 1.0)); }
    float step() const { return static_cast<float>(step_); }

private:
    double step_;
    int maxSteps_;
    double accumulator_ = 0.0;
};

} // namespace engine
