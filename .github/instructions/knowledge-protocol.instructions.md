---
applyTo: "**"
---

# Knowledge protocol

Durable knowledge lives in `docs/knowledge/`: one Markdown file per entry,
listed in `docs/knowledge/index.md`, format in `docs/knowledge/README.md`.

## Read before

Changes to retained data, sleep/wake, the refresh schedule, concurrency,
digest formats or hardware behavior; removing apparent redundancy; or claims
about an important defect. Scan the index for the area and read the 1-3
relevant entries. Empty results don't need more searching or a question.

## Record selectively

Write an entry only for a verified, non-obvious lesson likely to prevent an
important future mistake that isn't already captured by code, docs,
instructions or another entry:

| Trigger | Kind |
|---|---|
| A dashboard behavior, data contract or workflow that should stay stable | `decision` or `domain` |
| A hardware, memory, power or API constraint, or a recurring trap | `constraint` or `trap` |
| A choice between real alternatives a future reader couldn't re-derive | `decision` |
| An unresolved, verified defect affecting an important behavior | `defect` |

Not for routine progress, refactors, dependency updates, what the diff already
shows, or speculation. If the value is marginal, skip it.

## How

1. Create `docs/knowledge/K-NNN-short-title.md` with the next free id, following
   `docs/knowledge/README.md`; fill in **Fact** (evidence first) and **Why it
   matters**. Use the areas in `docs/knowledge/kb.config.json`.
2. Cite code by path and symbol, never by line number.
3. Never edit an old entry's meaning: supersede it or mark it fixed.
4. Add or update its row in `docs/knowledge/index.md`, then tell the user the
   id and title.
5. Never record secrets, credentials, Wi-Fi details, device backups, personal
   data, or anything about other projects or the local machine.

## When knowledge is wrong

The code is current behavior. If an entry contradicts it, say so and
supersede the entry once confirmed.
