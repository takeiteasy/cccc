# Benchmarks

The VM runs about 1.6x slower than Lua and about 19x slower than `gcc -O2`. Use `-c=native` when speed matters.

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
| ackermann | 123.7 | 48.7 | 15.6 | 7.5 |
| binary_tree | 186.3 | 125.2 | 17.9 | 17.0 |
| dispatch | 202.6 | 171.3 | 14.6 | 6.5 |
| fib | 118.1 | 52.8 | 10.0 | 7.8 |
| mandelbrot | 412.4 | 392.4 | 61.7 | 28.2 |
| matrix_mul | 431.7 | 234.8 | 20.2 | 7.5 |
| nqueens | 74.2 | 59.1 | 7.8 | 5.2 |
| quicksort | 159.1 | 63.8 | 14.2 | 11.6 |
| sieve | 460.2 | 332.3 | 34.5 | 18.3 |
| **Geometric mean** | **200.9** | **122.8** | **18.0** | **10.5** |

The VM is 1.05x to 2.5x slower than Lua (1.6x on the geometric mean) and 11x to 58x slower than `gcc -O2` (19x), worst on tight double-precision loops such as `matrix_mul`. Tiny native timings (`fib`, `binary_tree`) are dominated by process start-up, so `gcc-O0` can beat `gcc-O2` there.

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

## Memory

Peak memory, measured by `tools/bench.py` as the maximum resident set of each process (the footprint on macOS, which counts compressed pages).

Running the benchmarks, in MB. The `cccc` column is compile and run in one process, `gcc` is the prebuilt binary alone, and `lua` is the interpreter.

| Benchmark | `cccc` | `lua` | `gcc-O0` | `gcc-O2` |
|---|---|---|---|---|
| ackermann | 8.8 | 2.4 | 1.7 | 1.6 |
| binary_tree | 18.2 | 12.2 | 4.7 | 4.7 |
| dispatch | 8.8 | 1.9 | 1.6 | 1.6 |
| fib | 8.7 | 1.9 | 1.6 | 1.6 |
| mandelbrot | 9.0 | 1.9 | 1.6 | 1.6 |
| matrix_mul | 10.0 | 4.1 | 2.6 | 2.6 |
| nqueens | 8.8 | 1.9 | 1.6 | 1.6 |
| quicksort | 9.5 | 4.1 | 2.0 | 2.0 |
| sieve | 18.5 | 238.6 | 11.1 | 11.1 |

The VM's baseline is about 9 MB, so it stays within a few megabytes of `gcc` on small programs. `sieve` is the exception: the C versions use a 10 MB byte array, while the Lua port keeps its 10 million flags in a table.

## Reproducing

```sh
./cccc --build build.c --build-target=bench_compare   # builds the release binary, runs everything
python3 tools/bench.py --cccc build/cccc-release --filter fib.c   # one benchmark
```

The C programs are in `tests/benchmarks/` and the Lua ports in `tests/benchmarks/lua/`. `tools/bench.py` pins `-ffp-contract=off -std=c11` for GCC so floating-point results match the VM, and checks that every configuration prints the same output. The Lua column is skipped when `lua` is not installed (`--lua PATH` picks another interpreter).

[^lua]: Lua is dynamically typed with tables instead of structs and arrays, and the ports are idiomatic rather than line for line (`dispatch` is an `if` chain where the C uses computed goto). Both interpreters' timings include parsing and compiling the source. Read the column as a rough yardstick for interpreter speed, not a contest.
