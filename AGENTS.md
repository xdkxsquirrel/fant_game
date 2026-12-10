# AGENTS.md — Autonomous Task & Repository Protocol

This file governs all AI coding agents (Antigravity, Claude Code, and local sub-agents) operating in this repository. Follow every rule strictly.

---

## 1. Repository Layout & State Files

* `AGENTS.md` — System rules and build/test commands (symlink `CLAUDE.md` here).
* `tasks/` — Source of truth for all work items. One Markdown file per story (`001-short-slug.md`).
* `tasks/_TEMPLATE.md` — Canonical schema for new stories.
* `PROGRESS.md` — Append-only architectural and interface log read by downstream tasks.

---

## 2. Build, Lint, and Test Commands

Replace these placeholders with your exact project commands before running the worker loop:

* **Build:** `<e.g., cmake --build build -j || cargo build || npm run build>`
* **Unit Test (Single):** `<e.g., ctest --test-dir build -R <test_name> --output-on-failure>`
* **Full Test Suite:** `<e.g., ctest --test-dir build --output-on-failure || pytest>`
* **Lint / Format:** `<e.g., clang-format --dry-run --Werror src/* || ruff check .>`

---

## 3. Planner Mode: Creating Tasks

When asked to plan an epic, feature, or roadmap, **do not write implementation code**. Instead, decompose the work into atomic task files inside `tasks/`:

1. **Numbering & Naming:** Scan `tasks/` for the highest existing numeric prefix and increment sequentially (`001-init-repo.md`, `002-db-schema.md`).
2. **Atomicity Rule:** Every task must be small enough to complete in a single context window (1–3 files modified, ~150–300 lines changed max). If a story is larger, split it.
3. **Explicit Dependencies:** Populate `depends_on` in YAML frontmatter with exact task IDs (e.g., `["001", "002"]`). Never create circular dependencies.
4. **Testable Acceptance Criteria:** Every task MUST include a `verify_cmd` in frontmatter that exits `0` only when the feature works. Never create tasks whose verification is "manual inspection."
5. **Commit Plan:** Commit all newly generated `tasks/*.md` files to `main` with message `chore(tasks): add epic breakdown for <feature>` and stop for human review.

---

## 4. Worker Mode: Executing a Single Task

When invoked to work on the backlog (or a specific task ID), process **strictly ONE task per session** so context stays clean:

### Step 1: Select & Lock
1. Read `PROGRESS.md` to understand recent architectural changes.
2. Scan `tasks/*.md` (ignoring `_TEMPLATE.md`). Select the lowest-numbered task where:
   * `status: todo`
   * Every ID listed in `depends_on` has `status: done`.
   * If no task qualifies, report `NO_READY_TASKS` and exit immediately.
3. Immediately update the selected task's frontmatter to `status: in-progress` and set `assigned_agent` (`antigravity` or `claude-code`).
4. Create and switch to an isolated branch from `main`:
   ```bash
   git checkout main && git pull --ff-only
   git checkout -b feat/task-<ID>-<slug>

## 5. Architecture & MISRA C++:2023 Coding Standards

### Boundary Isolation (SDL3 vs. Game Core)
* **`src/game_core/` (MISRA C++17 Enforced):** Pure simulation, ECS, state machines, pathfinding, and combat logic.
  * **FORBIDDEN:** Never `#include <SDL3/...>` or any OS/graphics headers inside `src/game_core/`.
  * **Data Flow:** `platform_sdl3` passes a fixed-size `InputFrame` struct into `game_core::tick()`, and `game_core` writes draw commands into a caller-owned `RenderCommandBuffer` (`std::array` + count).
* **`src/platform_sdl3/` (Thin Shell):** Handles window creation, SDL3 event polling, audio playback, and rendering `RenderCommandBuffer`. Keep game rules out of this directory.

### Mandatory MISRA C++ Rules for `src/game_core/`
Agents MUST obey these constraints in all `game_core` code:
1. **No Dynamic Memory After Init:** Never use `new`, `delete`, `malloc`, `free`, `std::vector`, `std::string`, or `std::map` inside `game_core`. Use fixed-capacity `std::array<T, N>`, `std::span<T>`, or custom pre-allocated arena/pool types.
2. **No Exceptions or RTTI:** Never use `try`, `catch`, `throw`, `dynamic_cast`, or `typeid`. Return explicit `enum class ErrorCode` or `std::optional<T>` values.
3. **Explicit Types & Conversions:** Always use fixed-width integers (`std::uint32_t`, `std::int32_t`, `std::size_t`). Never rely on implicit narrowing or signed/unsigned conversions—use `static_cast<T>(...)` explicitly. Never use C-style `(type)val` casts.
4. **Initialize Everything:** Every variable and struct member must be initialized at declaration (`std::uint32_t hp{0U};`).
5. **Bounded Control Flow:** No `goto`, no recursion, and every `switch` over an `enum class` must explicitly handle all enumerators without relying on `default:` to hide missing cases.
6. **Single Exit / Guard Clauses:** Keep functions under 60 lines with clear, predictable exit paths and `const` correctness on all non-mutated parameters and methods.
7. **Verification Gate:** Every task touching `src/game_core/` MUST include `clang-tidy -p build src/game_core/*.cpp` inside its `verify_cmd` alongside `ctest`.