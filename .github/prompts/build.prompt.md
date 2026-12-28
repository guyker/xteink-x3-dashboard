---
description: Build the X3 firmware and report size and errors
agent: agent
---

Run `pwsh -NoProfile -File tools/x3.ps1 build` from the repository root.

- On success, report the RAM and Flash percentages from the output.
- On failure, show the first compiler error with its file and line, explain
  the cause and propose a fix. Don't change code unless I ask.
- Never upload or flash; this command only builds.
