---
id: "008"
title: "Implement SDL3 event polling and keyboard-to-InputFrame mapper"
status: todo
priority: high
depends_on: ["003", "006"]
assigned_agent: ""
verify_cmd: "cmake -B build -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON && cmake --build build -j && ctest --test-dir build -R test_input_mapper --output-on-failure"
context_files:
  - "CMakeLists.txt"
  - "src/game_core/input_frame.hpp"
  - "src/platform_sdl3/input_mapper.hpp"
  - "src/platform_sdl3/input_mapper.cpp"
  - "tests/test_input_mapper.cpp"
completed_at: ""
---

## User Story
As a player, I want keyboard controls (WASD, arrow keys, Space, Escape) and window-close events translated from SDL3 into `game_core::InputFrame` so that the platform layer cleanly isolates input hardware details from the simulation.

## Technical Specification
* Create `src/platform_sdl3/input_mapper.hpp` in `namespace platform_sdl3`:
  * Declare pure, directly unit-testable translation helpers:
    * `void apply_sdl_event(const SDL_Event& event, game_core::InputFrame& frame) noexcept;`
    * `void apply_keyboard_state(const bool* key_state, int num_keys, game_core::InputFrame& frame) noexcept;`
  * Declare the live SDL3 polling entry point:
    * `[[nodiscard]] game_core::InputFrame poll_input_frame(std::uint64_t tick_index, float dt_seconds) noexcept;`
* Create `src/platform_sdl3/input_mapper.cpp`:
  * `apply_sdl_event`:
    * Sets `frame.quit_requested = true` on `SDL_EVENT_QUIT`.
    * Sets `frame.quit_requested = true` on `SDL_EVENT_KEY_DOWN` when `event.key.scancode == SDL_SCANCODE_ESCAPE`.
  * `apply_keyboard_state`:
    * Guards against `key_state == nullptr` or `num_keys <= 0`, and checks `static_cast<int>(scancode) < num_keys` before indexing each scancode.
    * Maps `SDL_SCANCODE_W || SDL_SCANCODE_UP` -> `move_up`, `SDL_SCANCODE_S || SDL_SCANCODE_DOWN` -> `move_down`, `SDL_SCANCODE_A || SDL_SCANCODE_LEFT` -> `move_left`, `SDL_SCANCODE_D || SDL_SCANCODE_RIGHT` -> `move_right`, `SDL_SCANCODE_SPACE` -> `action_primary`.
  * `poll_input_frame`:
    * Initializes `game_core::InputFrame frame{};` with `tick_index` and `dt_seconds`.
    * Drains pending events via `while (SDL_PollEvent(&event)) { apply_sdl_event(event, frame); }`.
    * Samples live keyboard state via SDL3 `const bool* keys = SDL_GetKeyboardState(&num_keys);` and calls `apply_keyboard_state(keys, num_keys, frame)`.
* Link `platform_sdl3` to `PUBLIC game_core` (if not already linked), add `src/platform_sdl3/input_mapper.cpp`, and register `test_input_mapper` (`tests/test_input_mapper.cpp`) in `CMakeLists.txt` with `fant_copy_runtime_dlls(test_input_mapper)` and `ENVIRONMENT "SDL_VIDEODRIVER=dummy"`.
* Edge cases to test in `tests/test_input_mapper.cpp`:
  * `SDL_EVENT_QUIT` and Escape `SDL_EVENT_KEY_DOWN` set `quit_requested = true`; non-Escape keys do not.
  * Synthetic `bool` scancode table maps WASD, arrow keys, and Space accurately.
  * `nullptr` key state or `num_keys == 0` is handled safely without modifying flags or crashing.
  * Under `SdlContext` (`SDL_VIDEODRIVER=dummy`), pushing a synthetic `SDL_EVENT_QUIT` via `SDL_PushEvent` and calling `poll_input_frame` yields `quit_requested == true`.

## Acceptance Criteria
- [ ] `input_mapper` uses SDL3 event enums (`SDL_EVENT_QUIT`, `SDL_EVENT_KEY_DOWN`) and `const bool* SDL_GetKeyboardState`
- [ ] `test_input_mapper` passes all synthetic and live SDL3 event-queue tests headlessly via CTest
- [ ] Zero game rules or SDL3 types leak into `src/game_core/`

## Execution Log
<!-- Agents append timestamps, commits, and verification output below -->
