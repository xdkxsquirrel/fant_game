---
name: Agent Task
about: Atomic, machine-parseable engineering task governed by AGENTS.md
title: ""
labels: ["agent-task", "status:todo"]
assignees: ""
---

## Task Metadata
```yaml
priority: high # high | medium | low
depends_on: [] # e.g., [1, 2] (exact GitHub Issue numbers)
verify_cmd: "<exact command that exits 0 on pass; include clang-tidy for src/game_core/>"
context_files:
  - "CMakeLists.txt"
  - "AGENTS.md"
```

## Dependencies
<!-- List exact issue links (e.g., - #1) or "None" -->
None

## User Story
As a <role>, I want <capability> so that <outcome>.

## Technical Specification
* Concrete implementation details, function signatures, data structures, or file paths.
* Edge cases to handle.

## Acceptance Criteria
- [ ] Criterion 1 (mapped to automated test)
- [ ] Criterion 2 (mapped to automated test)
- [ ] Code compiles cleanly with zero warnings and passes linter
