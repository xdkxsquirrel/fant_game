---
id: "001"
title: "Bootstrap CMake build system, CTest harness, and project state files"
status: done
priority: high
depends_on: []
assigned_agent: "antigravity"
verify_cmd: "cmake -B build -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON && cmake --build build -j && ctest --test-dir build --output-on-failure"
context_files:
  - "CMakeLists.txt"
  - "AGENTS.md"
  - "PROGRESS.md"
  - ".clang-tidy"
completed_at: "2026-12-09T22:55:00-06:00"
---

## User Story
As a developer and autonomous worker agent, I want a working CMake + CTest + SDL3 build configuration and initialized project state files so that every subsequent framework task can compile, link SDL3, run automated tests, and export `compile_commands.json` for `clang-tidy`.

## Technical Specification
* Update `CMakeLists.txt` at the repository root:
  * Add `cmake_minimum_required(VERSION 3.24)` and `project(fant_game VERSION 0.1.0 LANGUAGES CXX)`.
  * Force `set(CMAKE_EXPORT_COMPILE_COMMANDS ON)` so `build/compile_commands.json` is generated for `clang-tidy`.
  * Enable testing with `include(CTest)` (and guard tests under `if(BUILD_TESTING)`).
  * Create an `INTERFACE` target `game_core_strict_options` that enforces `cxx_std_17` and the MISRA-style GCC/Clang flags (`-fno-exceptions`, `-fno-rtti`, `-Wall`, `-Wextra`, `-Wpedantic`, `-Werror`, `-Wconversion`, `-Wsign-conversion`, `-Wdouble-promotion`, `-Wshadow`, `-Wold-style-cast`, `-Wnull-dereference`, `-Wformat=2`, `-Wundef`, `-Wswitch-enum`).
  * Resolve `SDL3::SDL3` via `find_package(SDL3 CONFIG QUIET)`. If not found locally, fall back to `FetchContent` (`https://github.com/libsdl-org/SDL.git`, pinned `GIT_TAG release-3.4.22`, `GIT_SHALLOW TRUE`, with `SDL_TESTS OFF`, `SDL_TEST_LIBRARY OFF`, `SDL_EXAMPLES OFF`, `SDL_SHARED OFF`, `SDL_STATIC ON`) so builds succeed out of the box even without system-installed SDL3.
  * Provide a reusable helper function `fant_copy_runtime_dlls(target_name)` that copies `$<TARGET_RUNTIME_DLLS:${target_name}>` on `WIN32` when non-empty (prevents missing `SDL3.dll` failures when linking against shared system SDL3).
  * Remove the broken placeholder `add_library(game_core ...)` and `add_executable(game_client ...)` lines referencing non-existent source files; subsequent tasks will register `game_core`, `platform_sdl3`, and `game_client` incrementally.
  * Register a bootstrap CTest smoke check (`bootstrap_state_files`) verifying `PROGRESS.md` exists and is readable (`${CMAKE_COMMAND} -E cat ${CMAKE_SOURCE_DIR}/PROGRESS.md`), plus verify at configure time that `TARGET SDL3::SDL3` exists (`if(NOT TARGET SDL3::SDL3) message(FATAL_ERROR ...) endif()`).
* Create `PROGRESS.md` with an initial header, repository architecture summary (`src/game_core/` vs. `src/platform_sdl3/`), and an append-only task log section.
* Update `AGENTS.md` Section 2 only, replacing the command placeholders with concrete project commands:
  * Configure: `cmake -B build -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON`
  * Build: `cmake --build build -j`
  * Unit Test (Single): `ctest --test-dir build -R <test_name> --output-on-failure`
  * Full Test Suite: `ctest --test-dir build --output-on-failure`
  * Lint / Static Analysis: `clang-tidy -p build src/game_core/*.cpp`

## Acceptance Criteria
- [x] `cmake -B build -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON` succeeds and resolves target `SDL3::SDL3`
- [x] `cmake --build build -j` succeeds with zero warnings or errors
- [x] `ctest --test-dir build --output-on-failure` executes and passes `bootstrap_state_files`
- [x] `PROGRESS.md` exists and `AGENTS.md` Section 2 contains concrete build, test, and lint commands

## Execution Log
<!-- Agents append timestamps, commits, and verification output below -->
* **2026-12-09T22:55:00-06:00** (`antigravity` on `feat/task-001-bootstrap-cmake-and-tooling`):
  * Implemented root `CMakeLists.txt` (`game_core_strict_options`, `SDL3::SDL3` via `find_package` + pinned `FetchContent` `release-3.4.22`, `fant_copy_runtime_dlls`, `bootstrap_state_files` CTest), created `PROGRESS.md`, and filled concrete commands into `AGENTS.md` Section 2.
  * Verification passed (`exit 0`): `cmake -B build -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON`, `cmake --build build -j` (built `libSDL3.a` cleanly, generated `build/compile_commands.json`), and `ctest --test-dir build --output-on-failure` (`1/1 Test #1: bootstrap_state_files ... Passed`).
