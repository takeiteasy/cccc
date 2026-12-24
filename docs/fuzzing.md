# Fuzzing

Fuzz the cccc front end with AFL++ or libFuzzer.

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
