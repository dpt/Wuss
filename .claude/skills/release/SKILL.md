---
name: release
description: Cut, merge, push or start a Wuss release with DPTLib's tools/release.py, including the Wuss-specific SUMMARY.md and GIT_TAG rules.
---

# Wuss releases

Run DPTLib's `tools/release.py` from the repo root: `python3 ../DPTLib/tools/release.py <command>`. See DPTLib's AGENTS.md for the steps (`check`, `cut --test`, `merge`, `push`, `start`). Wuss differs in three ways:

- `merge` makes a `--no-ff` merge commit on `main`, as Wuss always did.
- `cut` also changes the `Unreleased.` line in `SUMMARY.md` to `Released YYYY-MM-DD.`. `check` needs the summary headed `# Wuss X.Y.Z`.
- `check` refuses a DPTLib `GIT_TAG` that is not a release tag (e.g. `develop`). Release DPTLib and bump the pin first.

After `start`, when you summarise the new version's changes, rewrite `SUMMARY.md` for that version.
