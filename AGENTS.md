# Changelog and releases

- Before opening or updating a PR that changes scanner behavior, recorded data, configuration, or installation, add a short English bullet under `## [Unreleased]` in `CHANGELOG.md`. Describe what the operator will notice and any action needed on upgrade. Use `Added`, `Changed`, or `Fixed` as appropriate.
- Ask a maintainer to apply `no-changelog` for internal-only changes. The `Changelog` check compares the proposed merge with its base and accepts a new entry or a prepared release section.
- For a requested release, set `MANDEYE_VERSION` in `CMakeLists.txt`, move the agreed entries into `## [X.Y] - YYYY-MM-DD`, and leave `Unreleased` empty. An approved tag `vX.Y` (or `vX.Y.Z`) on the fork's default branch builds and tests the Bookworm ARM64 package and publishes it with its SHA-256 and that version's notes. Wait for explicit release authorization before pushing a tag.
