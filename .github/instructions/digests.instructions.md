---
applyTo: "tools/**,tests/*_digest_test.py,.github/workflows/**"
---

# Digest scripts and Pages workflow

- `tools/*_digest.py` runs in GitHub Actions on Python 3.12 with the
  **standard library only**. `tools/generate-*.py` (Pillow) are local developer
  tools and never run in CI.
- A digest is a small, flat JSON object (`"v"`, `"generated"`, prefixed
  keys) read by a bounded key scanner on the ESP32-C3. Bound strings by UTF-8
  bytes to the matching `src/<name>.h` buffer and keep the file under
  `MAX_DIGEST_BYTES`. Change both sides together and keep older digests
  parseable.
- Keep `build()` pure (raw inputs in, digest out). Write atomically, and on
  failure exit non-zero without touching the published file.
- All digests are built and deployed by the one job in
  `.github/workflows/tennis-digest.yml`; a Pages deploy replaces the whole
  site. Keep actions SHA-pinned and permissions minimal.
- Details: the `add-digest-feed` skill. Workflow security: the
  `github-actions-hardening` skill.
