# Knowledge base

Durable "why" knowledge for this repository: decisions, traps, constraints and
known defects that the code alone doesn't explain. One Markdown file per entry,
named `K-NNN-short-title.md`, listed in `index.md`. Current behavior lives in the
code and `README.md`; rules live in `AGENTS.md` and `.github/instructions/`.
`kb.config.json` lists the allowed areas.

## Keep it useful

Record only verified, non-obvious lessons likely to prevent an important future
mistake: firmware invariants, retained-data or power constraints, digest and
workflow contracts, hardware findings, and recurring traps. Search `index.md`
first; don't duplicate code, docs, instructions or existing entries. Skip routine
changes, test counts, transient build issues and marginal facts.

## Entry format

```markdown
---
id: K-001
kind: trap                 # decision | trap | constraint | defect | domain
title: "RTC_NOINIT storage must go through RetainedValue::NoInit"
area: [retained-data]      # one or more areas from kb.config.json
status: active             # active | fixed | superseded | archived
supersedes: []             # ids this entry replaces
superseded_by:             # set when replaced
created: 2026-12-28
cites:                     # path + symbol; never line numbers
  - path: src/retained_value.h
    symbol: RetainedValue::NoInit
---

**Fact:** what is true, with evidence (file, symbol, observed behavior).

**Why it matters:** the failure or cost if this is forgotten.

**Rejected:** (decisions only) the alternatives considered and why.
```

## Rules

- Never rewrite an entry's fact. Change its `status` to `fixed`, `superseded`
  (with `superseded_by`) or `archived` (move it to `archive/`), and add a new
  entry when the fact changed.
- One fact per entry, evidence before interpretation, written for a reader
  with no memory of the conversation that produced it.
- Cite by path and symbol so a reader can check the entry against the code.
- Add a row to `index.md` for every new entry and update the row when its
  status changes.
- Never record secrets, credentials, Wi-Fi details, device backups or personal
  data, and nothing about other projects or the machine it was written on.
