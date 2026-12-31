# Releasing

How to cut a CCCC release: version stamping, the tag workflow, and the
GitHub Actions release automation. See [install.md](install.md) for the
`release` build target and [test-infrastructure.md](test-infrastructure.md) for the audit the
release process gates on.

## Version stamping

`CCCC_RELEASE_VERSION` (`src/core/version.h`) is the product version.

`--version` prints `CCCC_RELEASE_VERSION`, plus a git describe string
(`CCCC_GIT_DESC`, stamped in by `build.c`/`Makefile` from `git describe
--tags --always --dirty` whenever a `.git` directory is present — absent
from release tarballs, which have no `.git`), the host triple, and which
optional features (`backtrace`, `curl`) this binary was built
with.

```
$ ./cccc --version
cccc 0.1.0 (v0.1.0-3-gabc1234)
host: aarch64-darwin
features: backtrace
```

Bump `CCCC_RELEASE_VERSION` in `src/core/version.h` and commit it before
tagging — `tools/release.sh` refuses to tag if the source constant doesn't
match the version you're releasing. The bump and the tag are one operation,
not two: a version bumped on `trunk` with no matching `v*` tag leaves
GitHub's Releases page on the previous version and never triggers the
release workflow below, so don't commit the bump and stop there — finish
by tagging and pushing the tag (see Tagging, below) in the same sitting.

## Branches

`trunk` is the only long-lived branch, and a `v*` tag marks what shipped. A hotfix
branches off the release tag, merges into `trunk`, and gets a tag of its own when it is
worth a release.

## Release build mode

```
./cccc build build.c --target=release
```

Builds `cccc-release` at `-O2 -g -DNDEBUG` (the *host* compiler optimizing
the cccc binary itself — there is no VM bytecode optimiser).
`-g` is kept even in release builds; symbols are stripped at
packaging time by the release workflow, not at compile time, so a release
binary a user hands back a crash report from is still debuggable locally.

On macOS, also build once with gcc, which rejects some Apple headers that clang
accepts. Use a separate checkout, because the build replaces `./cccc`:

```
make -j8 CC=gcc-16
```

## Audit gate

Before tagging, run the full matrix:

```
./cccc build build.c --target=test         # baseline
./cccc build build.c --target=opt_test_O1   # host -O1
./cccc build build.c --target=opt_test_O2   # host -O2
./cccc build build.c --target=opt_test_O3   # host -O3
./cccc build build.c --target=test_ubsan   # suites against cccc-ubsan
./cccc build build.c --target=test_asan    # suites against cccc-asan
./cccc build build.c --target=test_asan_loose  # loose tests against cccc-asan
./cccc build build.c --target=test_tsan    # suites against cccc-tsan
./cccc build build.c --target=test_extra   # also on Linux amd64 and arm64
./cccc build build.c --target=cbmc_proofs  # needs cbmc
python3 tools/difftest.py --seeds 1000-1199 # random programs, with seeds not used before
```

Changes land after targeted tests only, so this is where a sanitizer report or a
failure on one platform first shows. Start it a day or more before the tag.

The `opt_test_*` targets exist to catch UB the interpreter gets away with at
`-O0` (aliasing, uninitialized reads, signed overflow) that only misbehaves
once the host compiler optimizes across it. A systematic failure here
(many tests, or any miscompile) is grounds to pause the release and fix the
root cause before proceeding; an isolated failure gets its own ticket and
ships in the next patch release instead.

The `linux-aarch64` job also runs `test_msan`; a failure there blocks the
release. Run it locally as described in [ci.md](ci.md#memorysanitizer).

## Tagging

```
sh tools/release.sh 0.1.0
```

Verifies: clean working tree, `CCCC_RELEASE_VERSION` matches the requested
version, `CHANGELOG.md` has a matching `## [0.1.0]` section (the `[Unreleased]` entries,
renamed), then builds the
Doxygen docs (`docs`, needs `doxygen`) and runs the full `test` and `test_extra`
build targets. On success it creates an annotated `v0.1.0` tag
locally (message = the matching `CHANGELOG.md` section) and prints the push
commands — it does **not** push anything itself.

The clean-tree check is `git status --porcelain`, which flags *untracked*
files too, not just uncommitted changes — a stray scratch file left in the
repo root blocks tagging even though nothing is
actually pending. Move such files outside the repo temporarily rather than
`git clean -f`, which can just as easily eat something someone meant to
keep; move them back once the tag exists.

Review the tag, then push deliberately:

```
git push origin trunk
git push origin v0.1.0
```

`origin` hosts the Doxygen docs (GitHub Pages, via `.github/workflows/ci.yml`, deployed on
every `v*` tag push or by hand). Pushing a `v*` tag to `origin` is what triggers
`.github/workflows/release.yml` (see below), which is also where all three
quadrants get built and tested. GitHub's regular-push workflow is docs-only, so
they are only exercised at release time.

## GitHub release automation

`.github/workflows/release.yml` triggers on `v*` tag pushes. Three jobs
(linux-amd64, linux-aarch64, macos-arm64) each bootstrap,
build the `release` target, run the full test suite against that exact
release binary, then package `cccc-<version>-<os>-<arch>.tar.gz` (binary +
`LICENSE` + `LICENSE-EXCEPTION.md` + `THIRD_PARTY_NOTICES.md` + `README.md`), emit `SHA256SUMS`, and publish everything to the
GitHub release for that tag. This is the only place the compiler is built and
tested in CI — `ci.yml` only builds and publishes the Doxygen docs, so there is
no per-push coverage between releases.

Testing the release binary itself (not just the debug build) before
publishing is deliberate — an artifact that skipped the audit gate on its
own platform defeats the point of gating on it in the first place.

Adding a vendored
component that ends up in the binary means adding its license text to
`THIRD_PARTY_NOTICES.md`.
