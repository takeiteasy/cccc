# Contributing

Bug reports, fixes and new libraries are welcome. In short: pick a ticket, say that you
are on it, keep the change small, add a test, and open a pull request against `trunk`.

## Pick a ticket

Work is tracked in [GitHub issues](https://github.com/takeiteasy/cccc/issues).

| Ticket | For you? |
|---|---|
| No milestone (the backlog) | **Start here.** Nobody is working through these, so conflicts are unlikely |
| `good first issue`, `help wanted` | Yes |
| In a milestone | Ask in the ticket first. The next release is made from these, and one may be half done already |
| Assigned to somebody | Taken |

1. Comment that you want the ticket, and wait for it to be assigned to you. Without
   write access you cannot assign yourself.
2. One ticket per person at a time. If you stop, say so, and it goes back.
3. For a feature or a change in behaviour, settle the design in the ticket before you
   write it: the options, and what speaks for and against each. A bug fix needs none of
   this.

No ticket for it yet? Open one, with a small program that shows the problem, what you
expected, and what `clang` and `gcc` do with it.

## Build and test

```sh
git clone --recurse-submodules https://github.com/takeiteasy/cccc
cd cccc
make                               # builds ./cccc
python3 tools/affected.py          # the tests your change affects
./cccc build build.c test -j8 -k   # every suite, in the VM and natively
```

Run these two before a pull request. [`affected.py`](docs/test-infrastructure.md#affected-tests)
finds the tests that compile to something else than on trunk. It cannot see a change to
what runs beside the compiled program, so add the check for the area you touched:

| You changed | Run as well |
|---|---|
| Macros, comptime | `test_macros` |
| Native output, `serialize_*.c` | `test_serialize`, `test_native_loose` |
| Warnings | `test_warnings` |
| The build runner | `test_build_mode` |
| A safety check | `test_safety` |
| Memory or lifetimes in cccc itself | `test_asan` |
| Threads, signals, atomics | `test_tsan` |
| Constant folding, ranges | `cbmc_proofs` |
| Types, sizes, headers | your new and changed tests on Linux as well |
| The VM or anything for speed | `bench_compare`, with the numbers in the pull request, slower ones included |

The full matrix (`test_extra`, every sanitizer, both Linux platforms, random programs) runs
before a [release](docs/releasing.md#audit-gate), not for each change.

There is no CI on pull requests, so say which targets you ran, and on what.
[install.md](docs/install.md) covers building in more detail and
[test-infrastructure.md](docs/test-infrastructure.md) the test layout.

cccc supports macOS (aarch64) and Linux (aarch64 and x86_64). If you can only test one of
them, say so.

## Make the change

[architecture.md](docs/architecture.md) shows where things are, and
[extending.md](docs/extending.md) what a new attribute, builtin, header, option or libc
function needs besides its code.

- Check that the feature works before you change it. Fix a bug that is in your way; open
  a ticket for one that is not.
- Tests, docs and an example come with the feature, in the same pull request.
- Every new behaviour has a test that fails without it. Tests return 42 on success.
- Removing a feature removes its docs, tests and table rows too.
- An extension is a library on the comptime API where that is possible
  (`include/cccc/`), not a change to the core language.
- Until 1.0, a better design beats backwards compatibility. Say in the changelog what
  breaks.

### Where gcc and clang differ

Neither compiler is the default. Weigh, in this order: the C standard, consistency with
cccc's neighbouring rules, least surprise. Layout and ABI follow the platform's system
compiler. Show what both compilers do in the ticket. The choice then holds in the VM and
in native builds, whichever compiler builds them.

### Code

- C23, four spaces, 80 columns. Match the code around it, and leave code you do not
  change as it is. Do not run `clang-format` on it: it breaks `${` and `<=>`.
- Every line has to earn its place, comments most of all. A comment says what the code
  cannot: a reason, a trap, a limit.
- A simplification with a known limit (a global lock, a quadratic scan) and a
  placeholder have a `TODO` that names the limit, what should replace it, and an open
  ticket.
- Code, tests and guides name a ticket only in a `TODO` or a note about a limitation,
  and only while it is open.

### Documentation

`docs/` holds guides for people who use cccc. Update the page when the behaviour changes.

- Start with the gist and an example. Use short sections, and tables for comparisons.
- One topic per page, 100 to 300 lines, 400 at most. A large topic is a hub page with
  sub-pages named `<hub>-<topic>.md`. A detail few people need goes in a footnote.
- Describe what cccc does, in the present tense. No history ("can now"), and no account
  of why it was built that way.
- How it works inside goes in the pages listed under *Contributing* in
  [docs/README.md](docs/README.md). `coverage.md` and `stdlib.md` are tables, and may be
  as long as they need to be.
- In examples, use `@name` for a cccc attribute, and put each attribute on its own line
  when there is more than one.
- Add a new page to `docs/README.md`. `python3 tools/doclinks.py` checks the links.
- `README.md` is generated: edit `tools/README.imd` or the files it includes
  (`docs/features.md`, `docs/getting-started.md`, `docs/README.md`,
  `examples/readme_comptime.c`), then run this from the root. Without libcurl the URL
  options are missing from the usage text.

  ```sh
  CCCC_HAS_CURL=1 make -B
  python3 tools/imdb.py -o README.md tools/README.imd
  ```

### CI workflows

Skip changes to docs only (`paths-ignore`), cancel superseded runs (`concurrency`), and run
large platform matrices on tags or by hand.

## Open the pull request

- Branch from `trunk`, which is the only long-lived branch. Keep unrelated changes apart.
- Add a line under `[Unreleased]` in `CHANGELOG.md` for a change users can notice, without
  a ticket number. The release notes are made from it.
- Commit messages say what changes, in the imperative: "Accept a comptime call as an array
  length". `Closes #N` closes the ticket.
- Leave out trailers and comments that name the tools you used.
- Agent instruction files such as `CLAUDE.md` and `AGENTS.md` are not part of the
  repository. The rules for everyone are on this page.

Contributions are under the project's [license](LICENSE), with its
[exception for built programs](LICENSE-EXCEPTION.md). A vendored component needs its
license text in `THIRD_PARTY_NOTICES.md`.
