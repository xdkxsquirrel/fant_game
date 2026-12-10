---
id: "009"
title: "Implement SDL3 RenderCommandBuffer renderer"
status: todo
priority: high
depends_on: ["004", "006"]
assigned_agent: ""
verify_cmd: "cmake -B build -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON && cmake --build build -j && ctest --test-dir build -R test_sdl_renderer --output-on-failure"
context_files:
  - "CMakeLists.txt"
  - "src/game_core/render_command.hpp"
  - "src/platform_sdl3/sdl_context.hpp"
  - "src/platform_sdl3/renderer.hpp"
  - "src/platform_sdl3/renderer.cpp"
  - "tests/test_sdl_renderer.cpp"
completed_at: ""
---

## User Story
As a graphics/platform developer, I want a thin SDL3 renderer module in `src/platform_sdl3/` that executes every command in a `game_core::RenderCommandBuffer` and presents the frame so that `game_core` remains completely decoupled from SDL3 rendering calls.

## Technical Specification
* Create `src/platform_sdl3/renderer.hpp` in `namespace platform_sdl3`:
  * Declare:
    * `[[nodiscard]] bool render_commands(SDL_Renderer* renderer, const game_core::RenderCommandBuffer& buffer) noexcept;`
* Create `src/platform_sdl3/renderer.cpp`:
  * Return `false` immediately if `renderer == nullptr`.
  * Iterate `std::size_t i{0U}` through `buffer.size()`:
    * Fetch `const auto maybe_cmd = buffer.get(i);` (skip or return `false` if unexpectedly empty).
    * Convert `cmd.rect` to `SDL_FRect{cmd.rect.x, cmd.rect.y, cmd.rect.width, cmd.rect.height}`.
    * Execute an exhaustive `switch (cmd.type)` over `game_core::RenderCommandType` (no `default:` hiding unhandled enumerators):
      * `RenderCommandType::Clear`: `SDL_SetRenderDrawColor` + `SDL_RenderClear(renderer)`.
      * `RenderCommandType::FillRect`: `SDL_SetRenderDrawColor` + `SDL_RenderFillRect(renderer, &frect)`.
      * `RenderCommandType::OutlineRect`: `SDL_SetRenderDrawColor` + `SDL_RenderRect(renderer, &frect)`.
    * Check SDL3 `bool` return values; on any SDL3 error, log `SDL_GetError()` and return `false`.
  * Call `SDL_RenderPresent(renderer)` and return its `bool` status.
* Add `src/platform_sdl3/renderer.cpp` to `platform_sdl3` and register `test_sdl_renderer` (`tests/test_sdl_renderer.cpp`) in `CMakeLists.txt` with `fant_copy_runtime_dlls(test_sdl_renderer)` and `ENVIRONMENT "SDL_VIDEODRIVER=dummy"`.
* Edge cases to test in `tests/test_sdl_renderer.cpp`:
  * Passing `nullptr` as `SDL_Renderer*` returns `false` cleanly.
  * Rendering an empty `RenderCommandBuffer` against a valid headless `SdlContext` renderer returns `true`.
  * Rendering a buffer containing `Clear`, `OutlineRect`, and `FillRect` commands returns `true`.

## Acceptance Criteria
- [ ] `render_commands` handles all `game_core::RenderCommandType` values exhaustively via SDL3 float-rect APIs
- [ ] `test_sdl_renderer` passes headlessly under `SDL_VIDEODRIVER=dummy` via CTest
- [ ] Renderer contains zero game state or simulation logic

## Execution Log
<!-- Agents append timestamps, commits, and verification output below -->
