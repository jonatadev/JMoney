# Contribuindo com o JMoney

Este projeto segue rigorosamente a especificação [**Conventional Commits v1.0.0**](https://www.conventionalcommits.org/en/v1.0.0/).

## Formato das Mensagens de Commit

```text
<tipo>[escopo opcional][! opcional]: <descrição>

[corpo opcional]

[rodapé(s) opcional(is)]
```

### Tipos Permitidos

| Tipo | Quando usar |
| :--- | :--- |
| `feat` | Nova funcionalidade (corresponde a `MINOR` no SemVer) |
| `fix` | Correção de bug (corresponde a `PATCH` no SemVer) |
| `docs` | Alterações apenas em documentação (`README.md`, `CONTRIBUTING.md`, comentários) |
| `style` | Formatação, espaços, ponto e vírgula (sem alteração de lógica) |
| `refactor` | Refatoração de código que não corrige bug nem adiciona funcionalidade |
| `perf` | Melhoria de desempenho |
| `test` | Adição ou correção de testes |
| `build` | Alterações no sistema de build (`CMakeLists.txt`, Emscripten, dependências) |
| `ci` | Alterações em workflows de CI/CD (`.github/workflows/*`) |
| `chore` | Tarefas de manutenção que não modificam `src/` nem testes |
| `revert` | Reversão de um commit anterior |

### Escopos Sugeridos

`ledger`, `tui`, `wasm`, `web`, `bacen`, `cmake`, `pages`, `repo`

### Breaking Changes

Mudanças incompatíveis (`MAJOR` no SemVer) devem incluir `!` antes de `:` ou o rodapé `BREAKING CHANGE: <descrição>`.

### Exemplos

```text
feat(wasm): add localStorage persistence for browser ledger
fix(ledger): prevent posting unbalanced double-entry batch
docs(readme): add GitHub Pages deployment instructions
ci(pages): compile C++23 target with Emscripten SDK
feat(ledger)!: change binary snapshot header to JMNYBIN3

BREAKING CHANGE: main.dat snapshots from v2 are no longer readable directly.
```

### Coautoria

Quando houver coautores (incluindo assistentes de IA), inclua o rodapé após uma linha em branco:

```text
Co-authored-by: Google Antigravity <176961590+gemini-code-assist[bot]@users.noreply.github.com>
```
