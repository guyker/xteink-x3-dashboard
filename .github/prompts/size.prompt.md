---
description: Report X3 firmware Flash, RAM and RTC memory use and the largest symbols
agent: agent
argument-hint: "[-Top 15]"
---

Run `pwsh -NoProfile -File tools/x3.ps1 size ${input:args:-Top 15}` from the
repository root.

- Report Flash (2 MB app slot), RAM and RTC memory (8 KB, which holds every
  retained snapshot) with their percentages and the change since the last run.
- Name the largest symbols that belong to this project (from `src/`, not the
  Arduino/ESP-IDF libraries) and anything that grew.
- Warn if RTC memory is close to full: a larger retained struct won't fit.
  Suggest where to save space only if I ask.
