# Contributing to JMoney

This project strictly follows the [**Conventional Commits v1.0.0**](https://www.conventionalcommits.org/en/v1.0.0/) specification.

## Commit Message Format

```text
<type>[optional scope][optional !]: <description>

[optional body]

[optional footer(s)]
```

### Allowed Types

| Type | When to use |
| :--- | :--- |
| `feat` | A new feature (correlates with `MINOR` in SemVer) |
| `fix` | A bug fix (correlates with `PATCH` in SemVer) |
| `docs` | Documentation-only changes (`README.md`, `CONTRIBUTING.md`, comments) |
| `style` | Formatting, whitespace, semicolons (no logic change) |
| `refactor` | Code refactoring that neither fixes a bug nor adds a feature |
| `perf` | Performance improvement |
| `test` | Adding or fixing tests |
| `build` | Changes affecting the build system (`CMakeLists.txt`, Emscripten, dependencies) |
| `ci` | Changes to CI/CD workflows (`.github/workflows/*`) |
| `chore` | Maintenance tasks that do not modify `src/` or tests |
| `revert` | Reverts a previous commit |

### Suggested Scopes

`ledger`, `tui`, `wasm`, `web`, `bacen`, `cmake`, `pages`, `repo`

### Breaking Changes

Breaking API changes (`MAJOR` in SemVer) must include `!` before `:` or a `BREAKING CHANGE: <description>` footer.

### Examples

```text
feat(wasm): add localStorage persistence for browser ledger
fix(ledger): prevent posting unbalanced double-entry batch
docs(readme): add GitHub Pages deployment instructions
ci(pages): compile C++23 target with Emscripten SDK
feat(ledger)!: change binary snapshot header to JMNYBIN3

BREAKING CHANGE: main.dat snapshots from v2 are no longer readable directly.
```

### Co-authorship

When co-authors are involved (including AI assistants), add the trailer after a blank line:

```text
Co-authored-by: Google Antigravity <176961590+gemini-code-assist[bot]@users.noreply.github.com>
```
