---
id: "004"
title: "Implement fixed-capacity RenderCommandBuffer in game_core"
status: todo
priority: high
depends_on: ["002"]
assigned_agent: ""
verify_cmd: "cmake -B build -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON && cmake --build build -j && ctest --test-dir build -R test_render_command_buffer --output-on-failure && clang-tidy -p build src/game_core/*.cpp"
context_files:
  - "CMakeLists.txt"
  - "src/game_core/types.hpp"
  - "src/game_core/render_command.hpp"
  - "src/game_core/render_command.cpp"
  - "tests/test_render_command_buffer.cpp"
completed_at: ""
---

## User Story
As a game architecture developer, I want a caller-owned, fixed-capacity `RenderCommandBuffer` in `src/game_core/` so that `game_core::tick()` can emit draw commands without heap allocations or any coupling to SDL3's renderer API.

## Technical Specification
* Create `src/game_core/render_command.hpp` in `namespace game_core`:
  * `enum class RenderCommandType : std::uint8_t { Clear = 0U, FillRect = 1U, OutlineRect = 2U };`
  * Flat, trivially copyable `struct RenderCommand` (avoids raw `union` and throwing `std::variant`):
    * `RenderCommandType type{RenderCommandType::Clear};`
    * `RectF rect{};`
    * `ColorRgba color{};`
  * Helper factory declarations:
    * `[[nodiscard]] RenderCommand make_clear_command(const ColorRgba& color) noexcept;`
    * `[[nodiscard]] RenderCommand make_fill_rect_command(const RectF& rect, const ColorRgba& color) noexcept;`
    * `[[nodiscard]] RenderCommand make_outline_rect_command(const RectF& rect, const ColorRgba& color) noexcept;`
  * `class RenderCommandBuffer`:
    * `static constexpr std::size_t kCapacity{256U};`
    * Private fixed storage: `std::array<RenderCommand, kCapacity> commands_{};` and `std::size_t count_{0U};`
    * `void clear() noexcept;`
    * `[[nodiscard]] ErrorCode push(const RenderCommand& command) noexcept;` (returns `ErrorCode::BufferFull` if `count_ >= kCapacity`, otherwise stores and increments `count_`)
    * `[[nodiscard]] std::size_t size() const noexcept;`
    * `[[nodiscard]] constexpr std::size_t capacity() const noexcept { return kCapacity; }`
    * `[[nodiscard]] std::optional<RenderCommand> get(std::size_t index) const noexcept;` (returns `std::nullopt` when `index >= count_`; use bounds-checked access compatible with `-fno-exceptions` and `.clang-tidy` without pointer arithmetic or unchecked `[]`)
* Create `src/game_core/render_command.cpp` implementing all factory helpers and `RenderCommandBuffer` methods (keep every function under 60 lines).
* Add `src/game_core/render_command.cpp` to `game_core` and register `test_render_command_buffer` (`tests/test_render_command_buffer.cpp`) in `CMakeLists.txt`.
* Edge cases to test in `tests/test_render_command_buffer.cpp`:
  * Newly constructed buffer has `size() == 0U` and `get(0U) == std::nullopt`.
  * Pushing `Clear`, `OutlineRect`, and `FillRect` preserves insertion order and exact payload values.
  * Filling to `kCapacity` succeeds (`ErrorCode::Ok`), and the `(kCapacity + 1)`-th push returns `ErrorCode::BufferFull` without modifying `size()` or prior entries.
  * `clear()` resets `size()` to `0U` and allows refilling cleanly.

## Acceptance Criteria
- [ ] `RenderCommandBuffer` uses strictly `std::array` fixed storage with zero heap allocations
- [ ] `test_render_command_buffer` passes all boundary, overflow, and retrieval tests via CTest
- [ ] `clang-tidy -p build src/game_core/*.cpp` passes with zero warnings or errors

## Execution Log
<!-- Agents append timestamps, commits, and verification output below -->
