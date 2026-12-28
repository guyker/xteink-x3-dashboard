---
description: Build the firmware and run all host and digest tests
agent: agent
---

Run `pwsh -NoProfile -File tools/x3.ps1 check` from the repository root
(build, then every `tests/*_test.cpp` and `tests/*_digest_test.py`).

Report which tests passed or failed and the build's RAM/Flash use. For a
failure, show the failing assertion and its likely cause. Follow the
`build-and-test` skill's reporting rules: say what was not validated
(hardware, emulator, live network).
