---
description: Deploy to the X3 or run any post-code step (build, test, backup, flash, verify, log, roll back)
agent: agent
---

Follow the `deploy` skill for what I ask next (for example "flash main",
"build and test", "back up the device", "roll back"). If I give no task, ask
which recipe I want.

- Ask before anything that touches the device, and get the typed `FLASH` or
  `RESTORE` word from me before any write.
- Never work around a refusal from `tools\x3-device.ps1`.
- End with the skill's report: what ran, what was deployed, the backup path,
  the log summary and what still needs a physical check.
