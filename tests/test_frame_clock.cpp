#include "frame_clock.hpp"

#include "types.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>

namespace {

// 1.0e-6F verifies float step conversion matches game_core::kFixedTimestepSeconds cleanly.
constexpr float kDtTolerance{1.0e-6F};

// 1,000,000,000 ns (1 s) is a non-zero starting baseline so backward-timestamp tests can subtract.
constexpr std::uint64_t kBaseStartNs{1000000000ULL};

/**
 * @brief Checks whether two single-precision floats agree within an absolute tolerance.
 *
 * @param lhs First value to compare.
 * @param rhs Second value to compare.
 * @param tolerance Maximum allowed absolute difference.
 * @return true if |lhs - rhs| <= tolerance; false otherwise.
 */
[[nodiscard]] bool nearly_equal(const float lhs, const float rhs, const float tolerance) noexcept {
    return std::fabs(lhs - rhs) <= tolerance;
}

/**
 * @brief Evaluates a test assertion and prints a failure diagnostic to stderr when false.
 *
 * @param condition Assertion result to verify.
 * @param message Human-readable diagnostic logged if condition is false.
 * @return The evaluated condition value.
 */
[[nodiscard]] bool check(const bool condition, const char* const message) noexcept {
    // Log failures immediately so CTest output pinpoints the exact failing assertion.
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

/**
 * @brief Verifies sub-step accumulation and two half-step advances summing to 1 tick.
 *
 * @return true if sub-step and half-step assertions pass; false otherwise.
 */
[[nodiscard]] bool test_substep_and_halfstep_accumulation() noexcept {
    bool ok{true};

    // 5,000,000 ns (5 ms) is strictly below one 60 Hz step (~16.67 ms).
    constexpr std::uint64_t kSubStepNs{5000000ULL};

    // Verify a single sub-step delta returns 0 ticks and preserves elapsed time in accumulator.
    platform_sdl3::FrameClock clock{};
    clock.reset(kBaseStartNs);
    const std::uint32_t sub_steps{clock.advance(kBaseStartNs + kSubStepNs)};
    ok = check(sub_steps == 0U, "Sub-step delta returns 0 ticks") && ok;
    ok = check(
             clock.accumulator_ns() == kSubStepNs,
             "Sub-step delta preserves elapsed time in accumulator_ns()") &&
         ok;

    // Split one full step into two complementary halves summing to exact kDefaultStepNs.
    constexpr std::uint64_t kFirstHalfNs{platform_sdl3::kDefaultStepNs / 2ULL};
    constexpr std::uint64_t kSecondHalfNs{platform_sdl3::kDefaultStepNs - kFirstHalfNs};
    clock.reset(kBaseStartNs);
    const std::uint32_t first_steps{clock.advance(kBaseStartNs + kFirstHalfNs)};
    const std::uint32_t second_steps{
        clock.advance(kBaseStartNs + kFirstHalfNs + kSecondHalfNs)};
    ok = check(first_steps == 0U, "First half-step returns 0 ticks") && ok;
    ok = check(second_steps == 1U, "Second half-step completes and returns exactly 1 tick") && ok;
    ok = check(
             clock.accumulator_ns() == 0ULL,
             "Accumulator resets to 0 after two exact complementary half-steps") &&
         ok;

    return ok;
}

/**
 * @brief Verifies advancing by 2.5 steps emits 2 ticks and retains the 0.5-step remainder.
 *
 * @return true if multi-step count and remainder assertions pass; false otherwise.
 */
[[nodiscard]] bool test_fractional_multi_step() noexcept {
    bool ok{true};

    // 2 whole steps plus half a step exercises multi-tick consumption with remainder retention.
    constexpr std::uint64_t kHalfStepNs{platform_sdl3::kDefaultStepNs / 2ULL};
    constexpr std::uint64_t kTwoAndHalfStepsNs{(2ULL * platform_sdl3::kDefaultStepNs) + kHalfStepNs};

    platform_sdl3::FrameClock clock{};
    clock.reset(kBaseStartNs);
    const std::uint32_t steps{clock.advance(kBaseStartNs + kTwoAndHalfStepsNs)};
    ok = check(steps == 2U, "Advancing by 2.5 * kDefaultStepNs triggers 2 ticks") && ok;
    ok = check(
             clock.accumulator_ns() == kHalfStepNs,
             "Advancing by 2.5 * kDefaultStepNs retains 0.5 * kDefaultStepNs remainder") &&
         ok;

    return ok;
}

/**
 * @brief Verifies huge 5-second hitches clamp steps to kMaxStepsPerFrame and cap residual backlog.
 *
 * @return true if hitch clamping and backlog-cap assertions pass; false otherwise.
 */
[[nodiscard]] bool test_huge_hitch_clamping() noexcept {
    bool ok{true};

    // 5,000,000,000 ns (5 seconds) simulates a severe OS hitch or debugger pause per Issue #7.
    constexpr std::uint64_t kFiveSecondHitchNs{5000000000ULL};

    platform_sdl3::FrameClock clock{};
    clock.reset(kBaseStartNs);

    // First 5-second hitch must be clamped and emit at most kMaxStepsPerFrame ticks.
    const std::uint64_t first_hitch_time{kBaseStartNs + kFiveSecondHitchNs};
    const std::uint32_t first_steps{clock.advance(first_hitch_time)};
    ok = check(
             first_steps == platform_sdl3::kMaxStepsPerFrame,
             "5-second hitch clamps to kMaxStepsPerFrame ticks") &&
         ok;
    ok = check(
             clock.accumulator_ns() <= platform_sdl3::kMaxFrameDeltaNs,
             "Accumulator stays <= kMaxFrameDeltaNs after first hitch") &&
         ok;

    // A second back-to-back 5-second hitch verifies residual accumulator cannot grow past clamp.
    const std::uint64_t second_hitch_time{first_hitch_time + kFiveSecondHitchNs};
    const std::uint32_t second_steps{clock.advance(second_hitch_time)};
    ok = check(
             second_steps == platform_sdl3::kMaxStepsPerFrame,
             "Repeated 5-second hitch clamps to kMaxStepsPerFrame ticks") &&
         ok;
    ok = check(
             clock.accumulator_ns() <= platform_sdl3::kMaxFrameDeltaNs,
             "Residual accumulator is capped at kMaxFrameDeltaNs to prevent runaway backlog") &&
         ok;

    return ok;
}

/**
 * @brief Verifies non-monotonic timestamps (now_ns < last_ns) yield 0 ticks without underflow.
 *
 * @return true if backward-timestamp guard assertions pass; false otherwise.
 */
[[nodiscard]] bool test_non_monotonic_timestamp() noexcept {
    bool ok{true};

    // 100,000,000 ns (100 ms) backward step tests unsigned underflow protection cleanly.
    constexpr std::uint64_t kBackwardOffsetNs{100000000ULL};
    // 1,000,000 ns (1 ms) pre-existing remainder verifies backward advance does not corrupt state.
    constexpr std::uint64_t kPreExistingRemainderNs{1000000ULL};

    platform_sdl3::FrameClock clock{};
    clock.reset(kBaseStartNs);
    const std::uint32_t prep_steps{clock.advance(kBaseStartNs + kPreExistingRemainderNs)};
    ok = check(prep_steps == 0U, "Setup sub-step returns 0 ticks") && ok;

    // Feed a timestamp earlier than last_ns_ and confirm zero ticks and intact remainder.
    const std::uint32_t backward_steps{clock.advance(kBaseStartNs - kBackwardOffsetNs)};
    ok = check(backward_steps == 0U, "Non-monotonic timestamp produces 0 ticks") && ok;
    ok = check(
             clock.accumulator_ns() == kPreExistingRemainderNs,
             "Non-monotonic timestamp does not underflow or corrupt accumulator_ns()") &&
         ok;

    return ok;
}

/**
 * @brief Verifies constructor clamping, fixed_dt_seconds(), and SDL3 now_ns() monotonicity.
 *
 * @return true if constructor safety, dt match, and monotonic clock checks pass; false otherwise.
 */
[[nodiscard]] bool test_constructor_clamping_and_sdl_clock() noexcept {
    bool ok{true};

    // Passing 0ULL step_ns and 0U max_steps_per_frame must clamp to 1ULL and 1U respectively.
    // 10ULL ns delta then consumes exactly 1 clamped step without hanging.
    constexpr std::uint64_t kTinyDeltaNs{10ULL};
    platform_sdl3::FrameClock clamped_clock{0ULL, platform_sdl3::kMaxFrameDeltaNs, 0U};
    clamped_clock.reset(kBaseStartNs);
    const std::uint32_t clamped_steps{clamped_clock.advance(kBaseStartNs + kTinyDeltaNs)};
    ok = check(
             clamped_steps == 1U,
             "Zero step_ns and max_steps_per_frame clamp safely to >= 1") &&
         ok;

    // Default FrameClock step in seconds must match game_core::kFixedTimestepSeconds (1/60 s).
    const platform_sdl3::FrameClock default_clock{};
    ok = check(
             nearly_equal(
                 default_clock.fixed_dt_seconds(),
                 game_core::kFixedTimestepSeconds,
                 kDtTolerance),
             "Default fixed_dt_seconds() matches game_core::kFixedTimestepSeconds") &&
         ok;

    // Verify SDL_GetTicksNS() wrapper executes and behaves monotonically across two reads.
    const std::uint64_t t1{platform_sdl3::FrameClock::now_ns()};
    const std::uint64_t t2{platform_sdl3::FrameClock::now_ns()};
    ok = check(t2 >= t1, "FrameClock::now_ns() is monotonically non-decreasing") && ok;

    return ok;
}

}  // namespace

/**
 * @brief Entry point for the test_frame_clock CTest suite.
 *
 * @return 0 if all FrameClock tests pass; 1 if any assertion fails.
 */
int main() {
    // Run every test group so all failures print together in a single CTest invocation.
    bool all_ok{true};
    all_ok = test_substep_and_halfstep_accumulation() && all_ok;
    all_ok = test_fractional_multi_step() && all_ok;
    all_ok = test_huge_hitch_clamping() && all_ok;
    all_ok = test_non_monotonic_timestamp() && all_ok;
    all_ok = test_constructor_clamping_and_sdl_clock() && all_ok;
    return all_ok ? 0 : 1;
}
