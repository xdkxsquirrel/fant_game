# AGENTS.md — Autonomous Task & Repository Protocol

This file governs all AI coding agents (Antigravity, Claude Code, and local sub-agents) operating in this repository. Follow every rule strictly.

---

## 1. Repository Layout & State Files

* `AGENTS.md` — System rules, build/test commands, and agent workflow protocol (`CLAUDE.md` imports this file for Claude Code).
* **GitHub Issues (`xdkxsquirrel/fant_game`)** — Source of truth for all work items, managed via GitHub CLI (`gh issue`) and labeled `agent-task`.
* `.github/ISSUE_TEMPLATE/agent-task.md` — Canonical machine-parseable schema for new work items.
* `PROGRESS.md` — Append-only architectural and interface log read by downstream tasks.

### GitHub Issue Label Taxonomy
* **Type:** `agent-task` (required on all agent-executable issues).
* **Workflow Status (mutually exclusive while open):**
  * `status:todo` — Queued work item not yet started.
  * `status:in-progress` — Locked and actively being implemented by an agent.
  * `status:in-review` — Implementation complete; Pull Request open awaiting human review/merge.
  * `status:blocked` — Blocked on an external dependency or human decision.
  * *(When a Pull Request merges and closes the issue, GitHub's `CLOSED` state is the authoritative `done` signal for downstream `depends_on` checks.)*
* **Priority:** `priority:high` | `priority:medium` | `priority:low`
* **Agent Lock:** `agent:antigravity` | `agent:claude-code`
* **Epic (optional):** `epic:<slug>` (e.g., `epic:basic-sdl3-framework`)

---

## 2. Build, Lint, and Test Commands

* **Configure:** `cmake -B build -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON`
* **Build:** `cmake --build build -j`
* **Unit Test (Single):** `ctest --test-dir build -R <test_name> --output-on-failure`
* **Full Test Suite:** `ctest --test-dir build --output-on-failure`
* **Lint / Static Analysis:** `clang-tidy -p build src/game_core/*.cpp`
* **GitHub CLI Auth:** Authenticate `gh` via a repo-scoped fine-grained PAT in `GH_TOKEN` (minimum permissions: `Metadata: Read-only`, `Issues: Read and write`, `Pull requests: Read and write`; add `Contents: Read and write` if pushing via the token).
* **Windows PowerShell 5.1 Note:** Do not chain commands with `&&` in Windows PowerShell 5.1; execute each command sequentially and verify `$LASTEXITCODE -eq 0`.

---

## 3. Planner Mode: Creating Tasks

When asked to plan an epic, feature, or roadmap, **do not write implementation code**. Instead, decompose the work into atomic GitHub Issues via `gh issue create`:

1. **Canonical Schema & Labels:** Format every issue body using `.github/ISSUE_TEMPLATE/agent-task.md` (`## Task Metadata` YAML block, `## Dependencies`, `## User Story`, `## Technical Specification`, `## Acceptance Criteria`). Apply `agent-task`, `status:todo`, `priority:<high|medium|low>`, and an optional `epic:<slug>` label.
2. **Atomicity Rule:** Every issue must be small enough to complete in a single context window (1–3 files modified, ~150–300 lines changed max). If a story is larger, split it.
3. **Explicit Dependencies (Topological Creation Order):** Create prerequisite issues first so their exact GitHub Issue numbers exist before creating dependent issues. Record dependencies as integer issue numbers inside `## Task Metadata` (`depends_on: [1, 2]`) and as clickable references under `## Dependencies` (`- #1`, `- #2`). Never create circular dependencies.
4. **Testable Acceptance Criteria:** Every issue MUST include a concrete `verify_cmd` in `## Task Metadata` that exits `0` only when the feature works (and MUST include `clang-tidy -p build src/game_core/*.cpp` whenever touching `src/game_core/`). Never create issues whose verification is "manual inspection."
5. **Review Gate:** Report the created issue numbers, titles, links, and dependency order to the user and stop for human review before beginning implementation.

---

## 4. Worker Mode: Executing a Single Task

When invoked to work on the backlog (or a specific issue `#N`), process **strictly ONE issue per session** so context stays clean:

### Step 1: Select & Lock
1. Read `PROGRESS.md` to understand recent architectural changes and available CMake targets/interfaces.
2. Sync local `main`:
   ```bash
   git checkout main
   git pull --ff-only
   ```
3. Query open `agent-task` issues labeled `status:todo`:
   ```bash
   gh issue list --state open --label "agent-task" --label "status:todo" --json number,title,body,labels --limit 100
   ```
4. Select the **lowest-numbered** issue (or the specific issue `#N` requested by the user) where **every** issue ID in `depends_on` has state `CLOSED` (verify each dependency with `gh issue view <dep> --json state --jq .state`).
   * If no issue qualifies, report `NO_READY_TASKS` and exit immediately.
5. Immediately lock the selected issue `#N` on GitHub before writing code:
   ```bash
   gh issue edit <N> --remove-label "status:todo" --add-label "status:in-progress" --add-label "agent:<antigravity|claude-code>"
   ```
6. Create and switch to an isolated branch from `main`:
   ```bash
   git checkout -b feat/issue-<N>-<slug>
   ```

### Step 2: Implement & Verify
1. Implement strictly within the issue's Technical Specification and Section 5 architecture/MISRA standards.
2. Run every command in the issue's `verify_cmd` and confirm exit code `0` with zero warnings or linter errors.
3. For any change touching `src/game_core/`, verify `clang-tidy -p build src/game_core/*.cpp` passes cleanly alongside `ctest`.

### Step 3: Document, Push & Open Pull Request
1. Append a concise summary entry for Issue `#N` to `PROGRESS.md` (date, changes, public interfaces / CMake targets added).
2. Commit all changes on `feat/issue-<N>-<slug>` with a conventional commit message referencing `#N` (e.g., `feat(core): add MISRA value types (#2)`).
3. Push the feature branch and open a Pull Request targeting `main` with `Closes #<N>` in the PR body (so GitHub automatically closes Issue `#N` when the PR merges):
   ```bash
   git push -u origin feat/issue-<N>-<slug>
   gh pr create --base main --head feat/issue-<N>-<slug> --title "<type>(<scope>): <summary> (#<N>)" --body "Closes #<N> ..."
   ```
4. Post an **Execution Log** comment on Issue `#N` via `gh issue comment <N>` recording the timestamp, agent name, branch, commit SHA, PR URL, and verification results.
5. Update the issue status label from `status:in-progress` to `status:in-review`:
   ```bash
   gh issue edit <N> --remove-label "status:in-progress" --add-label "status:in-review"
   ```
6. Stop and report the PR URL to the user for review/merge. Never push directly to `main` or self-merge a PR without explicit user instruction.

### Handling Blockers
* If an unresolvable blocker occurs, post the blocker details in a comment on Issue `#N`, swap `status:in-progress` to `status:blocked` (`gh issue edit <N> --remove-label "status:in-progress" --add-label "status:blocked"`), and report the block to the user.

---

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

### Documentation & Commenting Standards (All C++ Code)
Agents MUST follow these documentation rules across `src/game_core/`, `src/platform_sdl3/`, and `tests/`:
1. **Function & Type Docstrings:** Every function (header declarations, `.cpp` definitions, internal helpers, and test functions) MUST have a Doxygen-style docstring (`/** ... */`) with `@brief`, `@param` for every parameter, and `@return` for non-void functions. Public `struct`, `class`, and `enum class` declarations must also include concise docstrings.
2. **Constant Number Rationales:** Every `const` / `constexpr` numeric value (and non-obvious numeric default initializer, threshold, tolerance, or timing interval) MUST have an explanatory comment stating **why** that specific number was chosen.
3. **Control-Flow & Block Comments:** Place a concise explanatory comment directly above every `if` statement, guard clause, loop, `switch`, or logical block of code explaining what it is doing and why.
