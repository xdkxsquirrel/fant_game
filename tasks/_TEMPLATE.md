---

### `tasks/_TEMPLATE.md`

Create this file alongside `AGENTS.md` so both Antigravity and Claude Code stamp out identical, machine-parseable stories:

```markdown
---
id: "001"
title: "Short descriptive title"
status: todo # todo | in-progress | done | blocked
priority: high # high | medium | low
depends_on: [] # e.g., ["001", "002"]
assigned_agent: ""
verify_cmd: "<exact shell command that exits 0 on pass>"
context_files:
  - "src/main.cpp"
  - "include/config.h"
completed_at: ""
---

## User Story
As a <role>, I want <capability> so that <outcome>.

## Technical Specification
* Concrete implementation details, function signatures, data structures, or file paths.
* Edge cases to handle.

## Acceptance Criteria
- [ ] Criterion 1 (mapped to automated test)
- [ ] Criterion 2 (mapped to automated test)
- [ ] Code compiles cleanly with zero warnings and passes linter

## Execution Log
<!-- Agents append timestamps, commits, and verification output below -->