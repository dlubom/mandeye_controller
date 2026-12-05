# Changelog and releases

- Before opening or updating a PR that changes scanner behavior, recorded data, configuration, or installation, add a short English bullet under `## [Unreleased]` in `CHANGELOG.md`. Describe what the operator will notice and any action needed on upgrade. Use `Added`, `Changed`, or `Fixed` as appropriate.
- Ask a maintainer to apply `no-changelog` for internal-only changes. The `Changelog` check compares the proposed merge with its base and accepts a new entry or a prepared release section.
- For a requested release, set `MANDEYE_VERSION` in `CMakeLists.txt`, move the pending entries into `## [X.Y] - YYYY-MM-DD`, and leave `Unreleased` empty. Run `python3 .github/ci/release_notes.py --tag vX.Y` to verify the version and print its notes. Push a release tag only after explicit authorization.
