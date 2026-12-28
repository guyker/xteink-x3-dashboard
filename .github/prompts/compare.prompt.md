---
description: Compare dashboard screenshots with a saved baseline (before/after a change)
agent: agent
argument-hint: "[-Baseline] [views|all] [-Offline]"
---

Compare dashboards: ${input:args:all -Offline}

Run `pwsh -NoProfile -File tools/x3.ps1 compare <args>` from the repository root.

- With `-Baseline`, it only saves the "before" screenshots in
  `.cache/screens/baseline`; report which views were saved and stop.
- Otherwise it captures the same views again and prints one line per view
  (identical, changed with the pixel count and changed area, new or missing).
  Open each image in `.cache/screens/diff/` (before | after | changes in red)
  and describe what changed.
- Say whether the change looks intended. With live data (no `-Offline`), the
  clock, weather and digests change between runs, so treat changes limited to
  those as expected; for a refactor, an `-Offline` comparison should be
  identical.
- If there's no baseline, tell me to run it with `-Baseline` first, before
  making the change.
