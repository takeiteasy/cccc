# Benchmarks

The VM runs about 1.5x slower than Lua and about 20x slower than `gcc -O2`. Use a native build when speed matters.

## Running code

Median wall-clock milliseconds, lower is better. Each column runs the same workload end to end from source:

| Column | What runs |
|---|---|
| `cccc` | The VM: source to bytecode, then interpreted |
| `lua` | Lua 5.5.1: source to bytecode, then interpreted. A reference point only[^lua] |
| `gcc-O0`, `gcc-O2` | Prebuilt native binaries (Homebrew GCC 16.2.0) |

Apple M1, macOS 27, release-built `cccc`, 5 timed runs after 1 warmup.

| Benchmark | `cccc` | `lua` | `gcc-O0` | `gcc-O2` |
|---|---|---|---|---|
| ackermann | 114.2 | 48.5 | 13.7 | 4.6 |
| binary_tree | 174.5 | 124.3 | 17.5 | 16.0 |
| dispatch | 200.1 | 171.1 | 12.0 | 6.0 |
| ffi_calls | 195.7 | 203.8 | 43.1 | 41.5 |
| fib | 110.6 | 53.0 | 6.8 | 3.9 |
| mandelbrot | 401.7 | 388.9 | 61.5 | 28.3 |
| matrix_mul | 400.0 | 235.1 | 19.0 | 4.4 |
| nqueens | 72.1 | 59.2 | 8.0 | 5.7 |
| quicksort | 148.4 | 64.2 | 13.1 | 8.5 |
| sieve | 443.1 | 324.8 | 33.8 | 17.7 |
| **Geometric mean** | **191.3** | **128.8** | **18.0** | **9.7** |

The VM is up to 2.4x slower than Lua (1.5x on the geometric mean; level on `mandelbrot`, slightly ahead on `ffi_calls`) and 4.7x to 91x slower than `gcc -O2` (20x), worst on tight double-precision loops such as `matrix_mul`. `ffi_calls` measures calls into the host C library (`snprintf`, `strlen`, `sqrt`), so its native columns are mostly libc time. Tiny native timings (`fib`, `binary_tree`) are dominated by process start-up, so `gcc-O0` can beat `gcc-O2` there.

A native build hands the program to a host compiler and runs at native speed.

## Safety checks

Seconds for one run of a release-built `cccc`, Apple M1. The first column has no `--safety`; the last turns on `bounds`, `uaf`, `types` and `dangling` together:

| Benchmark | none | `overflow` | `bounds` | `uaf` | `types` | `dangling` | all four |
|---|---|---|---|---|---|---|---|
| fib | 0.12 | 0.16 | 0.15 | 0.15 | 0.15 | 0.18 | 0.18 |
| sieve | 0.45 | 1.84 | 2.29 | 1.81 | 1.91 | 1.90 | 2.61 |

Array-heavy code pays most: the checks turn off the fused indexed loads and promoted locals the VM otherwise uses ([safety.md](safety.md)).

## Dangling-pointer checks

`--safety=dangling` finds the frame behind an interior pointer (`&a[i]`) with one binary search over the ranges frames have tagged, so a check costs the same however many ranges a program has tagged. Seconds for one run of a release-built `cccc` with `--safety=dangling`, Apple M1, median of 3:

| Workload | Seconds |
|---|---|
| Recursion 2,000 deep with an escaping array and an interior dereference per level, 200 times | 0.45 |
| 1.3 million interior dereferences with 2,000 tagged ranges retained | 0.28 |

## Compile time

Seconds to compile and run `int f(int x) { return x + x + ... + x; }`, a release-built `cccc`, Apple M1:

| Terms | Seconds |
|---|---|
| 2,500 | 0.02 |
| 5,000 | 0.02 |
| 10,000 | 0.04 |
| 20,000 | 0.10 |

Compile time grows linearly with the length of an operator chain.

Nested parentheses in a declarator (`int ((((x))));`) also compile in time proportional to their depth: 64 levels take under 0.01 s.

With checked pointers (`--plugin=checked`), seconds to compile and run a function of `x += p[i] + n;` statements:

| Statements | Seconds |
|---|---|
| 100 | 0.09 |
| 1,000 | 0.27 |
| 4,000 | 0.95 |
| 8,000 | 1.90 |

## Memory

Peak memory, measured by `tools/bench.py` as the maximum resident set of each process (the footprint on macOS, which counts compressed pages).

Running the benchmarks, in MB. The `cccc` column is compile and run in one process, `gcc` is the prebuilt binary alone, and `lua` is the interpreter.

| Benchmark | `cccc` | `lua` | `gcc-O0` | `gcc-O2` |
|---|---|---|---|---|
| ackermann | 8.5 | 2.3 | 1.7 | 1.6 |
| binary_tree | 18.7 | 12.2 | 4.7 | 4.7 |
| dispatch | 8.5 | 1.9 | 1.6 | 1.6 |
| ffi_calls | 9.3 | 1.9 | 1.6 | 1.6 |
| fib | 8.4 | 1.9 | 1.6 | 1.6 |
| mandelbrot | 8.7 | 1.9 | 1.6 | 1.6 |
| matrix_mul | 9.8 | 4.1 | 2.6 | 2.6 |
| nqueens | 8.5 | 1.9 | 1.6 | 1.6 |
| quicksort | 9.2 | 4.1 | 2.0 | 2.0 |
| sieve | 18.1 | 238.6 | 11.1 | 11.1 |

The VM's baseline is about 9 MB, so it stays within a few megabytes of `gcc` on small programs. `sieve` is the exception: the C versions use a 10 MB byte array, while the Lua port keeps its 10 million flags in a table.

## Reproducing

```sh
./cccc build build.c --target=bench_compare   # builds the release binary, runs everything
python3 tools/bench.py --cccc build/cccc-release --filter fib.c   # one benchmark
```

The C programs are in `tests/benchmarks/` and the Lua ports in `tests/benchmarks/lua/`. `tools/bench.py` pins `-ffp-contract=off -std=c11` for GCC so floating-point results match the VM, and checks that every configuration prints the same output. The Lua column is skipped when `lua` is not installed (`--lua PATH` picks another interpreter).

[^lua]: Lua is dynamically typed with tables instead of structs and arrays, and the ports are idiomatic rather than line for line (`dispatch` is an `if` chain where the C uses computed goto). Both interpreters' timings include parsing and compiling the source. Read the column as a rough yardstick for interpreter speed, not a contest.
