---
id: "005"
title: "Implement deterministic game_core simulation state and tick loop"
status: todo
priority: high
depends_on: ["002", "003", "004"]
assigned_agent: ""
verify_cmd: "cmake -B build -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON && cmake --build build -j && ctest --test-dir build -R test_simulation --output-on-failure && clang-tidy -p build src/game_core/*.cpp"
context_files:
  - "CMakeLists.txt"
  - "src/game_core/types.hpp"
  - "src/game_core/input_frame.hpp"
  - "src/game_core/render_command.hpp"
  - "src/game_core/simulation.hpp"
  - "src/game_core/simulation.cpp"
  - "tests/test_simulation.cpp"
completed_at: ""
---

## User Story
As a game developer, I want a deterministic `WorldState` and `game_core::tick()` function that simulates a movable player character inside a bounded arena and emits render commands so that we have a working, testable core game loop independent of SDL3.

## Technical Specification
* Create `src/game_core/simulation.hpp` in `namespace game_core`:
  * `struct PlayerState`:
    * `Vec2f position{0.0F, 0.0F};`
    * `Vec2f size{32.0F, 32.0F};`
    * `float speed_px_per_sec{220.0F};`
    * `ColorRgba color{80U, 200U, 120U, 255U};`
    * `ColorRgba action_color{240U, 196U, 64U, 255U};`
  * `struct WorldState`:
    * `float arena_width{800.0F};`
    * `float arena_height{600.0F};`
    * `PlayerState player{};`
    * `std::uint64_t tick_count{0ULL};`
    * `bool action_active{false};`
    * `bool initialized{false};`
  * Declare:
    * `[[nodiscard]] ErrorCode init_world(WorldState& world, float arena_width, float arena_height) noexcept;`
    * `[[nodiscard]] ErrorCode tick(WorldState& world, const InputFrame& input, RenderCommandBuffer& out_commands) noexcept;`
* Create `src/game_core/simulation.cpp`:
  * `init_world`: validates finite `arena_width >= world.player.size.x` and `arena_height >= world.player.size.y`; centers `world.player.position` inside the arena; resets `tick_count = 0ULL`, `action_active = false`, sets `initialized = true`.
  * `tick`:
    * Clears `out_commands` immediately.
    * Validates `world.initialized` and `validate_input_frame(input)` (returns `ErrorCode::InvalidArgument` on failure).
    * Computes normalized movement direction via `compute_move_direction(input)`, integrates `position += dir * speed_px_per_sec * input.dt_seconds`, and clamps `position.x` to `[0.0F, arena_width - player.size.x]` and `position.y` to `[0.0F, arena_height - player.size.y]`.
    * Updates `world.action_active = input.action_primary` and increments `world.tick_count`.
    * Emits render commands into `out_commands` (propagating `ErrorCode` if any `push` fails):
      1. `Clear` with dark slate background (`ColorRgba{24U, 28U, 38U, 255U}`).
      2. `OutlineRect` for the arena border (`RectF{0.0F, 0.0F, arena_width, arena_height}`).
      3. `FillRect` for the player (`RectF{player.position.x, player.position.y, player.size.x, player.size.y}`, using `action_color` when `action_active` is true else `color`).
* Add `src/game_core/simulation.cpp` to `game_core` and register `test_simulation` (`tests/test_simulation.cpp`) in `CMakeLists.txt`.
* Edge cases to test in `tests/test_simulation.cpp`:
  * Calling `tick()` on an uninitialized `WorldState` returns `ErrorCode::InvalidArgument`.
  * Calling `init_world()` with zero/negative or smaller-than-player dimensions returns `ErrorCode::InvalidArgument`.
  * Cardinal and diagonal movement updates position deterministically and respects unit speed.
  * Sustained movement in all four directions clamps cleanly at all arena boundaries.
  * Emitted `RenderCommandBuffer` contains exactly 3 commands (`Clear`, `OutlineRect`, `FillRect`) with matching player coordinates and color toggle when `action_primary` is pressed.
  * Replaying an identical `InputFrame` sequence across two `WorldState` instances yields identical final state.

## Acceptance Criteria
- [ ] `src/game_core/simulation.hpp` and `.cpp` compile strictly under MISRA C++17 flags with zero warnings
- [ ] `test_simulation` passes all movement, clamping, render-emission, and determinism checks via CTest
- [ ] `clang-tidy -p build src/game_core/*.cpp` passes with zero warnings or errors

## Execution Log
<!-- Agents append timestamps, commits, and verification output below -->
