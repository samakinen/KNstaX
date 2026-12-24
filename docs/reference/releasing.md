# Releasing

A release is a tag `v<version>` on `main`. Pushing it makes
`.github/workflows/release.yml` publish a GitHub release whose text is that
version's changelog entry.

## Version numbers

[Semantic Versioning](https://semver.org/). Before 1.0, a change that breaks a
product's source or its stored data raises the minor version; anything else
raises the patch version. A suffix (`-alpha`, `-rc.1`) marks a pre-release, and
GitHub shows it as one.

The version is stated in `idf_component.yml`, which CMake reads, and repeated
in `include/knx/knx.hpp` for sources compiled without it.

## Steps

1. Check what CI cannot: for a change to a TP1 backend, a download and group
   communication on a real bus; and that the firmwares built on the stack still
   build with it. Say in the changelog what was not run on hardware.
2. In `CHANGELOG.md`, rename `[Unreleased]` to `[<version>] - <yyyy-mm-dd>` and
   start a new, empty `[Unreleased]` above it.
3. Set the version in `idf_component.yml` and `include/knx/knx.hpp`, and check:

   ```bash
   python3 scripts/ci/check_release.py --tag v<version>
   ```

4. Commit, push to `main`, and wait until CI has passed on that commit.
5. Tag it and push the tag:

   ```bash
   git tag -a v<version> -m "KNstaX <version>"
   git push origin v<version>
   ```

The workflow refuses a tag that does not match the version, has no changelog
entry, is not on `main`, or on whose commit CI has not passed. Release tags are
never moved: when something is wrong with a release, make the next one.

## Repository rules

The rules of the GitHub repository are kept in `.github/rulesets/`:

| File | Rule |
|---|---|
| `main-history.json` | `main` can be neither deleted nor force-pushed, by anybody |
| `main-ci.json` | `main` takes only commits on which "CI passed" succeeded; administrators may push directly |
| `release-tags.json` | A tag `v*` can be neither moved nor deleted |

GitHub does not read the files. An administrator creates a rule with

```bash
gh api -X POST repos/samakinen/KNstaX/rulesets --input .github/rulesets/<file>
```
