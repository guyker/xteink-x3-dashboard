---
name: add-digest-feed
description: >-
  Create or change a tools/*_digest.py script for the Xteink X3 dashboards and
  its publication in .github/workflows/tennis-digest.yml (tennis.json,
  surf.json, trends.json and their state files on GitHub Pages). Use when
  adding a data source, changing a digest's JSON fields, ranking or history
  rules, or editing the Pages workflow.
---

# Add or change a digest feed

Digests run hourly on GitHub Actions (`.github/workflows/tennis-digest.yml`,
cron `52 * * * *`, ready for the device's XX:02 refresh) and are served from
`https://guyker.github.io/xteink-x3-dashboard/`. Use `tools/trends_digest.py`
and `tests/trends_digest_test.py` as the template.

## Script conventions

- Python 3.12, **standard library only** (`urllib.request`, `json`,
  `xml.etree`, `argparse`). The workflow installs nothing.
- `fetch(url, attempts=3)` with a `User-Agent: xteink-x3-dashboard/1.0` header
  and `timeout=30`.
- Separate the pure parts from I/O: `build(...inputs..., generated=None,
  state=None)` takes raw payloads and returns the digest, so tests can call it
  without the network.
- Output is a **flat** JSON object with `"v": <version>` and `"generated":
  <unix seconds>`, and keys like `us`, `us_traffic`, `us2`. The device parser
  is a small key scanner, not a full JSON parser; don't nest.
- Bound every string by **UTF-8 bytes** to the C++ buffer size minus 1
  (`bounded(text, max_bytes)`), and keep the file under the script's
  `MAX_DIGEST_BYTES`. Change the limits in the script and `src/<name>.h` together.
- Drop text the device can't draw (see `drawable()`: printable ASCII and
  Hebrew, which `src/hebrew_text.h` maps and strips of vowel points; no emoji
  or other scripts).
- Write with `write_atomically()` (`.tmp` then `os.replace`). On any failure,
  exit non-zero without touching the output, so the workflow keeps the
  previous file.
- History or state goes in a separate `<name>-state.json` with its own
  `STATE_VERSION`. Accept a missing or old state as a first run.
- Command line: `--output` defaulting to `site/<name>.json`, plus `--state`
  defaulting to `<name>-state.json` next to the output when there is history.
  Print the digest to stdout for the logs.

## Workflow rules

- Add a step to the **existing** job. Each Pages deploy replaces the whole
  site, so a separate workflow would delete the other digests.
- Add the new file (and its state) to the "Fetch the previous site" loop, so
  a failed build republishes the previous copy. Only a 404 counts as a first run.
- End the build step with `|| echo "::warning::<name>.json not rebuilt;
  keeping the previous one"` and `rm -f site/<name>.json.tmp`. One feed's
  failure must not block the others.
- Keep the actions SHA-pinned with a version comment, `permissions` minimal and
  `cancel-in-progress: false`. Review edits with the `github-actions-hardening`
  skill.
- Secrets aren't needed today. Optional settings come from repository
  variables (`vars.TENNIS_FAVOURITES`) passed through `env:`, never interpolated
  into `run:`.

## Tests and validation

- Always run `python tests\<name>_digest_test.py` (unittest, `sys.path` points
  at `tools/`, network mocked with `unittest.mock.patch`).
- Add tests only for a **new** digest or a major rule change (selection or
  ranking, byte bounds, state carry-over, the failure path that keeps the
  previous file). Field tweaks, wording and threshold changes need no new tests
  (Testing policy in `AGENTS.md`).
- When the JSON contract changes, check that a generated sample still parses
  on the C++ side (`tests/<name>_test.cpp`).
- A local run against live sources is optional and needs network access. Say
  whether it was done.
