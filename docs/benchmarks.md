# Benchmarks

The VM runs about 1.5x slower than Lua and about 21x slower than `gcc -O2`. Use `-c=native` when speed matters.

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
| ackermann | 118.8 | 51.5 | 14.8 | 4.3 |
| binary_tree | 177.8 | 111.8 | 17.3 | 16.0 |
| dispatch | 198.6 | 171.8 | 11.9 | 5.9 |
| ffi_calls | 187.4 | 204.7 | 42.8 | 41.2 |
| fib | 113.9 | 52.5 | 6.7 | 3.6 |
| mandelbrot | 399.7 | 388.7 | 61.5 | 28.2 |
| matrix_mul | 412.3 | 235.3 | 18.9 | 4.4 |
| nqueens | 73.1 | 59.1 | 8.2 | 5.3 |
| quicksort | 152.5 | 66.4 | 12.3 | 7.8 |
| sieve | 443.5 | 321.4 | 33.7 | 17.3 |
| **Geometric mean** | **193.3** | **128.5** | **17.9** | **9.4** |

The VM is up to 2.3x slower than Lua (1.5x on the geometric mean; level on `mandelbrot`, slightly ahead on `ffi_calls`) and 5x to 94x slower than `gcc -O2` (21x), worst on tight double-precision loops such as `matrix_mul`. `ffi_calls` measures calls into the host C library (`snprintf`, `strlen`, `sqrt`), so its native columns are mostly libc time. Tiny native timings (`fib`, `binary_tree`) are dominated by process start-up, so `gcc-O0` can beat `gcc-O2` there.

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
./cccc --build build.c --build-target=bench_compare   # builds the release binary, runs everything
python3 tools/bench.py --cccc build/cccc-release --filter fib.c   # one benchmark
```

The C programs are in `tests/benchmarks/` and the Lua ports in `tests/benchmarks/lua/`. `tools/bench.py` pins `-ffp-contract=off -std=c11` for GCC so floating-point results match the VM, and checks that every configuration prints the same output. The Lua column is skipped when `lua` is not installed (`--lua PATH` picks another interpreter).

[^lua]: Lua is dynamically typed with tables instead of structs and arrays, and the ports are idiomatic rather than line for line (`dispatch` is an `if` chain where the C uses computed goto). Both interpreters' timings include parsing and compiling the source. Read the column as a rough yardstick for interpreter speed, not a contest.
