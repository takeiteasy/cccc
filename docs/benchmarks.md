# Benchmarks

The VM runs about 1.4x slower than Lua and about 19x slower than `gcc -O2`. Use a native build when speed matters.

## Running code

Median wall-clock milliseconds, lower is better. Each column runs the same workload end to end from source:

| Column | What runs |
|---|---|
| `cccc` | The VM: source to bytecode, then interpreted |
| `lua` | Lua 5.5.1: source to bytecode, then interpreted. A reference point only[^lua] |
| `gcc-O0`, `gcc-O2` | Prebuilt native binaries (Homebrew GCC 16.2.0) |

Apple M1, macOS 27, release-built `cccc`, 3 timed runs after 1 warmup.

| Benchmark | `cccc` | `lua` | `gcc-O0` | `gcc-O2` |
|---|---|---|---|---|
| ackermann | 112.7 | 50.4 | 14.3 | 4.3 |
| binary_tree | 162.7 | 130.1 | 18.3 | 16.7 |
| dispatch | 163.7 | 176.7 | 12.4 | 5.9 |
| ffi_calls | 197.9 | 212.5 | 44.4 | 42.9 |
| fib | 110.8 | 54.5 | 6.3 | 3.8 |
| mandelbrot | 401.3 | 401.8 | 63.8 | 29.4 |
| matrix_mul | 385.3 | 243.8 | 20.2 | 4.2 |
| nqueens | 68.9 | 61.4 | 8.4 | 5.4 |
| quicksort | 136.8 | 65.6 | 12.8 | 7.8 |
| sieve | 423.7 | 319.8 | 33.8 | 17.6 |
| **Geometric mean** | **182.3** | **132.7** | **18.3** | **9.6** |

The VM is up to 2.2x slower than Lua (1.4x on the geometric mean; level on `mandelbrot`, slightly ahead on `dispatch` and `ffi_calls`) and 4.6x to 92x slower than `gcc -O2` (19x), worst on tight double-precision loops such as `matrix_mul`. `ffi_calls` measures calls into the host C library (`snprintf`, `strlen`, `sqrt`), so its native columns are mostly libc time. Tiny native timings (`fib`, `binary_tree`) are dominated by process start-up, so `gcc-O0` can beat `gcc-O2` there.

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

A comptime library is compiled with every program that loads it. Seconds to compile and run an empty program:

| Command | Seconds |
|---|---|
| `cccc run` | 0.008 |
| `cccc run --plugin=checked` | 0.113 |
| `cccc run --plugin=borrow` | 0.111 |

With checked pointers (`--plugin=checked`), seconds for a function of `x += p[i] + n;` statements:

| Statements | `cccc run` | Native build (`-c`) |
|---|---|---|
| 1,000 | 0.50 | 0.62 |
| 4,000 | 1.75 | 2.12 |
| 8,000 | 3.46 | 4.29 |

Seconds for a function that stores a pointer and its count `n` times into a checked struct member (`s.p = two; s.n = 2;`):

| Stores | `cccc run` | Native build (`-c`) |
|---|---|---|
| 1,000 | 0.74 | 1.15 |
| 2,000 | 1.34 | 2.19 |
| 4,000 | 2.58 | 4.25 |

Seconds to run `while (g[i]) i++;` over an `@ntarray` with no bounds, held in a global:

| Characters | Seconds |
|---|---|
| 2,000 | 0.15 |
| 32,000 | 0.15 |
| 320,000 | 0.25 |

With the borrow checker (`--plugin=borrow`), seconds to run a program of one function with 40 allocations and many branches:

| Statements | Without | Borrow checker | Checked pointers |
|---|---|---|---|
| 1,000 | 0.02 | 0.20 | 0.44 |
| 4,000 | 0.07 | 0.40 | 1.43 |
| 8,000 | 0.13 | 0.64 | 2.81 |

When each group of four statements reads a pointer out of a struct into a local of its own and calls a function that may change the struct, 4,000 statements take 0.55 seconds, and 0.05 without the checker. When most of them copy a struct with two pointers, as in a swap, 1,500 lines take 0.55 seconds, and 0.05 without.

A function with thousands of locals of its own takes longer to build natively without optimisation, in the host compiler: 16,000 take 8 seconds with Apple clang.

## Memory

Peak memory, measured by `tools/bench.py` as the maximum resident set of each process (the footprint on macOS, which counts compressed pages).

Running the benchmarks, in MB. The `cccc` column is compile and run in one process, `gcc` is the prebuilt binary alone, and `lua` is the interpreter.

| Benchmark | `cccc` | `lua` | `gcc-O0` | `gcc-O2` |
|---|---|---|---|---|
| ackermann | 9.1 | 2.4 | 1.7 | 1.6 |
| binary_tree | 19.3 | 12.2 | 4.7 | 4.7 |
| dispatch | 9.1 | 1.9 | 1.6 | 1.6 |
| ffi_calls | 10.0 | 1.9 | 1.6 | 1.6 |
| fib | 9.0 | 1.9 | 1.6 | 1.6 |
| mandelbrot | 9.2 | 1.9 | 1.6 | 1.6 |
| matrix_mul | 10.4 | 4.1 | 2.6 | 2.6 |
| nqueens | 9.1 | 1.9 | 1.6 | 1.6 |
| quicksort | 9.8 | 4.1 | 2.0 | 2.0 |
| sieve | 18.7 | 238.6 | 11.1 | 11.1 |

The VM's baseline is about 9 MB, so it stays within a few megabytes of `gcc` on small programs. `sieve` is the exception: the C versions use a 10 MB byte array, while the Lua port keeps its 10 million flags in a table.

## Reproducing

```sh
./cccc build build.c --target=bench_compare   # builds the release binary, runs everything
python3 tools/bench.py --cccc build/cccc-release --filter fib.c   # one benchmark
```

The C programs are in `tests/benchmarks/` and the Lua ports in `tests/benchmarks/lua/`. `tools/bench.py` pins `-ffp-contract=off -std=c11` for GCC so floating-point results match the VM, and checks that every configuration prints the same output. The Lua column is skipped when `lua` is not installed (`--lua PATH` picks another interpreter).

[^lua]: Lua is dynamically typed with tables instead of structs and arrays, and the ports are idiomatic rather than line for line (`dispatch` is an `if` chain where the C uses computed goto). Both interpreters' timings include parsing and compiling the source. Read the column as a rough yardstick for interpreter speed, not a contest.
