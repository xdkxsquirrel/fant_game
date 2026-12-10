---
id: "007"
title: "Implement fixed-timestep FrameClock accumulator in platform_sdl3"
status: todo
priority: high
depends_on: ["002", "006"]
assigned_agent: ""
verify_cmd: "cmake -B build -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON && cmake --build build -j && ctest --test-dir build -R test_frame_clock --output-on-failure"
context_files:
  - "CMakeLists.txt"
  - "src/game_core/types.hpp"
  - "src/platform_sdl3/frame_clock.hpp"
  - "src/platform_sdl3/frame_clock.cpp"
  - "tests/test_frame_clock.cpp"
completed_at: ""
---

## User Story
As a game loop developer, I want a fixed-timestep `FrameClock` accumulator in `src/platform_sdl3/` backed by SDL3's nanosecond monotonic clock so that `game_core::tick()` runs at a deterministic 60 Hz cadence regardless of display refresh rate or frame hitches.

## Technical Specification
* Create `src/platform_sdl3/frame_clock.hpp` in `namespace platform_sdl3`:
  * Constants:
    * `inline constexpr std::uint64_t kDefaultStepNs{16666667ULL};` (~60 Hz)
    * `inline constexpr std::uint64_t kMaxFrameDeltaNs{250000000ULL};` (250 ms spiral-of-death clamp)
    * `inline constexpr std::uint32_t kMaxStepsPerFrame{5U};`
  * `class FrameClock`:
    * Explicit constructor accepting `std::uint64_t step_ns = kDefaultStepNs`, `std::uint64_t max_delta_ns = kMaxFrameDeltaNs`, `std::uint32_t max_steps_per_frame = kMaxStepsPerFrame` (clamping `step_ns` to at least `1ULL` and `max_steps_per_frame` to at least `1U`).
    * `void reset(std::uint64_t start_ns) noexcept;`
    * `[[nodiscard]] std::uint32_t advance(std::uint64_t now_ns) noexcept;` — computes safe delta (`0ULL` if `now_ns < last_ns_`), clamps delta to `max_delta_ns_`, adds to `accumulator_ns_`, consumes up to `max_steps_per_frame_` whole steps of `step_ns_`, and if still above `max_delta_ns_`, caps residual accumulator to prevent runaway backlog.
    * `[[nodiscard]] std::uint64_t accumulator_ns() const noexcept;`
    * `[[nodiscard]] float fixed_dt_seconds() const noexcept;` (returns `static_cast<float>(step_ns_) / 1.0e9F`, matching `game_core::kFixedTimestepSeconds` for default step)
    * `[[nodiscard]] static std::uint64_t now_ns() noexcept;` (wraps `SDL_GetTicksNS()`)
* Create `src/platform_sdl3/frame_clock.cpp` implementing `FrameClock`.
* Add `src/platform_sdl3/frame_clock.cpp` to `platform_sdl3` and register `test_frame_clock` (`tests/test_frame_clock.cpp`) in `CMakeLists.txt` (with `fant_copy_runtime_dlls(test_frame_clock)`).
* Edge cases to test in `tests/test_frame_clock.cpp`:
  * Sub-step delta returns `0U` ticks and preserves the elapsed time in `accumulator_ns()`.
  * Two half-step advances sum to trigger exactly `1U` tick.
  * Advancing by `2.5 * kDefaultStepNs` triggers `2U` ticks and retains `0.5 * kDefaultStepNs` remainder.
  * Huge hitch (`5'000'000'000ULL` ns = 5 s) is clamped and produces at most `kMaxStepsPerFrame` ticks.
  * Non-monotonic timestamp (`now_ns < last_ns`) produces `0U` ticks without unsigned underflow.

## Acceptance Criteria
- [ ] `FrameClock` compiles cleanly with zero warnings and links against `SDL3::SDL3`
- [ ] `test_frame_clock` passes all deterministic accumulator, clamping, and underflow tests via CTest
- [ ] Timing logic lives exclusively in `src/platform_sdl3/` with no game simulation rules

## Execution Log
<!-- Agents append timestamps, commits, and verification output below -->
