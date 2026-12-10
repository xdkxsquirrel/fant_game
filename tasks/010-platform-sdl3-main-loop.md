---
id: "010"
title: "Wire game_client executable main loop and headless end-to-end verification"
status: todo
priority: high
depends_on: ["005", "006", "007", "008", "009"]
assigned_agent: ""
verify_cmd: "cmake -B build -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON && cmake --build build -j && ctest --test-dir build --output-on-failure && clang-tidy -p build src/game_core/*.cpp"
context_files:
  - "CMakeLists.txt"
  - "AGENTS.md"
  - "src/game_core/simulation.hpp"
  - "src/platform_sdl3/sdl_context.hpp"
  - "src/platform_sdl3/frame_clock.hpp"
  - "src/platform_sdl3/input_mapper.hpp"
  - "src/platform_sdl3/renderer.hpp"
  - "src/platform_sdl3/main.cpp"
  - "tests/check_boundary_isolation.cmake"
completed_at: ""
---

## User Story
As a player and developer, I want a runnable `game_client` executable that wires together the SDL3 context, fixed-timestep loop, input mapper, `game_core` simulation, and renderer — plus automated headless smoke and boundary-isolation tests — so that the basic SDL3 framework runs end-to-end and enforces architectural guardrails continuously.

## Technical Specification
* Create `src/platform_sdl3/main.cpp`:
  * Parse optional CLI flag `--max-frames <N>` (positive unsigned 64-bit integer; if omitted, run until quit; if malformed or missing value, print usage to `stderr` and return exit code `2`).
  * Create `platform_sdl3::SdlContext` with `WindowConfig{"Fantasy Game - SDL3 Framework", 800, 600, true}`; if creation fails, return exit code `1`.
  * Initialize `game_core::WorldState` via `game_core::init_world(world, 800.0F, 600.0F)`, allocate stack/caller-owned `game_core::RenderCommandBuffer render_buffer{}`, and initialize `platform_sdl3::FrameClock clock{}` with `clock.reset(FrameClock::now_ns())`.
  * Run one initial `game_core::tick()` before entering the loop so frame 1 always has valid draw commands even if the first frame delta is sub-step.
  * Main loop (while `running`):
    1. Poll `const auto input = platform_sdl3::poll_input_frame(tick_index, clock.fixed_dt_seconds());`
    2. If `input.quit_requested`, break cleanly.
    3. Compute `const std::uint32_t steps = clock.advance(FrameClock::now_ns());` and run `game_core::tick(world, input, render_buffer)` for each step (incrementing `tick_index`, failing cleanly with non-zero exit if `ErrorCode != Ok`).
    4. Render via `platform_sdl3::render_commands(context.renderer(), render_buffer)` (fail cleanly with non-zero exit on error).
    5. Increment `presented_frames`; if `max_frames` is set and `presented_frames >= *max_frames`, exit cleanly with code `0`.
    6. Avoid busy-spinning CPU when VSync is disabled/unavailable (e.g., `SDL_Delay(1)` only when `--max-frames` is unset or when `steps == 0U`).
  * Keep ZERO game simulation rules in `main.cpp`.
* Create `tests/check_boundary_isolation.cmake`:
  * Cross-platform CMake script (`cmake -P`) that globs `src/game_core/*.hpp` and `src/game_core/*.cpp` and fails with `message(FATAL_ERROR ...)` if any file matches `#include[ \t]*[<"]SDL` or uses forbidden dynamic containers (`std::vector`, `std::string`, `std::map`).
* Update `CMakeLists.txt`:
  * Add `add_executable(game_client src/platform_sdl3/main.cpp)` linking `PRIVATE game_core platform_sdl3 SDL3::SDL3`, plus `fant_copy_runtime_dlls(game_client)`.
  * Register CTest `game_client_headless_smoke`: runs `$<TARGET_FILE:game_client> --max-frames 5` with `ENVIRONMENT "SDL_VIDEODRIVER=dummy"`.
  * Register CTest `game_client_invalid_args`: runs `$<TARGET_FILE:game_client> --max-frames invalid` with `WILL_FAIL TRUE`.
  * Register CTest `game_core_boundary_isolation`: runs `${CMAKE_COMMAND} -DPROJECT_ROOT=${CMAKE_SOURCE_DIR} -P ${CMAKE_SOURCE_DIR}/tests/check_boundary_isolation.cmake`.

## Acceptance Criteria
- [ ] `game_client` builds cleanly and links `game_core`, `platform_sdl3`, and `SDL3::SDL3`
- [ ] `game_client_headless_smoke` runs 5 frames headlessly under `SDL_VIDEODRIVER=dummy` and exits `0`
- [ ] `game_client_invalid_args` rejects malformed CLI arguments with a non-zero exit code
- [ ] `game_core_boundary_isolation` passes, verifying zero SDL3 includes or forbidden containers in `src/game_core/`
- [ ] Full test suite (`ctest --test-dir build --output-on-failure`) and `clang-tidy -p build src/game_core/*.cpp` pass with zero errors

## Execution Log
<!-- Agents append timestamps, commits, and verification output below -->
