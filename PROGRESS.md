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

### Workflow Migration — GitHub Issues & Pull Request Protocol
* **Date:** 2026-12-10
* **Changes:**
  * Replaced local `tasks/*.md` backlog with GitHub Issues (`#1`–`#10`) using labels (`agent-task`, `status:todo|in-progress|in-review|blocked`, `priority:*`, `agent:*`, `epic:*`).
  * Updated `AGENTS.md` Planner Mode and Worker Mode to select/lock issues via `gh issue`, work on `feat/issue-<N>-<slug>` branches, open Pull Requests with `Closes #<N>`, and post Execution Logs as issue comments.
  * Replaced `tasks/_TEMPLATE.md` with `.github/ISSUE_TEMPLATE/agent-task.md`, added `CLAUDE.md` importing `@AGENTS.md`, and removed legacy `tasks/`.
