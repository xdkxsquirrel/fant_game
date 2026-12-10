---
id: "003"
title: "Define fixed-size InputFrame contract and movement axis helpers"
status: todo
priority: high
depends_on: ["002"]
assigned_agent: ""
verify_cmd: "cmake -B build -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON && cmake --build build -j && ctest --test-dir build -R test_input_frame --output-on-failure && clang-tidy -p build src/game_core/*.cpp"
context_files:
  - "CMakeLists.txt"
  - "src/game_core/types.hpp"
  - "src/game_core/input_frame.hpp"
  - "src/game_core/input_frame.cpp"
  - "tests/test_input_frame.cpp"
completed_at: ""
---

## User Story
As a game engine developer, I want a fixed-size, platform-agnostic `InputFrame` struct and validation/axis helpers in `src/game_core/` so that `platform_sdl3` can pass player input into `game_core::tick()` without leaking SDL keycodes or events into the simulation layer.

## Technical Specification
* Create `src/game_core/input_frame.hpp` in `namespace game_core`:
  * Define fixed-size `struct InputFrame` with every member explicitly initialized:
    * `bool move_up{false};`
    * `bool move_down{false};`
    * `bool move_left{false};`
    * `bool move_right{false};`
    * `bool action_primary{false};`
    * `bool quit_requested{false};`
    * `std::uint64_t tick_index{0ULL};`
    * `float dt_seconds{kFixedTimestepSeconds};`
  * Add `inline constexpr float kMaxDeltaSeconds{0.25F};`
  * Declare pure functions:
    * `[[nodiscard]] ErrorCode validate_input_frame(const InputFrame& input) noexcept;`
    * `[[nodiscard]] Vec2f compute_move_direction(const InputFrame& input) noexcept;`
* Create `src/game_core/input_frame.cpp`:
  * `validate_input_frame`: returns `ErrorCode::InvalidArgument` if `!std::isfinite(input.dt_seconds)`, `input.dt_seconds <= 0.0F`, or `input.dt_seconds > kMaxDeltaSeconds`; otherwise `ErrorCode::Ok`.
  * `compute_move_direction`: maps `move_right` (`+1.0F`) / `move_left` (`-1.0F`) to `x`, `move_down` (`+1.0F`) / `move_up` (`-1.0F`) to `y` (screen-space Y-down convention), cancels opposing keys cleanly to `0.0F`, and normalizes via `normalize_vec2`.
* Add `src/game_core/input_frame.cpp` to `game_core` and register `test_input_frame` (`tests/test_input_frame.cpp`) in `CMakeLists.txt`.
* Edge cases to test in `tests/test_input_frame.cpp`:
  * Default-constructed `InputFrame` validates as `ErrorCode::Ok` and produces `(0.0F, 0.0F)`.
  * Zero, negative, NaN, Inf, and `> kMaxDeltaSeconds` `dt_seconds` return `ErrorCode::InvalidArgument`.
  * Opposing inputs (`move_left && move_right`, `move_up && move_down`) cancel to `0.0F`.
  * Diagonal inputs (`move_right && move_down`) return normalized unit vector `(0.7071F, 0.7071F)` within tolerance.

## Acceptance Criteria
- [ ] `InputFrame` is fixed-size, trivially copyable, and contains zero SDL3 or dynamic-memory types
- [ ] `test_input_frame` passes all validation and directional normalization cases via CTest
- [ ] `clang-tidy -p build src/game_core/*.cpp` passes with zero warnings or errors

## Execution Log
<!-- Agents append timestamps, commits, and verification output below -->
