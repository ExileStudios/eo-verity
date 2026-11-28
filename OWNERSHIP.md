# Lane ownership

| Path | Owner |
|---|---|
| `server/`, `compat/core/`, `tests/server/` | server lane (branch `lane/server`) |
| `client/`, `platform/`, `tests/client/`, `tests/e2e/` | client lane (branch `lane/client`) |
| root files (`README.md`, `CMakeLists.txt`, `OWNERSHIP.md`, `.gitignore`, `docs/`) | coordinator; lanes propose changes in their reports |

The coordinator merges lane branches into `main` at milestones.
