---
id: "002"
title: "Create MISRA C++17 game_core value types and math helpers"
status: todo
priority: high
depends_on: ["001"]
assigned_agent: ""
verify_cmd: "cmake -B build -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON && cmake --build build -j && ctest --test-dir build -R test_core_types --output-on-failure && clang-tidy -p build src/game_core/*.cpp"
context_files:
  - "CMakeLists.txt"
  - ".clang-tidy"
  - "AGENTS.md"
  - "src/game_core/types.hpp"
  - "src/game_core/types.cpp"
  - "tests/test_core_types.cpp"
completed_at: ""
---

## User Story
As a game simulation developer, I want foundational fixed-width value types, error codes, and deterministic 2D math helpers in `src/game_core/` so that all downstream simulation and rendering contracts share strictly typed, MISRA-compliant primitives with zero SDL3 dependencies.

## Technical Specification
* Create `src/game_core/types.hpp` in `namespace game_core`:
  * Strictly C++17, zero SDL3 or OS headers, no dynamic allocation, no exceptions, no RTTI.
  * `enum class ErrorCode : std::uint8_t { Ok = 0U, InvalidArgument = 1U, BufferFull = 2U };`
  * `struct Vec2f { float x{0.0F}; float y{0.0F}; };`
  * `struct RectF { float x{0.0F}; float y{0.0F}; float width{0.0F}; float height{0.0F}; };`
  * `struct ColorRgba { std::uint8_t r{0U}; std::uint8_t g{0U}; std::uint8_t b{0U}; std::uint8_t a{255U}; };`
  * Fixed simulation timestep constant: `inline constexpr float kFixedTimestepSeconds{1.0F / 60.0F};`
  * Declare pure helper functions:
    * `[[nodiscard]] float clamp_float(float value, float min_value, float max_value) noexcept;`
    * `[[nodiscard]] Vec2f normalize_vec2(const Vec2f& vec) noexcept;`
* Create `src/game_core/types.cpp`:
  * Implement `clamp_float` (if `min_value > max_value`, return `min_value`; otherwise clamp cleanly within `[min_value, max_value]`).
  * Implement `normalize_vec2` using `std::sqrt` on `float` (`<cmath>`, zero double promotion); if squared length `<= 1.0e-12F` (or non-finite), return `Vec2f{0.0F, 0.0F}` to prevent division by zero.
* Register `game_core` static library in `CMakeLists.txt` (`src/game_core/types.cpp`), linking `PRIVATE game_core_strict_options` and exposing `PUBLIC src/game_core`.
* Create `tests/test_core_types.cpp` and register CTest target `test_core_types`:
  * Verify default initialization of `Vec2f`, `RectF`, `ColorRgba`.
  * Verify `clamp_float` below min, within range, above max, and inverted bounds.
  * Verify `normalize_vec2` for zero vector, cardinal vectors, and diagonal `(1.0F, 1.0F)` producing unit length within `1e-5F`.

## Acceptance Criteria
- [ ] `game_core` compiles cleanly under `game_core_strict_options` with `-fno-exceptions -fno-rtti -Werror`
- [ ] `test_core_types` passes all assertions via CTest
- [ ] `clang-tidy -p build src/game_core/*.cpp` passes with zero warnings or errors
- [ ] Zero SDL3 or OS headers appear anywhere in `src/game_core/`

## Execution Log
<!-- Agents append timestamps, commits, and verification output below -->
