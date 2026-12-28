---
description: Run the firmware in the emulator and capture a dashboard as an image
agent: agent
argument-hint: "[weather|outside|hourly|sport|surf|trends|all] [-Offline] [-Battery 15]"
---

Capture these dashboards: ${input:views:weather}

Follow the `capture-screens` skill: run
`pwsh -NoProfile -File tools/x3.ps1 capture <views> [options]`, then open each
PNG it saved under `.cache/screens/` and describe what it shows. Point out
clipped or overlapping text, empty areas, error or "OLD DATA" states, and
anything that differs from the README's description of that dashboard.
