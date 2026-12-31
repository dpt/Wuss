---
name: release
description: Release DPTLib and Wuss together - update the docs, cut, push, wait for CI, merge, tag and start the next version - with DPTLib's tools/release.py. Also for a single cut, merge, push or start step.
---

# Releases

DPTLib's `tools/release.py` does each step. Run it from the root of the repo
that you release: `python3 tools/release.py <command>` in `../DPTLib`,
`python3 ../DPTLib/tools/release.py <command>` in Wuss. Its commands are
`check`, `cut`, `merge`, `push` and `start` (see DPTLib's AGENTS.md).
Add `--trailer "Co-Authored-By: ..."` to `cut` and `start`.

Release DPTLib first, then Wuss. Wuss pins DPTLib by tag, and Wuss's CI
fetches that tag, so the DPTLib tag must be on `origin` before Wuss pushes.

When the user asks for a release, that request authorises the pushes below.
Stop at the first failure (a `check` problem, a test, a CI run) and report
it. Do not work round it.

## 1. DPTLib

Work in `../DPTLib`, on `develop`.

1. Update the docs. Read `git log --oneline <last tag>..develop`.
   - `CHANGELOG.md`: each user-visible change has an entry under
     `## [Unreleased]`, in the right group (Added, Changed, Fixed,
     Removed). Internal refactors, test and CI changes need no entry.
   - `README.md`: the module list and the feature text cover new modules
     and features. Do not change the `version` line: `start` sets it.
   - `docs/`: a changed module's doc matches its header.
   Commit doc changes as `docs: ...`.
2. `release.py check`. Fix each problem it lists.
3. `release.py cut --test`.
4. Push `develop` and wait for CI (see "Wait for CI"). It must pass.
5. `release.py merge`, then `release.py push`.

## 2. Wuss

Work in this repo, on `develop`.

1. Pin the new DPTLib: set `GIT_TAG` in `CMakeLists.txt` to the DPTLib
   tag. Reconfigure and build `build-asan` so that the fetch is checked.
   Commit as `build: bump DPTLib to X.Y.Z`.
2. Update the docs, as for DPTLib, and also these:
   - `CHANGELOG.md`: a `### Changed` entry that Wuss needs DPTLib X.Y.Z.
   - `SUMMARY.md`: the heading is `# Wuss X.Y.Z` and the second line is
     `Unreleased. Changes since <last tag>; ...`. The Breaking section
     names the DPTLib tag, not a commit hash. The sections cover the main
     CHANGELOG entries in short form.
   - `README.md`: the task list and the feature text cover new tasks and
     features.
   - `docs/core/` and `docs/tasks/`: docs match changed APIs and tasks.
     `docs/core/wuss-keys.md` matches the `shortcuts[]` table.
   - The first bullet of `AGENTS.md` still describes the pin form.
   Commit doc changes as `docs: ...`.
3. `release.py check`. It refuses a pin that is not a DPTLib release tag.
4. `release.py cut --test`. This also marks `SUMMARY.md` released.
5. Push `develop` and wait for CI. It must pass.
6. `release.py merge` (a `--no-ff` merge commit), then `release.py push`.

## 3. Next version

In each repo, run `release.py start` (next minor), or `start X.Y.Z` if the
user names one. Push `develop` with the push command below. Do not wait for
CI. In Wuss, rewrite `SUMMARY.md` for the new version when you next
summarise its changes.

## Push and wait for CI

Push without an SSH prompt, which would hang:

```
GIT_SSH_COMMAND="ssh -o BatchMode=yes" git push origin develop </dev/null
```

If it fails for a key, ask the user to `ssh-add`. Do not try again.

Wait for every workflow run on the pushed commit. CI takes about 15 minutes,
so run this with `run_in_background`:

```
sha=$(git rev-parse HEAD)
for i in {1..12}; do
  ids=($(gh run list --commit $sha --json databaseId -q '.[].databaseId'))
  (( $#ids )) && break
  sleep 10
done
(( $#ids )) || { echo "no runs for $sha"; exit 1; }
for id in $ids; do
  gh run watch $id --exit-status >/dev/null || { echo "run $id failed"; exit 1; }
done
echo "CI passed for $sha"
```

On failure, read the log with `gh run view <id> --log-failed`, report the
first error and stop.
