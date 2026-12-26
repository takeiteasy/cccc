# Core Opcodes

Control flow, arithmetic, data movement and floating point.

## Opcode Reference

Opcodes are grouped by function.  Operands are shown as `rd = destination`, `rs = source`, `rs1/rs2 = sources`.  All integer arithmetic is signed 64-bit unless the opcode name begins with `U`.

### Control Flow

| Opcode | Operands | Description |
|--------|----------|-------------|
| `JMP` | 1 | Unconditional jump to absolute PC (`target`) |
| `CALL` | 1 | Direct call: push return address, jump to `target` |
| `CALLT` | 1 | Tail call: unwind current frame, jump to `target` (direct) |
| `CALLI` | 1 | Indirect call through register (`rs`) |
| `CALLN` | 8 | Native-aware indirect call: tries dynamic symbol first, falls back to VM call |
| `JMPT` | 3 | Jump table: `table_pc`, `count`, `default_pc`; index in `REG_A0` |
| `JMPI` | 1 | Indirect jump through register. Only emitted for computed goto (`goto *expr`); a register that resolves to a dynamic-symbol or FFI token target is not a supported use of computed goto and is a runtime error |
| `JZ3` | 2 | Branch if `regs[rs] == 0` |
| `JNZ3` | 2 | Branch if `regs[rs] != 0` |
| `BEQ3` … `BUGEI3` | 2 | Compare and branch; see [Compare and Branch](#compare-and-branch) |

### Function Frame

| Opcode | Operands | Description |
|--------|----------|-------------|
| `ENT3` | 4 | Enter function: `stack_size`, `spill_param_count`, `float_param_mask`, `f32_param_mask` |
| `LEV3` | 0 | Leave function: restore frame, return to caller |
| `ADJ` | 2 | Adjust stack pointer by signed immediate |
| `PSH3` | 1 | Push `regs[rs]` onto the stack |
| `POP3` | 1 | Pop stack into `regs[rd]` |

Local/parameter offsets (`assign_stack_offsets`, `src/core/codegen_stmt.c`) are word slots counted down from `bp`. `bp`'s absolute parity varies from call to call (the calling convention pins `bp[+1]` to the return address and `bp[+2..]` to stack-passed arguments), so no constant offset can be aligned. A local whose declared or natural alignment is `> 8` (an `_Alignas(16)+` local, `__int128`/wide `_BitInt`, a struct with an over-aligned member) instead gets a **padded slot** of `size + (A − 8)` bytes, and its address is `align_up(bp + offset*8, A)`, computed wherever the address is formed. `A` is `cc_effective_align()`'s result, so the same page-sized cap applies as for globals.

The rounding lives in `LEA3` (a 4-bit `log2(A/8)` field, see below), so ENT3, LEV3 and the frame layout are unchanged. Codegen must never address an over-aligned local as plain `bp + offset`: use `emit_lea3_var` (`local_align_log(var)` gives the field), and `is_simple_local_scalar` excludes such locals from the fused `LDR_LOCAL`/`STR_LOCAL` opcodes, so `__int128` and a 16-byte `long double` local use `LEA3` + `LDR`/`STR`. Other places that follow the same rule: `emit_static_chain_var_addr` (nested-function access rounds up from the owner's `bp`), the debugger (`DebugSymbol.align_log`, `debugger_rewrite_locals`), and the scratch pool's `alloc_aligned_temp` (the by-value struct/union parameter copy). A slot-resident over-aligned scalar parameter (a 16-byte-aligned `long double` on Linux) keeps its positional `ENT3` spill slot; the prologue copies the value into a padded slot. Compiler-internal wide `_BitInt` result temporaries are not aligned: they are only reached by runtime helpers, never by user code.

### Integer Arithmetic (3-Register)

| Opcode | Description |
|--------|-------------|
| `ADD3` | `rd = rs1 + rs2` |
| `SUB3` | `rd = rs1 - rs2` |
| `MUL3` | `rd = rs1 * rs2` |
| `MULI3` | `rd = rs1 * immediate` |
| `MULADD3` | `rd = rs1 + rs2 * rs3` |
| `MULADDI3` | `rd = rs1 + rs2 * immediate` |
| `DIV3` | `rd = rs1 / rs2` (signed; traps on divide-by-zero) |
| `ADDC` | Checked signed addition; traps when the result leaves the signed width in the width byte |
| `SUBC` | Checked signed subtraction (also unary `-` as `0 - x`); traps outside the width |
| `MULC` | Checked signed multiplication; traps outside the width |
| `DIVC` | Checked signed division; traps on divide-by-zero or `MIN / -1` of the width |
| `UDIV3` | Unsigned division |
| `MOD3` | Signed remainder (traps on modulo-by-zero) |
| `UMOD3` | Unsigned remainder |
| `AND3` | Bitwise AND |
| `OR3` | Bitwise OR |
| `XOR3` | Bitwise XOR |
| `SHL3` | Left shift; the count is taken modulo 64 |
| `SHR3` | Arithmetic right shift (signed); the count is taken modulo 64 |
| `USHR3` | Logical right shift (unsigned); the count is taken modulo 64 |
| `ADDI3` | `rd = rs1 + immediate` (RI format) |
| `SHLI3` | `rd = rs1 << immediate`, count 0-63 (RI format) |
| `SHRI3` | `rd = rs1 >> immediate`, arithmetic, count 0-63 (RI format) |
| `USHRI3` | `rd = rs1 >> immediate`, logical, count 0-63 (RI format) |
| `ANDI3` | `rd = rs1 & immediate` (RI format) |
| `ORI3` | `rd = rs1 \| immediate` (RI format) |
| `XORI3` | `rd = rs1 ^ immediate` (RI format) |
| `UBFX` | `rd = (rs1 >> off) & mask(w)`, zero-extended; `off` 0-63 and `w` 1-64 are in the operand word |
| `SBFX` | `rd` = bits `[off, off + w)` of `rs1`, sign-extended from bit `off + w - 1` |
| `BFI` | `rd = rs1` with bits `[off, off + w)` replaced by the low `w` bits of `rs2`; `off` and `w` are in a second word |
| `NEG3` | `rd = -rs1` |
| `NOT3` | `rd = !rs1` (logical) |
| `BNOT3` | `rd = ~rs1` (bitwise) |

### 32-bit Arithmetic with its Wrap

A 32-bit `int` or `unsigned` result is wrapped so the 64-bit register holds the value its type denotes. The clean-up fuses an `ADD3`, `SUB3`, `MUL3`, `ADDI3`, `MULI3` or `SHLI3` with the `SX4` / `ZX4` after it into one opcode of the same operand format; the register read as a source may also be the destination.

| Opcode | Description |
|--------|-------------|
| `ADDSX3`, `ADDZX3` | `rd = (int)(rs1 + rs2)`, `rd = (unsigned)(rs1 + rs2)` |
| `SUBSX3`, `SUBZX3` | `rd = (int)(rs1 - rs2)`, `rd = (unsigned)(rs1 - rs2)` |
| `MULSX3`, `MULZX3` | `rd = (int)(rs1 * rs2)`, `rd = (unsigned)(rs1 * rs2)` |
| `ADDISX3`, `ADDIZX3` | `rd = (int)(rs1 + imm)`, `rd = (unsigned)(rs1 + imm)` (RI format) |
| `MULISX3`, `MULIZX3` | `rd = (int)(rs1 * imm)`, `rd = (unsigned)(rs1 * imm)` (RI format) |
| `SHLISX3`, `SHLIZX3` | `rd = (int)(rs1 << imm)`, `rd = (unsigned)(rs1 << imm)`, count 0-63 (RI format) |

An immediate op that leaves its operand unchanged (`ADDI3`, `ORI3`, `XORI3`, `SHLI3`, `SHRI3` or `USHRI3` by 0, `ANDI3` by -1, `MULI3` by 1) becomes a `MOV3`, and `ANDI3` or `MULI3` by 0 becomes a `MOV3` from the zero register.

A negation and its wrap (`NEG3` then `SX4` / `ZX4`) is `SUBSX3` / `SUBZX3 rd, zero, rs`. A `NOT3`, a divide by a positive value and a `BNOT3` of a sign-extended value need no wrap, because the clean-up knows their result already fits 32 bits.

### Comparisons (3-Register)

| Opcode | Description |
|--------|-------------|
| `SEQ3` | `rd = (rs1 == rs2)` |
| `SNE3` | `rd = (rs1 != rs2)` |
| `SLT3` | `rd = (rs1 <  rs2)` |
| `SLE3` | `rd = (rs1 <= rs2)` |
| `SGT3` | `rd = (rs1 >  rs2)` |
| `SGE3` | `rd = (rs1 >= rs2)` |
| `ULT3` | `rd = (rs1 <  rs2)`, unsigned 64-bit |
| `ULE3` | `rd = (rs1 <= rs2)`, unsigned 64-bit |

### Comparisons (Immediate)

Same format as `ADDI3` (so are `MULI3`, `SHLI3`, `SHRI3`, `USHRI3`, `ANDI3`, `ORI3` and `XORI3`; codegen emits the shifts only for a count below the type's width): `[op][rd|rs1][imm64]`. Codegen emits them when one side of a comparison is an integer constant. The `G` forms are the constant on the left: `5 < x` is `SGTI3 x, 5`.

| Opcode | Description |
|--------|-------------|
| `SEQI3` | `rd = (rs1 == imm)` |
| `SNEI3` | `rd = (rs1 != imm)` |
| `SLTI3` | `rd = (rs1 <  imm)`, signed |
| `SLEI3` | `rd = (rs1 <= imm)`, signed |
| `SGTI3` | `rd = (rs1 >  imm)`, signed |
| `SGEI3` | `rd = (rs1 >= imm)`, signed |
| `ULTI3` | `rd = (rs1 <  imm)`, unsigned 64-bit |
| `ULEI3` | `rd = (rs1 <= imm)`, unsigned 64-bit |
| `UGTI3` | `rd = (rs1 >  imm)`, unsigned 64-bit |
| `UGEI3` | `rd = (rs1 >= imm)`, unsigned 64-bit |

### Compare and Branch

`[op][operands][target]`, the width of `JZ3`. The branch is taken when the relation holds. The clean-up pass writes one in place of an integer compare and the `JZ3` / `JNZ3` that tests it when nothing else reads the compare's result.

| Opcode | Taken when |
|--------|------------|
| `BEQ3`, `BNE3` | `rs1 == rs2`, `rs1 != rs2` |
| `BLT3`, `BLE3` | `rs1 < rs2`, `rs1 <= rs2`, signed |
| `BULT3`, `BULE3` | `rs1 < rs2`, `rs1 <= rs2`, unsigned 64-bit |
| `BEQI3`, `BNEI3` | `rs == imm`, `rs != imm` |
| `BLTI3`, `BLEI3`, `BGTI3`, `BGEI3` | `rs <`, `<=`, `>`, `>=` `imm`, signed |
| `BULTI3`, `BULEI3`, `BUGTI3`, `BUGEI3` | `rs <`, `<=`, `>`, `>=` `imm`, unsigned 64-bit |
| `BEQW3`, `BNEW3`, `BLTW3`, `BLEW3`, `BGTW3`, `BGEW3` | as the `I3` forms, wide immediate, signed |
| `BULTW3`, `BULEW3`, `BUGTW3`, `BUGEW3` | as the `I3` forms, wide immediate, unsigned 64-bit |

The register forms are `[op][rs1|rs2][target]`; `a > b` is `BLT3 b, a`. The immediate forms are `[op][rs | imm24 << 8][target]`: the constant is a signed 24-bit value, sign-extended to 64 bits (also for the unsigned forms).

The wide forms are `[op][rs | imm hi24 << 8][target][imm lo32]`, four words, the width of the `SLTI3` family. The constant is a signed 56-bit value (`-2^55` to `2^55 - 1`), sign-extended to 64 bits. A wide branch takes the place of the compare, so it is used only when the compare is the instruction directly before its jump. A compare against a constant outside 56 bits, or one with another instruction before the jump, stays a compare and a `JZ3`.

### Wide _BitInt Operations (64 < N ≤ 128)

Multi-word arithmetic and shift opcodes for `_BitInt(N)` types of 65 to 128 bits (and `__int128`); a wider type is refused by the VM with an error naming a native build. They call the helpers in `src/stdlib/wide_bitint.c`, which compute on the host's `__int128`. All are operand-free — source and destination registers are read from the fixed argument register block (REG_A0–REG_A5):

- **Arithmetic:** `REG_A0` = dst, `REG_A1` = a, `REG_A2` = b, `REG_A3` = word-count, `REG_A4` = bit-width
- **Division/remainder:** additionally `REG_A5` = is_signed flag
- **Shifts:** `REG_A0` = dst, `REG_A1` = src, `REG_A2` = shift-amount, `REG_A3` = word-count, `REG_A4` = bit-width

| Opcode | Description |
|--------|-------------|
| `WIDE_ADD` | `dst[i] = a[i] + b[i]` |
| `WIDE_SUB` | `dst[i] = a[i] - b[i]` |
| `WIDE_MUL` | `dst[i] = a[i] * b[i]` |
| `WIDE_DIV` | `dst[i] = a[i] / b[i]` (signed per `REG_A5`) |
| `WIDE_MOD` | `dst[i] = a[i] % b[i]` (signed per `REG_A5`) |
| `WIDE_SHL` | `dst[i] = src[i] << shift_amount` (arithmetic) |
| `WIDE_SHR` | `dst[i] = src[i] >> shift_amount` (arithmetic, signed) |
| `WIDE_USHR` | `dst[i] = src[i] >> shift_amount` (logical, unsigned) |

#### Wide _BitInt bitfields

A bitfield whose *declared type* is itself a wide `_BitInt` (`T f : W;`,
`T`'s width 65 to 128 bits) is not accessed through either the ordinary
scalar-register shift/mask idiom (the value doesn't fit one register) or a
whole-container load/store CALLF (the *bit packing* within the struct is
compact regardless of container width — `struct { _BitInt(128) f : 100; }`
packs `f` into bits `[0,100)`, though its container spans 16 bytes; the
struct itself is 32 bytes, not just enough to cover those bits, since the layout fix
made a named bitfield member's declared type also set the struct's own
size/alignment floor to its storage unit — so nothing guarantees the full
container is even present *at that offset*, only that the struct is at least
as large as the container). Instead two dedicated runtime helpers
(`src/stdlib/wide_bitint.c`, registered via `register_wide_bitint_functions`
alongside the `__cccc_bitint_*` family above) walk only the exact bytes the
field spans, one byte at a time:

- **`__cccc_bitfield_extract(dst, base, bit_off, width, words, is_signed)`** —
  reads `width` bits starting `bit_off` bits into `base` into the low bits
  of the `words`-word buffer at `dst`, then sign- or zero-extends up through
  the rest of `dst` (per `is_signed`) so the result is a full value of the
  bitfield's *declared* type, not just its `bit_width`.
- **`__cccc_bitfield_insert(base, src, bit_off, width)`** — writes the low
  `width` bits of `src` into the bitfield at `bit_off`, leaving every other
  bit in the spanned bytes untouched (the RMW proper — a neighbouring
  bitfield packed into the same bytes must survive).

Codegen reaches these from two places: the ordinary member-read path
(`ND_MEMBER`, `src/core/codegen_expr.c`) for `extract`, and — since a bitfield's
assignment type is its container type, which would otherwise route through
the generic struct/union/wide-`_BitInt` `MCPY` fast path in `ND_ASSIGN` —
a dedicated bitfield-aware arm ahead of that fast path for `insert`. The
same `insert` helper is also called directly (host-side, not via CALLF —
this runs at parse time, not inside the VM) from the global-initializer RMW
in `write_gvar_data` (`src/core/parse_init.c`), replacing that function's former
own word-array loop, which had the same past-the-object overwrite risk.

### Data Movement

| Opcode | Operands | Description |
|--------|----------|-------------|
| `LI3` | 3 | Load 64-bit immediate into `regs[rd]` |
| `LDA3` | 3 | `regs[rd] = data_seg + byte_offset` |
| `LDHA3` | 3 | `regs[rd] =` address of host data object `idx` (`cc_register_cdata`, or a `-l` library symbol resolved with dlsym). The FFI flags and the comptime policy apply to the object's name |
| `LTA3` | 3 | `regs[rd] = text_seg + byte_offset` (stores raw offset) |
| `LEA3` | 3 | `regs[rd] = bp + offset` (local variable address). Format: `[LEA3][rd:8\|unused:1\|align:4\|unused:51][offset:i64]`; a non-zero `align` field (`log2(A/8)`, bits 9-12) rounds the address up to `8<<align` bytes (over-aligned locals). |
| `RETADDR` | 3 | `regs[rd] = return address of the nth caller frame`. Walks the saved-bp chain `level` steps from `vm->bp`; each step loads `frame[0]` (saved old-bp). Bounds-checks each frame against the live stack (`vm->sp ≤ frame < vm->initial_sp`). On success, sets `regs[rd] = frame[+1]` (the `Pc` return address stored by `CALL`/`CALLI`). Returns `NULL` (0) past the outermost frame. Format: `[RETADDR][rd:8\|unused:56][level:i64]`. Lowered from `__builtin_return_address(n)`. The returned value (a `Pc`/`uint32_t` offset) can be passed to `__builtin_pc_function_name` or `__builtin_pc_source_location` for symbolization; see the [Source Map API](debugger-source-map.md#source-map-api). |
| `DYNOBJSZ` | 3 | `regs[rd] = runtime byte-size remaining at regs[rs]`. Looks up the containing allocation in the heap allocator for pointers into the VM heap (`heap_seg ≤ ptr < heap_end`; `malloc`/`calloc`/`realloc` need the VM heap, `alloca`/VLA, which lower to `ALCA`, `ALCAA` or `ALCV`, always qualify) and returns the block's requested size minus the offset. Base and interior pointers (`p + k`) resolve alike. Returns the conservative fallback — `(size_t)-1` (type 0/1) or `0` (type 2/3) — on a miss (a stack object through an opaque pointer, a freed or out-of-range pointer). The type argument decides the fallback even when the pointer is unknown. Format: `[DYNOBJSZ][rd:8\|rs:8\|unused:48][type:i64]`. Lowered from `__builtin_dynamic_object_size(ptr, type)` when the pointer's size cannot be resolved at compile time. |
| `MOV3` | 1 | Register-to-register move |

### Load / Store

Sizes: **B** = byte, **H** = half-word (16-bit), **W** = word (32-bit), **D** = double-word (64-bit).  Integer loads sign-extend to 64 bits; the **U** forms (`LDR_UB`, `LDR_UW`) zero-extend. An `unsigned char`, `_Bool` or `unsigned` load is one of those, not a sign-extending load followed by `ZX1` / `ZX4`.

| Opcode | Description |
|--------|-------------|
| `LDR_B` | `regs[rd] = *(char*)regs[rs]` |
| `LDR_H` | `regs[rd] = *(short*)regs[rs]` |
| `LDR_W` | `regs[rd] = *(int*)regs[rs]` |
| `LDR_UB` | `regs[rd] = *(unsigned char*)regs[rs]` |
| `LDR_UW` | `regs[rd] = *(unsigned*)regs[rs]` |
| `LDR_D` | `regs[rd] = *(long long*)regs[rs]` |
| `STR_B` | `*(char*)regs[rs] = regs[rd]` |
| `STR_H` | `*(short*)regs[rs] = regs[rd]` |
| `STR_W` | `*(int*)regs[rs] = regs[rd]` |
| `STR_D` | `*(long long*)regs[rs] = regs[rd]` |

### Fused Indexed Load / Store

`LDR_INDEX_{B,H,W,D}`, `STR_INDEX_{B,H,W,D}`, `FLDR_INDEX{,_F32}` and `FSTR_INDEX{,_F32}` access `base + index * scale + offset` in one instruction. They are `RRRS`-encoded (`[rd:8|base:8|index:8|scale:8]`) followed by a 64-bit byte offset, and check exactly what the matching plain `LDR_*`/`STR_*` opcode checks. A constant index uses `REG_ZERO` as the index register.

Codegen emits them for `*(base + index * k + c)` with `k` in 1..255 and a constant `c` (`a[i]`, `a[i + 1]`, `s->arr[i]`), unless the base or index contains a call. A constant added to or subtracted from a signed (or 64-bit) index, and the offset of an array member, fold into the offset field.

| Opcode | Description |
|--------|-------------|
| `LDR_INDEX_B` / `_H` / `_W` / `_D` | `regs[rd] = *(T*)(regs[base] + regs[index] * scale + offset)`, sign-extended |
| `LDR_INDEX_UB` / `_UW` | the same load of an `unsigned char` / `unsigned`, zero-extended |
| `STR_INDEX_B` / `_H` / `_W` / `_D` | `*(T*)(regs[base] + regs[index] * scale + offset) = regs[rd]` |
| `FLDR_INDEX` / `FLDR_INDEX_F32` | load a double / float into `fregs[rd]` |
| `FSTR_INDEX` / `FSTR_INDEX_F32` | store `fregs[rd]` as a double / float |

### Atomic Operations

Atomic load, store, and read-modify-write opcodes for concurrency. The access width is encoded in a 64-bit operand word (`(size << 1) | is_unsigned`). Under `-fthread-safety` the same word carries the memory orders from bit 8 up, for the [race checker](vm-opcodes-safety.md#race-checks).

| Opcode | Operands | Description |
|--------|----------|-------------|
| `ALDR` | 3 | `regs[rd] = *(T*)regs[rs]` — atomic load; `width_enc` in i64 |
| `ASTR` | 3 | `*(T*)regs[rs] = regs[rd]` — atomic store; `width_enc` in i64 |
| `AXCHG` | 2 | Atomic exchange: `old = *(T*)REG_A0; *(T*)REG_A0 = (T)REG_A1; REG_A0 = old`; `width_enc` in i64 |
| `ACAS` | 2 | Atomic compare-and-swap: if `*(T*)REG_A0 == *(T*)REG_A1` then `*(T*)REG_A0 = (T)REG_A2; REG_A0 = 1` else `*(T*)REG_A1 = *(T*)REG_A0; REG_A0 = 0`; `width_enc` in i64 |
| `AXCHGN` | 2 | Atomic exchange of any other object: swaps the `REG_A3` bytes at `REG_A0` with those at `REG_A1` |
| `ACASN` | 2 | `ACAS` on the `REG_A3` bytes of any other object, with the desired value at `REG_A2` |

`atomic_thread_fence`/`atomic_signal_fence` get no opcode — they lower to `ND_FENCE`, which just evaluates the `order` argument (for its side effects) and emits nothing (`RACEFENCE` under `-fthread-safety`). The GIL is held for the whole `vm_eval` and released only at explicit blocking cfunc points, never between bytecode instructions, so no cross-thread reordering of guest memory accesses is ever observable under the VM; guest signal handlers start at the dispatch loop's safe points, between instructions, so `atomic_signal_fence` needs no barrier here either. A native build has no GIL and gets a real `__atomic_thread_fence`/`__atomic_signal_fence` instead.

### Floating-Point Operations

All `F*` opcodes operate on `fregs[]`.  Comparisons write a boolean into an integer register.

The `FMADD3`/`FMSUB3`/`FNMSUB3` family replaces a multiply feeding an add or subtract of the same type. The product is rounded before the add, so the result is bit-identical to `FMUL3` followed by `FADD3`/`FSUB3`; it is not a single-rounding fused multiply-add (call `fma()` for that). The integer `MULADD3` forms wrap like the multiply and add they replace. Codegen emits all of them under the same flag condition as the indexed opcodes.

| Opcode | Description |
|--------|-------------|
| `FADD3` | `fregs[rd] = fregs[rs1] + fregs[rs2]` (f64) |
| `FSUB3` | `fregs[rd] = fregs[rs1] - fregs[rs2]` (f64) |
| `FMUL3` | `fregs[rd] = fregs[rs1] * fregs[rs2]` (f64) |
| `FDIV3` | `fregs[rd] = fregs[rs1] / fregs[rs2]` (f64; IEEE-754 semantics -- finite/0.0 is a correctly-signed infinity, 0.0/0.0 is NaN, neither is UB; traps only under the opt-in `-ftrap-fp-divzero`) |
| `FMOV3` | `fregs[rd] = fregs[rs1]` (f64) |
| `FNEG3` | `fregs[rd] = -fregs[rs1]` (f64) |
| `FMADD3` / `FMADD3_F32` | `fregs[rd] = fregs[rs1] + fregs[rs2] * fregs[rs3]` |
| `FMSUB3` / `FMSUB3_F32` | `fregs[rd] = fregs[rs2] * fregs[rs3] - fregs[rs1]` |
| `FNMSUB3` / `FNMSUB3_F32` | `fregs[rd] = fregs[rs1] - fregs[rs2] * fregs[rs3]` |
| `FEQ3` … `FGE3` | f64 comparisons |
| `FADD3_F32` … `FDIV3_F32` | f32 arithmetic |
| `FNEG3_F32` | f32 negation |
| `FEQ3_F32` … `FGE3_F32` | f32 comparisons |
| `FNZ3` / `FNZ3_F32` | `regs[rd] = (fregs[rs] != 0)`; NaN is nonzero. Tests a float, double or complex part used as a truth value (`if (d)`, `!d`, `(_Bool)d`) |
| `FLDR` | `fregs[rd] = *(double*)regs[rs]` |
| `FSTR` | `*(double*)regs[rs] = fregs[rd]` |
| `FLDR_F32` | `fregs[rd] = *(float*)regs[rs]` |
| `FSTR_F32` | `*(float*)regs[rs] = fregs[rd]` |
| `FROUND_F32` | `fregs[rd] = (float)fregs[rs]` |
| `I2F3` | `fregs[rd] = (double)regs[rs]` (signed source) |
| `F2I3` | `regs[rd] = (long long)fregs[rs]`, saturating: NaN → 0, ≥2⁶³ or +Inf → `LLONG_MAX`, <-2⁶³ or -Inf → `LLONG_MIN`, `FE_INVALID` raised on all three |
| `U2F3` | `fregs[rd] = (double)(unsigned long long)regs[rs]`; selected instead of `I2F3` whenever the cast source is an unsigned 64-bit integer, since `I2F3` reinterprets the register as signed |
| `F2U3` | `regs[rd] = (unsigned long long)fregs[rs]`, saturating: NaN → 0, ≥2⁶⁴ or +Inf → `ULLONG_MAX`, ≤-1 or -Inf → `0`, `FE_INVALID` raised on all three; a value in (-1, 0), e.g. `-0.5`, truncates to `0` with **no** exception, per well-defined `(unsigned long long)` cast semantics. Selected instead of `F2I3` whenever the cast destination is an unsigned 64-bit integer |
| `I2F3_F32` | `fregs[rd] = (float)regs[rs]` (signed source) |
| `F2I3_F32` | `regs[rd] = (long long)(float)fregs[rs]`, same saturating rules as `F2I3` |
| `U2F3_F32` | `fregs[rd] = (float)(unsigned long long)regs[rs]`, same selection rule as `U2F3` |
| `F2U3_F32` | `regs[rd] = (unsigned long long)(float)fregs[rs]`, same saturating rules as `F2U3` |
| `FR2R` | Bit-pattern transfer `freg → reg` (f64) |
| `R2FR` | Bit-pattern transfer `reg → freg` (f64) |
| `FR2R_F32` | Bit-pattern transfer `freg → reg` (f32) |
| `R2FR_F32` | Bit-pattern transfer `reg → freg` (f32) |
| `H2FR` | `fregs[rd] = (double)h`, where `h` is the `_Float16` bit pattern in `regs[rs]` |
| `FR2H` | `regs[rd]` = bit pattern of `(_Float16)fregs[rs]`, rounded to nearest even and zero-extended |

### Type Conversion

| Opcode | Description |
|--------|-------------|
| `SX1` | Sign-extend 1 byte → 64 bits |
| `SX2` | Sign-extend 2 bytes → 64 bits |
| `SX4` | Sign-extend 4 bytes → 64 bits |
| `ZX1` | Zero-extend 1 byte → 64 bits |
| `ZX2` | Zero-extend 2 bytes → 64 bits |
| `ZX4` | Zero-extend 4 bytes → 64 bits |
