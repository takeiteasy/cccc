# Benchmarks

The VM runs about 1.6x slower than Lua and about 17x slower than `gcc -O2`. Use `-c=native` when speed matters.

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
| ackermann | 120.3 | 48.8 | 15.7 | 7.7 |
| binary_tree | 181.6 | 123.7 | 18.3 | 17.1 |
| dispatch | 202.1 | 171.2 | 15.2 | 9.1 |
| fib | 115.5 | 52.6 | 10.4 | 8.5 |
| mandelbrot | 408.4 | 388.7 | 62.4 | 28.8 |
| matrix_mul | 430.4 | 234.8 | 20.5 | 8.1 |
| nqueens | 73.5 | 64.8 | 14.9 | 6.4 |
| quicksort | 156.5 | 63.2 | 14.4 | 11.3 |
| sieve | 465.2 | 321.1 | 34.4 | 18.8 |
| **Geometric mean** | **198.5** | **123.1** | **19.6** | **11.4** |

The VM is 1.05x to 2.5x slower than Lua (1.6x on the geometric mean) and 11x to 53x slower than `gcc -O2` (17x), worst on tight double-precision loops such as `matrix_mul`. Tiny native timings (`fib`, `binary_tree`) are dominated by process start-up, so `gcc-O0` can beat `gcc-O2` there.

`-c=native` hands the program to a host compiler and runs at native speed.

## Memory

Peak memory, measured by `tools/bench.py` as the maximum resident set of each process (the footprint on macOS, which counts compressed pages).

Running the benchmarks, in MB. The `cccc` column is compile and run in one process, `gcc` is the prebuilt binary alone, and `lua` is the interpreter.

| Benchmark | `cccc` | `lua` | `gcc-O0` | `gcc-O2` |
|---|---|---|---|---|
| ackermann | 8.7 | 2.4 | 1.7 | 1.6 |
| binary_tree | 18.0 | 12.2 | 4.7 | 4.7 |
| dispatch | 8.6 | 1.9 | 1.6 | 1.6 |
| fib | 8.5 | 1.9 | 1.6 | 1.6 |
| mandelbrot | 8.9 | 1.9 | 1.6 | 1.6 |
| matrix_mul | 9.8 | 4.1 | 2.6 | 2.6 |
| nqueens | 8.6 | 1.9 | 1.6 | 1.6 |
| quicksort | 9.3 | 4.1 | 2.0 | 2.0 |
| sieve | 18.3 | 238.6 | 11.1 | 11.1 |

The VM's baseline is about 9 MB, so it stays within a few megabytes of `gcc` on small programs. `sieve` is the exception: the C versions use a 10 MB byte array, while the Lua port keeps its 10 million flags in a table.

## Reproducing

```sh
./cccc --build build.c --build-target=bench_compare   # builds the release binary, runs everything
python3 tools/bench.py --cccc build/cccc-release --filter fib.c   # one benchmark
```

The C programs are in `tests/benchmarks/` and the Lua ports in `tests/benchmarks/lua/`. `tools/bench.py` pins `-ffp-contract=off -std=c11` for GCC so floating-point results match the VM, and checks that every configuration prints the same output. The Lua column is skipped when `lua` is not installed (`--lua PATH` picks another interpreter).

[^lua]: Lua is dynamically typed with tables instead of structs and arrays, and the ports are idiomatic rather than line for line (`dispatch` is an `if` chain where the C uses computed goto). Both interpreters' timings include parsing and compiling the source. Read the column as a rough yardstick for interpreter speed, not a contest.
