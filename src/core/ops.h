#pragma once

#include "sysdeps.h"
#include "cccc.h"

#define OPS_X                                                                    \
    /* Control flow */                                                           \
    X(JMP, 1)   /* Unconditional jump */                                         \
    X(CALL, 1)  /* Call function (direct) */                                     \
    X(CALLT, 1) /* Tail call (direct): reuse current frame */                    \
    X(CALLI, 1) /* Call function (indirect via register) */                      \
    X(CALLN, 9) /* Native-aware indirect call */                                 \
    X(JMPT, 3)  /* Jump table */                                                 \
    X(JMPI, 1)  /* Indirect jump */                                              \
    /* VM memory operations (self-contained, no system calls) */                 \
    X(MALC, 0)                                                                   \
    X(ALCA, 0)  /* bare `__builtin_alloca` storage: size=A0, result=A0; same     \
                   shape as MALC but tagged ALLOC_KIND_ALLOCA   \
                   so leak detection never reports it. A VLA's own               \
                   alloca(...) call                                              \
                   uses the separate ALCV opcode (appended at the end of         \
                   OPS_X) instead of this one: both used to share ALCA           \
                   under one ALLOC_KIND_FRAME value, but a VLA's storage dies    \
                   at the end of the *block* that declared it while a bare       \
                   alloca's storage lives until the *function* returns, and      \
                   block-exit reclamation pass must be able to sweep             \
                   the former without ever touching the latter -- so they        \
                   need distinguishable AllocKinds, and hence distinguishable    \
                   opcodes. __block boxes use the separate ALCB opcode below     \
                   (prerequisite) for the same reason: a __block box             \
                   legitimately outlives its declaring frame (Block_copy)        \
                   while alloca/VLA storage does not. */                         \
    X(MFRE, 0)                                                                   \
    X(MCPY, 0)                                                                   \
    X(MSET, 0)  /* memset to 0: dest=REG_A0, count=REG_A2; backs ND_MEMZERO */   \
    X(REALC, 0)                                                                  \
    X(CALC, 0)                                                                   \
    X(MALCA, 0) /* aligned_alloc: size=A0, alignment=A1, result=A0 */            \
    X(ALCAA, 0) /* __builtin_alloca_with_align: size=A0, alignment in bits=A1,    \
                   result=A0; otherwise ALCA */                                  \
    /* Type conversion instructions (in-register) */                             \
    X(SX1, 1)   /* Sign extend 1 byte to 8 bytes */                              \
    X(SX2, 1)   /* Sign extend 2 bytes to 8 bytes */                             \
    X(SX4, 1)   /* Sign extend 4 bytes to 8 bytes */                             \
    X(ZX1, 1)   /* Zero extend 1 byte to 8 bytes */                              \
    X(ZX2, 1)   /* Zero extend 2 bytes to 8 bytes */                             \
    X(ZX4, 1)   /* Zero extend 4 bytes to 8 bytes */                             \
    X(CALLF, 6) /* Foreign function interface */                                 \
    X(DLOPEN, 0)                                                                 \
    X(DLSYM, 0)                                                                  \
    X(DLCLOSE, 0)                                                                \
    X(DLERROR, 0)                                                                \
    /* Non-local jump instructions (setjmp/longjmp) */                           \
    X(SETJMP, 0)  /* Save execution context to jmp_buf, return 0 */              \
    X(LONGJMP, 0) /* Restore execution context from jmp_buf, return val */       \
    /* Register-based arithmetic */                                              \
    X(ADD3, 1)  /* rd = rs1 + rs2 */                                             \
    X(SUB3, 1)  /* rd = rs1 - rs2 */                                             \
    X(MUL3, 1)  /* rd = rs1 * rs2 */                                             \
    X(DIV3, 1)  /* rd = rs1 / rs2 (signed) */                                    \
    X(UDIV3, 1) /* rd = rs1 / rs2 (unsigned) */                                  \
    X(MOD3, 1)  /* rd = rs1 % rs2 (signed) */                                    \
    X(UMOD3, 1) /* rd = rs1 % rs2 (unsigned) */                                  \
    X(AND3, 1)  /* rd = rs1 & rs2 */                                             \
    X(OR3, 1)   /* rd = rs1 | rs2 */                                             \
    X(XOR3, 1)  /* rd = rs1 ^ rs2 */                                             \
    X(SHL3, 1)  /* rd = rs1 << rs2 */                                            \
    X(SHR3, 1)  /* rd = rs1 >> rs2 (arithmetic, signed) */                       \
    X(USHR3, 1) /* rd = rs1 >> rs2 (logical, unsigned) */                        \
    /* Wide _BitInt(N>64) multi-word arithmetic/shifts.  All operand-free   */   \
    /* (args read from fixed REG_A0-A5, like MCPY): arithmetic ops take     */   \
    /* dst=A0,a=A1,b=A2,words=A3,width=A4 (DIV/MOD add is_signed=A5);       */   \
    /* shifts take dst=A0,src=A1,shift_amount=A2,words=A3,width=A4.         */   \
    X(WIDE_ADD, 0)  /* dst[] = a[] + b[] */                                      \
    X(WIDE_SUB, 0)  /* dst[] = a[] - b[] */                                      \
    X(WIDE_MUL, 0)  /* dst[] = a[] * b[] */                                      \
    X(WIDE_DIV, 0)  /* dst[] = a[] / b[] (signed per A5) */                      \
    X(WIDE_MOD, 0)  /* dst[] = a[] % b[] (signed per A5) */                      \
    X(WIDE_SHL, 0)  /* dst[] = src[] << shift_amount */                          \
    X(WIDE_SHR, 0)  /* dst[] = src[] >> shift_amount (arithmetic, signed) */     \
    X(WIDE_USHR, 0) /* dst[] = src[] >> shift_amount (logical, unsigned) */      \
    /* Register-based comparisons */                                             \
    X(SEQ3, 1) /* rd = (rs1 == rs2) */                                           \
    X(SNE3, 1) /* rd = (rs1 != rs2) */                                           \
    X(SLT3, 1) /* rd = (rs1 < rs2) */                                            \
    X(SGE3, 1) /* rd = (rs1 >= rs2) */                                           \
    X(SGT3, 1) /* rd = (rs1 > rs2) */                                            \
    X(SLE3, 1) /* rd = (rs1 <= rs2) */                                           \
    X(ULT3, 1) /* rd = (rs1 <  rs2), unsigned 64-bit */                          \
    X(ULE3, 1) /* rd = (rs1 <= rs2), unsigned 64-bit */                          \
    /* Register operations */                                                    \
    X(LI3, 3)    /* rd = immediate */                                            \
    X(LDA3, 3)   /* rd = data_seg + immediate byte offset */                     \
    X(LDTLS3, 3) /* rd = current_tls_seg + immediate byte offset */              \
    X(LTA3, 3)   /* rd = text_seg + immediate byte offset */                     \
    X(MOV3, 1)   /* rd = rs1 */                                                  \
    X(NEG3, 1)   /* rd = -rs1 (integer unary negation) */                        \
    X(NOT3, 1)   /* rd = !rs (logical not) */                                    \
    X(BNOT3, 1)  /* rd = ~rs (bitwise not) */                                    \
    X(ADDI3, 3)  /* rd = rs1 + immediate */                                      \
    X(LEA3, 3)   /* rd = bp + immediate (local variable address) */              \
    /* Register-based control flow */                                            \
    X(JZ3, 2)  /* if (regs[rs] == 0) pc = target */                              \
    X(JNZ3, 2) /* if (regs[rs] != 0) pc = target */                              \
    /* Register-based function frame */                                          \
    X(ENT3, 4) /* Enter function: stack_size|param_count */                      \
    X(LEV3, 0) /* Leave function: return value in REG_A0 */                      \
    X(ADJ, 2)  /* Adjust stack pointer */                                        \
    X(PSH3, 1) /* Push regs[rs] onto stack: *--sp = regs[rs] */                  \
    X(POP3, 1) /* Pop from stack into regs[rd]: rd = *sp++ */                    \
    /* Register-based load/store */                                              \
    X(LDR_B, 1) /* regs[rd] = *(char*)regs[rs] (load byte, sign-extend) */       \
    X(LDR_H,                                                                     \
      1) /* regs[rd] = *(short*)regs[rs] (load halfword, sign-extend) */         \
    X(LDR_W, 1) /* regs[rd] = *(int*)regs[rs] (load word, sign-extend) */        \
    X(LDR_D, 1) /* regs[rd] = *(long long*)regs[rs] (load dword) */              \
    X(STR_B, 1) /* *(char*)regs[rs] = regs[rd] (store byte) */                   \
    X(STR_H, 1) /* *(short*)regs[rs] = regs[rd] (store halfword) */              \
    X(STR_W, 1) /* *(int*)regs[rs] = regs[rd] (store word) */                    \
    X(STR_D, 1) /* *(long long*)regs[rs] = regs[rd] (store dword) */             \
    /* Atomic register-based load/store (ALDR/ASTR) and RMW (AXCHG/ACAS) */      \
    X(ALDR, 3)  /* atomic load:  rd = *(T*)regs[rs]; width_enc in i64            \
                   width_enc = (size<<1)|is_unsigned */                          \
    X(ASTR, 3)  /* atomic store: *(T*)regs[rs] = rd; width_enc in i64 */         \
    X(AXCHG, 2) /* atomic exchange: old=*(T*)A0; *(T*)A0=(T)A1; A0=old           \
                   width_enc in i64 */                                           \
    X(ACAS, 2)  /* atomic CAS: if *(T*)A0==*(T*)A1 {*(T*)A0=(T)A2;A0=1}          \
                   else {*(T*)A1=*(T*)A0;A0=0}; width_enc in i64 */              \
    /* Floating-point register operations */                                     \
    X(FLDR, 1)  /* fregs[rd] = *(double*)regs[rs] */                             \
    X(FSTR, 1)  /* *(double*)regs[rs] = fregs[rd] */                             \
    X(FADD3, 1) /* fregs[rd] = fregs[rs1] + fregs[rs2] */                        \
    X(FSUB3, 1) /* fregs[rd] = fregs[rs1] - fregs[rs2] */                        \
    X(FMUL3, 1) /* fregs[rd] = fregs[rs1] * fregs[rs2] */                        \
    X(FDIV3, 1) /* fregs[rd] = fregs[rs1] / fregs[rs2] */                        \
    X(FMOV3, 1) /* fregs[rd] = fregs[rs1] */                                     \
    X(FNEG3, 1) /* fregs[rd] = -fregs[rs1] */                                    \
    X(FEQ3, 1)  /* rd = (fregs[rs1] == fregs[rs2]) */                            \
    X(FNE3, 1)  /* rd = (fregs[rs1] != fregs[rs2]) */                            \
    X(FLT3, 1)  /* rd = (fregs[rs1] < fregs[rs2]) */                             \
    X(FLE3, 1)  /* rd = (fregs[rs1] <= fregs[rs2]) */                            \
    X(FGT3, 1)  /* rd = (fregs[rs1] > fregs[rs2]) */                             \
    X(FGE3, 1)  /* rd = (fregs[rs1] >= fregs[rs2]) */                            \
    X(I2F3, 1)  /* fregs[rd] = (double)regs[rs] */                               \
    X(F2I3, 1)  /* regs[rd] = (long long)fregs[rs] */                            \
    X(U2F3, 1)  /* fregs[rd] = (double)(unsigned long long)regs[rs] */           \
    X(F2U3, 1)  /* regs[rd] = (unsigned long long)fregs[rs] */                   \
    X(FR2R, 1) /* regs[rd] = *(long long*)&fregs[rs] (bit-pattern transfer) */   \
    X(R2FR, 1) /* fregs[rd] = *(double*)&regs[rs] (bit-pattern transfer,         \
               reverse of FR2R) */                                               \
    X(FADD3_F32, 1) /* fregs[rd] = (float)(fregs[rs1] + fregs[rs2]) */           \
    X(FSUB3_F32, 1) /* fregs[rd] = (float)(fregs[rs1] - fregs[rs2]) */           \
    X(FMUL3_F32, 1) /* fregs[rd] = (float)(fregs[rs1] * fregs[rs2]) */           \
    X(FDIV3_F32, 1) /* fregs[rd] = (float)(fregs[rs1] / fregs[rs2]) */           \
    X(FNEG3_F32, 1) /* fregs[rd] = (float)-fregs[rs1] */                         \
    X(FEQ3_F32, 1)  /* rd = ((float)fregs[rs1] == (float)fregs[rs2]) */          \
    X(FNE3_F32, 1)  /* rd = ((float)fregs[rs1] != (float)fregs[rs2]) */          \
    X(FLT3_F32, 1)  /* rd = ((float)fregs[rs1] < (float)fregs[rs2]) */           \
    X(FLE3_F32, 1)  /* rd = ((float)fregs[rs1] <= (float)fregs[rs2]) */          \
    X(FGT3_F32, 1)  /* rd = ((float)fregs[rs1] > (float)fregs[rs2]) */           \
    X(FGE3_F32, 1)  /* rd = ((float)fregs[rs1] >= (float)fregs[rs2]) */          \
    X(I2F3_F32, 1)  /* fregs[rd] = (float)regs[rs] */                            \
    X(F2I3_F32, 1)  /* regs[rd] = (long long)(float)fregs[rs] */                 \
    X(U2F3_F32, 1)  /* fregs[rd] = (float)(unsigned long long)regs[rs] */        \
    X(F2U3_F32, 1)  /* regs[rd] = (unsigned long long)(float)fregs[rs] */        \
    X(FR2R_F32, 1)  /* regs[rd] = raw float payload bits from fregs[rs] */       \
    X(R2FR_F32, 1)  /* fregs[rd] = raw float payload bits from regs[rs] */       \
    X(H2FR, 1)      /* fregs[rd] = (double)_Float16 bits in regs[rs] */          \
    X(FR2H, 1)      /* regs[rd] = _Float16 bits of fregs[rs], zero-extended */   \
    /* Struct return buffer support */                                           \
    X(RETBUF, 0)   /* Get next return buffer: REG_A0 = rotating pool buffer */   \
    X(FLDR_F32, 1) /* fregs[rd] = *(float*)regs[rs] (widened to double) */       \
    X(FSTR_F32, 1) /* *(float*)regs[rs] = fregs[rd] as f32 */                    \
    X(FROUND_F32,                                                                \
      1)           /* fregs[rd] = (float)fregs[rs] (rounded to float prec) */    \
    X(BTRAP, 0)    /* Halt execution (unreachable/builtin trap) */               \
    /* VM-managed signal handling */                                             \
    X(VSIGNAL, 0) /* signal(sig, handler): register VM signal action */          \
    X(VRAISE, 0)  /* raise(sig): deliver signal from VM context */               \
    /* Bit-manipulation builtins */                                              \
    X(CLZ, 3)      /* rd = clz(rs); operand2 = bit-width (32 or 64) */           \
    X(CTZ, 3)      /* rd = ctz(rs); operand2 = bit-width (32 or 64) */           \
    X(POPCOUNT, 1) /* rd = popcount(rs) — width-agnostic 64-bit */               \
    X(FFS, 3)      /* rd = ffs(rs); operand2 = bit-width; 0 maps to 0 */         \
    X(BSWAP, 3)    /* rd = bswap(rs); operand2 = byte-width (2,4,8) */           \
    /* Checked arithmetic builtins */                                            \
    X(IOVFL, 2) /* overflow arith: a=A0,b=A1,ptr=A2,bool→A0;                   \
                   operand = (op_type<<8)|type_kind */                           \
    /* Fused bp-relative (local) load/store — replaces LEA3+LDR/STR */           \
    X(LDR_LOCAL_B, 3)    /* regs[rd] = *(char*)(bp+offset) */                    \
    X(LDR_LOCAL_H, 3)    /* regs[rd] = *(short*)(bp+offset) */                   \
    X(LDR_LOCAL_W, 3)    /* regs[rd] = *(int*)(bp+offset) */                     \
    X(LDR_LOCAL_D, 3)    /* regs[rd] = *(long long*)(bp+offset) */               \
    X(STR_LOCAL_B, 3)    /* *(char*)(bp+offset) = regs[rd] */                    \
    X(STR_LOCAL_H, 3)    /* *(short*)(bp+offset) = regs[rd] */                   \
    X(STR_LOCAL_W, 3)    /* *(int*)(bp+offset) = regs[rd] */                     \
    X(STR_LOCAL_D, 3)    /* *(long long*)(bp+offset) = regs[rd] */               \
    X(FLDR_LOCAL, 3)     /* fregs[rd] = *(double*)(bp+offset) */                 \
    X(FSTR_LOCAL, 3)     /* *(double*)(bp+offset) = fregs[rd] */                 \
    X(FLDR_LOCAL_F32, 3) /* fregs[rd] = *(float*)(bp+offset) */                  \
    X(FSTR_LOCAL_F32, 3) /* *(float*)(bp+offset) = (float)fregs[rd] */           \
    /* Return-address capture */                                                 \
    X(RETADDR, 3) /* rd = return address n frames up; NULL past outermost        \
                     frame. Format: [RETADDR][rd:8|unused:56][level:i64] */      \
    /* Runtime dynamic object sizing */                                          \
    X(DYNOBJSZ, 3) /* rd = runtime object byte-size at regs[rs].                 \
                      Reads the block's requested size for VM heap               \
                      allocations; falls back to (size_t)-1 (type 0/1) or 0      \
                      (type 2/3) for non-heap, freed, or unknown pointers.       \
                      Format: [DYNOBJSZ][rd:8|rs:8|roff:8|unused:8][type:i64];   \
                      DYNOBJSZ_SUBOBJECT in type caps the result at              \
                      (type >> 8) - regs[roff], the rest of a member. */         \
    X(ALCB, 0)     /* __block variable heap box: size=A0, result=A0; identical   \
                      register shape to ALCA/MALC. Split out of ALCA so a __block box   \
                      gets its own                                \
                      kind ALLOC_KIND_BLOCK_BOX, distinguishable     \
                      from alloca/VLA's ALLOC_KIND_FRAME -- Block_copy is        \
                      expected to let a __block box legitimately outlive its     \
                      declaring frame, so any future reclamation pass targeting  \
                      frame-scoped storage must never sweep this kind.           \
                      CHKB/CHKBN/CHKP3/DYNOBJSZ are unaffected, same as ALCA. */ \
    /* appended (never interleaved)                                              \
       so no existing opcode renumbers. */                                       \
    X(ALCV, 0) /* VLA storage: size=A0, result=A0; identical register shape      \
                  to ALCA/MALC/ALCB, tagged ALLOC_KIND_FRAME    \
                  instead of ALCA's ALLOC_KIND_ALLOCA (see ALCA's own            \
                  comment above for why the two are not interchangeable).        \
                  A VLA's own lowered `alloca(...)` call (parse.c's              \
                  new_alloca, only reached through a VLA declaration's           \
                  ND_ASSIGN(ND_VLA_PTR, ...)) emits this opcode instead of       \
                  ALCA; an explicit alloca call emits ALCA or ALCAA.             \
                  Distinguished at parse time via Node.is_vla_alloca_call,       \
                  set only by new_alloca() (src/parse.c), never by the two       \
                  explicit `__builtin_alloca`/`__builtin_alloca_with_align`      \
                  call-construction sites in primary()/unary(). */               \
    /* appended (never interleaved)                                              \
       so no existing opcode renumbers. */                                       \
    X(HMRK, 1) /* Heap mark: [HMRK] [depth:i32], before each ALCV. Does an     \
                  HREL D, then records {vm->bp, D, frame alloc count}. */           \
    X(HREL, 1) /* Heap release: [HREL] [depth:i32], at the end of a block that \
                  declares a VLA. Drops this frame's marks at depth >= D and   \
                  releases from the oldest, only ALLOC_KIND_FRAME (see         \
                  frame_allocs_release, src/core/ops.c). */                          \
    /* Appended (never interleaved) so no                                        \
       existing opcode renumbers. */                                             \
    X(HOLE, 0) /* Fills reclaimed text inside live code so instruction walkers   \
                  stay aligned; executing it is a runtime error. */              \
    X(LDHA3, 3) /* rd = address of host data object #idx (cc_register_cdata);    \
                   Format: [LDHA3][rd:8][idx:i64], same shape as LDA3. */        \
    /* Fused indexed load/store: base + index * scale + byte offset. */          \
    X(LDR_INDEX_B, 3)    /* regs[rd] = *(signed char*)(base+idx*scale+off) */    \
    X(LDR_INDEX_H, 3)    /* regs[rd] = *(short*)(base+idx*scale+off) */          \
    X(LDR_INDEX_W, 3)    /* regs[rd] = *(int*)(base+idx*scale+off) */            \
    X(LDR_INDEX_D, 3)    /* regs[rd] = *(long long*)(base+idx*scale+off) */      \
    X(STR_INDEX_B, 3)    /* *(char*)(base+idx*scale+off) = regs[rd] */           \
    X(STR_INDEX_H, 3)    /* *(short*)(base+idx*scale+off) = regs[rd] */          \
    X(STR_INDEX_W, 3)    /* *(int*)(base+idx*scale+off) = regs[rd] */            \
    X(STR_INDEX_D, 3)    /* *(long long*)(base+idx*scale+off) = regs[rd] */      \
    X(FLDR_INDEX, 3)     /* fregs[rd] = *(double*)(base+idx*scale+off) */        \
    X(FSTR_INDEX, 3)     /* *(double*)(base+idx*scale+off) = fregs[rd] */        \
    X(FLDR_INDEX_F32, 3) /* fregs[rd] = *(float*)(base+idx*scale+off) */         \
    X(FSTR_INDEX_F32, 3) /* *(float*)(base+idx*scale+off) = fregs[rd] */         \
    /* Fused multiply-add. Integer forms wrap; FP forms round twice, exactly     \
       like the FMUL3 + FADD3/FSUB3 pair they replace. */                        \
    X(MULI3, 3)    /* rd = rs1 * immediate */                                    \
    X(MULADD3, 1)  /* rd = rs1 + rs2 * rs3 */                                    \
    X(MULADDI3, 3) /* rd = rs1 + rs2 * immediate */                              \
    X(FMADD3, 1)   /* fregs[rd] = fregs[rs1] + fregs[rs2]*fregs[rs3] (f64) */    \
    X(FMADD3_F32, 1) /* same, f32 */                                             \
    X(FMSUB3, 1) /* fregs[rd] = fregs[rs2]*fregs[rs3] - fregs[rs1] (f64) */      \
    X(FMSUB3_F32, 1) /* same, f32 */                                             \
    X(FNMSUB3, 1) /* fregs[rd] = fregs[rs1] - fregs[rs2]*fregs[rs3] (f64) */     \
    X(FNMSUB3_F32, 1) /* same, f32 */                                            \
    /* Compare against an immediate: rd = (rs1 OP imm), 0 or 1. Format as        \
       ADDI3. SGT/SGE/UGT/UGE serve a constant on the left: `5 < x` is           \
       SGTI3 x, 5. */                                                            \
    X(SEQI3, 3)  /* rs1 == imm */                                                \
    X(SNEI3, 3)  /* rs1 != imm */                                                \
    X(SLTI3, 3)  /* rs1 < imm, signed */                                         \
    X(SLEI3, 3)  /* rs1 <= imm, signed */                                        \
    X(SGTI3, 3)  /* rs1 > imm, signed */                                         \
    X(SGEI3, 3)  /* rs1 >= imm, signed */                                        \
    X(ULTI3, 3)  /* rs1 < imm, unsigned */                                       \
    X(ULEI3, 3)  /* rs1 <= imm, unsigned */                                      \
    X(UGTI3, 3)  /* rs1 > imm, unsigned */                                       \
    X(UGEI3, 3)  /* rs1 >= imm, unsigned */                                      \
    X(SHLI3, 3)  /* rd = rs1 << imm, imm in 0..63 */                             \
    X(SHRI3, 3)  /* rd = rs1 >> imm, arithmetic, imm in 0..63 */                 \
    X(USHRI3, 3) /* rd = rs1 >> imm, logical, imm in 0..63 */                    \
    X(ANDI3, 3)  /* rd = rs1 & imm */                                            \
    X(ORI3, 3)   /* rd = rs1 | imm */                                            \
    X(XORI3, 3)  /* rd = rs1 ^ imm */                                            \
    /* Bit-field extract and insert; off and w ride in the operand word. */      \
    X(UBFX, 1) /* rd = (rs1 >> off) & mask(w), zero-extended */                  \
    X(SBFX, 1) /* rd = bits [off, off+w) of rs1, sign-extended */                \
    X(BFI, 2)  /* rd = rs1 with [off, off+w) taken from the low w of rs2 */      \
    /* A 32-bit operation and the wrap after it: rd = (int)(rs1 OP rs2) (SX)     \
       or (unsigned)(rs1 OP rs2) (ZX), sign- or zero-extended to 64 bits. */     \
    X(ADDSX3, 1)   /* rd = (int)(rs1 + rs2) */                                   \
    X(ADDZX3, 1)   /* rd = (unsigned)(rs1 + rs2) */                              \
    X(SUBSX3, 1)   /* rd = (int)(rs1 - rs2) */                                   \
    X(SUBZX3, 1)   /* rd = (unsigned)(rs1 - rs2) */                              \
    X(MULSX3, 1)   /* rd = (int)(rs1 * rs2) */                                   \
    X(MULZX3, 1)   /* rd = (unsigned)(rs1 * rs2) */                              \
    X(ADDISX3, 3)  /* rd = (int)(rs1 + imm) */                                   \
    X(ADDIZX3, 3)  /* rd = (unsigned)(rs1 + imm) */                              \
    X(MULISX3, 3)  /* rd = (int)(rs1 * imm) */                                   \
    X(MULIZX3, 3)  /* rd = (unsigned)(rs1 * imm) */                              \
    X(SHLISX3, 3)  /* rd = (int)(rs1 << imm), imm in 0..63 */                    \
    X(SHLIZX3, 3)  /* rd = (unsigned)(rs1 << imm), imm in 0..63 */               \
    X(FNZ3, 1)     /* rd = (fregs[rs] != 0), NaN is nonzero */                   \
    X(FNZ3_F32, 1) /* rd = ((float)fregs[rs] != 0) */                            \
    X(BEQ3, 2)     /* branch to target if rs1 == rs2 */                          \
    X(BNE3, 2)     /* branch to target if rs1 != rs2 */                          \
    X(BLT3, 2)     /* branch to target if rs1 < rs2, signed */                   \
    X(BLE3, 2)     /* branch to target if rs1 <= rs2, signed */                  \
    X(BULT3, 2)    /* branch to target if rs1 < rs2, unsigned */                 \
    X(BULE3, 2)    /* branch to target if rs1 <= rs2, unsigned */                \
    X(BEQI3, 2)    /* branch to target if rs == imm24 */                         \
    X(BNEI3, 2)    /* branch to target if rs != imm24 */                         \
    X(BLTI3, 2)    /* branch to target if rs < imm24, signed */                  \
    X(BLEI3, 2)    /* branch to target if rs <= imm24, signed */                 \
    X(BGTI3, 2)    /* branch to target if rs > imm24, signed */                  \
    X(BGEI3, 2)    /* branch to target if rs >= imm24, signed */                 \
    X(BULTI3, 2)   /* branch to target if rs < imm24, unsigned */                \
    X(BULEI3, 2)   /* branch to target if rs <= imm24, unsigned */               \
    X(BUGTI3, 2)   /* branch to target if rs > imm24, unsigned */                \
    X(BUGEI3, 2)   /* branch to target if rs >= imm24, unsigned */               \
    X(BEQW3, 3)    /* branch to target if rs == imm56 */                         \
    X(BNEW3, 3)    /* branch to target if rs != imm56 */                         \
    X(BLTW3, 3)    /* branch to target if rs < imm56, signed */                  \
    X(BLEW3, 3)    /* branch to target if rs <= imm56, signed */                 \
    X(BGTW3, 3)    /* branch to target if rs > imm56, signed */                  \
    X(BGEW3, 3)    /* branch to target if rs >= imm56, signed */                 \
    X(BULTW3, 3)   /* branch to target if rs < imm56, unsigned */                \
    X(BULEW3, 3)   /* branch to target if rs <= imm56, unsigned */               \
    X(BUGTW3, 3)   /* branch to target if rs > imm56, unsigned */                \
    X(BUGEW3, 3)   /* branch to target if rs >= imm56, unsigned */               \
    /* Zero-extending loads: rd = *(unsigned char*)addr (UB) or                  \
       *(unsigned*)addr (UW). Same operands as LDR_B/LDR_W, LDR_LOCAL_B/W and    \
       LDR_INDEX_B/W. */                                                         \
    X(LDR_UB, 1)                                                                 \
    X(LDR_UW, 1)                                                                 \
    X(LDR_LOCAL_UB, 3)                                                           \
    X(LDR_LOCAL_UW, 3)                                                           \
    X(LDR_INDEX_UB, 3)                                                           \
    X(LDR_INDEX_UW, 3)                                                           \
    /* Checked signed arithmetic, emitted only under --safety=overflow:          \
       [rd:8|rs1:8|rs2:8|width:8], width = signed bits of the operation's type;  \
       a result outside it, or division by zero, is a runtime error. */          \
    XS(ADDC, 1)                                                                   \
    XS(SUBC, 1)                                                                   \
    XS(MULC, 1)                                                                   \
    XS(DIVC, 1)                                                                   \
    /* Pointer checks, emitted under --safety=bounds, uaf, types, dangling,      \
       alignment, provenance and arith. */                                       \
    XS(CHKP3, 1) /* Check pointer validity: regs[rs] */                           \
    XS(CHKA3, 3) /* Check alignment: regs[rs], immediate alignment */             \
    XS(CHKB, 1)  /* Check `p + n` against p's allocation: [rs1:base, rs2:off] */  \
    XS(CHKBN, 1) /* Same for `p - n`: the offset is subtracted */                 \
    XS(CHKD, 3)  /* Check a dereference of regs[rs_addr] of access_size bytes */  \
    XS(CHKBS, 3) /* Check a scaled offset against a compile-time array bound */   \
    XS(CHKPA, 1) /* Check `p + n` / `p - n` against p's provenance: as CHKB */      \
    XS(MARKP, 4) /* Record provenance: [rs_ptr:8|rs_base:8] origin size */         \
    /* Stack checks, emitted under --safety=stack-canaries, dangling and stack.  \
       XS opcodes (every safety opcode) share one dispatch label, so they cost the -0 loop nothing. */ \
    XS(FRMENT, 1)  /* After ENT3: reserve the canary slot, push the frame epoch */ \
    XS(FRMEXIT, 1) /* Before LEV3/CALLT: check the canary, retire the epoch */    \
    XS(LEA3R, 3)   /* LEA3 that tags the address with its scope's epoch */       \
    XS(STKTAG, 5)  /* Tag [bp+off, +size) with its scope's epoch: [align|scope] off size */ \
    XS(SCOPEIN, 1)  /* Enter a block with its own epoch: [depth] */               \
    XS(SCOPEOUT, 1) /* Leave the block at depth, retiring its epoch: [depth] */   \
    XS(CHKI, 2)     /* Fail if the local at bp+offset was never written */        \
    XS(MARKI, 2)    /* Mark the local at bp+offset written */                     \
    XS(CHKT3, 3)    /* Effective-type check, stamp or clear: [rs|mode] size|kind */ \
    /* Race checks, emitted under -fthread-safety (race.h). */                    \
    XS(RACECHK, 3)   /* Check part of regs[rs]'s object: [rs|kind] bytes */        \
    XS(RACEATOM, 3)  /* Atomic access with no opcode of its own: [rs|op] size */   \
    XS(RACEFENCE, 2) /* atomic_thread_fence: order */                              \
    /* AXCHG and ACAS on the regs[A3] bytes of an object, by address: rare, and   \
       a call in the hot handlers slows them */                                  \
    XS(AXCHGN, 2) /* swap *A0 with *A1 */                                         \
    XS(ACASN, 2)  /* desired value at *A2, else as ACAS */

typedef uint32_t InstrWord;
#define CCCC_INVALID_PC UINT32_MAX

/*!
 @brief VM instruction opcodes for the CCCC bytecode.
 @details
 The VM is stack-based with an accumulator `ax`. These opcodes are
 emitted by the code generator and interpreted by the VM executor.
*/
// Rows in the libm_builtins table (src/core/parse_decl.c).
#define CCCC_LIBM_BUILTINS 22

// CHKT3 modes: check a load, stamp a store, or forget a range (union members).
typedef enum {
    CHKT3_MODE_CHECK = 0,
    CHKT3_MODE_STAMP = 1,
    CHKT3_MODE_CLEAR = 2,
    CHKT3_MODE_MCPY  = 3, // after MCPY: copy the stamps
    CHKT3_MODE_MSET  = 4, // after MSET: forget the stamps
} Chkt3Mode;

typedef enum {
#define X(NAME, OPERANDS)  NAME,
#define XS(NAME, OPERANDS) X(NAME, OPERANDS)
    OPS_X
#undef XS
#undef X
        OP_COUNT,
} CCCC_OP;
