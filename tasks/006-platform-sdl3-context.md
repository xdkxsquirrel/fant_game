---
id: "006"
title: "Implement RAII SDL3 window and renderer context"
status: todo
priority: high
depends_on: ["001"]
assigned_agent: ""
verify_cmd: "cmake -B build -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON && cmake --build build -j && ctest --test-dir build -R test_sdl_context --output-on-failure"
context_files:
  - "CMakeLists.txt"
  - "AGENTS.md"
  - "src/platform_sdl3/sdl_context.hpp"
  - "src/platform_sdl3/sdl_context.cpp"
  - "tests/test_sdl_context.cpp"
completed_at: ""
---

## User Story
As a platform developer, I want an RAII `SdlContext` wrapper in `src/platform_sdl3/` that initializes SDL3 video, creates a window and renderer, and tears them down safely so that resource lifetime is deterministic and leak-free across normal and error paths.

## Technical Specification
* Create `src/platform_sdl3/sdl_context.hpp` in `namespace platform_sdl3`:
  * `struct WindowConfig`:
    * `const char* title{"Fantasy Game"};`
    * `int width{800};`
    * `int height{600};`
    * `bool enable_vsync{true};`
  * `class SdlContext`:
    * Non-copyable (`SdlContext(const SdlContext&) = delete;`, `SdlContext& operator=(const SdlContext&) = delete;`).
    * Movable (`SdlContext(SdlContext&& other) noexcept;`, `SdlContext& operator=(SdlContext&& other) noexcept;`).
    * Destructor cleans up in reverse order: `SDL_DestroyRenderer`, `SDL_DestroyWindow`, and `SDL_Quit` (only when `sdl_initialized_` is true).
    * `[[nodiscard]] static std::optional<SdlContext> create(const WindowConfig& config) noexcept;`
    * `[[nodiscard]] SDL_Window* window() const noexcept;`
    * `[[nodiscard]] SDL_Renderer* renderer() const noexcept;`
    * `[[nodiscard]] bool is_valid() const noexcept;`
* Create `src/platform_sdl3/sdl_context.cpp`:
  * Validate `config.title != nullptr`, `config.width > 0`, and `config.height > 0` before calling SDL3; return `std::nullopt` on invalid inputs.
  * Use SDL3 `bool`-returning APIs:
    * `if (!SDL_Init(SDL_INIT_VIDEO))` -> log `SDL_GetError()` and return `std::nullopt`.
    * `if (!SDL_CreateWindowAndRenderer(config.title, config.width, config.height, 0U, &window, &renderer))` -> log `SDL_GetError()`, call `SDL_Quit()`, and return `std::nullopt`.
    * When `config.enable_vsync` is true, call `SDL_SetRenderVSync(renderer, 1)` as best-effort (do not fail creation if unsupported, e.g., under the headless `dummy` video driver).
* Register a `platform_sdl3` static library in `CMakeLists.txt` (`src/platform_sdl3/sdl_context.cpp`), exposing `PUBLIC src/platform_sdl3` and linking `PUBLIC SDL3::SDL3`.
* Create `tests/test_sdl_context.cpp` and register CTest target `test_sdl_context` (with `fant_copy_runtime_dlls(test_sdl_context)` and `set_tests_properties(test_sdl_context PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy")`):
  * Verify `SdlContext::create` fails cleanly (`!ctx.has_value()`) when `width <= 0`, `height <= 0`, or `title == nullptr`.
  * Verify `SdlContext::create` succeeds under `SDL_VIDEODRIVER=dummy`, returning non-null `window()` and `renderer()` and `is_valid() == true`.
  * Verify move construction and move assignment transfer ownership cleanly and leave the moved-from `SdlContext` invalid without double-free on scope exit.

## Acceptance Criteria
- [ ] `platform_sdl3` compiles and links cleanly against `SDL3::SDL3` with zero warnings
- [ ] `test_sdl_context` passes headlessly under `SDL_VIDEODRIVER=dummy` via CTest
- [ ] Zero game rules or simulation state exist inside `src/platform_sdl3/sdl_context.*`

## Execution Log
<!-- Agents append timestamps, commits, and verification output below -->
