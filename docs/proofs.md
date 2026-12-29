# Proofs of the core's integer logic

`tests/cbmc/` proves that the constant folding and the range tracking in
`src/core/` agree with C, for every input rather than for chosen ones. It uses
[CBMC](https://www.cprover.org/cbmc/), a bounded model checker, on the real
source files.

```bash
brew install cbmc                            # brings z3
./cccc build build.c cbmc_proofs -j6 -k      # one to two minutes
```

The target is not part of `test`. Without CBMC or z3 each step prints that it is
skipped.

## What is proved

| Harness | Claim |
|---|---|
| `peep_ranges.c` | The range helpers of the peephole pass never claim more about a register than is true |
| `peep_folding.c` | When the pass replaces an instruction by a constant, the VM would have computed that constant |
| `codegen_folding.c` | Folding in `codegen_emit.c` gives the C result |
| `parse_folding.c` | So does `eval2`, which computes constant expressions |

The last three compare with `reference.h`, a short version of C's integer
arithmetic, so they also show that the three places agree with each other.

## Limits

- **Multiplication in the peephole pass, and every division**, are proved for
  operands of 8 bits. The solver does not finish at 64.
- **Integers up to 64 bits** only. Wider ones and floating point are left out.
- **Casts to `_Bool` in `eval2`** are left out until `(_Bool)256` is 1 (#633).
- The folding harnesses cover one operator applied to constants, not the way an
  expression is walked.

## One proof at a time

```bash
sh tests/cbmc/prove.sh peep_ranges --unwind 40
```

A failure prints the claim that does not hold. For the values that break it, add
`--trace` to the `cbmc` line of `prove.sh` and read the whole log. The arguments
of each proof are in the `cbmc_proofs` target of `build.c`. A slow one runs in
parts: `-DSHARDS=4 -DSHARD=0` proves the first quarter of its cases.

## Adding one

A harness includes the source file, so it can call its `static` functions, gives
them arbitrary values from `nondet_ll()` and states the claim with
`__CPROVER_assert`. Check that it can fail: plant a bug in the function and run
the proof again.
