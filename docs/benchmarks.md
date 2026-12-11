# Benchmarks

The VM runs about 1.6x slower than Lua and about 15x slower than `gcc -O2`. Use `-c=native` when speed matters.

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
| ackermann | 117.8 | 48.5 | 16.2 | 7.7 |
| binary_tree | 186.0 | 114.7 | 18.8 | 17.4 |
| dispatch | 198.2 | 170.2 | 15.3 | 9.4 |
| ffi_calls | 330.1 | 204.1 | 43.0 | 44.0 |
| fib | 112.8 | 53.5 | 10.2 | 8.4 |
| mandelbrot | 396.1 | 398.7 | 61.6 | 29.0 |
| matrix_mul | 411.5 | 234.7 | 19.6 | 8.5 |
| nqueens | 73.0 | 59.8 | 12.2 | 10.7 |
| quicksort | 151.6 | 63.0 | 14.8 | 11.3 |
| sieve | 443.3 | 321.7 | 34.0 | 19.2 |
| **Geometric mean** | **204.7** | **127.9** | **20.8** | **13.9** |

The VM is up to 2.4x slower than Lua (1.6x on the geometric mean; level on `mandelbrot`) and 7x to 48x slower than `gcc -O2` (15x), worst on tight double-precision loops such as `matrix_mul`. `ffi_calls` measures calls into the host C library (`snprintf`, `strlen`, `sqrt`), so its native columns are mostly libc time. Tiny native timings (`fib`, `binary_tree`) are dominated by process start-up, so `gcc-O0` can beat `gcc-O2` there.

`-c=native` hands the program to a host compiler and runs at native speed.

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

## Memory

Peak memory, measured by `tools/bench.py` as the maximum resident set of each process (the footprint on macOS, which counts compressed pages).

Running the benchmarks, in MB. The `cccc` column is compile and run in one process, `gcc` is the prebuilt binary alone, and `lua` is the interpreter.

| Benchmark | `cccc` | `lua` | `gcc-O0` | `gcc-O2` |
|---|---|---|---|---|
| ackermann | 8.9 | 2.4 | 1.7 | 1.6 |
| binary_tree | 19.0 | 12.2 | 4.7 | 4.7 |
| dispatch | 8.8 | 1.9 | 1.6 | 1.6 |
| ffi_calls | 9.2 | 1.9 | 1.6 | 1.6 |
| fib | 8.7 | 1.9 | 1.6 | 1.6 |
| mandelbrot | 8.9 | 1.9 | 1.6 | 1.6 |
| matrix_mul | 10.0 | 4.1 | 2.6 | 2.6 |
| nqueens | 8.8 | 1.9 | 1.6 | 1.6 |
| quicksort | 9.5 | 4.1 | 2.0 | 2.0 |
| sieve | 18.4 | 238.6 | 11.1 | 11.1 |

The VM's baseline is about 9 MB, so it stays within a few megabytes of `gcc` on small programs. `sieve` is the exception: the C versions use a 10 MB byte array, while the Lua port keeps its 10 million flags in a table.

## Reproducing

```sh
./cccc --build build.c --build-target=bench_compare   # builds the release binary, runs everything
python3 tools/bench.py --cccc build/cccc-release --filter fib.c   # one benchmark
```

The C programs are in `tests/benchmarks/` and the Lua ports in `tests/benchmarks/lua/`. `tools/bench.py` pins `-ffp-contract=off -std=c11` for GCC so floating-point results match the VM, and checks that every configuration prints the same output. The Lua column is skipped when `lua` is not installed (`--lua PATH` picks another interpreter).

[^lua]: Lua is dynamically typed with tables instead of structs and arrays, and the ports are idiomatic rather than line for line (`dispatch` is an `if` chain where the C uses computed goto). Both interpreters' timings include parsing and compiling the source. Read the column as a rough yardstick for interpreter speed, not a contest.
