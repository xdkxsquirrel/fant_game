# PROGRESS.md — Architectural & Interface Log

Append-only log of completed tasks, architectural decisions, public interfaces, and build conventions for downstream agents.

---

## Architecture Overview

* **`src/game_core/` (MISRA C++17 Enforced):** Pure, deterministic simulation library (`game_core`). No SDL3 or OS headers, no dynamic allocation after init, no exceptions or RTTI. Consumes caller-provided `InputFrame` and writes draw commands into caller-owned `RenderCommandBuffer`.
* **`src/platform_sdl3/` (Thin Shell):** SDL3 platform library (`platform_sdl3`) and `game_client` executable. Handles window/renderer RAII lifecycle, monotonic nanosecond fixed-timestep clock, SDL3 event/keyboard translation, and rendering `RenderCommandBuffer`.
* **`tests/`:** Automated CTest suites (headless SDL3 tests run with `SDL_VIDEODRIVER=dummy`).

## Build & Verification Conventions

* Configure: `cmake -B build -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON`
* Build: `cmake --build build -j`
* Test: `ctest --test-dir build --output-on-failure`
* Static Analysis (`game_core`): `clang-tidy -p build src/game_core/*.cpp`

---

## Task Log

### Task 001 — Bootstrap CMake build system, CTest harness, and project state files
* **Date:** 2026-12-09
* **Changes:**
  * Completed root `CMakeLists.txt` (`cmake_minimum_required(VERSION 3.24)`, `project(fant_game VERSION 0.1.0 LANGUAGES CXX)`, `CMAKE_EXPORT_COMPILE_COMMANDS ON`, `include(CTest)`).
  * Added `game_core_strict_options` `INTERFACE` target encapsulating MISRA C++17 compiler flags for `src/game_core/`.
  * Configured `SDL3::SDL3` resolution via `find_package(SDL3 CONFIG QUIET)` with pinned `FetchContent` fallback (`release-3.4.22`, static build, tests/examples disabled) and `fant_copy_runtime_dlls(target_name)` helper for Windows DLL targets.
  * Added `bootstrap_state_files` CTest check verifying `PROGRESS.md`.
  * Populated `AGENTS.md` Section 2 with concrete configure, build, test, and `clang-tidy` commands.
* **Public Interfaces / CMake Targets Available:**
  * `game_core_strict_options` (`INTERFACE`)
  * `SDL3::SDL3`
  * `fant_copy_runtime_dlls(target_name)` function

### Issue #2 — Create MISRA C++17 `game_core` value types and math helpers
* **Date:** 2026-12-10
* **Changes:**
  * Added `src/game_core/types.hpp` and `src/game_core/types.cpp` in `namespace game_core` with strict MISRA C++17 compliance (zero SDL3/OS headers, no dynamic allocation, no exceptions, no RTTI, zero double promotion).
  * Registered `game_core` static library target in `CMakeLists.txt` (`PRIVATE game_core_strict_options`, `PUBLIC src/game_core`).
  * Added `tests/test_core_types.cpp` and registered `test_core_types` CTest target verifying default initialization, `clamp_float` (normal and inverted bounds), and `normalize_vec2` (zero, below-epsilon, NaN/Inf/overflow, cardinal, and diagonal vectors).
* **Public Interfaces / CMake Targets Available:**
  * `game_core` (`STATIC` library target)
  * `game_core::ErrorCode` (`Ok`, `InvalidArgument`, `BufferFull`)
  * `game_core::Vec2f`, `game_core::RectF`, `game_core::ColorRgba`, `game_core::kFixedTimestepSeconds`
  * `game_core::clamp_float(float, float, float) noexcept`
  * `game_core::normalize_vec2(const Vec2f&) noexcept`

### Issue #3 — Define fixed-size `InputFrame` contract and movement axis helpers
* **Date:** 2026-12-10
* **Changes:**
  * Added `src/game_core/input_frame.hpp` and `src/game_core/input_frame.cpp` in `namespace game_core` with fixed-size, trivially copyable `InputFrame`, `kMaxDeltaSeconds` (`0.25F`), `validate_input_frame`, and `compute_move_direction` (screen-space Y-down axes, clean cancellation of opposing keys, unit-length diagonal normalization).
  * Added `src/game_core/input_frame.cpp` to `game_core` and registered `test_input_frame` (`tests/test_input_frame.cpp`) in `CMakeLists.txt`.
  * Added compile-time trivial-copyability checks and unit tests covering default state, `dt_seconds` validation boundaries/non-finite inputs, cardinal axes, opposing-key cancellation, and diagonal normalization.
* **Public Interfaces / CMake Targets Available:**
  * `game_core::kMaxDeltaSeconds` (`0.25F`)
  * `game_core::InputFrame`
  * `game_core::validate_input_frame(const InputFrame&) noexcept`
  * `game_core::compute_move_direction(const InputFrame&) noexcept`

### Issue #4 — Implement fixed-capacity `RenderCommandBuffer` in `game_core`
* **Date:** 2026-12-10
* **Changes:**
  * Added `src/game_core/render_command.hpp` and `src/game_core/render_command.cpp` in `namespace game_core` with `RenderCommandType`, flat trivially copyable `RenderCommand`, factory helpers (`make_clear_command`, `make_fill_rect_command`, `make_outline_rect_command`), and fixed-capacity `RenderCommandBuffer` (`std::array<RenderCommand, 256U>`, zero heap allocation, bounds-checked `push`/`get` compatible with `-fno-exceptions` and `clang-tidy`).
  * Added `src/game_core/render_command.cpp` to `game_core` and registered `test_render_command_buffer` (`tests/test_render_command_buffer.cpp`) in `CMakeLists.txt`.
  * Added compile-time trivial-copyability/capacity checks and unit tests covering empty state, `Clear`/`OutlineRect`/`FillRect` insertion order and payload preservation, full capacity + `BufferFull` overflow without corruption, and `clear()`/refill behavior.
* **Public Interfaces / CMake Targets Available:**
  * `game_core::RenderCommandType` (`Clear`, `FillRect`, `OutlineRect`)
  * `game_core::RenderCommand`
  * `game_core::make_clear_command`, `make_fill_rect_command`, `make_outline_rect_command`
  * `game_core::RenderCommandBuffer` (`kCapacity = 256U`, `clear`, `push`, `size`, `capacity`, `get`)

### Issue #5 — Implement deterministic `game_core` simulation state and tick loop
* **Date:** 2026-12-10
* **Changes:**
  * Added `src/game_core/simulation.hpp` and `src/game_core/simulation.cpp` in `namespace game_core` implementing `PlayerState`, `WorldState`, `init_world`, and `tick` (input validation, normalized unit-speed movement integration, arena boundary clamping, action-color state, deterministic tick counting, and ordered emission of `Clear`, `OutlineRect`, and `FillRect` commands into `RenderCommandBuffer`).
  * Added `src/game_core/simulation.cpp` to `game_core` and registered `test_simulation` (`tests/test_simulation.cpp`) in `CMakeLists.txt`.
  * Added unit tests verifying uninitialized `tick()` rejection, invalid `init_world()` dimension guards, cardinal and unit-speed diagonal movement, four-way arena boundary clamping, 3-command render emission + action color toggling, and bit-identical deterministic replay.
* **Public Interfaces / CMake Targets Available:**
  * `game_core::PlayerState`, `game_core::WorldState`
  * `game_core::init_world(WorldState&, float, float) noexcept`
  * `game_core::tick(WorldState&, const InputFrame&, RenderCommandBuffer&) noexcept`

### Issue #6 — Implement RAII SDL3 window and renderer context
* **Date:** 2026-12-10
* **Changes:**
  * Added `src/platform_sdl3/sdl_context.hpp` and `src/platform_sdl3/sdl_context.cpp` in `namespace platform_sdl3` providing `WindowConfig` and move-only RAII `SdlContext` (`create`, `window`, `renderer`, `is_valid`, reverse-order destructor tearing down renderer -> window -> `SDL_Quit`, and best-effort VSync via `SDL_SetRenderVSync`).
  * Registered `platform_sdl3` static library (`PUBLIC src/platform_sdl3`, `PUBLIC SDL3::SDL3`, C++17, `-Wall -Wextra -Wpedantic -Werror`) and `test_sdl_context` headless CTest target (`ENVIRONMENT "SDL_VIDEODRIVER=dummy"`, `fant_copy_runtime_dlls`) in `CMakeLists.txt`.
  * Added `tests/test_sdl_context.cpp` verifying move-only traits, invalid config rejection, headless creation/teardown under `SDL_VIDEODRIVER=dummy`, and move construction/assignment without double-free.
* **Public Interfaces / CMake Targets Available:**
  * `platform_sdl3` (`STATIC` library target)
  * `platform_sdl3::WindowConfig`
  * `platform_sdl3::SdlContext` (`create`, `window`, `renderer`, `is_valid`)

### Issue #7 — Implement fixed-timestep `FrameClock` accumulator in `platform_sdl3`
* **Date:** 2026-12-10
* **Changes:**
  * Added `src/platform_sdl3/frame_clock.hpp` and `src/platform_sdl3/frame_clock.cpp` in `namespace platform_sdl3` implementing `kDefaultStepNs` (`16666667ULL`), `kMaxFrameDeltaNs` (`250000000ULL`), `kMaxStepsPerFrame` (`5U`), and `FrameClock` (`reset`, `advance` with backward-timestamp safety, delta clamping, per-frame step cap, and residual backlog cap, `accumulator_ns`, `fixed_dt_seconds`, and `now_ns` wrapping `SDL_GetTicksNS()`).
  * Added `src/platform_sdl3/frame_clock.cpp` to `platform_sdl3` and registered `test_frame_clock` (`tests/test_frame_clock.cpp`, with `fant_copy_runtime_dlls`) in `CMakeLists.txt`.
  * Added unit tests verifying sub-step accumulation, two-half-step completion, `2.5 * kDefaultStepNs` multi-step remainder retention, 5-second hitch clamping + repeated-hitch backlog cap, non-monotonic underflow protection, constructor parameter clamping, `fixed_dt_seconds()` alignment with `game_core::kFixedTimestepSeconds`, and `SDL_GetTicksNS()` monotonicity.
* **Public Interfaces / CMake Targets Available:**
  * `platform_sdl3::kDefaultStepNs`, `kMaxFrameDeltaNs`, `kMaxStepsPerFrame`
  * `platform_sdl3::FrameClock` (`reset`, `advance`, `accumulator_ns`, `fixed_dt_seconds`, `now_ns`)

### Issue #8 — Implement SDL3 event polling and keyboard-to-`InputFrame` mapper
* **Date:** 2026-12-10
* **Changes:**
  * Added `src/platform_sdl3/input_mapper.hpp` and `src/platform_sdl3/input_mapper.cpp` in `namespace platform_sdl3` translating `SDL_EVENT_QUIT`, Escape `SDL_EVENT_KEY_DOWN`, and `const bool* SDL_GetKeyboardState` (WASD, arrow keys, Space with null/bounds guards) into `game_core::InputFrame`.
  * Linked `platform_sdl3` to `PUBLIC game_core`, added `src/platform_sdl3/input_mapper.cpp`, and registered headless `test_input_mapper` (`tests/test_input_mapper.cpp`, `fant_copy_runtime_dlls`, `ENVIRONMENT "SDL_VIDEODRIVER=dummy"`) in `CMakeLists.txt`.
  * Added unit tests covering quit/Escape event translation, synthetic WASD/arrows/Space mapping, null/zero/negative/short keyboard-table bounds guards, and live `SDL_PushEvent(SDL_EVENT_QUIT)` polling under `SdlContext`.
* **Public Interfaces / CMake Targets Available:**
  * `platform_sdl3::apply_sdl_event(const SDL_Event&, game_core::InputFrame&) noexcept`
  * `platform_sdl3::apply_keyboard_state(const bool*, int, game_core::InputFrame&) noexcept`
  * `platform_sdl3::poll_input_frame(std::uint64_t, float) noexcept`

### Issue #9 — Implement SDL3 `RenderCommandBuffer` renderer
* **Date:** 2026-12-11
* **Changes:**
  * Added `src/platform_sdl3/renderer.hpp` and `src/platform_sdl3/renderer.cpp` in `namespace platform_sdl3` providing stateless `render_commands(SDL_Renderer*, const game_core::RenderCommandBuffer&) noexcept`, dispatching exhaustively over `game_core::RenderCommandType` (`Clear`, `FillRect`, `OutlineRect`) using SDL3 floating-point rect APIs, checking all SDL3 `bool` returns with `SDL_GetError()` logging, and calling `SDL_RenderPresent`.
  * Added `src/platform_sdl3/renderer.cpp` to `platform_sdl3` and registered headless `test_sdl_renderer` (`tests/test_sdl_renderer.cpp`, `fant_copy_runtime_dlls`, `ENVIRONMENT "SDL_VIDEODRIVER=dummy"`) in `CMakeLists.txt`.
  * Added unit tests verifying `nullptr` renderer rejection (empty and populated buffers), empty buffer presentation, and full `Clear`/`OutlineRect`/`FillRect` batch rendering across consecutive frames under `SdlContext`.
* **Public Interfaces / CMake Targets Available:**
  * `platform_sdl3::render_commands(SDL_Renderer*, const game_core::RenderCommandBuffer&) noexcept`

### Issue #10 — Wire `game_client` executable main loop and headless end-to-end verification
* **Date:** 2026-12-11
* **Changes:**
  * Added `src/platform_sdl3/main.cpp` wiring `SdlContext`, `game_core::WorldState` + `init_world`, caller-owned `RenderCommandBuffer`, `FrameClock`, `poll_input_frame`, fixed-timestep `game_core::tick` loop (with an initial pre-loop tick so frame 1 is populated), `render_commands`, idle `SDL_Delay(1)` throttling, and validated optional `--max-frames <N>` CLI parsing (exit code `2` on malformed args, `1` on runtime failure, `0` on clean exit).
  * Added cross-platform `tests/check_boundary_isolation.cmake` (`cmake -P`) verifying zero SDL `#include` directives and zero `std::vector`, `std::string`, or `std::map` usages across `src/game_core/*.{hpp,cpp}`.
  * Registered `game_client` executable (`PRIVATE game_core platform_sdl3 SDL3::SDL3`, `-Wall -Wextra -Wpedantic -Werror`, `fant_copy_runtime_dlls`) plus CTest targets `game_client_headless_smoke` (`--max-frames 5` under `SDL_VIDEODRIVER=dummy`), `game_client_invalid_args` (`WILL_FAIL TRUE`), and `game_core_boundary_isolation` in `CMakeLists.txt`.
* **Public Interfaces / CMake Targets Available:**
  * `game_client` executable (`--max-frames <positive-integer>`)
  * `tests/check_boundary_isolation.cmake` (`game_core_boundary_isolation` CTest check)

### Issue #29 — Implement HLSL-to-DXBC (`d3dcompiler_47`) shader loader and graybox/debug-line shaders
* **Date:** 2026-12-25
* **Changes:**
  * Added `src/platform_sdl3/shader_loader.hpp` and `src/platform_sdl3/shader_loader.cpp` in `namespace platform_sdl3` providing `ShaderStage`, `CompiledShader`, `ShaderPair`, `compile_hlsl_to_dxbc` (wrapping Windows `D3DCompile` / `d3dcompiler_47` with RAII COM blob release and `noexcept` allocation guards), `compile_graybox_lit_shaders`, and `compile_debug_line_shaders`.
  * Built-in SM 5.1 HLSL shaders follow `SDL_GPU` D3D12 rules (`TEXCOORD0`/`TEXCOORD1` vertex semantics, `register(b0, space1)` vertex uniform buffers, `register(b0, space3)` fragment uniform buffers, `column_major float4x4`).
  * Linked `d3dcompiler_47` privately into `platform_sdl3` on `WIN32`, added `src/platform_sdl3/shader_loader.cpp`, and registered headless `test_shader_loader` (`tests/test_shader_loader.cpp`, `fant_copy_runtime_dlls`) in `CMakeLists.txt`.
* **Public Interfaces / CMake Targets Available:**
  * `platform_sdl3::ShaderStage` (`Vertex`, `Fragment`)
  * `platform_sdl3::CompiledShader`, `platform_sdl3::ShaderPair`
  * `platform_sdl3::compile_hlsl_to_dxbc(...) noexcept`
  * `platform_sdl3::compile_graybox_lit_shaders() noexcept`
  * `platform_sdl3::compile_debug_line_shaders() noexcept`
  * `test_shader_loader` CTest target

### Issue #23 — Add MISRA C++17 3D math types, matrices, and ray/AABB helpers
* **Date:** 2026-12-22
* **Changes:**
  * Added `src/game_core/math_3d.hpp` and `src/game_core/math_3d.cpp` in `namespace game_core` locking the canonical right-handed Y-up coordinate system (`+X` right, `+Y` up, `-Z` forward, `1.0F = 1 meter`, column-major `Mat4f`, zero-to-one `[0, 1]` NDC clip depth matching `SDL_GPU`).
  * Implemented trivially copyable `Vec3f`, `Mat4f`, `Transform3D`, `Aabb3D`, and `Ray3D` with safe single-precision vector/angle ops, TRS matrix builders, right-handed `mat4_look_at_rh`, `[0, 1]` `mat4_perspective_rh_zo`, AABB validation/overlap, and axis-parallel-safe slab `ray_intersects_aabb`.
  * Added `src/game_core/math_3d.cpp` to `game_core` and registered `test_math_3d` (`tests/test_math_3d.cpp`) in `CMakeLists.txt`.
* **Public Interfaces / CMake Targets Available:**
  * `game_core::kPi`, `kTwoPi`, `kHalfPi`, `kDegToRad`
  * `game_core::Vec3f`, `Mat4f`, `Transform3D`, `Aabb3D`, `Ray3D`
  * `game_core::vec3_add`, `vec3_sub`, `vec3_scale`, `vec3_dot`, `vec3_cross`, `vec3_length_sq`, `vec3_length`, `normalize_vec3`, `yaw_forward_xz`, `yaw_right_xz`, `wrap_angle_radians`
  * `game_core::mat4_identity`, `mat4_multiply`, `mat4_transform_point`, `mat4_translation`, `mat4_rotation_y`, `mat4_rotation_x`, `mat4_scale`, `mat4_from_transform`, `mat4_look_at_rh`, `mat4_perspective_rh_zo`
  * `game_core::aabb_is_valid`, `aabb_intersects`, `ray_intersects_aabb`
  * `test_math_3d` CTest target


### Issue #24 — Upgrade `InputFrame` and SDL3 `input_mapper` for 3D Hybrid MMO controls
* **Date:** 2026-12-25
* **Changes:**
  * Extended `game_core::InputFrame` in `src/game_core/input_frame.hpp` with `kDefaultViewportWidth` (`1280U`), `kDefaultViewportHeight` (`720U`), `look_delta_x`, `look_delta_y`, `zoom_delta`, `mouse_left_held`, `mouse_right_held`, `jump_held`, `jump_pressed`, `sprint_held`, `viewport_width`, and `viewport_height` while preserving trivial copyability and existing fields.
  * Updated `game_core::validate_input_frame` in `src/game_core/input_frame.cpp` to reject non-finite look/zoom deltas and zero viewport dimensions.
  * Added caller-owned `platform_sdl3::InputPollState`, `update_jump_pressed_edge`, and stateful 4-arg `poll_input_frame(SDL_Window*, InputPollState&, std::uint64_t, float)` in `src/platform_sdl3/input_mapper.{hpp,cpp}` supporting LMB/RMB-gated orbit mouse motion, wheel zoom accumulation, rising-edge `jump_pressed`, Left/Right Shift `sprint_held`, window resize propagation, and best-effort relative mouse capture during LMB/RMB drags while retaining the 2-arg `poll_input_frame` overload until cutover.
  * Expanded `tests/test_input_frame.cpp` and `tests/test_input_mapper.cpp` covering all new 3D validation guards, mouse/wheel/resize translation, jump rising edge, Shift sprint, and headless live polling.
* **Public Interfaces / CMake Targets Available:**
  * `game_core::kDefaultViewportWidth`, `game_core::kDefaultViewportHeight`
  * Extended `game_core::InputFrame` & `game_core::validate_input_frame`
  * `platform_sdl3::InputPollState`
  * `platform_sdl3::update_jump_pressed_edge(InputPollState&, game_core::InputFrame&) noexcept`
  * `platform_sdl3::poll_input_frame(SDL_Window*, InputPollState&, std::uint64_t, float) noexcept`


### Issue #25 — Implement fixed-capacity `RenderScene3D` command buffer in `game_core`
* **Date:** 2026-12-25
* **Changes:**
  * Added `src/game_core/render_scene_3d.hpp` and `src/game_core/render_scene_3d.cpp` in `namespace game_core` implementing `MeshId` (`Box`, `CharacterProxy`, `GroundGrid`), `CameraState3D`, `validate_camera_state_3d`, `DirectionalLight3D`, `DrawMeshCommand`, `DebugLineCommand`, and caller-owned trivially copyable `RenderScene3D` (`kMaxMeshCommands = 256U`, `kMaxDebugLines = 512U`, zero heap allocation, iterator-offset bounds-checked `push_mesh`/`push_line`/`get_mesh`/`get_line`, and atomic 12-edge `push_aabb_wireframe`).
  * Added `src/game_core/render_scene_3d.cpp` to `game_core` and registered `test_render_scene_3d` (`tests/test_render_scene_3d.cpp`) in `CMakeLists.txt`.
  * Added compile-time trivial-copyability checks and unit tests covering camera validation, FIFO mesh/line preservation, overflow `BufferFull` handling, atomic `push_aabb_wireframe`, out-of-bounds `std::nullopt`, and `clear()`/refill reuse.
* **Public Interfaces / CMake Targets Available:**
  * `game_core::MeshId` (`Box`, `CharacterProxy`, `GroundGrid`)
  * `game_core::CameraState3D`, `game_core::validate_camera_state_3d(const CameraState3D&) noexcept`
  * `game_core::DirectionalLight3D`, `game_core::DrawMeshCommand`, `game_core::DebugLineCommand`
  * `game_core::RenderScene3D` (`kMaxMeshCommands = 256U`, `kMaxDebugLines = 512U`, `clear`, `set_camera`, `camera`, `set_light`, `light`, `push_mesh`, `push_line`, `push_aabb_wireframe`, `mesh_count`, `mesh_capacity`, `line_count`, `line_capacity`, `get_mesh`, `get_line`)
  * `test_render_scene_3d` CTest target


### Issue #26 — Implement modular 3D graybox arena, AABB collision, and movement/jump physics
* **Date:** 2026-12-25
* **Changes:**
  * Added `src/game_core/arena_physics_3d.hpp` and `src/game_core/arena_physics_3d.cpp` in `namespace game_core` defining `MovementConfig` (centralized run/sprint/jump/gravity/accel/turn/coyote/buffer/collider tuning), `StaticBlock3D`, fixed-capacity `ArenaGeometry3D` (`kMaxBlocks = 32U`, `60 m x 60 m` floor bounds), `Player3DState`, `build_default_graybox_arena` (stepped jump platforms, elevated terrace + high jump pad, 4 tall occlusion pillars, cover wall, low jump block, and overhead archway with clear origin spawn), `compute_player_aabb`, `validate_movement_config`, and `step_player_movement_3d`.
  * Implemented FFXIV-Legacy camera-relative WASD + LMB/RMB forward run, RMB camera-forward facing lock, Shift sprint, coyote time, pre-landing jump buffer, light-to-moderate mid-air steering, strict-overlap separated-axis sweeps (X, Z wall-sliding; Y platform landing and ceiling stop), and outer perimeter clamping.
  * Added `src/game_core/arena_physics_3d.cpp` to `game_core` and registered `test_arena_physics_3d` (`tests/test_arena_physics_3d.cpp`) in `CMakeLists.txt`.
* **Public Interfaces / CMake Targets Available:**
  * `game_core::MovementConfig`, `game_core::StaticBlock3D`, `game_core::ArenaGeometry3D`, `game_core::Player3DState`
  * `game_core::build_default_graybox_arena() noexcept`
  * `game_core::compute_player_aabb(const Vec3f&, const MovementConfig&) noexcept`
  * `game_core::validate_movement_config(const MovementConfig&) noexcept`
  * `game_core::step_player_movement_3d(Player3DState&, const InputFrame&, float, const ArenaGeometry3D&, const MovementConfig&) noexcept`
  * `test_arena_physics_3d` CTest target


### Issue #27 — Implement Classic Hybrid MMO orbit camera with zoom and raycast spring-arm occlusion
* **Date:** 2026-12-25
* **Changes:**
  * Added `src/game_core/orbit_camera_3d.hpp` and `src/game_core/orbit_camera_3d.cpp` in `namespace game_core` implementing centralized `CameraConfig`, persistent `OrbitCameraState`, `validate_camera_config`, and `update_orbit_camera_3d`.
  * Implemented Classic Hybrid MMO mouse-orbit gating (only rotates yaw/pitch while LMB or RMB is held), yaw wrapping to `[-kPi, kPi]`, pitch clamping (`[-1.22, +1.22]` rad), scroll-wheel zoom (`[3.0, 16.0]` m), deterministic ray-vs-AABB pillar pull-in with `collision_margin_meters`, floor-clearance plane clamping (`min_eye_height_above_ground`), and live viewport aspect-ratio output into `CameraState3D`.
  * Added `src/game_core/orbit_camera_3d.cpp` to `game_core` and registered `test_orbit_camera_3d` (`tests/test_orbit_camera_3d.cpp`) in `CMakeLists.txt`.
* **Public Interfaces / CMake Targets Available:**
  * `game_core::CameraConfig`, `game_core::OrbitCameraState`
  * `game_core::validate_camera_config(const CameraConfig&) noexcept`
  * `game_core::update_orbit_camera_3d(OrbitCameraState&, const InputFrame&, const Vec3f&, const ArenaGeometry3D&, const CameraConfig&, CameraState3D&) noexcept`
  * `test_orbit_camera_3d` CTest target


### Issue #28 — Implement deterministic 3D `WorldState3D` simulation tick and scene emission
* **Date:** 2026-12-25
* **Changes:**
  * Added `src/game_core/simulation_3d.hpp` and `src/game_core/simulation_3d.cpp` in `namespace game_core` implementing trivially copyable `WorldState3D`, `init_world_3d`, and `tick_3d` wiring `arena_physics_3d`, `orbit_camera_3d`, and `RenderScene3D` emission (floor `GroundGrid`, one `Box` per static obstacle, state-tinted `CharacterProxy` distinguishing grounded/sprinting/airborne states, 4 arena perimeter debug lines, and 1.5 m player forward-facing debug ray).
  * Added `src/game_core/simulation_3d.cpp` to `game_core` and registered `test_simulation_3d` (`tests/test_simulation_3d.cpp`) in `CMakeLists.txt` covering uninitialized/invalid guards, LMB free-orbit vs. RMB steer-orbit, scene counts/tints, and bit-identical multi-tick deterministic replay.
* **Public Interfaces / CMake Targets Available:**
  * `game_core::WorldState3D`
  * `game_core::init_world_3d(WorldState3D&) noexcept`
  * `game_core::tick_3d(WorldState3D&, const InputFrame&, RenderScene3D&) noexcept`
  * `test_simulation_3d` CTest target


### Issue #30 — Implement RAII `GpuContext` for resizable `SDL_GPU` window, depth target, and headless mode
* **Date:** 2026-12-25
* **Changes:**
  * Added `src/platform_sdl3/gpu_context.hpp` and `src/platform_sdl3/gpu_context.cpp` in `namespace platform_sdl3` providing `GpuContextConfig` (`1280 x 720`, `resizable`, `enable_vsync`, `debug_mode`, `headless`) and move-only RAII `GpuContext` managing SDL3 video, resizable window, `SDL_GPUDevice` (`SDL_GPU_SHADERFORMAT_DXBC`), window swapchain claim + best-effort VSync, `D32_FLOAT` depth texture allocation/resize (`ensure_depth_texture`), explicit headless CI mode, and strict reverse-order teardown across normal exit, partial-init errors, and moves.
  * Added `src/platform_sdl3/gpu_context.cpp` to `platform_sdl3` and registered headless `test_gpu_context` (`tests/test_gpu_context.cpp`, `fant_copy_runtime_dlls`, `ENVIRONMENT "SDL_VIDEODRIVER=dummy"`) in `CMakeLists.txt`.
* **Public Interfaces / CMake Targets Available:**
  * `platform_sdl3::GpuContextConfig`
  * `platform_sdl3::GpuContext` (`kDepthFormat`, `create`, `ensure_depth_texture`, `window`, `device`, `depth_texture`, `swapchain_format`, `drawable_width`, `drawable_height`, `is_headless`, `is_valid`)
  * `test_gpu_context` CTest target


### Issue #31 — Implement procedural 3D graybox meshes (`Box`, `CharacterProxy` with visor, `GroundGrid`)
* **Date:** 2026-12-25
* **Changes:**
  * Added `src/platform_sdl3/graybox_meshes.hpp` and `src/platform_sdl3/graybox_meshes.cpp` in `namespace platform_sdl3` defining tightly packed vertex structs (`LitVertex3D` = 24 bytes, `DebugLineVertex3D` = 28 bytes), `MeshGeometry3D`, exhaustive `build_mesh_geometry(game_core::MeshId)` (flat-shaded CCW unit `Box`, 12-sided upright cylinder + protruding `-Z` forward visor `CharacterProxy`, and `+Y` `GroundGrid` quad), and `append_ground_grid_lines` (paired `LINELIST` vertices shading origin, major, and minor meter-scale grid lines).
  * Added `src/platform_sdl3/graybox_meshes.cpp` to `platform_sdl3` and registered headless `test_graybox_meshes` (`tests/test_graybox_meshes.cpp`, `fant_copy_runtime_dlls`) in `CMakeLists.txt` verifying bounds, outward CCW triangle winding, unit-length normals, forward visor orientation, and grid-line edge cases.
* **Public Interfaces / CMake Targets Available:**
  * `platform_sdl3::LitVertex3D`, `platform_sdl3::DebugLineVertex3D`, `platform_sdl3::MeshGeometry3D`
  * `platform_sdl3::build_mesh_geometry(game_core::MeshId)`
  * `platform_sdl3::append_ground_grid_lines(...)`
  * `test_graybox_meshes` CTest target


### Issue #32 — Implement `SDL_GPU` 3D lit-graybox and debug-line renderer (`Renderer3D`)
* **Date:** 2026-12-25
* **Changes:**
  * Added `src/platform_sdl3/renderer_3d.hpp` and `src/platform_sdl3/renderer_3d.cpp` in `namespace platform_sdl3` providing move-only RAII `Renderer3D` managing the depth-tested directional-lit triangle pipeline (`SDL_GPU_CULLMODE_BACK`, CCW front face, `D32_FLOAT` `LESS` depth test/write), the depth-tested `LINELIST` debug/grid line pipeline, static GPU vertex/index buffers uploaded once for all `game_core::MeshId` primitives (`Box`, `CharacterProxy`, `GroundGrid`), and a reusable dynamic line vertex + staging transfer buffer (`4096U` vertices, zero per-frame allocations).
  * Implemented `Renderer3D::render(GpuContext&, const game_core::RenderScene3D&)` supporting minimized-window swapchain skips, live depth-target resize via `GpuContext::ensure_depth_texture`, meter-scale ground grid + `DebugLineCommand` uploads, per-mesh uniform push, and headless verification mode matching `GpuContext::is_headless()`.
  * Added `src/platform_sdl3/renderer_3d.cpp` to `platform_sdl3` and registered headless `test_renderer_3d` (`tests/test_renderer_3d.cpp`, `fant_copy_runtime_dlls`, `ENVIRONMENT "SDL_VIDEODRIVER=dummy"`) in `CMakeLists.txt`.
* **Public Interfaces / CMake Targets Available:**
  * `platform_sdl3::Renderer3D` (`create`, `render`, `is_valid`, `is_headless`)
  * `test_renderer_3d` CTest target


### Issue #33 — Wire 1280x720 resizable 3D `game_client` main loop, `--headless` smoke test, and remove superseded 2D files
* **Date:** 2026-12-25
* **Changes:**
  * Rewrote `src/platform_sdl3/main.cpp` to wire `GpuContext` (1280x720 resizable `SDL_GPU` window, VSync, explicit `--headless` CLI flag and `SDL_VIDEODRIVER=dummy` auto-headless fallback), `Renderer3D` (destroyed strictly before `GpuContext`), `game_core::WorldState3D` + `init_world_3d`, `RenderScene3D`, `FrameClock`, and `InputPollState` (consuming one-shot `look_delta_x/y`, `zoom_delta`, and `jump_pressed` strictly on `step == 0U` during multi-step catch-up frames).
  * Removed superseded Milestone 1 2D framework files (`render_command.{hpp,cpp}`, `simulation.{hpp,cpp}`, `sdl_context.{hpp,cpp}`, `renderer.{hpp,cpp}`, `test_render_command_buffer.cpp`, `test_simulation.cpp`, `test_sdl_context.cpp`, `test_sdl_renderer.cpp`) and decoupled `tests/test_input_mapper.cpp` from deleted `SdlContext`.
  * Updated `CMakeLists.txt` (`game_client_headless_smoke` runs `game_client --headless --max-frames 5`) and strengthened `tests/check_boundary_isolation.cmake` to reject `<d3dcompiler.h>`, `<d3d12.h>`, and `<windows.h>` includes inside `src/game_core/`.
  * Verified both headless CTest (`17/17`), `clang-tidy`, and live 5-frame D3D12 `SDL_GPU` execution (`build/game_client.exe --max-frames 5` exited `0` with zero errors).
* **Public Interfaces / CMake Targets Available:**
  * `game_client` 3D sandbox executable (`[--headless] [--max-frames <positive-integer>]`)
  * Milestone 2 (`epic:3d-movement-sandbox`) complete across `game_core` and `platform_sdl3`

### Issue #45 — Extend `InputFrame`, `input_mapper`, and `orbit_camera_3d` for skill keys `1`–`4` and `Tab` crosshair toggle
* **Date:** 2026-12-26
* **Changes:**
  * Extended `src/game_core/input_frame.hpp` with `game_core::kSkillSlotCount` (`4U`), `InputFrame::skill_held`, `InputFrame::skill_pressed`, and `InputFrame::crosshair_cam_active` while preserving trivial copyability and zero heap allocation.
  * Updated `src/game_core/orbit_camera_3d.{hpp,cpp}` so mouse look deltas orbit yaw/pitch whenever LMB, RMB, or `crosshair_cam_active` is enabled.
  * Extended `platform_sdl3::InputPollState` and `src/platform_sdl3/input_mapper.{hpp,cpp}` with `update_skill_and_camera_edges`, top-row number keys `1`–`4` mapping + rising edges, `Tab` rising-edge crosshair camera toggling, free mouse-look delta accumulation, and relative-mouse capture while `crosshair_cam_active` is true.
  * Expanded `tests/test_input_frame.cpp`, `tests/test_input_mapper.cpp`, and `tests/test_orbit_camera_3d.cpp` covering skill slots `1`–`4`, `Tab` toggle stability, free mouse-look accumulation, bounds safety, and crosshair camera orbiting.
* **Public Interfaces / CMake Targets Available:**
  * `game_core::kSkillSlotCount` (`4U`)
  * Extended `game_core::InputFrame` (`skill_held`, `skill_pressed`, `crosshair_cam_active`)
  * Extended `platform_sdl3::InputPollState` (`prev_skill_held`, `prev_crosshair_toggle_held`, `crosshair_cam_active`)
  * `platform_sdl3::update_skill_and_camera_edges(InputPollState&, bool, game_core::InputFrame&) noexcept`

### Issue #46 — Add procedural `MeshId::Sphere` mesh to `RenderScene3D`, `graybox_meshes`, and `Renderer3D`
* **Date:** 2026-12-26
* **Changes:**
  * Added `MeshId::Sphere = 3U` (`radius = 0.5F`, unit diameter inscribed in `[-0.5, 0.5]^3`) to `src/game_core/render_scene_3d.hpp`.
  * Implemented indexed CCW UV-sphere generation (`12` longitude slices x `8` latitude stacks, 86 vertices, 168 non-degenerate outward-wound triangles) in `src/platform_sdl3/graybox_meshes.{hpp,cpp}` under an exhaustive `switch (mesh_id)`.
  * Expanded `Renderer3D::kMeshSlotCount` to `4U`, added `MeshId::Sphere` to `mesh_slot_index` and static GPU buffer staging in `src/platform_sdl3/renderer_3d.{hpp,cpp}`.
  * Expanded `tests/test_graybox_meshes.cpp`, `tests/test_renderer_3d.cpp`, and `tests/test_render_scene_3d.cpp` verifying sphere radius/bounds, unit outward normals, outward CCW triangle cross-products, and headless `Renderer3D` submission; also verified live 5-frame D3D12 `SDL_GPU` upload.
* **Public Interfaces / CMake Targets Available:**
  * `game_core::MeshId::Sphere` (`3U`)
  * `platform_sdl3::build_mesh_geometry(game_core::MeshId::Sphere)` and static GPU upload in `platform_sdl3::Renderer3D`

### Issue #47 — Add combat `MovementModifier` (cast speed scaling, facing lock, dash override) to `arena_physics_3d`
* **Date:** 2026-12-26
* **Changes:**
  * Added `game_core::kMaxMovementSpeedMultiplier` (`2.0F`), trivially copyable `game_core::MovementModifier`, `validate_movement_modifier`, and the 6-argument `step_player_movement_3d(..., const MovementModifier&)` overload in `src/game_core/arena_physics_3d.{hpp,cpp}` while keeping the 5-argument overload delegating with default `MovementModifier{}`.
  * Implemented moving-cast run-speed scaling (`speed_multiplier`), sprint gating (`allow_sprint`), smooth camera-forward facing alignment (`lock_facing_to_camera` and `InputFrame::crosshair_cam_active`), instant launch facing alignment (`snap_facing_to_camera`), and collision-safe horizontal dash override (`dash_override_active` + `dash_velocity_xz` swept cleanly against arena blocks and outer perimeter).
  * Expanded `tests/test_arena_physics_3d.cpp` covering trivial copyability, modifier validation guards, `0.45x` / `0.0x` cast slows, sprint suppression, crosshair/combat facing locks, 1-tick facing snap, and wall-clamped dashes.
* **Public Interfaces / CMake Targets Available:**
  * `game_core::kMaxMovementSpeedMultiplier` (`2.0F`)
  * `game_core::MovementModifier`
  * `game_core::validate_movement_modifier(const MovementModifier&) noexcept`
  * `game_core::step_player_movement_3d(..., const MovementModifier&) noexcept`

### Issue #48 — Add MISRA C++17 skill-shot geometry helpers and `SkillDefinition` catalog (`combat_skills`)
* **Date:** 2026-12-26
* **Changes:**
  * Added `src/game_core/combat_skills.hpp` and `src/game_core/combat_skills.cpp` in `namespace game_core` defining `SkillId`, `SkillShape`, `CastPhase`, trivially copyable `SkillDefinition`, `get_skill_definition` (starter 4-skill catalog: `QuickSlash` `1.0x`, `ChargedThrust` `0.45x` hold-to-charge, `RangedBolt` `0.75x` moving cast, `DodgeDash` i-frame burst), `validate_skill_definition`, and `skill_id_from_slot`.
  * Implemented exact zero-auto-target geometric skill-shot tests: `sphere_intersects_aabb`, `melee_arc_hits_aabb` (XZ circular sector + bisector/boundary rays + Y slab), and `melee_box_hits_aabb` (exact 2D SAT across world X/Z and thrust forward/right axes + Y slab).
  * Registered `src/game_core/combat_skills.cpp` in `game_core` and added `test_combat_skills` (`tests/test_combat_skills.cpp`) in `CMakeLists.txt`.
* **Public Interfaces / CMake Targets Available:**
  * `game_core::kMaxSkillMoveSpeedMultiplier` (`2.0F`)
  * `game_core::SkillId`, `SkillShape`, `CastPhase`, `SkillDefinition`
  * `game_core::get_skill_definition`, `validate_skill_definition`, `skill_id_from_slot`
  * `game_core::sphere_intersects_aabb`, `melee_arc_hits_aabb`, `melee_box_hits_aabb`
  * `test_combat_skills` CTest target

### Issue #49 — Implement fixed-capacity `CombatEntityPool`, `HealthState`/i-frames, and `ProjectilePool` (`combat_entities`)
* **Date:** 2026-12-26
* **Changes:**
  * Added `src/game_core/combat_entities.hpp` and `src/game_core/combat_entities.cpp` in `namespace game_core` defining `EntityFaction`, `EnemyArchetype`, `EnemyAiState`, and trivially copyable `HealthState`, `EnemyEntity`, `CombatEntityPool` (`kMaxEnemies = 16U`), `Projectile3D`, and `ProjectilePool` (`kMaxProjectiles = 32U`).
  * Implemented `apply_damage` (honoring dead status, active i-frames, HP clamping, and hit-flash), `tick_health_timers`, `compute_enemy_aabb`, `build_default_combat_enemies` (spawning `TrainingDummy` at `(0, 0, -6.5)` and `TelegraphStriker` at `(-6, 0, -12)` clear of all default arena obstacles), `spawn_projectile`, and linear non-homing `step_projectiles` (with swept/endpoint collision against static arena blocks, perimeter bounds, living enemies, and player).
  * Registered `src/game_core/combat_entities.cpp` in `game_core` and added `test_combat_entities` (`tests/test_combat_entities.cpp`) in `CMakeLists.txt`.
* **Public Interfaces / CMake Targets Available:**
  * `game_core::kDefaultHitFlashSeconds` (`0.15F`)
  * `game_core::EntityFaction`, `EnemyArchetype`, `EnemyAiState`
  * `game_core::HealthState`, `EnemyEntity`, `CombatEntityPool`, `Projectile3D`, `ProjectilePool`
  * `game_core::apply_damage`, `tick_health_timers`, `compute_enemy_aabb`, `build_default_combat_enemies`, `spawn_projectile`, `step_projectiles`
  * `test_combat_entities` CTest target

### Issue #50 — Implement player skill-shot combat state machine (`player_combat`)
* **Date:** 2026-12-26
* **Changes:**
  * Added `src/game_core/player_combat.hpp` and `src/game_core/player_combat.cpp` in `namespace game_core` implementing `kPlayerRespawnDelaySeconds` (`2.5F`), trivially copyable `ActiveSkillVisual` and `PlayerCombatState`, `compute_ranged_aim_direction` (horizontal Hybrid MMO vs. camera-center raycast Crosshair mode), and `step_player_combat`.
  * Implemented all four zero-auto-target starter skills (`QuickSlash` full-speed arc with single-hit-per-swing guard, `ChargedThrust` `0.45x` hold-to-charge corridor with early vs. full charge scaling, `RangedBolt` `0.75x` moving-cast linear bolt launcher, and `DodgeDash` cast-canceling directional burst with i-frames) plus `2.5 s` player defeat/respawn handling.
  * Registered `src/game_core/player_combat.cpp` in `game_core` and added `test_player_combat` (`tests/test_player_combat.cpp`) in `CMakeLists.txt`.
* **Public Interfaces / CMake Targets Available:**
  * `game_core::kPlayerRespawnDelaySeconds` (`2.5F`)
  * `game_core::ActiveSkillVisual`, `PlayerCombatState`
  * `game_core::compute_ranged_aim_direction(...) noexcept`
  * `game_core::step_player_combat(...) noexcept`
  * `test_player_combat` CTest target

### Issue #51 — Implement deterministic Enemy AI state machine (`TrainingDummy` and `TelegraphStriker`) (`enemy_ai`)
* **Date:** 2026-12-26
* **Changes:**
  * Added `src/game_core/enemy_ai.hpp` and `src/game_core/enemy_ai.cpp` in `namespace game_core` implementing trivially copyable `EnemyAiConfig`, `validate_enemy_ai_config`, and `step_enemies_ai` dispatching exhaustively over `EnemyArchetype` and `EnemyAiState`.
  * Implemented `TrainingDummy` (stationary home anchor, `4.0 s` idle regeneration, `3.0 s` defeat respawn) and `TelegraphStriker` (`Idle -> Chase` with separated X/Z obstacle-sliding sweeps and home leash -> stationary non-tracking `Telegraph` lock -> single-impact `Attack` honoring player i-frames -> `Recover` -> `Dead/Respawn`).
  * Registered `src/game_core/enemy_ai.cpp` in `game_core` and added `test_enemy_ai` (`tests/test_enemy_ai.cpp`) in `CMakeLists.txt`.
* **Public Interfaces / CMake Targets Available:**
  * `game_core::EnemyAiConfig`
  * `game_core::validate_enemy_ai_config(const EnemyAiConfig&) noexcept`
  * `game_core::step_enemies_ai(...) noexcept`
  * `test_enemy_ai` CTest target

### Issue #52 — Implement 3D world-space combat visual emitters (`combat_visuals_3d`)
* **Date:** 2026-12-26
* **Changes:**
  * Added `src/game_core/combat_visuals_3d.hpp` and `src/game_core/combat_visuals_3d.cpp` in `namespace game_core` implementing `select_player_combat_color` (strict priority across dead, hit-flash, Dodge i-frames, casting/active, airborne, sprint, and grounded states), `emit_combat_meshes` (living enemy `CharacterProxy` + hit-flash, `MeshId::Sphere` projectiles, camera-facing 3D overhead HP bars, and player cast/charge progress bar with ready tint shift), and `emit_combat_debug_lines` (`QuickSlash` 12-line fan arc, `ChargedThrust` active & live-charging 12-line oriented corridor wireframe, `TelegraphStriker` 16-segment outer/expanding-inner warning & blast rings, and 4-line near-plane crosshair reticle).
  * Registered `src/game_core/combat_visuals_3d.cpp` in `game_core` and added `test_combat_visuals_3d` (`tests/test_combat_visuals_3d.cpp`) in `CMakeLists.txt` covering tint priority, exact mesh/line counts, and `BufferFull` overflow propagation.
* **Public Interfaces / CMake Targets Available:**
  * `game_core::kSlashArcSegmentCount`, `kThrustCorridorLineCount`, `kTelegraphRingSegmentCount`, `kCrosshairLineCount`
  * `game_core::select_player_combat_color(...) noexcept`
  * `game_core::emit_combat_meshes(...) noexcept`
  * `game_core::emit_combat_debug_lines(...) noexcept`
  * `test_combat_visuals_3d` CTest target

### Issue #53 — Wire skill-shot combat simulation and 3D combat visuals into `WorldState3D` (`simulation_3d`)
* **Date:** 2026-12-26
* **Changes:**
  * Extended `game_core::WorldState3D` in `src/game_core/simulation_3d.hpp` with `enemy_ai_config`, `player_combat`, `enemies`, and `projectiles` while preserving trivial copyability and zero heap allocation.
  * Updated `init_world_3d` and `tick_3d` in `src/game_core/simulation_3d.cpp` to validate `EnemyAiConfig`, spawn default combat enemies (`TrainingDummy` + `TelegraphStriker`), execute the complete deterministic combat loop (`step_player_combat` -> `step_player_movement_3d(..., movement_modifier)` -> `step_projectiles` -> `step_enemies_ai` -> `update_orbit_camera_3d`), and emit all arena and 3D world-space combat meshes/debug lines via `select_player_combat_color`, `emit_combat_meshes`, and `emit_combat_debug_lines`.
  * Expanded `tests/test_simulation_3d.cpp` verifying `EnemyAiConfig` rejection, crosshair reticle & orbit, integrated `QuickSlash`/`ChargedThrust`/`RangedBolt` (including pillar blocking)/`DodgeDash` vs. `TelegraphStriker`, and bit-identical multi-tick combat replay.
* **Public Interfaces / CMake Targets Available:**
  * Extended `game_core::WorldState3D`, `init_world_3d`, and `tick_3d` integrating full Milestone 3 combat simulation and visuals

### Issue #54 — Wire `skill_pressed` catch-up clearing in `game_client` and run Milestone 3 end-to-end verification
* **Date:** 2026-12-26
* **Changes:**
  * Updated `step_simulation_3d` in `src/platform_sdl3/main.cpp` to clear `step_input.skill_pressed.fill(false)` on catch-up steps (`step > 0U`) alongside `look_delta_x`, `look_delta_y`, `zoom_delta`, and `jump_pressed` while preserving `step_input.skill_held` for hold-to-charge skills (`ChargedThrust`).
  * Updated `gpu_config.title` in `src/platform_sdl3/main.cpp` to `"Fantasy Game - 3D Skill-Shot Combat Sandbox"`.
  * Verified end-to-end Milestone 3 (`epic:skillshot-combat-sandbox`): full CTest suite (`22/22` including `game_client_headless_smoke`, `game_client_invalid_args`, and `game_core_boundary_isolation`), `clang-tidy -p build src/game_core/*.cpp` (0 user-code warnings), and live 5-frame D3D12 `SDL_GPU` execution (`build/game_client.exe --max-frames 5` exited `0` with zero stderr output).
* **Public Interfaces / CMake Targets Available:**
  * `game_client` 3D skill-shot combat sandbox executable (`[--headless] [--max-frames <positive-integer>]`)
  * Milestone 3 (`epic:skillshot-combat-sandbox`) complete across `game_core` and `platform_sdl3`
