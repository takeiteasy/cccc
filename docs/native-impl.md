# Native Output Implementation Notes

Contributor notes behind [native.md](native.md) and [headers-native.md](headers-native.md).

## Matching the VM without knowing the compiler

The output does not depend on which compiler, version or architecture builds it. A difference from the VM is one of:

| Kind | Example | Handling |
|---|---|---|
| Unspecified by C | argument and operand order | Sequenced in the emitted C |
| Compiler option | fp contraction, `char` signedness | A flag gcc and clang both accept |
| Target ABI | layout, `long` size | Follow the platform's system compiler |
| Host-only semantics | `pure` call elision, `asm`, divide by zero | Listed in [native-differences.md](native-differences.md) |

## Replayed includes

- **Chains.** A bodiless declaration sourced from a captured chain of ordinary includes is not re-derived. One reached through *another bundled* header (one bundled header including another) is still re-derived, because the replayed `<fcntl.h>` resolves to the host's own copy. Re-derived declarators are parenthesized (`int (getc)(FILE *stream);`) so a function-like macro of the same name does not expand, and a pointer type that is a from-include typedef keeps its alias spelling.
- **Expansion site decides.** Whether a header supplies a function body, a bodiless declaration or a global is keyed on where the text is written (the macro expansion site), not on the spelling location of a token-pasted name. A macro in a captured header that defines something only when invoked elsewhere is attributed to the invoking input.
- **Repeated library includes.** The replayed output shares one macro namespace. The surviving `#include` goes at the *last* input's position when a captured `#define`/`#undef` sits between occurrences, so every configuration macro is live, and at the first occurrence otherwise. An earlier input defining a colliding configuration macro after its own include would see it applied twice; no real usage does this.

## Host-owned layouts under self-hosting

When cccc compiles its own `src/stdlib/*.c` as guest input, a bundled header whose real host layout differs from CCCC's projection (`fenv.h` `fenv_t`, `time.h` `struct tm`) needs a `#ifdef __CCCC__` / `#include_next` hand-off. The `-idirafter` demotion covers user `-I` entries only.

Type layout re-materializes as source text (`sizeof(struct tm)`) and the host compiler resolves it, so it self-corrects. `fenv_t` is host-sized (`__CCCC_SIZEOF_FENV_T__`), and `FE_DFL_ENV`, an opaque host address, is re-emitted as the bare identifier by `serialize_expr.c`.

Check `--emit=expanded` or the native build output when debugging this class: `--emit=preprocessed` shows pre-serialization text, where a correct sentinel can look wrong.

## Dropped build bodies

`@build` bodies are always dropped from native output: the build runtime's `__builtin_build_*` calls are host-side only (`cc_load_build_runtime`) and have no native lowering, so emitting them would fail to link. `[[cccc::test]]` bodies are emitted with the same `__builtin_assert_*` runtime `cccc --testing --native` uses, which is inert without a harness.

## Shared runtimes

`c23_math`, `c23_mem` and `c23_strtol` each have one `runtime.c` that is both compiled into the VM and emitted verbatim as the native shim, so both agree by construction. `wide_bitint/runtime.c` is shim text only: the multi-word runtime for `_BitInt(N>128)`, which the VM refuses. The VM's own `_BitInt(65..128)` helpers are `src/stdlib/wide_bitint.c`.
