#ifndef FANT_GAME_PLATFORM_SDL3_FRAME_CLOCK_HPP
#define FANT_GAME_PLATFORM_SDL3_FRAME_CLOCK_HPP

#include <cstdint>

namespace platform_sdl3 {

// 16,666,667 ns is round(1e9 / 60), matching a deterministic 60 Hz simulation step
// and aligning with game_core::kFixedTimestepSeconds (1.0F / 60.0F).
inline constexpr std::uint64_t kDefaultStepNs{16666667ULL};

// 250,000,000 ns (250 ms) caps single-frame elapsed time to match game_core::kMaxDeltaSeconds
// and prevent a spiral of death after debugger pauses or OS stalls.
inline constexpr std::uint64_t kMaxFrameDeltaNs{250000000ULL};

// 5U caps catch-up ticks to ~83.3 ms simulated per rendered frame so slow frames cannot
// starve rendering or trap the loop in unbounded simulation catch-up.
inline constexpr std::uint32_t kMaxStepsPerFrame{5U};

/**
 * @brief Fixed-timestep nanosecond accumulator driving deterministic simulation ticks.
 *
 * Converts variable host frame intervals into bounded whole steps of step_ns_ while
 * preventing unsigned underflow on non-monotonic clocks and bounding hitch catch-up.
 */
class FrameClock {
public:
    /**
     * @brief Constructs a FrameClock with validated step size, delta clamp, and per-frame step cap.
     *
     * Clamps step_ns to at least 1ULL and max_steps_per_frame to at least 1U so advance()
     * always terminates in bounded iterations.
     *
     * @param step_ns Fixed duration of one simulation tick in nanoseconds.
     * @param max_delta_ns Maximum elapsed delta accepted from a single frame in nanoseconds.
     * @param max_steps_per_frame Maximum number of simulation ticks emitted per advance() call.
     */
    explicit FrameClock(
        std::uint64_t step_ns = kDefaultStepNs,
        std::uint64_t max_delta_ns = kMaxFrameDeltaNs,
        std::uint32_t max_steps_per_frame = kMaxStepsPerFrame) noexcept;

    /**
     * @brief Resets the baseline timestamp and clears any accumulated fractional time.
     *
     * @param start_ns Monotonic starting timestamp in nanoseconds.
     */
    void reset(std::uint64_t start_ns) noexcept;

    /**
     * @brief Advances the clock to now_ns and computes how many fixed steps should run.
     *
     * @param now_ns Current monotonic timestamp in nanoseconds.
     * @return Number of whole simulation steps to execute, bounded by [0, max_steps_per_frame_].
     */
    [[nodiscard]] std::uint32_t advance(std::uint64_t now_ns) noexcept;

    /**
     * @brief Returns the unconsumed residual time remaining in the accumulator.
     *
     * @return Residual accumulated time in nanoseconds.
     */
    [[nodiscard]] std::uint64_t accumulator_ns() const noexcept;

    /**
     * @brief Returns the configured fixed simulation step duration expressed in seconds.
     *
     * @return Fixed step duration as a single-precision float (step_ns_ / 1e9F).
     */
    [[nodiscard]] float fixed_dt_seconds() const noexcept;

    /**
     * @brief Reads the current monotonic SDL3 timestamp in nanoseconds.
     *
     * @return Monotonic nanosecond counter returned by SDL_GetTicksNS().
     */
    [[nodiscard]] static std::uint64_t now_ns() noexcept;

private:
    std::uint64_t step_ns_{kDefaultStepNs};               ///< Nanoseconds per fixed simulation tick.
    std::uint64_t max_delta_ns_{kMaxFrameDeltaNs};        ///< Maximum clamped frame delta and backlog cap.
    std::uint32_t max_steps_per_frame_{kMaxStepsPerFrame}; ///< Upper bound on ticks consumed per frame.
    std::uint64_t last_ns_{0ULL};                         ///< Previous accepted monotonic timestamp.
    std::uint64_t accumulator_ns_{0ULL};                  ///< Unconsumed time carried between frames.
};

}  // namespace platform_sdl3

#endif  // FANT_GAME_PLATFORM_SDL3_FRAME_CLOCK_HPP
