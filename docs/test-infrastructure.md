# Test Infrastructure

Contributor notes: the test layout, suites, loose tests and harnesses.

> Covers the test directory layout, the build.c test targets, the host and smoke harnesses,
> per-architecture build/test workflows, and CI. For *writing* tests with
> `[[cccc::test]]` and the loose-test header directives, see
> [testing.md](testing.md).

## Gist

The `[[cccc::test]]` suites in `tests/suites/` are the main framework.
`./cccc build build.c --target=test` runs each suite once in VM mode
and once in native mode, one build target per suite. Loose single-file
tests run by area target and are secondary. Everything is driven by
`build.c`; there is no separate suite runner in Python.

```bash
./cccc build build.c --target=test -j8 -k
```

(`make` builds `./cccc`; `build.c` builds `build/cccc` and every test target
builds its own fresh copy, so `make` is not required first. See
[install.md](install.md).)

## Test directory layout

| Directory | Contents | Pass condition |
|-----------|----------|----------------|
| `tests/suites/` | `[[cccc::test]]` suites (`test_*.c`) | `--testing` run exits 0 (VM and native) |
| `tests/` | Loose single-file tests (`test_*.c`) | Exit 42, unless the header says otherwise |
| `tests/macros/` | Loose macro/comptime tests (`test_*.c`) | Same as `tests/` |
| `tests/host/` | Host-side harnesses linked against the compiler sources | Exit 0 |
| `tests/fuzz/corpus/` | Fuzz regression corpus (currently empty) | Compiles without crashing |
| `tests/benchmarks/` | Benchmarks (`tools/bench.py`, `bench` target) | n/a |

## Suites (main framework)

| Target | Runs |
|---|---|
| `test` | Every suite in VM mode, then in native mode (`cccc --testing --native`) |
| `test_vm` / `test_native` | One pass only |
| `test_release` | `test` against the `-O2` `cccc-release` binary |
| `test_msan` | `test` against an MSan build (Linux + clang) |
| `test_ubsan` / `test_asan` / `test_tsan` | `test` against a UBSan, ASan+UBSan or TSan build; `test_ubsan` and `test_asan` abort on any UBSan report. `test_tsan` caps each suite step at 600s (`StepTimeout`), so a stall fails fast |
| `test_asan_loose` | The loose tests against the ASan+UBSan build. Any report but a leak fails a test, also one that expects an error |
| `opt_test_O1` / `_O2` / `_O3` | `test` against cccc built at that host `-O` level |

Each suite is its own build target, so `-j8` parallelises across
suites and `-k` reports every failing suite in one run.

`test_msan` marks host-call results, the bytes a host function writes through
its pointer arguments and the host allocations it returns as initialised,
because the host libc and libffi are not MSan-instrumented. In a container,
run with `--security-opt seccomp=unconfined`; MSan otherwise aborts at
start-up on `personality(ADDR_NO_RANDOMIZE)`.

A suite's leading comment takes two optional lines (full table in
[testing.md](testing-suites.md#test-file-header-directives)):

- `// CCCC_FLAGS: <flags>` — flags for the suite (default `--testing`, which the runner turns into `cccc --testing`); in the
  native pass `--testing` becomes `cccc --testing --native`.
- `// CCCC_NATIVE_SKIP: <reason>` — leave the suite out of the native pass.
- `// CCCC_SAFETY_OFF: overflow, format -- <reason>` — detectors `test_safety` leaves off for a suite that misbehaves on purpose.

A suite has no platform or compiler-family keyed skips: it is either in the
native pass or carries `CCCC_NATIVE_SKIP`. A loose test can skip itself under
gcc on macOS with `CCCC_NATIVE_GCC_MACOS_SKIP` (below).

`cccc --testing --native` serializes a standalone TAP harness into the generated C
(a table of the program's `[[cccc::test]]` records and a `main()` that forks
each test, giving per-test isolation, `exit_code=` support, stdout/stderr
regex capture and timeouts). Not supported natively, refused by the compiler
with a diagnostic: `test_setup`/`test_teardown` hooks and negative tests
(`error=`/`expect_compile_error=`). A per-test `flags=` delta and `RET_STRUCT`
return assertions are individually `SKIP`ped in the TAP output. A suite using
any of these carries `CCCC_NATIVE_SKIP` or accepts the skips. Known
VM-versus-native divergences are in
[native.md](native-differences.md#behaviour-differences).

To reproduce a native divergence against a specific host compiler, set
`CCCC_NATIVE_CC` (a real gcc on macOS needs installing separately, e.g.
`/opt/homebrew/bin/gcc-16`):

```bash
CCCC_NATIVE_CC=/opt/homebrew/bin/gcc-16 ./cccc build build.c --target=test_native
```

## Affected tests

`tools/affected.py` runs only the tests a change affects, in a few minutes:

```bash
python3 tools/affected.py               # compared with where the branch left trunk
python3 tools/affected.py --list        # only print the names
python3 tools/affected.py tests/suites/test_suite_blocks.c   # just these, no comparison
```

It compiles every test and example with `./cccc` and with the compiler of the base
commit (`--base`), which it builds once into `build/affected/`. A test is affected if its
file changed, or if its bytecode, printed C or messages differ, or the results of a suite
with tests that must not compile. Run `make` first.

| File | Runs |
|---|---|
| Suite | In the VM, at `-3`, and natively with clang and gcc |
| Loose test | In the VM, and natively with clang and gcc |
| Example | Compiled natively |

| Not seen | Run instead |
|---|---|
| VM instructions, library functions and other code that runs beside the program | `test`, `test_extra` |
| The build runner (`cccc build` tests) | `test_build_mode` |
| Smoke scripts and host tests | `test_smoke`, `host_tests` |

In a Linux container, name the files: there is no git history to compare with.

## Loose tests (area targets)

Loose tests are checked by `python3 tools/testcheck.py`:

```bash
python3 tools/testcheck.py <cccc> <test.c>      # run one test
python3 tools/testcheck.py --native <cccc> <test.c>  # build it natively, run the binary
python3 tools/testcheck.py --lint <files>       # check every directive pattern compiles
```

Directives (`EXPECT_COMPILE_ERROR`, `EXPECT_RUNTIME_ERROR`, `CCCC_FLAGS`,
`CCCC_RUN_ARGS`, `CCCC_EXPECT_STDOUT`/`REJECT_STDOUT`/`EXPECT_STDERR`/
`REJECT_STDERR`) are documented in
[testing.md](testing-suites.md#test-file-header-directives). Patterns are POSIX
ERE and every line applies; an unknown `CCCC_*:` directive is an error. A test
passes on exit 42 (also 0 for `--testing` or when `CCCC_EXPECT_STDOUT` is
set; non-zero is accepted for `--testing`/`cccc build` with
`CCCC_EXPECT_STDERR`). `ok` patterns must be anchored (`^ok 1 - name`), and a
`--testing` run fails on any `not ok` / `✗` / JSON fail line that no expect
pattern matches (`testcheck` reports `unexpected failure line`).

A test that passes `--timeout` (600s by default) is killed together with every process below it, including descendants in a process group of their own, such as the steps of a `cccc build` test. On Linux that includes a descendant that daemonised first;[^daemon] macOS leaves such a process running.

[^daemon]: `testcheck` is a child subreaper (`PR_SET_CHILD_SUBREAPER`), so an orphan reparents to it and the process walk finds it. macOS has no equivalent.

| Target | Files |
|---|---|
| `test_warnings` | `test_warning_*` |
| `test_serialize` | `test_serialize_*`, `test_native_*` |
| `test_build_mode` | `test_build_*` |
| `test_macros` | `tests/macros/` |
| `test_misc` | everything else |
| `test_native_loose` | every loose test again, built natively |
| `test_smoke` | `tests/smoke/*.sh` multi-step checks |
| `test_safety` | every suite in the VM with `-3` added, so a false report from a detector fails |
| `test_extra` | all of the above plus `test_smoke` |

These are secondary: run the matching target when work touches that area, not
on every push. No sharding — use `-j`.

The native pass (`testcheck --native`) compiles each test with a native build
and runs the binary with `CCCC_RUN_ARGS`; a `--testing` test runs as
`cccc --testing --native`. Compile and run output are checked together against the
test's patterns. It skips (prints `SKIP`, passes) a test that:

- carries `// CCCC_NATIVE_SKIP: <reason>` — VM-only semantics, or a native bug
  with its open ticket;
- expects a compile error (the front end is shared, so it adds nothing);
- picks its own output mode: `-c`, `--emit=expanded`, `--emit=lowered`, `-o`, `--emit=preprocessed`,
  `cccc build*`, `--watch`.

### Leak pass

`test_leaks` runs every suite and loose test through `testcheck --leaks`: a
passing test is rerun under `leaks -atExit` (macOS) or valgrind (elsewhere),
and a leak in cccc's own process fails it. The children a `--testing` run
forks are not followed.

On macOS `leaks -atExit` makes a process stop itself at exit, and the
instrumentation is inherited by every forked child, so a child of cccc's own
process stops for a tool that will only ever attach to the parent. cccc waits
for a child through `cc_wait_resume` (`src/core/wait_stop.h`), which continues it.
The leak pass runs a `cccc_leaks` build (`-DCCCC_LEAK_PASS`) whose guest
`wait`/`waitpid`/`wait3`/`wait4`/`waitid` do the same for a child the guest
forks, unless the guest asked for `WUNTRACED`/`WSTOPPED`. Each file is capped with `--timeout`, short on
macOS and the 600s default under valgrind, which is legitimately slower. The
report is read with NUL bytes blanked, and a
valgrind error that is not a leak (an uninitialised read) is labelled
`valgrind error (not a leak)`. Tests expecting a compile error are left out of
the pass because `error()` exits without teardown.

Guest `malloc` is made visible to the tool with `-fno-vm-heap`, except for tests that
use `--testing`, `-fno-vm-heap`, or carry `CCCC_LEAKS_KEEP_VM_HEAP`.

| Directive | Effect |
|---|---|
| `CCCC_EXPECT_LEAK[: reason]` | a leak is not a failure (a deliberate one, a known compiler leak, or one inside the host libc) |
| `CCCC_LEAKS_KEEP_VM_HEAP` | do not inject `-fno-vm-heap` (the test needs the VM heap) |
| `CCCC_LEAKS_SKIP: reason` | left out of the pass; the reason cites the open ticket for a known compiler bug, or names what cccc cannot follow (a guest fork) or what the leak tool reports in the host libc |

A suite takes `CCCC_LEAKS_SKIP` in its header like the other two lines.

### Sanitizer pass

`test_asan_loose` runs every loose test through `testcheck --asan` against `cccc-asan`. `CCCC_ASAN_SKIP: reason` leaves a test out, for one whose point is an access the sanitizer reports first.

### Not covered

| Gap | Follow-up |
|---|---|
| No sanitizer-binary selection, `--vm-profile`/`--perf` or per-pass optimisation matrix flags on loose tests (`opt_test_O*` and the `test_*san` targets cover the suites) | — |

## Host-side test harnesses

`tests/host/` holds regression tests that cannot be expressed as a single
`cccc`-compiled guest source file — for example, constructing multiple
`VirtualMachine` instances (or threads) in one process to catch cross-instance
static-state corruption. Each `tests/host/test_*.c` links directly against the
compiler sources (`#include "lang.h"`, like `src/cccc/fuzzing.c`), builds with
the same flags as the main binary, and `return 0`s on success (not the guest
exit-code-42 convention). They are chained `&&` in one command, so the first
failure stops the run. The `test` target runs them too; to run only them:

```bash
./cccc build build.c --target=host_tests
```

`test_doc_attr_namespaces.c` checks every `[[ns::name]]` in `docs/`,
`examples/` and `include/` against the attribute registry's namespaces. A
deliberate mismatch, such as a warning example, carries `attr-ns: ok` on its
line; `<!-- attr-ns: ok -->` on the line before a code fence covers the whole
block.

## Fuzz replay

```bash
./cccc build build.c --target=fuzz_replay
```

Runs `tools/fuzz_replay.py --binary PATH`, compiling every
`tests/fuzz/corpus/*.c` (compile-only). The corpus is currently empty.

## Native-backend serializer tests

The serializer that reconstructs a runtime translation unit only runs under
`--emit=expanded`/`--emit=lowered`/a native build, so suites run through the VM never touch it.
Three kinds of loose test cover it:

| Kind | Where | How |
|---|---|---|
| Round trip | `tests/test_native_*.c`, most `test_serialize_*.c` | plain exit-42 programs; the VM pass and the native pass of `test_native_loose` both run them |
| Output shape | `tests/test_serialize_*_m.c` | `CCCC_FLAGS: --emit=expanded` (or `--emit=lowered -o /dev/stdout`) with `CCCC_EXPECT_STDOUT`/`CCCC_REJECT_STDOUT` on the text |
| Multi-step | `tests/smoke/*.sh` | one script per scenario, run by `test_smoke` |

Helper sources shared by several tests (headers, extra translation units)
live in `tests/fixtures/`. A multi-TU test lists the helper `.c` files in
`CCCC_FLAGS`; the test file is the last TU.

**Directives for these tests.**

| Directive | Effect |
|---|---|
| `CCCC_HOST_CC[: flags]` | the stdout must also compile with the host `cc` (`$CC`); use `-Itests` when it replays an include of a fixture |
| `CCCC_ENV: NAME=value` | environment variable for cccc and the program (repeatable) |
| `CCCC_VM_SKIP: reason` | only the `--native` pass runs it (extended asm, VM-divergent `errno`) |
| `CCCC_NATIVE_GCC_MACOS_SKIP: reason` | left out of the `--native` pass when the host `cc` (`$CCCC_NATIVE_CC`, else `cc`) is gcc on macOS |
| `CCCC_NO_INCLUDE_DIR` | do not pass `-I./include`, so headers come from the embedded table |

**Writing a test.** Prefer an end-to-end round trip whose exit code depends on
the behaviour being right, plus a `_m` test for the textual shape. Header-
sourced declarations must not get a serialized prototype (the replayed
`#include` supplies it).

**Smoke scripts.** `tests/smoke/lib.sh` gives each script a scratch directory
and helpers (`expect_exit`, `expect_fail`, `logging_wrapper`, `find_family`).
The scripts cover what one `testcheck` run cannot: the argv handed to the host
compiler through a `CCCC_NATIVE_CC` wrapper, artifacts written or refused by
`--testing`, default output names (`a.out`, `a.gen.c`), linking
`--emit=lowered` output, and the width-0 bit-field layout guard against a real
clang and gcc. `find_family` skips a compiler that cannot build a program that
includes `<stdio.h>`, such as a Homebrew llvm clang with no matching SDK.

`doc_links.sh` runs `tools/doclinks.py`: the links in the guides resolve, and
every public header is in the `Doxyfile`'s `INPUT` and linked from
`docs/doxygen/mainpage.dox`. A new header needs both.

## Guide pages

| Page | Covers |
|---|---|
| [ci.md](ci.md) | Per-architecture workflows and continuous integration |
