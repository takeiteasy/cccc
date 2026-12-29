# Fuzzing

Two kinds of random testing:

| Tool | Finds |
|---|---|
| [Differential testing](#differential-testing) | Programs that compile and give a wrong result |
| [AFL++](#afl) and [libFuzzer](#libfuzzer) | Crashes and memory errors in the front end |

## Differential testing

```bash
./cccc build build.c difftest                      # about a minute
python3 tools/difftest.py --seeds 1000-1999        # a longer search
```

Each random program prints a checksum. It runs in the VM, in the VM with `-3`,
as a native build with every host compiler found, and built by those compilers
directly. All of them must print the same checksum.

| Mode (`--modes`) | Programs |
|---|---|
| `csmith` | Csmith's defaults |
| `float` | Csmith with floating point |
| `packed` | Csmith with more bit-fields and packed structs |
| `own` | `tools/difftest_gen.py`: `_BitInt`, `__int128`, constant tables and unions, cleanup, blocks, quoted macros |

[Csmith](https://github.com/csmith-project/csmith) is optional (`brew install
csmith`); without it only `own` runs.

A mismatch that has an open ticket is listed in `KNOWN` or `KNOWN_PROGRAMS` in
`tools/difftest.py`. Remove its row with the fix.

A mismatch is kept in `build/difftest/` as `<mode>-<seed>.c`, with every result
in the `.txt` beside it.

| Verdict | Meaning |
|---|---|
| `wrong result` | Two ways print different checksums |
| `failure` | One way does not compile, crashes, stops with a safety report, or never ends where `-3` does |
| `known` | A failure with an open ticket, listed in the script |
| `endless`, `slow` | A host compiler's build does not finish either, or only cccc's takes too long |
| `hosts disagree` | The host compilers' own builds differ, so the program has undefined behaviour |
| `host layouts differ` | clang and gcc lay out a packed struct differently |

Shrink a mismatch before filing it:

```bash
python3 tools/difftest.py --shrink build/difftest/own-1234.c   # writes own-1234.small.c
```

The shrinker drops lines and simplifies expressions while the mismatch stays,
and refuses a step that clang's undefined-behaviour checks reject.
`--check FILE` runs one program and exits 0 if it still mismatches, for use with
`creduce`.

## AFL++

```bash
./cccc build build.c afl          # build/cccc-afl; needs afl-clang-fast
mkdir -p fuzz/seeds
cp tests/test_*.c fuzz/seeds/

afl-fuzz -i fuzz/seeds -o fuzz/out -m none -t 1000 -- \
    build/cccc-afl -I./include --emit=lowered @@
```

`--emit=lowered` compiles and prints without a `main()` or a host compiler, so
mutated inputs still reach the whole front end.

| Task | Command |
|---|---|
| Resume a stopped session | `afl-fuzz -i - -o fuzz/out ...` |
| List the crashes | `ls fuzz/out/default/crashes` |
| Shrink a crash | `afl-tmin -i crash -o small.c -- build/cccc-afl -I./include --emit=lowered @@` |

`./cccc build build.c afl_asan` builds `build/cccc-afl-asan`, which is slower and
also finds memory errors that do not crash.

## libFuzzer

```bash
./cccc build build.c fuzz_harness
build/fuzz_harness fuzz/seeds/
```

The harness is `src/cccc/fuzzing.c`. It needs a clang that ships libFuzzer.

## Seeds

The files in `tests/` cover most C constructs. Useful additions are empty files,
very long identifiers, deep nesting, Unicode in comments and strings, and
malformed directives.

## Regression corpus

Commit a shrunk reproducer to `tests/fuzz/corpus/`
([format](../tests/fuzz/README.md)). `./cccc build build.c fuzz_replay` compiles
every file there and fails on a crash, a timeout or a sanitizer report.
