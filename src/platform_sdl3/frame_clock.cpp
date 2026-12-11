#include "frame_clock.hpp"

#include <SDL3/SDL.h>

namespace platform_sdl3 {

namespace {

// 1ULL is the minimum positive nanosecond step preventing infinite subtraction loops in advance().
constexpr std::uint64_t kMinStepNs{1ULL};

// 1U ensures advance() can always consume at least one step when enough time has accumulated.
constexpr std::uint32_t kMinStepsPerFrame{1U};

// 1.0e9F converts integer nanosecond durations into single-precision seconds.
constexpr float kNanosecondsPerSecond{1.0e9F};

}  // namespace

/**
 * @brief Constructs a FrameClock with validated step size, delta clamp, and per-frame step cap.
 *
 * @param step_ns Fixed duration of one simulation tick in nanoseconds (clamped to >= 1ULL).
 * @param max_delta_ns Maximum elapsed delta accepted from a single frame in nanoseconds.
 * @param max_steps_per_frame Maximum simulation ticks emitted per advance() (clamped to >= 1U).
 */
FrameClock::FrameClock(
    const std::uint64_t step_ns,
    const std::uint64_t max_delta_ns,
    const std::uint32_t max_steps_per_frame) noexcept
    : step_ns_{(step_ns < kMinStepNs) ? kMinStepNs : step_ns},
      max_delta_ns_{max_delta_ns},
      max_steps_per_frame_{
          (max_steps_per_frame < kMinStepsPerFrame) ? kMinStepsPerFrame : max_steps_per_frame} {}

/**
 * @brief Resets the baseline timestamp and clears any accumulated fractional time.
 *
 * @param start_ns Monotonic starting timestamp in nanoseconds.
 */
void FrameClock::reset(const std::uint64_t start_ns) noexcept {
    // Anchor subsequent deltas to start_ns and discard any prior fractional remainder.
    last_ns_ = start_ns;
    accumulator_ns_ = 0ULL;
}

/**
 * @brief Advances the clock to now_ns and computes how many fixed steps should run.
 *
 * @param now_ns Current monotonic timestamp in nanoseconds.
 * @return Number of whole simulation steps to execute, bounded by [0, max_steps_per_frame_].
 */
std::uint32_t FrameClock::advance(const std::uint64_t now_ns) noexcept {
    // Compute a safe non-negative delta; ignore backward timestamps to avoid unsigned underflow.
    std::uint64_t delta_ns{0ULL};
    if (now_ns >= last_ns_) {
        delta_ns = now_ns - last_ns_;
        last_ns_ = now_ns;
    }

    // Clamp single-frame hitches to max_delta_ns_ before adding to the accumulator.
    if (delta_ns > max_delta_ns_) {
        delta_ns = max_delta_ns_;
    }

    // Accumulate elapsed nanoseconds and consume whole fixed steps up to the per-frame cap.
    accumulator_ns_ += delta_ns;
    std::uint32_t steps{0U};
    while ((accumulator_ns_ >= step_ns_) && (steps < max_steps_per_frame_)) {
        accumulator_ns_ -= step_ns_;
        ++steps;
    }

    // Cap residual accumulator after stepping so repeated hitches cannot build unbounded backlog.
    if (accumulator_ns_ > max_delta_ns_) {
        accumulator_ns_ = max_delta_ns_;
    }

    return steps;
}

/**
 * @brief Returns the unconsumed residual time remaining in the accumulator.
 *
 * @return Residual accumulated time in nanoseconds.
 */
std::uint64_t FrameClock::accumulator_ns() const noexcept {
    return accumulator_ns_;
}

/**
 * @brief Returns the configured fixed simulation step duration expressed in seconds.
 *
 * @return Fixed step duration as a single-precision float (step_ns_ / 1e9F).
 */
float FrameClock::fixed_dt_seconds() const noexcept {
    return static_cast<float>(step_ns_) / kNanosecondsPerSecond;
}

/**
 * @brief Reads the current monotonic SDL3 timestamp in nanoseconds.
 *
 * @return Monotonic nanosecond counter returned by SDL_GetTicksNS().
 */
std::uint64_t FrameClock::now_ns() noexcept {
    return SDL_GetTicksNS();
}

}  // namespace platform_sdl3
