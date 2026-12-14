/*
 CCCC: Comprehensiev C Compensation Compiler

 Copyright (C) 2025 George Watson

 This program is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/

#ifndef CCCC_H
#define CCCC_H

#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <ffi.h>
#include <libgen.h>
#include <math.h>
#include <setjmp.h>
#include <signal.h>
#include <limits.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#if defined(_WIN32) || defined(_WIN64)
#include <windows.h>
#else
#include <dlfcn.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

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
                   so leak detection never reports it (#979). A VLA's own        \
                   alloca(...) call                                              \
                   uses the separate ALCV opcode (appended at the end of         \
                   OPS_X, #981) instead of this one: both used to share ALCA     \
                   under one ALLOC_KIND_FRAME value, but a VLA's storage dies    \
                   at the end of the *block* that declared it while a bare       \
                   alloca's storage lives until the *function* returns, and      \
                   #981's block-exit reclamation pass must be able to sweep      \
                   the former without ever touching the latter -- so they        \
                   need distinguishable AllocKinds, and hence distinguishable    \
                   opcodes. __block boxes use the separate ALCB opcode below     \
                   (#981's prerequisite) for the same reason: a __block box      \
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
                   width_enc = (size<<1)|is_unsigned; tags atomic_shadow */      \
    X(ASTR, 3)  /* atomic store: *(T*)regs[rs] = rd; width_enc in i64            \
                   tags atomic_shadow for mixed-access detection */              \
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
                      register shape to ALCA/MALC. Split out of ALCA (#981's     \
                      prerequisite) so a __block box gets its own                \
                      kind ALLOC_KIND_BLOCK_BOX, distinguishable     \
                      from alloca/VLA's ALLOC_KIND_FRAME -- Block_copy is        \
                      expected to let a __block box legitimately outlive its     \
                      declaring frame, so any future reclamation pass targeting  \
                      frame-scoped storage (#981) must never sweep this kind.    \
                      CHKB/CHKBN/CHKP3/DYNOBJSZ are unaffected, same as ALCA. */ \
    /* #981: appended (never interleaved)                                        \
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
    /* #981: appended (never interleaved)                                        \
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
    XS(LEA3R, 3)   /* LEA3 that tags the address with the frame's epoch */        \
    XS(STKTAG, 5)  /* Tag [bp+off, +size) with the frame's epoch: [align] off size */ \
    XS(SCOPEIN, 1)  /* Mark a scope's variables live: [scope_id] */               \
    XS(SCOPEOUT, 1) /* Mark a scope's variables dead: [scope_id] */               \
    XS(CHKL, 3)     /* Check a variable is live: [offset:i64] [scope_id] */       \
    XS(MARKR, 2)    /* Count a read of the variable at bp+offset */               \
    XS(MARKW, 2)    /* Count a write of the variable at bp+offset */                 \
    XS(CHKI, 2)     /* Fail if the local at bp+offset was never written */        \
    XS(MARKI, 2)    /* Mark the local at bp+offset written */                     \
    XS(CHKT3, 3)    /* Effective-type check, stamp or clear: [rs|mode] size|kind */

typedef uint32_t InstrWord;
typedef uint32_t Pc;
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

/*!
 @brief Bitwise flags for CCCC runtime features.
 @details
 These flags control debugging and runtime behavior.
 Flags can be combined with bitwise OR.
*/
typedef enum {
    // Safety detectors (bits 0-19; `--safety=` names in src/core/safety.c)
    CCCC_BOUNDS_CHECKS      = (1 << 0),
    CCCC_UAF_DETECTION      = (1 << 1),
    CCCC_TYPE_CHECKS        = (1 << 2),
    CCCC_UNINIT_DETECTION   = (1 << 3),
    CCCC_OVERFLOW_CHECKS    = (1 << 4),
    CCCC_STACK_CANARIES     = (1 << 5),
    CCCC_HEAP_CANARIES      = (1 << 6),
    CCCC_MEMORY_LEAK_DETECT = (1 << 7),
    CCCC_STACK_INSTR        = (1 << 8),
    CCCC_DANGLING_DETECT    = (1 << 9),
    CCCC_ALIGNMENT_CHECKS   = (1 << 10),
    CCCC_PROVENANCE_TRACK   = (1 << 11),
    CCCC_INVALID_ARITH      = (1 << 12),
    CCCC_FORMAT_STR_CHECKS  = (1 << 13),
    CCCC_RANDOM_CANARIES    = (1 << 14),
    CCCC_MEMORY_POISONING   = (1 << 15),
    CCCC_MEMORY_TAGGING     = (1 << 16),
    CCCC_VM_HEAP            = (1 << 17), // 0x00020000 - Force VM-managed heap
    CCCC_CFI                = (1 << 18),
    CCCC_STACK_INSTR_ERRORS = (1 << 19),
    CCCC_ENABLE_DEBUGGER = (1 << 20), // 0x00100000 - Interactive debugger
    CCCC_THREAD_SAFETY = (1 << 21), // 0x00200000 - Threading safety diagnostics
    CCCC_NO_DEBUG_ON_CRASH =
        (1 << 22),        // 0x00400000 - Suppress auto-debugger-on-crash
    CCCC_FMA = (1 << 23), // 0x00800000 - FMA fusion codegen (--fma)
    CCCC_FFI_ERRORS_FATAL =
        (1 << 24),        // 0x01000000 - Fatal FFI errors (--ffi-errors-fatal)
    CCCC_TRAP_FP_DIVZERO =
        (1 << 25),        // 0x02000000 - Abort on float division by zero
                          // (--trap-fp-divzero); IEEE-754 semantics (+-Inf/NaN)
                          // are the default and are not UB, so this is opt-in

    CCCC_POINTER_SANITIZER =
        (CCCC_BOUNDS_CHECKS | CCCC_UAF_DETECTION | CCCC_TYPE_CHECKS),
    CCCC_POINTER_CHECKS = (CCCC_UAF_DETECTION | CCCC_BOUNDS_CHECKS |
                           CCCC_DANGLING_DETECT | CCCC_MEMORY_TAGGING),
    // Every detector; the VM heap is not one.
    CCCC_SAFETY_DETECTORS = 0x000FFFFF & ~CCCC_VM_HEAP,
    // The VM heap is switched on by these (their metadata lives in it).
    CCCC_VM_HEAP_TRIGGERS =
        (CCCC_VM_HEAP | CCCC_HEAP_CANARIES | CCCC_MEMORY_LEAK_DETECT |
         CCCC_UAF_DETECTION | CCCC_BOUNDS_CHECKS | CCCC_TYPE_CHECKS |
         CCCC_MEMORY_TAGGING),
} CCCCFlags;

/*!
 @brief Bitwise flags for compiler warning categories.
 @details
 These flags control suppressible compiler diagnostics. They are separate from
 CCCCFlags because the warning set can grow independently of runtime safety
 flags and uses a 64-bit mask.
*/
typedef enum {
    CCCC_WARN_UNUSED                        = (1ULL << 0),
    CCCC_WARN_IMPLICIT_FUNCTION_DECLARATION = (1ULL << 1),
    CCCC_WARN_IMPLICIT_INT                  = (1ULL << 2),
    CCCC_WARN_RETURN_TYPE                   = (1ULL << 3),
    CCCC_WARN_SHADOW                        = (1ULL << 4),
    CCCC_WARN_FORMAT                        = (1ULL << 5),
    CCCC_WARN_CONVERSION                    = (1ULL << 6),
    CCCC_WARN_SIGN_COMPARE                  = (1ULL << 7),
    CCCC_WARN_POINTER_ARITH                 = (1ULL << 8),
    CCCC_WARN_PEDANTIC                      = (1ULL << 9),
    CCCC_WARN_DEPRECATED                    = (1ULL << 10),
    CCCC_WARN_CPP                           = (1ULL << 11),
    CCCC_WARN_EXTRA_TOKENS                  = (1ULL << 12),
    CCCC_WARN_LARGE_FILE_EMBED              = (1ULL << 13),
    CCCC_WARN_CCCC_MACRO                    = (1ULL << 14),
    CCCC_WARN_COMPTIME_BLOCK_LEAK =
        (1ULL << 15), // unclosed #pragma cccc comptime begin in included file
    // Conversion sub-categories (CCCC_WARN_CONVERSION is integer narrowing)
    CCCC_WARN_SIGN_CONVERSION =
        (1ULL << 16), // signed/unsigned mismatch on assign/arg/return
    CCCC_WARN_FLOAT_CONVERSION = (1ULL << 17), // float<->int or float narrowing
    CCCC_WARN_IGNORED_FEATURES =
        (1ULL << 18), // parsed-but-ignored features (_Atomic, TLS, etc.)
    CCCC_WARN_ATTRIBUTES = (1ULL << 19), // unknown attributes
    CCCC_WARN_NODISCARD  = (1ULL << 20), // [[nodiscard]] return value discarded
    CCCC_WARN_FALLTHROUGH =
        (1ULL << 21), // switch case falls through without [[fallthrough]]
    CCCC_WARN_STATIC_ARRAY_SIZE =
        (1ULL << 22), // [static N] array param: argument too small
    CCCC_WARN_STRICT_PROTOTYPES = (1ULL << 23), // () without void in pre-C23
    CCCC_WARN_DISCARDED_QUALIFIERS =
        (1ULL << 24), // const/volatile/restrict discarded in pointer assignment

    // Ticket #410: lower-priority / safety-overlap flags
    // The five names below are accepted but never emitted (runtime safety
    // covers them at -S2/-S3), so they share one bit.
    CCCC_WARN_NULL_DEREFERENCE    = (1ULL << 25),
    CCCC_WARN_RESTRICT            = CCCC_WARN_NULL_DEREFERENCE,
    CCCC_WARN_ARRAY_BOUNDS        = CCCC_WARN_NULL_DEREFERENCE,
    CCCC_WARN_STRINGOP_OVERFLOW   = CCCC_WARN_NULL_DEREFERENCE,
    CCCC_WARN_STRINGOP_TRUNCATION = CCCC_WARN_NULL_DEREFERENCE,
    // An unregistered [[cccc::name]] attribute (on by default)
    CCCC_WARN_UNKNOWN_ATTRIBUTES  = (1ULL << 26),
    CCCC_WARN_EMPTY_DECLARATION =
        (1ULL << 27), // a declaration that declares nothing; on by default,
                      // named missing-declarations as in clang
    CCCC_WARN_TENTATIVE_DEFINITION_ARRAY = (1ULL << 28), // on by default
    // TODO(#219): this was the last free bit of the 64-bit warning mask; widen it
    // before the next flag.
    CCCC_WARN_COMPARE_DISTINCT_POINTER_TYPES =
        (1ULL << 29), // `==`/`<` between unrelated pointer types; on by default
    CCCC_WARN_DUPLICATED_BRANCHES = (1ULL << 30), // identical then/else bodies
    CCCC_WARN_DUPLICATED_COND =
        (1ULL << 31), // same condition repeated in if/else-if chain
    CCCC_WARN_UNUSED_VALUE =
        (1ULL << 32), // expression result discarded, no side effects
    CCCC_WARN_MULTICHAR = (1ULL << 33), // multi-character character constant
    CCCC_WARN_MAIN      = (1ULL << 34), // suspicious main() signature
    CCCC_WARN_SWITCH_DEFAULT = (1ULL << 35), // switch with no default: label
    CCCC_WARN_SWITCH_BOOL = (1ULL << 36), // switch on _Bool / bool expression
    CCCC_WARN_FLOAT_EQUAL = (1ULL << 37), // == or != on floating-point operands
    CCCC_WARN_SHIFT_NEGATIVE_VALUE =
        (1ULL << 38),                     // shift amount is a negative constant
    CCCC_WARN_SHIFT_OVERFLOW =
        (1ULL << 39), // shift amount >= promoted type bit-width
    CCCC_WARN_LOGICAL_OP = (1ULL << 40), // constant operand in && or ||
    CCCC_WARN_TAUTOLOGICAL_COMPARE =
        (1ULL << 41),                // comparison always true or always false
    CCCC_WARN_SIZEOF_POINTER_MEMACCESS =
        (1ULL << 42),                // sizeof(ptr) passed as size to mem fn
    CCCC_WARN_SWITCH = (1ULL << 43), // missing enum case, no default
    CCCC_WARN_SWITCH_ENUM =
        (1ULL << 44),                // missing enum case, even with default
    CCCC_WARN_ENUM_COMPARE =
        (1ULL << 45), // == / != / < etc. between different named enums
    CCCC_WARN_OLD_STYLE_DEFINITION =
        (1ULL << 46), // K&R-style function parameter declarations

    // Ticket #469: pointer safety, cast quality, and prototype flags
    CCCC_WARN_INCOMPATIBLE_POINTER_TYPES =
        (1ULL << 47), // implicit pointer type mismatch (not void*)
    CCCC_WARN_CAST_QUAL =
        (1ULL << 48), // explicit cast drops const/volatile/restrict
    CCCC_WARN_CAST_ALIGN =
        (1ULL << 49), // explicit cast raises pointer alignment requirement
    CCCC_WARN_MISSING_PROTOTYPES =
        (1ULL << 50), // external fn defined without prior full prototype
    CCCC_WARN_MISSING_DECLARATIONS =
        (1ULL << 51), // external fn defined without any prior declaration

    // Ticket #471: misc analysis flags
    CCCC_WARN_REDUNDANT_DECLS =
        (1ULL << 52), // same-linkage declaration seen twice in same scope
    CCCC_WARN_OVERRIDE_INIT =
        (1ULL << 53), // later designator overrides earlier initializer
    CCCC_WARN_UNUSED_MACROS = (1ULL << 54), // #define that is never expanded
    CCCC_WARN_NONNULL       = (1ULL << 55), // null passed to a nonnull param /
                                            // returned from returns_nonnull
    CCCC_WARN_MAYBE_NONNULL =
        (1ULL << 56), // maybe-null (post-branch-merge) value reaching a nonnull
                      // param / returns_nonnull return; opt-in, not in
                      // -Wall/-Wextra (#687)
    CCCC_WARN_SENTINEL =
        (1ULL << 57), // missing/non-literal NULL terminator in a call to a
                      // sentinel-marked variadic function (#658)
    CCCC_WARN_DESIGNATED_INIT =
        (1ULL << 58), // positional member initializer of a struct declared
                      // __attribute__((designated_init)); on by default
    CCCC_WARN_INT_CONVERSION =
        (1ULL << 59), // implicit integer <-> pointer conversion with no cast
    CCCC_WARN_NATIVE_NAME_COLLISION =
        (1ULL << 60), // -m/a native build/--lowered: a colliding name reaches the
                      // serializer's rename passes but can't be renamed (e.g. a
                      // header-exposed enumerator vs. a file-scope identifier,
                      // #1017)
    CCCC_WARN_EXCESS_INIT =
        (1ULL << 61), // brace initializer supplies more elements than the
                      // fixed-size array/struct holds, or an
                      // over-long string initializer; part of -Wall (#1222)

    CCCC_WARN_AUTO_DECLARATOR =
        (1ULL << 62), // `auto`/`__auto_type` with a pointer declarator or
                      // several declarators: accepted, but gcc rejects it;
                      // part of -Wall

    CCCC_WARN_POINTER_SIGN =
        (1ULL << 63), // pointer conversion between integer types differing
                      // only in signedness; part of -Wall

    // Umbrella for all three conversion sub-types; -Wconversion enables this
    // group.
    CCCC_WARN_CONVERSION_GROUP = CCCC_WARN_CONVERSION |
        CCCC_WARN_SIGN_CONVERSION | CCCC_WARN_FLOAT_CONVERSION,

    CCCC_WARN_ALL = CCCC_WARN_UNUSED | CCCC_WARN_IMPLICIT_FUNCTION_DECLARATION |
        CCCC_WARN_IMPLICIT_INT | CCCC_WARN_RETURN_TYPE | CCCC_WARN_SHADOW |
        CCCC_WARN_FORMAT | CCCC_WARN_CONVERSION | CCCC_WARN_SIGN_COMPARE |
        CCCC_WARN_POINTER_ARITH | CCCC_WARN_PEDANTIC | CCCC_WARN_DEPRECATED |
        CCCC_WARN_CPP | CCCC_WARN_EXTRA_TOKENS | CCCC_WARN_LARGE_FILE_EMBED |
        CCCC_WARN_CCCC_MACRO | CCCC_WARN_IGNORED_FEATURES |
        CCCC_WARN_ATTRIBUTES | CCCC_WARN_NODISCARD |
        CCCC_WARN_STATIC_ARRAY_SIZE | CCCC_WARN_DISCARDED_QUALIFIERS |
        CCCC_WARN_MULTICHAR | CCCC_WARN_MAIN | CCCC_WARN_SWITCH_DEFAULT |
        CCCC_WARN_SWITCH_BOOL | CCCC_WARN_FLOAT_EQUAL |
        CCCC_WARN_SHIFT_NEGATIVE_VALUE | CCCC_WARN_SHIFT_OVERFLOW |
        CCCC_WARN_LOGICAL_OP | CCCC_WARN_TAUTOLOGICAL_COMPARE |
        CCCC_WARN_SIZEOF_POINTER_MEMACCESS | CCCC_WARN_SWITCH |
        CCCC_WARN_ENUM_COMPARE | CCCC_WARN_INCOMPATIBLE_POINTER_TYPES |
        CCCC_WARN_OVERRIDE_INIT | CCCC_WARN_NONNULL | CCCC_WARN_SENTINEL |
        CCCC_WARN_INT_CONVERSION | CCCC_WARN_NATIVE_NAME_COLLISION |
        CCCC_WARN_EXCESS_INIT | CCCC_WARN_AUTO_DECLARATOR |
        CCCC_WARN_POINTER_SIGN | CCCC_WARN_COMPARE_DISTINCT_POINTER_TYPES,
    CCCC_WARN_EXTRA = CCCC_WARN_SHADOW | CCCC_WARN_SIGN_COMPARE |
        CCCC_WARN_CONVERSION | CCCC_WARN_POINTER_ARITH | CCCC_WARN_FALLTHROUGH |
        CCCC_WARN_STRICT_PROTOTYPES | CCCC_WARN_OLD_STYLE_DEFINITION |
        CCCC_WARN_REDUNDANT_DECLS | CCCC_WARN_COMPTIME_BLOCK_LEAK,
} CCCCWarning;

// What is enabled, and what is an error, without any -W option.
#define CCCC_WARN_ON_BY_DEFAULT                                                \
    ((uint64_t)CCCC_WARN_UNKNOWN_ATTRIBUTES |                                  \
     (uint64_t)CCCC_WARN_ATTRIBUTES |                                          \
     (uint64_t)CCCC_WARN_INCOMPATIBLE_POINTER_TYPES |                          \
     (uint64_t)CCCC_WARN_DISCARDED_QUALIFIERS |                                \
     (uint64_t)CCCC_WARN_COMPARE_DISTINCT_POINTER_TYPES |                      \
     (uint64_t)CCCC_WARN_DESIGNATED_INIT |                                     \
     (uint64_t)CCCC_WARN_EMPTY_DECLARATION |                                   \
     (uint64_t)CCCC_WARN_TENTATIVE_DEFINITION_ARRAY)
#define CCCC_WARN_ERROR_BY_DEFAULT                                             \
    ((uint64_t)CCCC_WARN_INCOMPATIBLE_POINTER_TYPES)

/*!
 @brief Simple key/value bucket used by the project's HashMap.
*/
typedef struct HashEntry {
    char *key;    /**< Null-terminated string key. */
    int   keylen; /**< Length of the key in bytes. */
    void *val;    /**< Pointer to the stored value. */
} HashEntry;

/*!
 @brief Lightweight open-addressing hashmap used for symbol tables,
           macros, and other small maps.
*/
typedef struct HashMap {
    HashEntry *buckets;  /**< Pointer to an array of HashEntry buckets. */
    int        capacity; /**< Number of buckets allocated. */
    int        used; /**< Number of occupied buckets, including tombstones. */
} HashMap;

/*!
 @brief Represents the contents and metadata of a source file.
*/
typedef struct LineComment {
    char               *loc;
    struct LineComment *next;
} LineComment;

typedef struct File {
    const char *name;     /**< Original filename string. */
    int         file_no;  /**< Unique numeric id for the file. */
    char       *contents; /**< File contents as a NUL-terminated buffer. */

    // For #line directive
    const char
        *display_name; /**< Optional name emitted by a `#line` directive. */
    int  line_delta;   /**< Line number delta applied for `#line` handling. */

    bool is_system_header;   // true when included via <...> from system search
                             // paths
    int  include_next_start; // search-path index where #include_next and
                             // __has_include_next begin; 0 searches all

    // Pre-C99 `//` comments no #if has skipped, warned once preprocessed
    LineComment *line_comments, *line_comments_tail;
    struct File *next_commented;
} File;

/*!
 @brief A relocation record for a global variable initializer that
           references another global symbol.
 @details
 Each relocation describes a pointer-sized slot within a global's
 initializer data that must be patched with the address of another
 global (or label) when codegen finalizes the data segment.
*/
typedef struct Relocation {
    struct Relocation *next;
    int                offset;
    char             **label;
    long               addend;
} Relocation;

/*!
 @brief Dynamic array of strings used for include paths and similar
           small lists.
*/
typedef struct StringArray {
    char **data;     /**< Pointer to N entries of char* strings. */
    int    capacity; /**< Allocated capacity of the array. */
    int    len;      /**< Current length (number of strings stored). */
} StringArray;

/*!
 @brief #1050: one entry per libc Obj a reflection-API comptime builder
        (Memcpy()/Strlen()/Strcmp() et al)
        resolved a call to, with no #include of the real host header
        reaching a native build output on its own: the genuine Obj reflection.h's
        own internal `#include <string.h>` parse left in scope (never a
        captured user #include). It is registered by
        register_synth_libc_call() (reflection.c), reached via
        var_ref_lookup(), so a native build can emit the real header on
        demand (src/core/serialize_program.c) instead of printing a prototype
 that could collide with the real one. See vm->compiler.synth_libc_decls.
*/
typedef struct SynthLibcDecl {
    struct Obj *obj;    /**< The Obj a call resolved to (identity match against
                           ND_VAR callees). */
    const char *header; /**< Header name providing it, e.g. "string.h". */
} SynthLibcDecl;

typedef struct SynthLibcDeclArray {
    SynthLibcDecl *data;
    int            capacity;
    int            len;
} SynthLibcDeclArray;

/*!
 @brief Represents an enumerator constant within an enum type.
*/
// #1031: which operator a folded layout constant re-materializes as.
// LAYOUT_ALIGN is C11 `_Alignof(type)`; LAYOUT_ALIGN_GNU is `__alignof__`
// and `_Alignof expr`.
typedef enum {
    LAYOUT_SIZEOF,
    LAYOUT_ALIGN,
    LAYOUT_ALIGN_GNU,
} LayoutOp;

typedef struct EnumConstant {
    char   *name;  /**< Name of the enumerator. */
    int64_t value; /**< Integer value of the enumerator (int64_t to support C23
                      wide underlying types). */
    struct EnumConstant
        *next;     /**< Pointer to the next enumerator in the linked list. */
    // #1095: set alongside value (enum-specifier parsing, parse_types.c)
    // when the enumerator's own `= expr` was a bare sizeof/_Alignof of a
    // from_include type -- mirrors Type.array_len_layout_ty's own comment.
    // value itself stays CCCC's own folded projection regardless; only
    // serialize_enum_def() (the enum body) and a *use* of the enumerator
    // (see VarScope.enum_layout_ty, parse_internal.h) read these.
    // `struct Type *`, not the `Type` typedef -- that typedef isn't in
    // scope yet this early in the file (Type itself is defined below).
    struct Type *layout_ty;
    LayoutOp     layout_is_align;
    // The enumerator's type while its enum's body is still being parsed
    // (C23 6.7.2.2); NULL once the body is complete.
    struct Type *body_ty;
} EnumConstant;

/*!
 @brief Represents a set of macro names that have been hidden to
           prevent recursive macro expansion.
*/
typedef struct Hideset {
    struct Hideset *next;
    char           *name;
} Hideset;

/*!
 @brief Kinds of lexical tokens produced by the tokenizer and
           used by the preprocessor and parser.
*/
typedef enum {
    TK_IDENT,            // Identifiers
    TK_PUNCT,            // Punctuators
    TK_KEYWORD,          // Keywords
    TK_STR,              // String literals
    TK_NUM,              // Numeric literals
    TK_PP_NUM,           // Preprocessing numbers
    TK_MACRO_SCOPE_PUSH, // Synthetic: push macro-table snapshot (#283); never
                         // from lexer
    TK_MACRO_SCOPE_POP,  // Synthetic: pop/restore macro-table snapshot (#283)
    TK_RAW,              // Backtick text, with its reader name if it has one
    TK_PRAGMA,           // A pragma handler's use, until the expansion pass
    TK_STRAY,            // Unmatched quote or stray byte; an error if kept
    TK_EOF,              // End-of-file markers
} TokenKind;

typedef struct Type Type;

/*!
 @brief Token produced by the lexer or by macro expansion.
*/
typedef struct VirtualMachine VirtualMachine;

// Cold Token fields live in lazily allocated groups reached through tok_lit()
// and tok_rare() (read; an all-zero group when none was allocated) and
// tok_lit_mut()/tok_rare_mut() (write). token_assign() duplicates both, so a
// copy never shares a group with its original.

// Literal value of a TK_NUM / TK_STR / TK_RAW / TK_PRAGMA token.
typedef struct TokenLit {
    int64_t     val;  // If kind is TK_NUM, its value
    long double fval; // If kind is TK_NUM, its value
    Type       *ty;   // Used if TK_NUM or TK_STR
    char *str; /**< String literals and backtick text: unescaped contents.
                    TK_PRAGMA: the pragma as written, after `#pragma`. */
    struct PragmaUse *pragma; // TK_PRAGMA
    int   name_len; // TK_RAW: length of the reader name at `loc`, 0 if none
    struct Token *pieces; // TK_RAW: the adjacent pieces merged into this one
    // TK_RAW from `#pragma cccc reader`: the span holding the text, as written
    struct Token *body;
    char *wide_digits; // wb/uwb _BitInt literal: full-precision digit text
                       // (no prefix/suffix/separators) when bit_width > 64
    int   wide_base;   // base (2/8/10/16) for wide_digits, else unused
    // C23 _Decimal32/64/128 literal (df/dd/dl suffix): verbatim,
    // separator-stripped, suffix-stripped digit text. It must NOT go through
    // strtold (that binary-rounds it), so `fval` is left at 0.0 for a
    // decimal-typed token and this is the only source of truth -- printed as
    // written by the lowered output.
    char *dec_digits;
} TokenLit;

// `#pragma GCC visibility` kinds (0 = no pragma in effect).
enum {
    CCCC_VIS_NONE,
    CCCC_VIS_DEFAULT,
    CCCC_VIS_HIDDEN,
    CCCC_VIS_INTERNAL,
    CCCC_VIS_PROTECTED,
};
const char *cccc_visibility_name(int kind);

// `#pragma STDC` pragmas, each held as 2 bits of a state byte: 0 for the
// implementation's default (also what `DEFAULT` sets), then ON and OFF.
enum {
    CCCC_STDC_FP_CONTRACT,
    CCCC_STDC_FENV_ACCESS,
    CCCC_STDC_CX_LIMITED_RANGE,
    CCCC_STDC_COUNT,
};
enum { CCCC_STDC_DEFAULT, CCCC_STDC_ON, CCCC_STDC_OFF };
const char *cccc_stdc_name(int kind);
static inline int cccc_stdc_get(unsigned char state, int kind) {
    return (state >> (kind * 2)) & 3;
}

// A pragma written inside a function body, kept for the statement it comes
// before: it rides on that statement's first token.
typedef struct PendingPragma {
    struct PendingPragma *next;
    const char           *text; // after `#pragma`
} PendingPragma;

// One `#pragma GCC optimize` / `target` string. The options in effect are a
// chain, newest first, shared by every token and stack entry that sees it.
typedef struct PragmaOpt {
    const struct PragmaOpt *prev;
    bool                    is_target;
    const char             *text;
} PragmaOpt;

// Diagnostic and pack state stamped by the preprocessor.
// Immutable once stamped and shared by the tokens of a run
// (cc_stamp_token_state).
typedef struct TokenState {
    // When diag_stamped, the warning state at the point this token was
    // emitted; it overrides vm->compiler.warnings/warning_errors.
    uint64_t diag_warnings;
    uint64_t diag_werror;
    bool     diag_stamped;
    // Effective #pragma pack(N) alignment cap. 0 means "no pack in effect".
    // Read off the `struct`/`union` keyword token by struct_union_decl.
    int pack_align;
    // Effective `#pragma GCC visibility` (CCCC_VIS_*).
    unsigned char visibility;
    // Effective `#pragma GCC optimize` / `target` options.
    const PragmaOpt *gcc_opts;
    // Effective file-scope `#pragma STDC` state (cccc_stdc_get).
    unsigned char stdc;
    // Pragmas written inside a function body just before this token.
    const PendingPragma *pragmas;
} TokenState;

typedef struct TokenRare {
    struct Token *src_site; // Token synthesized from source text: the source
                            // token diagnostics point at
    // Comptime expansion-origin chain stamped when this token is created by
    // (or attached to a node created by) comptime code. Set on an
    // arena-allocated *copy* of the call-site token in execute_macro_fn and on
    // synthetic tokens in __builtin_ast_synthetic_token -- never on the real
    // source token. Walked by the diagnostic printer to print "note: in
    // expansion of ..." lines.
    struct ExpansionFrame *expansion;
} TokenRare;

typedef struct Token {
    TokenKind     kind;          /**< Token kind (see TokenKind). */
    int           len;           /**< Number of characters in the token text. */
    int           line_no;       // Line number
    int           col_no;        // Column number (1-based)
    int           line_delta;    // Line number
    bool          at_bol    : 1; // True if this token is at beginning of line
    bool          has_space : 1; // True if this token follows a space character
    bool          from_arg  : 1; // Substituted from a macro argument written by
                                 // the user: diagnostics stop at its spelling
    // Literal findings, reported only if the token is kept.
    bool bad_escape : 1;
    bool bad_utf8   : 1;
    bool multichar  : 1;
    bool long_char  : 1; // more characters than int holds
    bool u8_char    : 1; // u8'x' before C23

    struct Token *next;          // Next token
    char *
        loc; /**< Pointer into the source buffer where the token text begins. */
    File       *file;     // Source location
    const char *filename; // Filename
    Hideset    *hideset;  // For macro expansion
    struct Token
        *origin; // If this is expanded from a macro, the original token

    const TokenState *state;
    TokenLit         *lit;
    TokenRare        *rare;
} Token;

_Static_assert(sizeof(Token) <= 96,
               "Token grew: put cold fields in a TokenLit/TokenRare group");

static const TokenLit   tok_lit_none   = {0};
static const TokenRare  tok_rare_none  = {0};
static const TokenState tok_state_none = {0};

static inline const TokenLit *tok_lit(const Token *t) {
    return t->lit ? t->lit : &tok_lit_none;
}
static inline const TokenRare *tok_rare(const Token *t) {
    return t->rare ? t->rare : &tok_rare_none;
}
static inline const TokenState *tok_state(const Token *t) {
    return t->state ? t->state : &tok_state_none;
}
TokenLit *tok_lit_mut(VirtualMachine *vm, Token *t);
TokenRare *tok_rare_mut(VirtualMachine *vm, Token *t);

/*!
 @brief Kind tag for an ExpansionFrame (see below): what kind of comptime
 activity produced the generated code a diagnostic points at.
*/
typedef enum {
    EXPANSION_MACRO_CALL,   // inline/expression- or declaration-position macro
    EXPANSION_ATTR_HANDLER, // @attr handler running against a decl
    EXPANSION_FILE_SCOPE,   // pre-parse file-scope generation
    EXPANSION_MACRO_BODY,   // preprocessor macro: call_tok is in the macro body
    EXPANSION_SYNTAX_MACRO, // output of a syntax macro; target_tok defines it
    EXPANSION_SYNTAX_CASE,  // a case that did not match; target_tok defines it
    EXPANSION_READER,       // run or output of a reader; target_tok defines it
    EXPANSION_PRAGMA,       // run or output of a pragma handler
} ExpansionKind;

/*!
 @brief One frame of the comptime expansion backtrace (#966): "this
 diagnostic's token was produced while running macro/attribute X, invoked
 from source location call_tok". Arena-allocated in
 vm->compiler.parser_arena (same lifetime as Node/CompileError), so a
 pointer snapshot on a Token outlives the frame's pop from the live stack.
*/
typedef struct ExpansionFrame {
    ExpansionKind kind;
    char         *name;        // macro or attribute name
    Token        *call_tok;    // where the user wrote the invocation
    char         *target_desc; // e.g. "struct Point" (attr frames only)
    Token        *target_tok;  // the decl's own token (attr frames only)
    struct ExpansionFrame *parent;
} ExpansionFrame;

/*!
 @brief Kind tag for the `Type` structure describing C types.
*/
typedef enum {
    TY_VOID      = 0,
    TY_BOOL      = 1,
    TY_CHAR      = 2,
    TY_SHORT     = 3,
    TY_INT       = 4,
    TY_LONG      = 5,
    TY_FLOAT     = 6,
    TY_DOUBLE    = 7,
    TY_LDOUBLE   = 8,
    TY_ENUM      = 9,
    TY_PTR       = 10,
    TY_FUNC      = 11,
    TY_ARRAY     = 12,
    TY_VLA       = 13, // variable-length array
    TY_STRUCT    = 14,
    TY_UNION     = 15,
    TY_ERROR     = 16, // error type for recovery
    TY_BLOCK     = 17, // Apple blocks (closures)
    TY_COMPLEX   = 18, // C99 complex scalar, base is float/double/long double
    TY_NULLPTR_T = 19, // C23 nullptr_t
    TY_BITINT =
        20,       // C23 _BitInt(N), N in [1,256]; N>64 uses multi-word storage
    TY_AUTO = 21, // C23 auto type-inference sentinel (never reaches codegen)
    // C23 _Decimal32/64/128: lowered by a native build/-m/--lowered, never run
    // by the VM.
    TY_DECIMAL32  = 22,
    TY_DECIMAL64  = 23,
    TY_DECIMAL128 = 24,
    // _Float16 travels as its 16-bit pattern in an integer register; casts
    // widen it through a double (H2FR) and round back (FR2H), and add_type
    // lowers its arithmetic to float operations.
    TY_FLOAT16 = 25,
    // What a comptime call is typed as until it expands.
    TY_COMPTIME = 26,
} TypeKind;

typedef struct Node             Node;
typedef struct Obj              Obj;
typedef struct Scope            Scope;
typedef struct ThreadRecord     ThreadRecord;
typedef struct SyncHandle       SyncHandle;
typedef struct PthreadKeyRecord PthreadKeyRecord;
typedef struct PthreadState     PthreadState;

typedef enum {
    CCCC_EMIT_SOURCE,
    CCCC_EMIT_OBJECT,
} EmitEventKind;

typedef struct EmitEvent {
    struct EmitEvent *next;
    EmitEventKind     kind;
    char             *source;
    Obj              *obj;
} EmitEvent;

typedef struct VirtualMachine VirtualMachine;

// Cold Type fields live in lazily allocated groups reached through the
// type_*() accessors, which return an all-zero group when none was allocated.
// Reads use type_X(t); writes use type_X_mut(vm, t). copy_type() duplicates
// every allocated group, so a copy never shares a group with its original.

// struct/union/enum definition data
typedef struct TypeAgg {
    struct Member *members;
    // `_Static_assert` written in the member list, in source order, for native
    // re-emission inside the struct body.
    struct StaticAssertRecord *member_asserts;
    Token *struct_tag; // tag name token (survives declarator name-overwrite)
    EnumConstant *enum_constants;
    bool          enum_in_body; // body being parsed: see EnumConstant.body_ty
    struct Type  *enum_base_type; // C23: underlying type (NULL = default int)
    Token *enum_tag; // tag name token (survives declarator name-overwrite)
    Token      *typedef_name; // first typedef naming an untagged aggregate; the
                              // typedef a non-aggregate alias copy belongs to
    bool   block_scope;  // declared inside a function
    struct Obj *scope_fn; // block_scope: the named function it is declared in
} TypeAgg;

// An attribute cccc does not act on, as the source text a native build prints.
typedef struct OpaqueAttr OpaqueAttr;
struct OpaqueAttr {
    const char *text;
    OpaqueAttr *next;
};

// Declaration attributes carrying a payload.
typedef struct TypeAttrs {
    // opaque, alias_target and weak belong to the declared symbol: they ride
    // on the declarator's type until its Obj takes them.
    OpaqueAttr *opaque;
    OpaqueAttr *declspec; // struct/union: written after the keyword
    char       *alias_target; // __attribute__((alias("name")))
    bool        weak;
    char *asm_label;        // GNU asm("symbol") label for function declarations
    char        *deprecated_msg;
    char        *nodiscard_msg;
    char *attr_error_msg;     // __attribute__((error("msg"))): error if called
    char *attr_warning_msg;   // __attribute__((warning("msg"))): warn if called
    struct CustomAttrUse *custom_attrs;
    struct Obj *cleanup_fn; // transport: __attribute__((cleanup(fn))); moved to
                            // Obj by claim_cleanup()
    uint64_t    nonnull_mask; // 1-based arg indices marked non-null (bit i-1);
                              // >64 args ignored
    int         format_style; // 0=none, 1=printf, 2=scanf
    int         format_string_index; // 1-based index of format string arg
    int format_fmt_first_arg; // 1-based index of first variadic arg to check
    int sentinel_pos; // trailing non-sentinel args allowed before the NULL (0 =
                      // last arg)
    int alloc_size_idx;  // alloc_size: size arg, or first factor for 2-arg form
    int alloc_size_idx2; // second factor (calloc-style product), 0 if 1-arg
    int init_priority; // CCCC_NO_INIT_PRIORITY unless an explicit priority was
                       // given
} TypeAttrs;

// Array and variable-length-array extras.
typedef struct TypeArr {
    // Set alongside array_len when the dimension was a bare sizeof/_Alignof of
    // a from_include type; only the serializer reads them.
    Type    *array_len_layout_ty;
    LayoutOp array_len_layout_is_align;
    int      static_min; // [static N] minimum required elements; 0 = none
    Node *vla_len;  // # of elements
    Obj  *vla_size; // sizeof() value
    // TY_VLA: first token of the length expression, so a function definition
    // can re-parse a parameter's inner lengths in its own body scope.
    Token *vla_len_tok;
} TypeArr;

/*!
 @brief Central representation of a C type in the compiler.
*/
struct Type {
    // The first four fields are positionally initialized by the singleton
    // types in src/core/type.c (`&(Type){TY_INT, 4, 4, true}`): keep their order.
    TypeKind kind; /**< One of TypeKind indicating the category of this type. */
    int      size; /**< sizeof() value in bytes. */
    int      align;           /**< Alignment requirement in bytes. */
    bool     is_unsigned : 1; // unsigned or signed
    // `long long`: a distinct type from `long` (compatibility, rank, _Generic)
    // that shares TY_LONG's size and representation.
    bool is_long_long : 1;
    // `signed char`: distinct from plain `char`, same representation.
    bool is_signed_char : 1;
    bool is_atomic    : 1; // true if _Atomic
    bool is_const     : 1; // true if const-qualified
    bool is_volatile  : 1; // true if volatile-qualified
    bool is_restrict  : 1; // true if restrict-qualified
    bool is_flexible  : 1;
    bool is_packed            : 1;
    bool is_may_alias         : 1; // for the host compiler; the VM has no TBAA
    bool is_transparent_union : 1; // an argument of any member's type passes
    bool designated_init      : 1; // __attribute__((designated_init)): all
                                   // initializers must be designated
    // Set when this enum has no fixed `enum_base_type` and every enumerator
    // fit `int`: the enum type is `unsigned int` but each enumerator
    // identifier still has type `int` (C17/C23 6.7.2.2p3).
    bool enum_members_are_int : 1;
    bool is_variadic          : 1;
    // Pre-C23 `()` or an implicit declaration: accepts any arguments (with
    // is_variadic set) but calls use the fixed-parameter convention.
    bool is_unprototyped      : 1;
    // Defined with an identifier list (`int f(a) char a; {}`): the parameter
    // types are the declared ones, but callers still promote arguments.
    bool is_knr_def           : 1;
    // Declared with an identifier list (`f(a, b)`): the entries not typed by
    // a declaration list default to `int`.
    bool has_ident_list       : 1;
    bool is_maybe_unused      : 1;
    bool is_deprecated        : 1;
    bool is_noreturn          : 1;
    bool is_nodiscard         : 1;
    bool is_pure       : 1; // __attribute__((pure)): no side effects, may read
                            // globals
    bool is_func_const : 1; // __attribute__((const)): no side effects, no
                            // global reads
    bool is_gnu_inline : 1; // __attribute__((gnu_inline)): `extern inline` is
                            // inline-only, never an external definition
    bool nonnull_all   : 1; // bare nonnull: every pointer parameter is non-null
    bool returns_nonnull : 1;
    bool is_sentinel     : 1; // the function requires a NULL sentinel arg
    bool is_malloc       : 1; // __attribute__((malloc)): informational
    bool is_constructor  : 1; // run before main(), ordered by init_priority
    bool is_destructor : 1; // run after main() returns normally, reverse order
    bool is_vector : 1; // vector_size: an array of scalars with layout only
    bool align_set : 1; // typedef aligned(N): `align` is the request, may lower

    struct Type *origin; // for type compatibility check
    // Pointer-to or array-of type. The same member represents the pointer/array
    // duality in C: code that expects a pointer examines this instead of
    // "kind", so "array of T" is handled as "pointer to T".
    struct Type *
        base; /**< For pointer/array types: the referenced element/base type. */
    // Set only on function parameter Types, which are owned copies.
    Token       *param_name;
    Token       *param_name_pos;
    struct Type *return_ty;
    struct Type *params;
    struct Type *next;

    TypeAgg     *agg;
    TypeAttrs   *attrs;
    TypeArr     *arr;

    int          array_len;
    int          bit_width; // _BitInt(N): bit width for TY_BITINT types
    // aligned(N) seen in declarator-suffix position on this declarator. Kept
    // apart from `align` (the natural alignment) so the serializer still sees
    // a real gap to re-emit; a floor, never lowers.
    int decl_align;
    // `#pragma pack(N)` cap in effect when this struct/union was defined (0 =
    // none). Unlike `is_packed`, it caps a member's implicit alignment at N.
    int pack_align;
};

_Static_assert(sizeof(Type) <= 128,
               "Type grew: put cold fields in a TypeAgg/TypeAttrs/TypeArr "
               "group");

static const TypeAgg     type_agg_none   = {0};
static const TypeAttrs   type_attrs_none = {0};
static const TypeArr     type_arr_none   = {0};

static inline const TypeAgg *type_agg(const Type *t) {
    return t->agg ? t->agg : &type_agg_none;
}
static inline const TypeAttrs *type_attrs(const Type *t) {
    return t->attrs ? t->attrs : &type_attrs_none;
}
static inline const TypeArr *type_arr(const Type *t) {
    return t->arr ? t->arr : &type_arr_none;
}
TypeAgg *type_agg_mut(VirtualMachine *vm, Type *t);
TypeAttrs *type_attrs_mut(VirtualMachine *vm, Type *t);
TypeArr *type_arr_mut(VirtualMachine *vm, Type *t);

// Sentinel meaning "no explicit constructor/destructor priority given" — such
// functions form the default-priority group, which GCC runs last for
// constructors and first for destructors relative to explicitly prioritised
// ones.
#define CCCC_NO_INIT_PRIORITY (-1)

/*!
 @brief Member (field) descriptor for struct and union types.
*/
typedef struct Member {
    struct Member *next;
    Type          *ty;   /**< Type of the member. */
    Token         *tok;  // for error message
    Token         *name; /**< Token pointing to the member identifier. */
    int            idx;
    int            align;
    int offset;          /**< Byte offset of the member within its aggregate. */

    // Bitfield
    bool is_bitfield;
    int  bit_offset;
    int  bit_width;

    // #1163: an *explicit* aligned(N)/_Alignas(N) request on this member's
    // own declarator (0 if none). `align` above already folds this in for
    // the common (non-packed) case, but under a packed aggregate an
    // explicit request must still survive while every *implicit* (natural)
    // alignment is suppressed -- `align` alone can't tell those apart (an
    // explicit aligned(N) equal to the member's natural alignment looks
    // identical to no request at all). See explicit_decl_align()
    // (parse_types.c) and struct_decl()/union_decl()'s mem_align locals.
    int explicit_align;

    // Custom comptime attributes written on this member ([[cccc::name]]).
    // Read through the Member* query builtins; run by the attribute handlers.
    struct CustomAttrUse *custom_attrs;
} Member;

/*!
 @brief Kinds of AST nodes produced by the parser.
*/
typedef enum {
    ND_NULL_EXPR     = 0,  // Do nothing
    ND_ADD           = 1,  // +
    ND_SUB           = 2,  // -
    ND_MUL           = 3,  // *
    ND_DIV           = 4,  // /
    ND_NEG           = 5,  // unary -
    ND_MOD           = 6,  // %
    ND_BITAND        = 7,  // &
    ND_BITOR         = 8,  // |
    ND_BITXOR        = 9,  // ^
    ND_SHL           = 10, // <<
    ND_SHR           = 11, // >>
    ND_EQ            = 12, // ==
    ND_NE            = 13, // !=
    ND_LT            = 14, // <
    ND_LE            = 15, // <=
    ND_ASSIGN        = 16, // =
    ND_COND          = 17, // ?:
    ND_COMMA         = 18, // ,
    ND_MEMBER        = 19, // . (struct member access)
    ND_ADDR          = 20, // unary &
    ND_DEREF         = 21, // unary *
    ND_NOT           = 22, // !
    ND_BITNOT        = 23, // ~
    ND_LOGAND        = 24, // &&
    ND_LOGOR         = 25, // ||
    ND_RETURN        = 26, // "return"
    ND_IF            = 27, // "if"
    ND_FOR           = 28, // "for" or "while"
    ND_DO            = 29, // "do"
    ND_SWITCH        = 30, // "switch"
    ND_CASE          = 31, // "case"
    ND_BLOCK         = 32, // { ... }
    ND_GOTO          = 33, // "goto"
    ND_GOTO_EXPR     = 34, // "goto" labels-as-values
    ND_LABEL         = 35, // Labeled statement
    ND_LABEL_VAL     = 36, // [GNU] Labels-as-values
    ND_FUNCALL       = 37, // Function call
    ND_EXPR_STMT     = 38, // Expression statement
    ND_STMT_EXPR     = 39, // Statement expression
    ND_VAR           = 40, // Variable
    ND_VLA_PTR       = 41, // VLA designator
    ND_NUM           = 42, // Integer
    ND_CAST          = 43, // Type cast
    ND_MEMZERO       = 44, // Zero-clear a stack variable
    ND_ASM           = 45, // "asm"
    ND_CAS           = 46, // Atomic compare-and-swap
    ND_EXCH          = 47, // Atomic exchange
    ND_FRAME_ADDR    = 48, // __builtin_frame_address(0) - returns base pointer
    ND_BLOCK_LITERAL = 49, // Block literal ^{ ... }
    ND_BLOCK_CALL    = 50, // Block invocation
    ND_MACRO_CALL = 51, // Pragma macro invocation (deferred until macro pass)
    ND_COMPLEX    = 52, // Native complex construction/projection helper
    ND_UNREACHABLE =
        53, // __builtin_unreachable() - code path that must not execute
    ND_BITOP =
        54, // Bit-manipulation builtins; val = (op<<8)|bit_width, lhs = arg
    ND_OVERFLOW_ARITH = 55, // Checked arithmetic; val = 0/1/2 (add/sub/mul),
                            // lhs=a, rhs=b, cas_addr=ptr
    ND_INIT_SPLICE =
        56,                 // Deferred compound-literal $@k splice; expanded by
            // quote_substitute var=lvar, lhs=ND_VAR($@k placeholder)
    ND_ALOAD = 57, // Atomic load via __builtin_atomic_load; lhs=addr ptr
    ND_ASTORE =
        58, // Atomic store via __builtin_atomic_store; lhs=addr ptr, rhs=value
    ND_RETURN_ADDR =
        59, // __builtin_return_address(n) - returns return address n frames up
            // val = level (compile-time constant); ty = void*
    ND_DYNOBJ_SIZE =
        60, // __builtin_dynamic_object_size(ptr, type) — runtime heap size.
            // lhs = ptr expr (evaluated at runtime); val = type arg (0-3);
            // ty = size_t (ulong).  Emits DYNOBJSZ opcode. For a type 1/3
            // query into a member, member is set and lhs is evaluated as
            // cond (the member's address) + rhs (byte offset into it).
    ND_FENCE = 61, // __builtin_atomic_thread_fence(order) /
                   // __builtin_atomic_signal_fence(order) (#1188). lhs = the
                   // memory-order expr (evaluated for side effects only,
                   // never read by the VM); val = 1 for the signal fence, 0
                   // for the thread fence; ty = void. No opcode -- see
                   // codegen_expr.c's ND_FENCE case for why.
    ND_VA_NAMED_COUNT =
        62, // __cccc_va_named_count() (<stdarg.h>'s va_start): int leaf that
            // codegen replaces with the length of the enclosing function's
            // parameter list -- resolved there, not at parse time, so it is
            // right under quote templates and reflection-built bodies.
} NodeKind;

// Linked list of locals with __attribute__((cleanup(fn))) in one block scope.
// Used by ND_BLOCK (parse) and CleanupScopeEntry (codegen) to emit LIFO calls.
typedef struct CleanupVar {
    struct Obj        *var;        // local variable with cleanup
    struct Obj        *cleanup_fn; // void fn(T *) to call at scope exit
    struct CleanupVar *next;
} CleanupVar;

// Text range [start, end) in which a cleanup local is initialized and its
// handler has not yet run, so the debugger knows which handlers a popped
// frame still owes. Several per variable: each early exit closes and reopens.
typedef struct CleanupRange {
    struct CleanupRange *next;
    struct Obj          *var;
    long long            start;
    long long            end;    // -1 while open during codegen
    bool                 reopen; // closed by an early exit, reopens after it
} CleanupRange;

// Parse-time ancestry node for cleanup scopes. Unlike the flat
// cleanup_scope_depth counter, the parent chain gives each cleanup scope an
// identity so resolve_goto_labels can compute the lowest common ancestor of a
// goto and its label and distinguish ancestors from same-depth siblings.
typedef struct CleanupChainNode {
    int depth;   // == cleanup_scope_depth of this scope
    struct CleanupChainNode
        *parent; // enclosing cleanup scope (NULL at fn level)
} CleanupChainNode;

/*! @brief One operand of a GNU extended asm statement. */
typedef struct AsmOperand {
    char *constraint;
    char *name; // symbolic `[name]`, NULL if absent
} AsmOperand;

typedef enum {
    JUMP_GOTO = 0,
    JUMP_BREAK,
    JUMP_CONTINUE,
} JumpKind;

enum {
    ASM_VOLATILE = 1 << 0,
    ASM_INLINE   = 1 << 1,
    ASM_GOTO     = 1 << 2,
    ASM_EXTENDED = 1 << 3, // a ':' followed the template
};

// Cold Node fields live in lazily allocated groups reached through the
// node_*() accessors, which return an all-zero group when none was allocated.
// Reads use node_X(n); writes use node_X_mut(vm, n). node_assign() and
// node_clone() duplicate every allocated group, so a copy never shares one
// with its original. Write a group only when there is a value to store: a
// write allocates it.

// Control flow, labels, switch/case, cleanup scopes, declaration groups.
typedef struct NodeCtl {
    // "if" or "for" statement
    struct Node *cond;
    struct Node *then;
    struct Node *els;
    struct Node *init;
    struct Node *inc;
    // "break" and "continue" labels
    char *brk_label;
    char *cont_label;
    // Goto or labeled statement, or labels-as-values
    char        *label;
    char        *unique_label;
    struct Node *goto_next;
    // Switch
    struct Node *case_next;
    struct Node *default_case;
    // Case
    long begin;
    long end;
    // The case label's value expression was a bare sizeof/_Alignof of a
    // from_include type; serializer only. begin/end stay CCCC's folded values.
    Type    *case_begin_layout_ty;
    Type    *case_end_layout_ty;
    LayoutOp case_begin_layout_is_align;
    LayoutOp case_end_layout_is_align;
    // A block-scope `_Static_assert` parses to an otherwise-empty ND_BLOCK; its
    // condition and message are kept here so the serializer can re-emit it.
    Node *static_assert_cond;
    char *static_assert_msg;
    int   static_assert_msg_len;
    // An otherwise-empty ND_BLOCK standing for a `#pragma` written in a body:
    // the serializer prints it as `_Pragma` where it was.
    char *pragma_text;
    // ND_GOTO (break/continue): cleanup_scope_depth of the target.
    int               cleanup_target_depth;
    CleanupChainNode *cleanup_chain; // ND_GOTO/ND_LABEL: innermost active
                                     // cleanup scope (NULL if none)
    // ND_GOTO/ND_RETURN: only cleanup vars with cleanup_seq below this were
    // declared before the jump; 0 means no limit.
    int cleanup_seq_limit;
    // The last node of a cleanup var's declaration (its initializer, or the
    // marker when there is none): codegen opens the var's CleanupRange once it
    // has emitted this node.
    struct Obj *cleanup_open;
    // ND_BLOCK: cleanup vars declared in this scope (declaration order);
    // codegen emits LIFO
    CleanupVar *cleanup_vars;
    int cleanup_scope_depth; // parse-time cleanup_scope_depth for this block
    // is_decl_group blocks: every object the declaration declares, including
    // ones that emit no node (`int x;`, `static int n;`).
    Obj **decl_vars;
    int   decl_var_count;
    // Tail expressions after a deferred initializer splice (ND_INIT_SPLICE)
    struct Node *init_tail;
    int          init_start_index; // positional field/element index
} NodeCtl;

// On the synthesized `*tmp` derefs of to_assign()'s RMW desugar: the original
// lvalue, so addr_is_local_frame() classifies by what the user wrote rather
// than by the opaque temp.
typedef struct NodeChk {
    struct Node *rmw_lvalue;
} NodeChk;

// Atomic compare-and-swap and `op=` operators.
typedef struct NodeAtom {
    struct Node *cas_addr;
    struct Node *cas_old;
    struct Node *cas_new;
    Obj         *atomic_addr;
    struct Node *atomic_expr;
} NodeAtom;

// Inline asm: string literal; extended-asm operand expressions live in `args`
// (outputs then inputs), parallel to asm_ops.
typedef struct NodeAsm {
    char        *asm_str;
    AsmOperand  *asm_ops;
    int          asm_n_outputs, asm_n_inputs;
    char       **asm_clobbers;
    int          asm_n_clobbers;
    struct Node *asm_labels; // ND_GOTO refs chained by ->next
} NodeAsm;

// Non-trivial numeric literal text.
typedef struct NodeLit {
    long double fval;
    bool  snan; // __builtin_nans*: fval is a NaN, the pattern is signaling
    char *wide_digits; // wb/uwb _BitInt literal digit text, when bit_width > 64
    int   wide_base;   // base (2/8/10/16) for wide_digits, else unused
    char *dec_digits;  // _Decimal32/64/128 literal digit text, else NULL
} NodeLit;

// Everything else that is set on a few node kinds.
typedef struct NodeMisc {
    Obj *ret_buffer; // call: struct-return slot
    // ND_NUM folded from sizeof/_Alignof of this type: a native build re-emits the
    // operator when the type's layout is host-owned.
    Type    *layout_ty;
    LayoutOp layout_is_align; // layout_ty came from _Alignof, not sizeof
    // Block literal (Apple blocks extension)
    Obj  *block_fn;           // Synthetic function for block's body
    Obj **block_captures;     // Array of captured variables
    int   num_block_captures; // Number of captured variables
    Obj *block_desc_var; // Stack slot in enclosing frame for descriptor storage
    // Pragma macro call (ND_MACRO_CALL)
    char  *macro_name;      // Name of pragma macro to invoke
    int    macro_arg_count; // Number of arguments
    Scope *macro_scope;     // Parser scope active at the macro call site
    // Wrapper for a parsed __builtin_va_*(): the node stays the VM-ABI impl
    // expression; these annotations are read only by the serializer, which
    // prints the host <stdarg.h> form instead.
    enum {
        VA_NONE = 0,
        VA_START,
        VA_ARG,
        VA_COPY,
        VA_END,
    } va_form;
    struct Node *va_ap;  // the `ap` argument expression (all four forms)
    struct Node
        *va_last;        // VA_START only: the `last` fixed-parameter expression
    struct Node *va_src; // VA_COPY only: the `src` argument expression
    Type        *va_type; // VA_ARG only: the requested type argument
    // ND_CAST converting a comptime call that has not expanded: the AggrConv
    // plus one, and the argument number for AGGR_ARG.
    uint8_t pending_conv;
    int     pending_arg;
    // Classification builtin of a comptime call that has not expanded: its
    // FpClass plus one.
    uint8_t pending_fpclass;
    // __builtin_tgmath on a comptime call: its candidate functions.
    struct Node *tgmath_fns;
} NodeMisc;

/*!
 @brief Represents a node in the parser's abstract syntax tree.
*/
struct Node {
    NodeKind kind; /**< Node kind (see NodeKind). */
    // Comptime list builtins: who owns this node's ->next (0 free, 1 pending
    // NodeList chain, 2 linked into a list); see reflect_link().
    uint8_t list_link;
    // Memory order of an __atomic_* builtin (ND_ALOAD/ASTORE/EXCH/CAS), stored
    // as order + 1 so zero means seq_cst; the serializer emits it, the VM
    // ignores it. A CAS failure order and the weak flag ride along.
    uint8_t atomic_mo, atomic_mo_fail;
    uint8_t asm_flags;
    bool    atomic_weak : 1;
    // ND_GOTO: which statement spelled it (a JumpKind).
    uint8_t jump_kind : 2;

    // Function call
    bool pass_by_stack  : 1;
    bool has_splice_arg : 1; // deferred arity/cast check needed after
                             // quote_substitute
    bool validate_after_expansion : 1; // an argument holds a comptime call
    // True only for the alloca(...) ND_FUNCALL synthesized by new_alloca() to
    // back a VLA declaration, not for an explicit __builtin_alloca call: lets
    // codegen choose ALCV (block-scoped) over ALCA (frame-scoped).
    bool is_vla_alloca_call  : 1;
    bool is_explicit_cast    : 1; // ND_CAST written as `(T)expr` in source

    bool label_used          : 1;
    bool label_maybe_unused  : 1;
    bool is_fallthrough      : 1; // [[fallthrough]] on a null statement
    bool is_sizeof_ptr_expr  : 1; // ND_NUM from sizeof(pointer_type), for
                                  // -Wsizeof-pointer-memaccess
    // ND_BLOCK: the synthetic wrapper declaration() returns to bundle one
    // declaration statement's per-declarator initializers -- not a real C
    // scope. Codegen looks through it when deciding whether the enclosing real
    // scope needs a VLA watermark, and never instruments it itself.
    bool is_decl_group       : 1;
    bool init_inferred_array : 1; // array length must be finalized post-splice

    bool is_rmw_temp_addr    : 1; // the `&A` of to_assign()'s generic RMW
                                  // desugar: it never leaves the comma
                                  // expression, so it does not poison A's
                                  // propagated bounds
    bool rmw_addr_feeds_temp : 1; // that `&A` only feeds the `*tmp` read and
                                  // write that follow: not provenance, and not
                                  // an address escape
    bool dbg_frame_local     : 1; // ND_DEREF the debugger builds for a
                                  // paused-frame local: skips the dangling
                                  // check a stale tag would trip
    // Static array bounds check: an ND_DEREF under `&` only forms an address
    // (no_deref_access); otherwise its pointer-add records the bytes accessed
    // (deref_bytes) so the check rejects the one-past-the-end element.
    bool no_deref_access : 1;
    // Serializer-only annotations on desugared nodes
    bool is_inc_dec_result : 1; // outer ND_CAST of a postfix `A++`/`A--`: a
                                // discard context peels it
    bool is_atomic_rmw     : 1; // ND_STMT_EXPR of an `_Atomic` RMW: a discard
                                // context drops the trailing read
    bool atomic_fetch_old : 1, atomic_fetch_scaled : 1;
    bool is_user_comma   : 1; // ND_COMMA written as `a, b` in source: an rvalue
    bool is_operator_seq : 1; // ND_COMMA `(t = lhs, f(t, rhs))` that fixes a
                              // bound operator's operand order
    // ND_STMT_EXPR built by build_atomic_fetch_op() for a fetch-and-op builtin:
    // the op (0 = not one). The VM runs the CAS loop; the serializer emits the
    // host builtin instead when it accepts the operand.
    NodeKind     atomic_fetch_op;
    int          deref_bytes;

    struct Node *next; // Next node
    Type  *ty;  /**< Resolved type of this node (after semantic analysis). */
    Token *tok; // Representative token

    struct Node *lhs; /**< Left-hand side child (when applicable). */
    struct Node *rhs; /**< Right-hand side child (when applicable). */

    // Block or statement expression
    struct Node *body;
    // Struct member access
    Member *member;
    // Function call
    Type        *func_ty;
    struct Node *args;
    // Variable
    Obj *var;
    // Numeric literal
    int64_t val;
    // ND_NUM folded from an enumerator reference whose own type is int per
    // C17/C23 6.7.2.2p3, not the enum type: kept so collect_node_types() still
    // discovers the enum's tag definition. NULL for every other ND_NUM.
    Type     *enum_source_ty;

    NodeCtl  *ctl;
    NodeChk  *chk;
    NodeAtom *atom;
    NodeAsm  *asmx;
    NodeLit  *lit;
    NodeMisc *misc;
};

_Static_assert(sizeof(Node) <= 168,
               "Node grew: put cold fields in a NodeCtl/NodeChk/NodeAtom/"
               "NodeAsm/NodeLit/NodeMisc group");

static const NodeCtl  node_ctl_none  = {0};
static const NodeChk  node_chk_none  = {0};
static const NodeAtom node_atom_none = {0};
static const NodeAsm  node_asm_none  = {0};
static const NodeLit  node_lit_none  = {0};
static const NodeMisc node_misc_none = {0};

#define NODE_GROUP_READER(fn, field, T)                                        \
    static inline const T *fn(const Node *n) {                                 \
        return n->field ? n->field : &fn##_none;                               \
    }
NODE_GROUP_READER(node_ctl, ctl, NodeCtl)
NODE_GROUP_READER(node_chk, chk, NodeChk)
NODE_GROUP_READER(node_atom, atom, NodeAtom)
NODE_GROUP_READER(node_asm, asmx, NodeAsm)
NODE_GROUP_READER(node_lit, lit, NodeLit)
NODE_GROUP_READER(node_misc, misc, NodeMisc)
#undef NODE_GROUP_READER
NodeCtl *node_ctl_mut(VirtualMachine *vm, Node *n);
NodeChk *node_chk_mut(VirtualMachine *vm, Node *n);
NodeAtom *node_atom_mut(VirtualMachine *vm, Node *n);
NodeAsm *node_asm_mut(VirtualMachine *vm, Node *n);
NodeLit *node_lit_mut(VirtualMachine *vm, Node *n);
NodeMisc *node_misc_mut(VirtualMachine *vm, Node *n);

// Cold Obj fields live in lazily allocated groups reached through the
// obj_*() accessors, which return an all-zero group when none was allocated.
// Reads use obj_X(o); writes use obj_X_mut(vm, o). obj_assign() and
// obj_clone() duplicate every allocated group. Write a group only when there
// is a value to store: a write allocates it.

// Declaration attribute payloads and cleanup state.
typedef struct ObjAttr {
    OpaqueAttr *opaque;
    char       *alias_target; // cc_resolve_aliases removes the alias
    char       *asm_label; // External symbol name from GNU asm("symbol") label
    char       *deprecated_msg;
    char       *nodiscard_msg;
    char       *attr_error_msg;   // __attribute__((error("msg")))
    char       *attr_warning_msg; // __attribute__((warning("msg")))
    const char *builtin_spelling; // printed verbatim for a private builtin stub
    unsigned char stdc; // file-scope `#pragma STDC` state at its definition
    unsigned char
        pragma_visibility; // CCCC_VIS_* of the region it was first declared in
    struct Type
        *def_ty; // the definition's own declarator type (parameter spelling)
    int  init_priority; // constructor/destructor: CCCC_NO_INIT_PRIORITY unless
                        // an explicit priority was given
    struct Obj   *cleanup_fn;     // non-NULL: void fn(T*) called at scope exit
                                  // (__attribute__((cleanup)))
    int           cleanup_seq;    // declaration order among cleanup vars
    CleanupRange *cleanup_ranges; // function: where each handler is owed
    CleanupRange *cleanup_cur;    // cleanup local: its open range in codegen
    int cleanup_fp_retval_offset; // stack offset for float retval save slot
                                  // (set by assign_stack_offsets)
} ObjAttr;

// Function definition, nesting and code-generation state.
typedef struct ObjFn {
    Obj  *params;
    Node *body;
    Obj  *locals;
    Obj  *va_area;
    // Composite of every declaration of this name in the TU, including block-
    // scope ones no longer visible; NULL when it equals Obj.ty.
    Type *link_ty;
    Obj  *alloca_bottom;
    int   stack_size;
    // Nested function support (GNU C extension)
    struct Obj *parent_fn;     // Enclosing function (NULL if top-level)
    int         nesting_depth; // 0 = top-level, 1 = one level deep, etc.
    // Every nested function defined directly inside this function/block's
    // body, linked through next_nested_sibling. compound_stmt() never appends
    // an AST node for a nested function definition, so a block literal has no
    // other way to reach a variable referenced only inside such a child when
    // collecting its transitive captures (block_literal(), parse_blocks.c).
    struct Obj *nested_children;
    struct Obj *next_nested_sibling;
    // Static inline function
    StringArray refs;
    // Code generation (for VM)
    long long code_addr;     /**< For functions compiled to VM bytecode: start
                                address in the text segment. */
    long long code_end_addr; // Address after function code in text segment
    Token    *def_begin, *def_end; // source span of a file-scope definition
    Token    *gen_site; // file-scope comptime call that generated this Obj
    int       gen_input;   // index of the input whose call generated this Obj
    Token    *attr_origin; // the attribute use whose handler generated this Obj
    // Hot reload (REPL / cc_redefine_function): a redefinition is a fresh Obj
    // whose reload_of is the Obj it replaces. The oldest Obj stays the
    // canonical entry; its ENT3 is overwritten with a JMP to the newest body.
    Obj *reload_of;
    // Reload of a whole file: this Obj repeats an unchanged function body or a
    // kept global of the Obj it names. It is not compiled; calls, addresses and
    // storage resolve to the named Obj.
    Obj *reuse_of;
    // Block-scope static local: the function whose body declared it, so a
    // reload can keep the old storage.
    Obj *static_owner;
    // Lazy membership set for belongs_to_outer_function. Populated on first
    // query; keyed by (long long)(intptr_t)var_ptr -> var_ptr. Free with
    // hashmap_deinit_borrowed after codegen completes.
    HashMap local_set;
} ObjFn;

// __builtin_object_size tracking of a constant malloc-family allocation. Only
// honored when the pointer is assigned exactly once (its declaration
// initializer) and never has its address taken; see resolve_objsize_queries.
typedef struct ObjSize {
    int   objsize_alloc;       // bytes from a const malloc-family initializer;
                               // meaningless when objsize_derived_from is set
    Node *objsize_init_assign; // the initializer ND_ASSIGN node (exempt from
                               // poisoning)
    struct Obj *objsize_decl_fn; // the function this var was declared in; a
                                 // query is only registered when asked from
                                 // this same function
    // `q = p + const` initializer tracking, where p is itself alloc-tracked.
    // Chains resolve at query time (objsize_effective_remaining). NULL means
    // the size comes straight from objsize_alloc.
    struct Obj *objsize_derived_from;
    int         objsize_derived_offset; // byte offset from objsize_derived_from
    // A pointer-to-VLA local's declarator reads a runtime variable, so its
    // declaration can't be hoisted to the top of the function. Set to the
    // initializer's ND_ASSIGN node when one exists (the in-place declaration
    // anchor); NULL otherwise.
    Node *deferred_vla_ptr_init;
} ObjSize;

// Global variable initializer data.
typedef struct ObjInit {
    Relocation *rel;
    Node       *init_expr; // For constexpr: AST of initializer expression
    void
        *constexpr_init;   // For constexpr: private Initializer tree; also used
                         // temporarily for pending macro-init Initializer trees
} ObjInit;

// Block support (Apple blocks extension)
typedef struct ObjBlk {
    Obj **captures;     // Array of captured outer variables
    int   num_captures; // Number of captured variables
    // Parent scope's locals at definition time (for transitive capture). Set
    // for block literals and for genuine nested functions, so a block inside a
    // nested function can reach a variable owned by that function's ancestor.
    struct Obj *block_outer_locals;
    // For a block literal's descriptor local (Node.block_desc_var), the block
    // function it describes. Serializer only.
    Obj *block_desc_of;
} ObjBlk;

/*!
 @brief Represents a C object: either a variable (global/local) or a
           function. The parser and code generator use Obj for symbol
           and storage tracking.
*/
struct Obj {
    struct Obj *next;
    char       *name;         /**< Identifier name of the object. */
    char       *display_name; // Source identifier when storage uses a synthetic
                              // name
    Type       *ty;           /**< Type of the object. */
    Token      *tok;          // representative token
    char       *init_data;    // global: initial bytes
    int         align;        // alignment
    int         offset;       /**< For local variables: stack offset. */

    bool        is_local
        : 1; /**< True for local (stack) variables; false for globals. */
    bool is_used         : 1;
    bool is_maybe_unused : 1;
    // A caller-side struct-return slot allocated by funcall() for every
    // struct/union-returning call. VM codegen reads it purely as a frame
    // offset, so the serializer must never declare it.
    bool is_ret_buffer   : 1;
    bool is_deprecated   : 1;
    bool is_noreturn     : 1;
    bool is_nodiscard    : 1;
    bool is_pure         : 1;
    bool is_func_const   : 1;
    bool is_gnu_inline   : 1; // GNU extern-inline definition: emitted only if
                              // called
    bool may_return_null     : 1; // function has a provable null-returning path
                                  // (whole-TU summary)
    bool always_returns_null : 1; // every reachable return is provably null
    bool is_local_symbol     : 1;
    bool is_param            : 1; // true if this is a function parameter
    bool is_proto_param : 1; // prototype-scope stand-in for a parameter named
                             // in a later parameter's array length
    bool vla_extent_impure : 1; // param whose pointee extent has side effects:
                                // a native build takes it as `void *` and declares
                                // it after the entry-time size statements
    bool is_captured       : 1; // true if accessed by a nested function
    // Escape analysis for LEA3 epoch-recording pruning: set whenever this
    // local's address is provably observed escaping its creating frame. False
    // is the safe default (LEA3 records unless proven true).
    bool addr_escapes : 1;
    // Set for *every* syntactic `&expr` rooted at this local, even when the
    // address never escapes: precise initialization tracking (CHKI) is
    // suppressed once the address is taken.
    bool addr_taken        : 1;
    bool objsize_has_alloc : 1; // alloc-tracked, directly or derived
    bool objsize_unsafe    : 1; // reassigned or address-taken in scope

    // Global variable or function
    bool is_function   : 1; /**< True when this Obj represents a function. */
    bool is_definition : 1;
    bool is_static     : 1;
    bool is_builtin_alloca : 1; // the builtin alloca() used to lower VLAs
    bool is_constexpr      : 1;
    bool align_set         : 1; // aligned(N) on the declaration: `align` is the
                                // request, may lower
    bool is_implicit : 1; // synthesized by an implicit function declaration
    bool is_hidden_builtin  : 1; // synthesized prototype not yet on the globals
                                 // list
    bool is_macro_generated    : 1; // created by a #pragma macro via
                                    // MakeFunction/GlobalVar
    bool is_splice_placeholder : 1; // $@k var synthesised by quote_core
    // Created by new_gvar() while vm->compiler.in_macro_mode is set: its
    // storage lives in the *comptime program's* data segment, so a Quote()
    // referencing the same name outside macro mode must not resolve to it.
    bool is_macro_program_global : 1;
    bool is_tentative            : 1;
    // Storage was allocated with no initial value; an incremental compile
    // writes one if a later unit defines it.
    bool awaits_init             : 1;
    // Storage was allocated while the type was incomplete.
    bool storage_unsized         : 1;
    // Its storage is a CCCC_UNSIZED_SLOT headroom slot.
    bool in_headroom             : 1;
    // Its type was completed with a size its storage cannot hold.
    bool storage_refused         : 1;
    // A static or constexpr global named before the parse, which its runtime
    // definition has yet to take over.
    bool is_runtime_forward      : 1;
    // The input's own declaration, parsed into its file scope because a
    // file-scope call named it.
    bool is_input_splice         : 1;
    bool is_tls                  : 1;
    // Codegen materialized this global's storage address. Distinct from
    // is_used, which the parser sets on any identifier lookup including
    // sizeof/typeof.
    bool is_referenced       : 1;
    bool is_compound_literal : 1; // anonymous global holding a compound
                                  // literal's value
    bool is_anon_synthesized : 1; // anonymous global the compiler itself
                                  // synthesized and renamed to a real C
                                  // identifier; it has no source declaration,
                                  // so no header can supply its definition
    bool is_string_literal   : 1; // anonymous global holding a string literal's
                                  // bytes
    bool is_per_input_static : 1; // a header's static that a native build prints as
                                  // this input's own renamed copy
    bool has_pending_macro_init  : 1; // gvar init deferred: init expr contains
                                      // ND_MACRO_CALL
    bool is_inline               : 1;
    bool is_nested               : 1; // defined inside another function
    bool is_block                : 1; // a block's synthetic function
    bool is_block_var            : 1; // declared with __block storage qualifier
    bool block_return_ty_pending : 1; // while parsing a block literal whose
                                      // return type wasn't written: the type
                                      // is not final yet
    bool is_live                 : 1;
    bool is_root                 : 1;
    bool is_weak                 : 1; // a strong definition replaces it
    bool is_constructor          : 1;
    bool is_destructor           : 1;
    bool local_set_built         : 1;


    ObjAttr *ext_attr;
    ObjFn   *ext_fn;
    ObjSize *ext_size;
    ObjInit *ext_init;
    ObjBlk  *ext_blk;
};

_Static_assert(sizeof(Obj) <= 120,
               "Obj grew: put cold fields in an ObjAttr/ObjFn/ObjSize/ObjInit/"
               "ObjBlk group");

static const ObjAttr obj_attr_none = {0};
static const ObjFn   obj_fn_none   = {0};
static const ObjSize obj_size_none = {0};
static const ObjInit obj_init_none = {0};
static const ObjBlk  obj_blk_none  = {0};

#define OBJ_GROUP_READER(fn, field, T)                                         \
    static inline const T *fn(const Obj *o) {                                  \
        return o->field ? o->field : &fn##_none;                               \
    }
OBJ_GROUP_READER(obj_attr, ext_attr, ObjAttr)
OBJ_GROUP_READER(obj_fn, ext_fn, ObjFn)
OBJ_GROUP_READER(obj_size, ext_size, ObjSize)
OBJ_GROUP_READER(obj_init, ext_init, ObjInit)
OBJ_GROUP_READER(obj_blk, ext_blk, ObjBlk)
#undef OBJ_GROUP_READER
ObjAttr *obj_attr_mut(VirtualMachine *vm, Obj *o);
ObjFn *obj_fn_mut(VirtualMachine *vm, Obj *o);
ObjSize *obj_size_mut(VirtualMachine *vm, Obj *o);
ObjInit *obj_init_mut(VirtualMachine *vm, Obj *o);
ObjBlk *obj_blk_mut(VirtualMachine *vm, Obj *o);

/*!
 @brief Stack entry used to track nested #if/#elif/#else processing
           during preprocessing.
*/
typedef struct CondIncl {
    struct CondIncl *next;
    enum { IN_THEN, IN_ELIF, IN_ELSE } ctx;
    Token *tok;
    bool   included;
} CondIncl;

typedef struct CustomAttrUse CustomAttrUse;
struct CustomAttrUse {
    char          *name;
    Token         *tok;
    Node          *args;
    int            arg_count;
    CustomAttrUse *next;
};

typedef enum {
    ATTR_TARGET_TYPEDEF  = 1,
    ATTR_TARGET_TYPE     = 2,
    ATTR_TARGET_FUNCTION = 3,
    ATTR_TARGET_GLOBAL   = 4,
    ATTR_TARGET_MEMBER   = 5,
    ATTR_TARGET_PARAM    = 6,
} AttrTargetKind;

typedef struct AttrTarget {
    AttrTargetKind kind;
    char          *name;
    char          *attr_ns;   // the namespace and name that reached the
    char          *attr_name; // handler
    Type          *ty;    // ATTR_TARGET_PARAM: the parameter's type
    Obj           *obj;
    Token         *tok;
    Member        *mem;   // ATTR_TARGET_MEMBER: the attributed member
    Type          *owner; // MEMBER: the struct/union declaring it; PARAM: the
                          // function type
    int param_index;      // ATTR_TARGET_PARAM: position in the parameter list
} AttrTarget;

// A parameter list carrying custom attributes, queued by func_params() until
// the function declaration it belongs to claims it (see
// run_param_custom_attrs). One still queued at the end of a file-scope
// declaration sits on something that is not a function declaration.
typedef struct PendingParamAttrs {
    struct PendingParamAttrs *next;
    Type                     *params; // first parameter of the list
    Token                    *tok;
} PendingParamAttrs;

// A member carrying custom attributes, queued by struct_members() until the
// enclosing file-scope declaration is complete (see run_pending_member_attrs).
typedef struct PendingMemberAttrs {
    struct PendingMemberAttrs *next;
    Member                    *mem;
    Type                      *owner;
} PendingMemberAttrs;

/*!
 @brief Represents a compile-time macro function.
 @details Macro functions are functions marked with [[cccc::comptime]] or
             __attribute__((comptime)) that execute during compilation to
 generate or transform AST nodes.
*/
typedef struct MacroFn {
    char  *name;        /**< Function name. */
    Token *body_tokens; /**< Original token stream for function body (from
                           preprocessor). */
    Obj *compiled_fn;   /**< Compiled function object (NULL until compiled). */
    bool is_compiled;   /**< True after successful compilation. */
    bool
        is_macro_entry; /**< True if callable from user program macro call sites
                           (always true for [[cccc::comptime]] functions). */
    bool is_void_macro; /**< True if declared with void return type
                           (definition-only). */
    bool is_variadic;   // True if declaration has a trailing ...
    bool is_attribute_handler; // True for [[cccc::comptime(attribute("name"))]]
                               // handlers
    StringArray     attribute_names;   // "name" in cccc, else "ns::name"
    int             fixed_param_count; // Number of named parameters before ...
    struct MacroFn *next; /**< Pointer to next macro in linked list. */
} MacroFn;

// One `[[cccc::comptime(syntax("name"))]]`, `reader` or `pragma` registration.
// A syntax macro or reader takes effect once the expansion pass walks past
// `after` in the stream of input `input`.
typedef struct SyntaxReg {
    char             *name;    // trigger; "ns name" for a pragma
    char             *ns;      // pragma only, as is `pragma`
    char             *pragma;
    bool              block;   // a pragma used as `begin` ... `end`
    char             *fn_name; // comptime function that runs the case
    char             *pattern; // text after the name; NULL: a cursor case
    struct SyntaxPattern *compiled; // of `pattern`, once the pass starts
    Token            *def_tok;
    Token            *after; // NULL: from `first`
    Token            *first; // the input's own first token, past injected ones
    int               input;
    bool              seen;
    bool              reader; // `name`...``, not a syntax macro case
    struct SyntaxReg *next;   // registration order
} SyntaxReg;

// The input of a registration made in a REPL session. It applies to every
// later session unit, whose inputs are below it (-2 - unit).
#define CC_SESSION_INPUT (-1)

static inline bool cc_syntax_reg_applies(const SyntaxReg *r, int input) {
    return r->input == input ||
           (r->input == CC_SESSION_INPUT && input < CC_SESSION_INPUT);
}

typedef enum { PRAGMA_LINE, PRAGMA_BEGIN, PRAGMA_END } PragmaEdge;

typedef struct PragmaUse {
    SyntaxReg    *reg;
    PragmaEdge    edge;
    struct Token *args; // the rest of the line, ending in an EOF
} PragmaUse;

// A pragma that matched nothing; an error if its namespace gains a handler.
typedef struct PragmaMiss {
    struct Token      *tok; // the namespace
    int                input;
    struct PragmaMiss *next;
} PragmaMiss;

// A place the parser hands to comptime: it cannot resolve the construct itself.
// Core knows only this table; the comptime engine installs the handler.
typedef enum ParseSiteKind {
    SITE_CONST_EXPR,   // node: expression needing a constant -> expanded
    SITE_EAGER_EXPAND, // node: one macro call -> expanded
    SITE_ATTR,         // fn, tok, target, args, argc: run an attribute handler
    SITE_RESOLVE_TYPENAME, // tok: undeclared typedef name -> splice, retry
    SITE_RESOLVE_TAG,      // tok: undeclared struct/union/enum tag
    SITE_RESOLVE_VAR,      // tok: undeclared variable or function
    SITE_MEMBER_CALL,      // hook, node (receiver lvalue), args, argc -> call
    SITE_NOTE_SIGNATURE, // name, ty, file: a `__builtin_*` prototype was parsed
    SITE_NOTE_HANDLE,    // ptr, handle_kind: a Type or Obj reflect_name took
} ParseSiteKind;

typedef struct ParseSite {
    ParseSiteKind kind;
    Token        *tok;    // the construct, for diagnostics
    Node         *node;   // in: operand or receiver; out: replacement
    Node         *args;   // argument chain, argc entries
    int           argc;
    MacroFn      *fn;     // SITE_ATTR: handler
    AttrTarget   *target; // SITE_ATTR: what the attribute is on
    Obj          *hook;   // SITE_MEMBER_CALL: registered hook function
    bool          done;   // out: handled (resolvers: spliced, retry the lookup)
    const char   *name;   // SITE_NOTE_SIGNATURE: function name
    const Type   *ty;     // SITE_NOTE_SIGNATURE: its function type
    const char   *file;   // SITE_NOTE_SIGNATURE: the declaring file
    const void   *ptr;    // SITE_NOTE_HANDLE: the compiler object
    int           handle_kind; // SITE_NOTE_HANDLE: a CC_H_* kind
} ParseSite;

// A comptime function registered for calls of a name that is no member of the
// struct or union `ty` (the root of its origin chain).
typedef struct MemberHook {
    Type       *ty;
    const char *name;
    Obj        *fn;
} MemberHook;

typedef void (*ParseSiteFn)(VirtualMachine *vm, ParseSite *site);
extern ParseSiteFn cc_parse_site_default; // installed by the comptime engine

// What the VM asks of the comptime engine while comptime code runs. A NULL
// table leaves the VM with no comptime; the engine installs one, as it does
// the ParseSiteFn.
typedef struct ComptimeVmHooks {
    void (*registry_init)(VirtualMachine *vm); // cc_init
    void (*registry_free)(VirtualMachine *vm); // cc_destroy
    // Bytes left from `p` in host memory comptime code may touch, or 0.
    size_t (*host_range_left)(const void *p, bool write);
    // free/realloc of a host pointer: false unless the engine handed it out.
    bool (*host_ptr_take)(VirtualMachine *vm, void *p);
    void (*host_ptr_add)(VirtualMachine *vm, void *p);
    // A host data object (`stdout`) loaded at comptime.
    void *(*host_data)(VirtualMachine *vm, const char *name, void *addr,
                       size_t size);
    // Stops compilation when comptime may not call or load `name`.
    void (*enforce)(VirtualMachine *vm, const char *name);
    // True for a function of the comptime API, which skips the --ffi flags.
    bool (*is_builtin)(const void *func_ptr);
    // Before a native call at comptime: -1 after a diagnostic.
    int (*ffi_check)(VirtualMachine *vm, const void *func_ptr, const char *name,
                     long long *args, int nargs);
    // After a native call returning an integer; may rewrite `*result`.
    void (*ffi_result)(VirtualMachine *vm, const void *func_ptr,
                       const char *name, long long *args, int nargs,
                       long long *result);
} ComptimeVmHooks;
extern const ComptimeVmHooks *cc_comptime_hooks_default;

// Include names the preprocessor does not search for itself (URLs): `claims`
// picks them out (judging a prefix only: the name may run on past the
// operand), `resolve` returns a local file holding the contents, or
// NULL after writing the reason into `why`. Used by #include, #embed,
// __has_include and __has_embed. src/cccc/url_fetch.c installs one.
typedef struct IncludeResolver {
    bool (*claims)(const char *name);
    char *(*resolve)(VirtualMachine *vm, const char *name, char *why,
                     size_t why_len);
} IncludeResolver;
extern const IncludeResolver *cc_include_resolver_default;

// A struct member value captured from a comptime struct variable.
typedef struct ComptimeVarMember {
    char                     *name;
    bool                      is_float;
    int64_t                   int_val;
    double                    float_val;
    struct ComptimeVarMember *next;
} ComptimeVarMember;

// Comparison operator for test attribute assertions (error_count, return).
typedef enum {
    CMP_NONE = 0, // field not specified
    CMP_EQ,       // = or ==
    CMP_NE,       // !=
    CMP_LT,       // <
    CMP_LE,       // <=
    CMP_GT,       // >
    CMP_GE,       // >=
} CmpOp;

// Discriminator for the return= assertion type.
typedef enum {
    RET_NONE = 0, // return= not specified
    RET_INT,      // integer / char / enum (via vm->regs[REG_A0])
    RET_FLOAT,    // float / double (via vm->fregs[FREG_A0])
    RET_STR,      // char* compared with strcmp (pointer via vm->regs[REG_A0])
    RET_STRUCT,   // struct/union: compound literal; field-by-field comparison
    RET_PENDING,  // constant expression awaiting resolution at parse time
} RetKind;

// One expected field value for a RET_STRUCT return assertion.
// Linked list built by parse_test_args; consumed by cc_run_tests.
// `name == NULL` marks a positional entry (used for array-element lists,
// e.g. `.a = {1, 2, 3}`); named entries are matched by designator instead.
typedef struct TestRetField TestRetField;
struct TestRetField {
    char   *name;        // designated field name (e.g. "x"); NULL = positional
    RetKind kind; // RET_INT / RET_FLOAT / RET_STR / RET_STRUCT / RET_PENDING
    CmpOp   op; // CMP_EQ or CMP_NE; CMP_NONE for a positional entry (as CMP_EQ)
    union {
        int64_t       i; // RET_INT
        double        f; // RET_FLOAT
        char         *s; // RET_STR — heap-allocated strdup
        TestRetField *sub; // RET_STRUCT — nested struct/union/array child list
        Token        *expr; // RET_PENDING — EOF-terminated expression tokens
    } val;
    Token        *name_tok; // the designator's name token; NULL = positional
    Token        *type_tok; // RET_STRUCT: `(TYPE){...}` type start, else NULL
    TestRetField *next;
};

// Recursively frees a TestRetField list (including nested `val.sub` chains).
// Single shared implementation -- called from both the parser's error-recovery
// path (src/core/preprocess.c) and TestFnRecord teardown (src/core/vm.c).
void cc_free_ret_fields(TestRetField *f);

// True when any field of the list (or a nested child list) is still
// RET_PENDING.
bool ret_fields_pending(const TestRetField *f);

// Output bundle for cc_parse_test_flags(). Holds the full delta to apply when
// lazily recompiling for a per-test flags= attribute.
typedef struct {
    uint32_t or_bits;            // CCCCFlags bits to force on
    uint32_t set_mask;           // CCCCFlags bits explicitly named (on or off)
    uint64_t warn_or;            // CCCCWarning bits to enable
    uint64_t warn_mask;          // CCCCWarning bits explicitly named
    uint64_t warn_errors_or;     // warning_errors bits to enable
    uint64_t warn_errors_mask;   // warning_errors bits explicitly named
    bool     warn_as_errors;     // true if -Werror (global) was given
    bool     warn_as_errors_set; // true if any -Werror variant was present
    char   **ffi_allow;          // names to add to allow-list (heap-allocated)
    int      ffi_allow_count;    // number of entries in ffi_allow
} CcTestFlagsDelta;

// A test function registered via [[cccc::test]].
typedef struct TestFnRecord TestFnRecord;
struct TestFnRecord {
    char *name;        // C function name (used for address lookup)
    char
        *display_name; // human-readable name from name = "..."; NULL = use name
    char *suite;       // NULL if no suite assigned
    char *error_pat;   // expected error substring; NULL = normal test
    bool  error_pat_negate; // true = error must NOT contain error_pat
    int   neg_passed;       // 1=passed, 0=no error produced, -1=wrong error
    char  neg_actual[256];  // first actual error for failure diagnostics
    long  timeout_ms; // per-test timeout in ms (0 = use global --test-timeout)
    bool
        expect_compile_error; // true = any compile error passes the test (#615)
    int expect_errors;        // operand for error_count assertion (0 if unset)
    CmpOp
        error_count_op; // CMP_NONE = not set; otherwise the comparison operator
    RetKind ret_kind;   // RET_NONE = no return assertion
    CmpOp   ret_op;     // comparison operator for return (default CMP_EQ)
    union {
        int64_t ret_int;   // for RET_INT
        double  ret_float; // for RET_FLOAT
        char   *ret_str;   // for RET_STR
        TestRetField
            *ret_fields;   // for RET_STRUCT (linked list of expected fields)
    } ret_expect;
    char
        *ret_struct_text; // raw source span of compound literal (for error msg)
    Token *ret_expr;      // RET_PENDING: EOF-terminated expression tokens
    Token *ret_lit_tok;   // RET_STRUCT: first token of the compound literal
    Token *ret_type_tok;  // RET_STRUCT: `struct`/`union` or typedef name
    double ret_epsilon;   // 0.0 = use default 1e-9; set by return_epsilon=
    int expect_exit_code; // -1 = disabled; >=0 = expected shell-convention exit
                          // code
    // Per-test flags (from flags = "..." in [[cccc::test(flags = "...")]])
    char *test_flags; // raw flags string for display; NULL = no per-test flags
    uint32_t test_flags_or;   // bits to force on when compiling this test
    uint32_t test_flags_mask; // which bits the string explicitly controls (on
                              // or off)
    // Per-test warning delta (#612)
    uint64_t test_warn_or;            // CCCCWarning bits to enable
    uint64_t test_warn_mask;          // CCCCWarning bits explicitly named
    uint64_t test_warn_errors_or;     // warning_errors bits to enable
    uint64_t test_warn_errors_mask;   // warning_errors bits explicitly named
    bool     test_warn_as_errors;     // -Werror (global) given
    bool     test_warn_as_errors_set; // any -Werror variant present
    // Per-test ffi-allow list
    char **test_ffi_allow;       // NULL or names to allow; heap-allocated
    int    test_ffi_allow_count; // number of entries
    // Per-test output assertions (#614)
    char *expect_stderr; // POSIX ERE; test FAILS if stderr does not match
    char *reject_stderr; // POSIX ERE; test FAILS if stderr matches
    char *expect_stdout; // POSIX ERE; test FAILS if stdout does not match
    char *reject_stdout; // POSIX ERE; test FAILS if stdout matches
    TestFnRecord *next;
};

// A setup or teardown function registered via [[cccc::test_setup]] /
// [[cccc::test_teardown]].
typedef struct TestSetupRecord TestSetupRecord;
struct TestSetupRecord {
    char *fn_name;     // C function name (address lookup in prog)
    char *name_pat;    // NULL = all tests; fnmatch glob on test display name
    char *suite;       // NULL = all suites; exact suite name to match
    bool  once;        // run once at suite boundary (suite) or first/last match
                       // (name_pat)
    bool  once_fired;  // true after the once-hook has been executed
    bool  is_teardown; // false = setup, true = teardown
    bool
        inherit; // if true, hook applies to sub-suites via suite_matches (#515)
    TestSetupRecord *next;
};

// A build-entry function registered via [[cccc::build]]. Only the C function
// name is recorded; the --build runner resolves and invokes it by address.
typedef struct BuildFnRecord BuildFnRecord;
struct BuildFnRecord {
    char          *name; // C function name (used for address lookup)
    BuildFnRecord *next;
};

// A bodyless `[[cccc::comptime]] ret name(params);` declaration (#884).
// Forward declarations are unnecessary -- compile_macro_program already
// emits prototypes for every captured comptime function before any
// definition, so mutual recursion between comptime functions works without
// one. The declaration itself is a no-op; this only exists so that a name
// declared but never captured with an attributed definition can be
// diagnosed instead of silently ignored.
typedef struct ComptimeDeclRecord ComptimeDeclRecord;
struct ComptimeDeclRecord {
    char               *name;
    Token              *tok; // Declaration site, for the "never defined" error
    ComptimeDeclRecord *next;
};

// #1098: a file-scope `_Static_assert`/`static_assert` -- unlike the
// block-scope one (Node.static_assert_cond), static_assert_decl() has no
// Node of its own to stash onto at file scope (parse_file_scope_decls()
// just skips its tokens), so this list is where it survives instead.
// The serializer re-emits it for the host compiler to re-check when the
// condition folds a host-owned layout (type_layout_is_host_owned()) and
// `tok` is from a command-line input file -- see
// serialize_static_assert()/expr_has_host_owned_layout().
typedef struct StaticAssertRecord StaticAssertRecord;
struct StaticAssertRecord {
    Node               *cond;
    char               *msg;
    int                 msg_len;
    Token              *tok; // Declaration site, for the provenance gate
    StaticAssertRecord *next;
};

// A file-scope `asm("...");` (basic asm outside any function). It has no Node
// to hang off, so it lives on Compiler::file_asms in source order for the
// serializer to re-emit verbatim for the host compiler.
typedef struct FileAsmRecord FileAsmRecord;
struct FileAsmRecord {
    char          *text;
    FileAsmRecord *next;
};

// A factory function registered via [[cccc::build_target]] (or with
// kind=native). When --build-target=NAME matches a factory name the runner
// calls the factory directly (skipping build_main) and builds its returned
// target.
typedef struct BuildTargetFnRecord BuildTargetFnRecord;
struct BuildTargetFnRecord {
    char                *name; // C function name
    char                *kind; // "native" (default) or "bytecode" (#545)
    BuildTargetFnRecord *next;
};

// Test output format selector.
typedef enum {
    TEST_FORMAT_TAP,   // TAP version 13 (default)
    TEST_FORMAT_PLAIN, // Human-readable plain text
    TEST_FORMAT_JSON,  // JSON machine-readable output
} CcTestFormat;

// Options controlling which tests are run and how output is formatted.
typedef struct {
    const char *test_glob;    // --test=GLOB pattern, or NULL to run all
    const char *suite_filter; // --test-suite=NAME, or NULL to run all suites
    bool        list_only;    // --list-tests: enumerate without running
    bool        fail_fast;    // --fail-fast: stop after first failure
    int test_timeout; // --test-timeout=N: per-test timeout in seconds (0=off)
    CcTestFormat format; // --test-format=tap|plain|json
} CcTestOptions;

// A variable or struct instance declared with #pragma comptime.
// Values are read from the macro VM's data segment after compilation and
// cached here so macro FFI callbacks can return them without VM access.
typedef struct ComptimeVar {
    char  *name;        // Variable name
    Token *decl_tokens; // Full declaration tokens (included in macro program)
    bool   is_struct;   // True if the top-level type is a struct/union
    bool is_evaluated; // True after values have been read from the data segment
    bool is_float;     // True for float/double scalar types
    int64_t int_val;   // Scalar integer value (or 0 for structs)
    double  float_val; // Scalar float/double value
    Obj    *ptr_obj;   // Parent-side shadow object for GetComptimePtr
    bool    keep_value; // A reload keeps the live storage and value
    ComptimeVarMember
        *members;       // Per-field values for struct vars (NULL for scalars)
    struct ComptimeVar *next;
} ComptimeVar;

/*!
 @brief Represents a parser block scope. Two kinds of block scopes are
           used: one for variables/typedefs and another for tags.
*/
/*!
 @brief Linked list node for variable/typedef scope entries.
 @details EVERY field of VarScope (parse_internal.h) must appear here, in the
          same order, as a leading prefix -- push_scope() (parse_core.c)
          allocates a VarScopeNode and every caller (parse_types.c,
          reflection.c) casts the returned pointer to VarScope* and writes
          through it. #1095 (found while investigating #1155) added
          enum_layout_ty/enum_layout_is_align to the end of VarScope without
          adding them here, so they silently aliased this struct's own
          name/name_len fields -- writing an enumerator's layout provenance
          clobbered the *next* enumerator's own name pointer/length (or, from
          the other direction, EnumAddConstant's name/name_len writes were
          read back as a bogus Type* and bool), corrupting scope lookups on
          the VM path and segfaulting the a native build serializer when it
          dereferenced the forged Type*. A `static_assert` in parse_core.c
          pins this invariant so it can't drift again silently.
*/
typedef struct VarScopeNode {
    // VarScope fields (must come first for casting; keep in exact sync)
    Obj    *var;      /**< Pointer to variable object (if variable). */
    Type   *type_def; /**< Pointer to typedef type (if typedef). */
    Type   *enum_ty;  /**< Pointer to enum type (if enum constant). */
    int64_t enum_val; /**< Enum constant value (int64_t to support C23 wide
                         underlying types). */
    bool  is_deprecated;
    char *deprecated_msg;
    // #1095/#1155: mirrors VarScope.enum_layout_ty/enum_layout_is_align
    // exactly -- see this struct's own doc comment above.
    Type    *enum_layout_ty;
    LayoutOp enum_layout_is_align;
    Type    *fn_ty; /**< Block-scope function declaration's own type (NULL means
                       var->ty). */
    // Additional fields for linked list
    char                *name;     /**< Variable or typedef name. */
    int                  name_len; /**< Length of name. */
    struct VarScopeNode *next;     /**< Pointer to next node in list. */
} VarScopeNode;

/*!
 @brief Linked list node for struct/union/enum tag scope entries.
*/
typedef struct TagScopeNode {
    char                *name;     /**< Tag name. */
    int                  name_len; /**< Length of name. */
    Type                *ty;       /**< Pointer to tagged type. */
    struct TagScopeNode *next;     /**< Pointer to next node in list. */
} TagScopeNode;

struct Scope {
    struct Scope *next;
    // C has two block scopes; one is for variables/typedefs and
    // the other is for struct/union/enum tags.
    VarScopeNode *vars; // Linked list (kept for relfection.c iteration)
    TagScopeNode *tags; // Linked list (kept for relfection.c iteration)
    HashMap var_map;    // O(1) name lookup; NULL buckets = use linear fallback
    HashMap tag_map;
    struct Scope *owned_next; // Compiler.all_scopes chain; see new_scope()
    struct OperatorDef *operators; // file scopes only; parse_operator.c
    bool holds_params; // a function body's scope shares these names
};

/*!
 @brief Tracks labels used for goto and labeled statements and their
           defined addresses in the generated text segment.
*/
typedef struct LabelEntry {
    char *name;         // Label name (for named labels)
    char *unique_label; // Unique label identifier (for break/continue)
    Pc    address;      // Instruction index where label is defined
} LabelEntry;

/*!
 @brief Records a forward jump (JMP) that must be patched once the
           destination label is defined.
*/
typedef struct GotoPatch {
    char *name;         // Label name to jump to
    char *unique_label; // Or unique label identifier
    Pc    location;     // Instruction index of JMP target operand
} GotoPatch;

typedef struct VirtualMachine VirtualMachine;

/* Per-signal action slot for VM-managed signal handling */
#define CCCC_NSIG 32

typedef struct {
    int       action;     /* 0=DFL, 1=IGN, 2=VM handler */
    long long handler_fn; /* VM function pointer when action==2 */
    /* sa_mask/sa_flags (#738): populated and round-tripped through oact by
       sigaction() (signal.c) for guest struct-field fidelity, mostly NOT
       enforced at the OS level -- cccc_set_guest_signal_action only ever
       installs a fixed handler/ignore/default disposition (same as
       signal()/VSIGNAL), so SA_RESTART/SA_NODEFER/SA_RESETHAND etc. are
       stored but inert. signal()/raise() (VSIGNAL/VRAISE, ops.c) leave
       these at 0. SA_SIGINFO (#745) is the one exception: both the
       dispatch loop's pending-signal poll (vm.c) and op_VRAISE_fn (ops.c)
       check it and, when set, deliver via the three-argument
       sa_sigaction(int, siginfo_t *, void *) form instead of sa_handler,
       and cccc_set_guest_signal_action installs the matching host-level
       SA_SIGINFO handler for action==2. */
    unsigned int sa_mask;
    int          sa_flags;
} SigSlot;

/* #787: sa_mask/SA_NODEFER/SA_RESETHAND enforcement needs to notice when a
   VM-managed signal handler *returns*, so the blocked-signal mask it
   installed on entry can be restored -- there is no bytecode-level "handler
   return" hook, so this is detected by watermarking vm->sp at the moment
   the handler is entered (right after its return address is pushed) and
   comparing against the live vm->sp on each dispatch-loop poll: once sp has
   risen back above the watermark, the handler's RET has executed and the
   frame is popped. This is robust to a handler longjmp()ing out (the
   watermark comparison doesn't care how sp got back above it) and needs no
   new opcode, so it doesn't perturb the text segment or .c4 round-trip. */
#define CCCC_SIG_FRAME_MAX 8

/* #877: async delivery (the dispatch loop's pending-signal poll and
   SIGEV_THREAD poll, src/core/vm.c) can land between ANY two bytecode
   instructions, not just at a call boundary -- unlike a real hardware
   interrupt, it wrote straight into REG_A0 (an ordinary caller-saved
   general-purpose register, live across many instructions, e.g. inside a
   loop body) with no save/restore, corrupting whatever the interrupted
   code had there. Fixed by giving each async SigFrame a snapshot of the
   full register file, taken at delivery and restored when the handler
   genuinely returns (see save_slot/saved_pc below and
   cccc_signal_poll_handler_returns in src/stdlib/signal.c). Synchronous
   delivery (raise()/VRAISE, op_VRAISE_fn in ops.c) doesn't need this --
   it runs at a call boundary, where the normal caller-saved ABI already
   protects the caller. */
typedef struct {
    int          sig;
    unsigned int saved_blocked;
    long long   *sp_at_entry;
    Pc           saved_pc; /* async only: pc to compare against on return, so a
                               longjmp() out of the handler (which also changes pc,
                               but not back to this exact value) doesn't trigger a
                               register restore over the jmp_buf's own REG_A0 */
    int save_slot; /* index into vm->async_reg_saves, or -1 if this frame
                       carries no register snapshot (sync delivery, or the
                       save-area allocation failed) */
} SigFrame;

/* The floating-point register file is a flat double. The frontend already
 * emits type-specific opcodes (FADD3 vs FADD3_F32, FLDR vs FLDR_F32), so the
 * register itself does not need to carry a precision tag. A `float` value is
 * stored as the double that results from rounding to float precision and then
 * widening (which is exact), so reading any register as a double is correct
 * with no per-access branch; the F32 opcodes round their result through
 * `(float)` before the (exact) widening store. */
typedef struct {
    double f64;
} FReg;

/* #877: one slot's worth of register-file snapshot for async signal/
   SIGEV_THREAD delivery (see the SigFrame comment above). 32 matches
   NUM_REGS (src/internal.h) -- duplicated as a literal here the same way
   VirtualMachine::regs[32]/fregs[32] already are, since
   internal.h includes this header rather than the reverse. The array of
   CCCC_SIG_FRAME_MAX slots is lazily malloc'd on a VM's first async
   delivery (VirtualMachine is stack-allocated in main.c/fuzzing.c -- a
   program that never takes a signal shouldn't pay for it) and freed at VM
   teardown. */
typedef struct {
    long long regs[32];
    FReg      fregs[32];
} AsyncRegSave;

/*!
 @brief Callback invoked when an `asm("...")` statement is encountered
           during code generation.
 @param vm The VM/compiler instance.
 @param asm_str The asm string literal content.
 @param user_data User-provided context pointer (set via cc_set_asm_callback).
 @details The callback may emit custom bytecode into the VM's text
             segment, perform logging, or otherwise handle the asm string.
*/
typedef void (*AsmCallback)(VirtualMachine *vm, const char *asm_str,
                            void *user_data);

/*!
 @brief Represents a registered foreign (native C) function callable from VM
 code.
*/
// What the FFI policy makes of a callee, kept for the address it was worked
// out for: a new address (re-registration, dlsym) works it out again.
typedef struct FfiVerdict {
    const void *for_ptr;
    int         kind; // FfiCalleeKind
} FfiVerdict;

typedef struct ForeignFunc {
    char *name;   /**< Function name (for lookup during compilation). */
    size_t
        name_len; // strlen(name), cached to avoid O(n) strlen per lookup (#164)
    void *func_ptr;     /**< Pointer to the native C function. */
    int   num_args;     /**< Number of arguments the function expects (total for
                           non-variadic, fixed args for variadic). */
    int returns_double; /**< True if function returns double, false if returns
                           long long. */
    int returns_float;  /**< True if function returns a single-precision float
                           (mutually exclusive with returns_double). */
    int is_variadic; /**< True if function is variadic (accepts ... arguments).
                      */
    int num_fixed_args; /**< For variadic functions: number of fixed args before
                           ... (e.g., printf has 1: format string). */
                        // are variable)
    uint64_t double_arg_mask; // Bitmask indicating which args are doubles (bit
                              // N = arg N)
    int      is_dynamic_placeholder; // 1 for extern declarations awaiting dlsym
    int      is_asm_passthru;        // 1 if generated by --asm-passthru
    int      sig; // 1-based FfiSig index of an extern with by-value slots
    FfiVerdict verdict;
} ForeignFunc;

// How the VM's value in one native call slot reaches the host.
typedef enum {
    FFI_SLOT_PLAIN,   // by the call's masks
    FFI_SLOT_ADDR,    // the VM holds the value's address; the host gets a copy
    FFI_SLOT_LDOUBLE, // the VM holds a double; the host's long double
    FFI_SLOT_HALF,    // the host returns a _Float16
    FFI_SLOT_CALLBACK, // a function pointer; a guest function becomes a closure
} FfiSlot;

// The host signature a guest function takes when passed as a callback,
// interned by shape. `reject` names a prototype no closure can carry.
typedef struct FfiCallback {
    ffi_type           *ret;
    ffi_type          **args;
    int                 nargs;
    const char         *reject;
    struct FfiCallback *next;
} FfiCallback;

extern ffi_type cc_ffi_int128_type; // an __int128 argument or return

// The slots of one native call whose host ABI differs from the VM's. `ret` and
// `args[i]` are NULL for plain slots; `reject` names a shape that cannot cross
// the boundary.
typedef struct {
    ffi_type     *ret;
    ffi_type    **args;
    unsigned char ret_kind;
    unsigned char *arg_kinds;
    int           nargs;
    bool          int128_args; // an argument is an __int128 (see ffi_cif_cache.c)
    const char   *reject;
    FfiCallback **callbacks; // per argument, set for FFI_SLOT_CALLBACK; or NULL
} FfiSig;

// Open-addressing table of prepared cifs (ffi_cif_cache.c).
typedef struct FfiCifSlot FfiCifSlot;
typedef struct {
    FfiCifSlot *slots;
    int         capacity; // a power of two, or 0
    int         count;
} FfiCifCache;

// A host object an undefined `extern` global binds to (cc_register_cdata).
typedef struct {
    char  *name;
    size_t name_len;
    void  *addr;
    size_t size;
    void  *init; // owned slots: value restored at each run start, else NULL
    bool   placeholder; // extern from a -l library: addr is set by dlsym
    bool   referenced;  // codegen bound a use to this placeholder
} HostData;

// A static initialiser slot holding the address of a placeholder HostData.
typedef struct {
    int       cdata;
    long long slot;
    long long addend;
    bool      tls;
} HostDataReloc;

typedef struct DynamicLibrary {
    void *handle;
    char *path;
    int   token;
    int   live_symbol_count;
    int   is_closed;
} DynamicLibrary;

typedef struct DynamicSymbol {
    void *func_ptr;
    char *name;
    int   token;
    int   library_index;
    int   is_live;
    FfiVerdict verdict;
} DynamicSymbol;

/*!
 @brief Kind of storage a VM heap block backs.
 @details
 ALLOC_KIND_USER is the default (MALC/REALC/aligned_alloc/... -- ordinary
 user-visible heap memory). ALLOC_KIND_FRAME, ALLOC_KIND_ALLOCA, and
 ALLOC_KIND_BLOCK_BOX all originate from ALCA-family opcodes rather than
 MALC and are excluded from the leak-detection AllocRecord list (#979)
 since none of them is ever meant to be user-freed, but they are NOT
 interchangeable:
   - ALLOC_KIND_FRAME is a VLA's alloca-backed storage. Its lifetime ends
     at the end of the *block* that declared it (C11 6.8.3), so #981's
     reclamation sweeps it at both block exit (HREL) and frame exit
     (LEV3).
   - ALLOC_KIND_ALLOCA is a bare `__builtin_alloca` call's storage. Unlike
     a VLA, its lifetime extends to the end of the *function*, not the
     block it was called in -- C practice (and every mainstream compiler)
     treats it as frame-scoped, so #981's reclamation sweeps it only at
     frame exit (LEV3), never at a block's HREL. Before this split, both
     shared ALLOC_KIND_FRAME; sweeping that kind at block exit would have
     reclaimed a still-live alloca'd block stashed past the end of its
     enclosing block, a real miscompile rather than a missed optimization.
   - ALLOC_KIND_BLOCK_BOX is a `__block` variable's heap box (backed by
     ALCB), which `Block_copy` is expected to let legitimately outlive its
     declaring frame -- #981's reclamation must never sweep it, at either
     block or frame exit.
 Splitting what used to be a single `is_internal` bool into this enum is
 the prerequisite #981 itself names for adding any reclamation logic at
 all.
*/
typedef enum {
    ALLOC_KIND_USER = 0, /**< Ordinary user-visible allocation (malloc & co). */
    ALLOC_KIND_FRAME = 1,     /**< VLA backing storage (ALCA); block-scoped --
                                 reclaimed at HREL and LEV3. */
    ALLOC_KIND_BLOCK_BOX = 2, /**< __block variable's heap box (ALCB); may
                                 outlive its frame -- never reclaimed. */
    ALLOC_KIND_ALLOCA = 3,    /**< Bare __builtin_alloca storage (ALCA);
                                 frame-scoped -- reclaimed at LEV3 only. */
} AllocKind;

/*! @brief The VM heap allocator (src/core/heap_alloc.c). */
typedef struct HeapAlloc HeapAlloc;

/*! @brief Declaration-level record of one stack variable (--safety=stack). */
typedef struct StackVarMeta {
    char     *name;
    long long bp;     /**< bp of the most recent activation. */
    long long offset; /**< Offset from bp. */
    int       scope_id;
    int       is_alive;
    int       initialized;
    long long read_count;
    long long write_count;
} StackVarMeta;

/*! @brief The variables declared in one scope, activated by SCOPEIN. */
typedef struct {
    StackVarMeta **v;
    int            count;
    int            capacity;
} ScopeVars;

/*! @brief One live frame's epoch: the dangling-pointer detector's frame identity. */
typedef struct {
    long long         **bps;    // bp of each frame that pushed an epoch
    unsigned long long *epochs; // parallel: the epoch it was given
    int                 count;
    int                 capacity;
} FrameEpochs;

/*! @brief CFI shadow call stack: the return address each frame entered with. */
typedef struct {
    long long **bps;  // bp of each frame, innermost last
    long long  *rets; // parallel: its return address at entry
    int         count;
    int         capacity;
} ShadowStack;

/*! @brief Stack address ranges tagged by STKTAG, kept after their frame dies. */
typedef struct {
    struct {
        long long          lo, hi; // [lo, hi)
        unsigned long long epoch;
    }  *iv;
    int count;
    int capacity;
} StackIntervals;

/*!
 @brief Tracks pointer provenance (origin) for validation.
*/
typedef struct ProvenanceInfo {
    int       origin_type; /**< Type of origin: 0=HEAP, 1=STACK, 2=GLOBAL. */
    long long base;        /**< Base address of the original object. */
    size_t    size;        /**< Size of the original object. */
} ProvenanceInfo;

/*!
 @brief Maps bytecode offsets to source file locations for debugger support.
*/
typedef struct SourceMap {
    long long pc_offset; /**< Offset in text segment (bytecode) where this
                            mapping applies. */
    File *file;          /**< Source file containing this code. */
    int   line_no;       /**< Line number in source file. */
    int   col_no;        // Column number (1-based)
    int   end_col_no;    // End column number (1-based)
} SourceMap;

/*!
 @brief Secondary index keyed by (file, line_no) for O(log n) breakpoint
 lookups.
*/
typedef struct SourceIndex {
    File *file;     /**< Source file. */
    int   line_no;  /**< Line number in source. */
    Pc    first_pc; /**< First bytecode PC offset for this source location. */
} SourceIndex;

/*!
 @brief Represents a variable's debug information for expression evaluation.
*/
typedef struct DebugSymbol {
    char     *name;   /**< Variable name (for lookup). */
    long long offset; /**< Offset from BP (negative for locals) or address in
                         data segment (globals). */
    Type *ty;         /**< Type of the variable. */
    int is_local; /**< True if local variable (BP-relative), false if global. */
    int scope_depth; /**< Scope depth (for handling shadowing). */
    Obj *owner_fn;   // Owning function for locals, NULL for globals
    int  align_log;  /**< Local's address is rounded up to 8<<align_log (0 = no
                        rounding, #1137). */
} DebugSymbol;

typedef struct TypeNameRecord {
    Type *ty;
    char *name;
    int   name_len;
    Obj  *owner_fn;
    bool  is_tag;
    // #891: provenance, used by cc_serialize_program's !generated_only path
    // (a native build, -m without --lowered) to avoid re-emitting a definition
    // the consumer's own #include already provides -- e.g. `typedef void FILE;`
    // alongside an auto-captured `#include <stdio.h>` colliding with the
    // real system stdio.h's `struct __sFILE`. from_include is true when the
    // declaring token's file is not the primary source file (so it came
    // from some #include, whether CCCC's own polyfill or a project header).
    // always_emit overrides from_include for comptime/reflection-synthesized
    // records (src/cccc/reflection.c), which have no primary-file token to check
    // and must never be silently dropped from generated output.
    bool from_include;
    bool always_emit;
    bool in_system_header; // declared in a `<...>`-included header
    // #953: the declaring token's resolved file path (NULL when there is no
    // token, i.e. always_emit records). Lets cc_serialize_program's
    // generated_only path (--lowered) tell a from_include type whose
    // header was actually auto-captured into the output (safe to skip
    // re-deriving) apart from one reached only via a never-captured
    // include inside a comptime block, which has
    // nothing else to supply its definition.
    const char *file_path;
    // #1010: true only for a tag record created at a struct/union/enum
    // *definition* (install_tag_definition's two record_type_name call
    // sites, src/core/parse_types.c) -- never for a forward-declaration's
    // push_tag_scope record. record_type_name() prepends, so with more than
    // one command-line input file a later TU's own forward declaration of
    // an already-completed tag (from re-parsing a shared header, #1001's
    // per-TU preprocessor isolation) can end up ahead of the completing
    // record in scan order; same_type_or_origin() also deliberately treats
    // a tagged incomplete aggregate as equal to the tagged complete one
    // (src/core/serialize_type.c), so a naive first-match scan could pick the
    // forward-declaration's from_include=true record and wrongly suppress
    // the only definition available. serialize_type.c's
    // find_tag_name_for_provenance() prefers a defines_type record over a
    // merely-first one.
    bool                   defines_type;
    struct TypeNameRecord *next;
} TypeNameRecord;

/*!
 @brief Represents a data breakpoint that triggers on memory access.
*/
#ifndef MAX_WATCHPOINTS
#define MAX_WATCHPOINTS 64
#endif

// Watchpoint type flags
#define WATCH_READ   (1 << 0) // Trigger on reads
#define WATCH_WRITE  (1 << 1) // Trigger on writes
#define WATCH_CHANGE (1 << 2) // Only trigger if value actually changes

typedef struct Watchpoint {
    void     *address;        /**< Memory address being watched. */
    int       size;           /**< Size of watched region in bytes. */
    int       type; /**< Type flags: WATCH_READ | WATCH_WRITE | WATCH_CHANGE. */
    long long old_value; /**< Last known value (for change detection). */
    char     *expr;      /**< Original expression string (for display). */
    int       enabled;   /**< Whether this watchpoint is currently active. */
    int hit_count; /**< Number of times this watchpoint has been triggered. */
} Watchpoint;

/*!
 @brief Represents a debugger breakpoint at a specific program counter
 location.
*/
#ifndef MAX_BREAKPOINTS
#define MAX_BREAKPOINTS 256
#endif

typedef struct Breakpoint {
    Pc    pc;      /**< Program counter address where the breakpoint is set. */
    int   enabled; /**< Whether this breakpoint is currently active. */
    int   hit_count; /**< Number of times this breakpoint has been hit. */
    char *condition; /**< Optional condition expression source (NULL if
                        unconditional). */
    struct Obj
        *cond_fn; /**< Compiled condition wrapper function (NULL until the first
                     hit compiles it, or compilation fails -- see
                     cond_compile_failed). Compiled once per breakpoint (its pc
                     fixes the enclosing function and therefore every local's
                     frame offset) and reused on every later hit; only the live
                     frame pointer varies between hits (ticket 113). */
    bool cond_compile_failed; /**< Set when compiling `condition` failed, so
                                 later hits don't retry and re-print the same
                                 diagnostic every time. */
    struct File *src_file;    /**< `file:line` / `line` breakpoints: the source
                                   location, re-resolved after a function is
                                   redefined. */
    int   src_line;
    char *func; /**< `function` breakpoints: the name, re-resolved after a
                     redefinition. */
} Breakpoint;

/*!
 @brief What one incremental compile (cc_repl_compile_new_marked) appended to
        the VM, so a throw-away wrapper's code and data can be given back.
 @details Start values are taken once the compile is under way; end values and
          the counts only when it finished. See cc_code_release.
*/
/*! @brief A run of reclaimed text words, [start, end). */
typedef struct TextHole {
    Pc start, end;
} TextHole;

/*! @brief A run of reclaimed data bytes, [start, end). */
typedef struct DataHole {
    char *start, *end;
} DataHole;

typedef struct CcCodeMark {
    bool  started, ended;
    bool  text_done, data_done; // already given back (or never to be)
    Pc    text_start, text_end;
    char *data_start, *data_end;
    int   global_labels, global_labels_end;
    File *last_file;
    int   last_line, last_col;
    int   new_fns, new_vars;

    // Compile into a text hole: set hole_start/hole_end (words, end
    // exclusive) before the compile; the rest is kept for the rollback.
    Pc   hole_start, hole_end;
    bool in_hole;
    Pc   saved_top;
    int  saved_source_map;

    // Set by the caller once cc_wrapper_is_confined holds: no address the
    // wrapper made (data, block, label) outlives its run, so all of it may be
    // given back.
    bool confined;

    // Allocate the new globals in a data hole: set before the compile.
    // data_in_hole is set when they were placed there.
    char *data_hole_start, *data_hole_end;
    bool  data_in_hole;
    char *data_first; // the first new global, aligned: the data's packed extent
                      // is [data_first, data_end)
} CcCodeMark;

/*!
 @brief A compiled breakpoint condition shared by the breakpoints that use it.
*/
typedef struct DbgCond {
    char       *text;
    struct Obj *scope_fn;
    struct Obj *wrapper;
    CcCodeMark  mark;
    int         refs;
} DbgCond;

/*!
 @brief Represents a compilation error or warning collected during
 compilation.
*/
typedef struct CompileError {
    struct CompileError
               *next;      /**< Pointer to the next error in the linked list. */
    char       *message;   /**< Formatted error message string. */
    const char *text;      /**< The message alone, without location. */
    const char *filename;  /**< Source file name where the error occurred. */
    int         line_no;   /**< Line number in the source file. */
    int         col_no;    /**< Column number in the source file. */
    int         severity;  /**< 0 for error, 1 for warning, 2 for a note. */
    const char *warn_name; // Warning option name, or NULL for errors
    struct CompileError
        *notes; /**< Comptime expansion backtrace (#966), one CompileError
                    node (severity 2) per frame, innermost first. NULL for
                    an ordinary diagnostic with no generated-code origin. */
} CompileError;

/*!
 @brief Represents a single memory block in an arena allocator.
*/
typedef struct ArenaBlock {
    char *base;              /**< Pointer to the start of the memory block (from
                                mmap/VirtualAlloc). */
    char              *ptr;  /**< Current allocation pointer (bump pointer). */
    size_t             size; /**< Total size of this block in bytes. */
    struct ArenaBlock *next; /**< Pointer to the next block in the chain. */
} ArenaBlock;

/*!
 @brief Arena allocator for fast, bulk memory allocation with single
 deallocation.
 @details Arena allocators use bump-pointer allocation within large memory
             blocks (allocated via mmap/VirtualAlloc). All allocations are
             freed together when the arena is destroyed. Used for parser
             frontend (tokens, AST nodes) which have fire-and-forget lifetime.
*/
typedef struct Arena {
    ArenaBlock *current; /**< Currently active block for allocations. */
    ArenaBlock
        *blocks; /**< Linked list of all allocated blocks (for cleanup). */
    size_t
        default_block_size; /**< Default size for new blocks (typically 1MB). */
} Arena;

/*!
 @brief Encapsulates all debugger state for the CCCC VM.
 @details Contains breakpoints, stepping control, source mapping,
             debug symbols, and watchpoints. Enabled via CCCC_ENABLE_DEBUGGER
 flag.
*/
/*!
 @brief Entry snapshot of one call frame, taken by ENT3 under -g so the
           debugger's `restart` can re-enter the function with its original
           arguments.
 */
typedef struct FrameRecord {
    long long *bp;        /**< The frame's bp (its saved-bp slot). */
    long long  regs[8];   /**< REG_A0..A7 on entry. */
    FReg       fregs[8];  /**< FREG_A0..A7 on entry. */
} FrameRecord;

/*! One thread's frame records, outermost first; bp strictly decreasing. */
typedef struct FrameRecords {
    FrameRecord *v;
    int          len;
    int          cap;
} FrameRecords;

/*! Frame operation scheduled by the debugger, applied at the next dispatch
    safe point. */
typedef enum {
    CC_FRAME_OP_NONE,
    CC_FRAME_OP_RETURN,
    CC_FRAME_OP_RESTART,
} FrameOp;

typedef struct DebuggerState {
    // Breakpoints
    Breakpoint breakpoints[MAX_BREAKPOINTS];
    int        num_breakpoints;
    DbgCond   *conds; // compiled conditions, oldest first
    int        num_conds, conds_cap;

    // Frame control (`restart` / `return`)
    bool         frame_records_on; // ENT3 snapshots frames (explicit -g only)
    FrameRecords frame_records;    // The running thread's; saved with its ExecState
    int          selected_frame;   // Frame the REPL inspects; 0 = innermost
    FrameOp      pending_op;
    long long   *pending_bp;       // Target frame; NULL = paused at its entry
    Pc           pending_entry;    // restart: canonical entry to re-enter
    bool         pending_has_value;
    long long    pending_a0;
    double       pending_fa0;

    // Stepping control
    int        single_step; // Single-step mode (stop after each instruction)
    int        step_over;   // Step over mode (skip function calls)
    int        step_out;    // Step out mode (run until function returns)
    Pc         step_over_return_addr; // Return PC for step over
    long long *step_out_bp;           // Base pointer for step out
    int        debugger_attached;     // Debugger REPL is active
    bool       crash_debug_auto; // Debugger auto-enabled for crash-trapping
                                 // only (not via explicit -g): run
                                 // normally instead of stopping at entry
    volatile sig_atomic_t host_fault_signal; // Terminal native signal, if any

    // Source mapping (bytecode ↔ source lines)
    SourceMap *source_map;          // Array of PC to source location mappings
    int        source_map_count;    // Number of source map entries
    int        source_map_capacity; // Allocated capacity
    File      *last_debug_file;     // Last file during debug info emission
    int        last_debug_line; // Last line number during debug info emission
    int        last_debug_col;  // Last column number during debug info emission

    // Secondary source index for O(log n) line→PC lookups
    SourceIndex *source_index;       // Sorted by (file, line_no)
    int          source_index_count; // Number of entries in source_index
    int source_index_built_for; // source_map_count the index was built from

    // Debug symbols for expression evaluation
    DebugSymbol *debug_symbols;
    int          num_debug_symbols, debug_symbols_cap;

    // Watchpoints (data breakpoints)
    Watchpoint watchpoints[MAX_WATCHPOINTS];
    int        num_watchpoints;

    // Compile-and-run conditional breakpoints (ticket 113): a single global
    // pointer variable, lazily declared once per session, that each compiled
    // condition wrapper dereferences to reach the paused frame's locals. Set
    // to the live vm->bp immediately before each conditional-breakpoint hit
    // runs its cached wrapper -- see debugger_eval_condition in debugger.c.
    struct Obj *dbg_frame_var;
    int         cond_depth; // condition wrappers running; their code stays put
} DebuggerState;

typedef enum {
    DBG_STOP_ENTRY,       // at main, before it runs
    DBG_STOP_BREAKPOINT,  // `index` is the breakpoint
    DBG_STOP_STEP,        // single step, step over or step out finished
    DBG_STOP_WATCH,       // `index`, `access` and `addr` describe the access
    DBG_STOP_TRAP,        // BTRAP, or raise(SIGTRAP) when `signal` is set
    DBG_STOP_FAULT,       // a VM-detected error; `what` names it
    DBG_STOP_HOST_SIGNAL, // `signal` at `addr` in native code; cannot resume
} DbgStopReason;

typedef struct DbgStop {
    DbgStopReason reason;
    int           index;
    int           access; // WATCH_READ or WATCH_WRITE
    int           signal;
    void         *addr;
    const char   *what;
} DbgStop;

// What the VM asks of a debugger UI. A NULL table, or a NULL slot, leaves
// that event unanswered: a stop returns at once and a conditional breakpoint
// never fires. The UI in src/cccc/debugger.c installs one.
typedef struct VmDebugHooks {
    // The program is paused; returns to resume it. May schedule a frame
    // operation (vm->dbg.pending_op).
    void (*stop)(VirtualMachine *vm, const DbgStop *why);
    bool (*condition)(VirtualMachine *vm, Breakpoint *bp);
    // A removed breakpoint's compiled condition, or NULL.
    void (*drop_condition)(VirtualMachine *vm, struct Obj *cond_fn);
    // Runs at a dispatch safe point after cc_request_safe_point.
    void (*safe_point)(VirtualMachine *vm);
} VmDebugHooks;
extern const VmDebugHooks *cc_debug_hooks_default;

#ifndef MAX_CALLS
#define MAX_CALLS 16384
#endif

#ifndef MAX_LABELS
#define MAX_LABELS 256
#endif

#ifndef MAX_SPARSE_CASES
#define MAX_SPARSE_CASES 256
#endif

#define RETURN_BUFFER_POOL_SIZE 8

/*!
 @brief Encapsulates all compiler frontend state: preprocessor, parser, and
 code generator.
 @details Contains state for preprocessing (#include, #define, #if), parsing
 (AST construction, scope management), and code generation (labels, patches,
 FFI). Separated from VM runtime state to clarify the compilation/execution
 boundary.
*/
/*!
 @brief Selected C language standard version.
 @details Used to drive __STDC_VERSION__ and other standard-dependent
 predefined macros. GNU variants (gnu99, gnu11, etc.) are stored separately
 in Compiler.c_std_gnu.
*/
typedef enum {
    CCCC_STD_C89, // C89/C90 / GNU89/GNU90 — __STDC_VERSION__ not defined
    CCCC_STD_C99, // C99  / GNU99  — __STDC_VERSION__ 199901L
    CCCC_STD_C11, // C11  / GNU11  — __STDC_VERSION__ 201112L
    CCCC_STD_C17, // C17/C18 / GNU17/GNU18 — __STDC_VERSION__ 201710L (default)
    CCCC_STD_C23, // C23/C2x / GNU23/GNU2x — __STDC_VERSION__ 202311L
} CStdVersion;

typedef enum { CTX_COMPTIME, CTX_EMIT, CTX_SHARED } ComptimeCtxType;

typedef struct {
    ComptimeCtxType type;
    bool            needs_end; // false = bare whole-file form, true = begin/end
    File           *file;      // for comptime auto-close on file boundary
    Token          *open_tok;  // for unclosed-block diagnostics
} ComptimeCtxEntry;

// One __attribute__((constructor)) / ((destructor)) function, gathered by
// gen() (codegen.c) and run around main() by cc_run() (vm.c).
typedef struct {
    long long code_addr; // Address in text_seg where the function starts
    int       priority;  // CCCC_NO_INIT_PRIORITY unless explicitly given
    int       seq;       // Declaration order, for a stable sort tie-break
} CCCCInitEntry;

typedef struct MemberAlias {
    struct MemberAlias *next;
    char               *name;
} MemberAlias;

// What an input's file-scope calls left behind: the scope their names were
// declared in. The parse of the same input adopts it.
typedef struct PreparseSeed {
    Scope *scope;
} PreparseSeed;

typedef struct Compiler {
    // Preprocessor state
    bool         skip_preprocess; // Skip preprocessing step
    char       **forced_includes; // #include lines ahead of each input;
    int          forced_includes_count; // borrowed
    bool              in_preparse_calls; // file-scope calls are running
    int               runtime_forwards;  // Objs with is_runtime_forward
    bool              in_index_splice;   // a declaration is being spliced in
    HashMap spliced_aggs; // `{` token of an aggregate spliced in -> its Type
    Token  *agg_body;     // `{` of the aggregate struct_union_decl just parsed
    PreparseSeed
        *preparse_seeds;         // one per input; NULL without file-scope calls
    int  preparse_seed_count;
    Scope           *preparse_root; // the scope the seeds sit on
    PreparseSeed    *parse_seed; // for the next runtime parse(), or NULL
    PreparseSeed    *session_seed; // in place of the input's, during a session
                                   // unit's or reload's expansion pass
    int              cur_input;  // input whose calls run or whose text parses
    Scope       *runtime_file_scope;
    Scope       *all_scopes; // every new_scope(), whose maps cc_destroy frees
    HashMap      macros;          // Macro definitions
    MemberAlias *member_aliases;  // see note_member_alias_macro(); survives TUs
    CondIncl    *cond_incl;       // Conditional inclusion stack
    HashMap      pragma_once;     // #pragma once tracking
    HashMap included_headers; // Track included headers for lazy stdlib loading
    HashMap include_guards;   // Header include guard cache (path -> guard name)
    HashMap guard_macros;     // Set of macro names used as include guards

    // Compile-time macro state
    MacroFn            *macro_fns; // Linked list of captured macro functions
    MacroFn *macro_fns_floor; // A reload compares captures only against the
                              // entries newer than this (NULL: all)
    ComptimeDeclRecord *comptime_decls; // Linked list of bodyless
                                        // [[cccc::comptime]] decls (#884)
    StaticAssertRecord *static_asserts; // #1098: file-scope _Static_assert
                                        // records, for native re-emission
    FileAsmRecord      *file_asms; // file-scope asm("..."), in source order
    FileAsmRecord      *file_asms_tail; // append point for file_asms
    ComptimeVar
        *comptime_vars;     // Linked list of [[cccc::comptime]] variable decls
    ComptimeVar  *comptime_vars_floor; // as macro_fns_floor
    TestFnRecord *test_fns; // Linked list of [[cccc::test]] function names
    CcTestFormat  test_format; // --testing=native harness output format
    TestSetupRecord
        *test_setups; // Linked list of [[cccc::test_setup/teardown]] records
    BuildFnRecord
        *build_fns;   // Linked list of [[cccc::build]] entry function names
    BuildTargetFnRecord *
        build_target_fns; // Linked list of [[cccc::build_target]] factory names
    bool  build_mode;     // True when running under --build (no main required)
    bool  testing_mode;  // True when running under --testing (no main required)
    char *current_suite; // Active suite path ("a/b/c") set by nested #pragma
                         // cccc suite begin
    struct SuiteLenEntry {
        size_t prev_len; // strlen(current_suite) before this begin was pushed
        Token *open_tok; // token of the #pragma cccc suite begin (for error
                         // messages)
    }  *suite_len_stack; // Stack entry per open suite begin block
    int suite_stack_len; // Number of currently open suite begin blocks
    int suite_stack_cap; // Allocated capacity of suite_len_stack

    bool in_macro_mode;      // True when compiling/executing a macro function
    bool in_macro_expansion; // True during macro AST expansion pass
    ComptimeCtxEntry *ctx_stack;     // Stack of active comptime/emit contexts
    int               ctx_stack_len; // Number of entries in ctx_stack
    int               ctx_stack_cap; // Allocated capacity of ctx_stack
    bool        macro_fns_compiled;  // True after compile_all_macros has run
    SyntaxReg  *syntax_regs;
    SyntaxReg  *pragma_regs;
    PragmaMiss *pragma_misses;
    bool        pp_records_syntax; // inside cc_preprocess of an input file
    Token      *pp_out_first;      // its output so far, as a definition is read
    Token      *pp_out_last;
    HashMap    *input_macros; // each input's macros after preprocessing it, for
                              // handler output and debugger expressions
    int         input_macro_count;
    struct SyntaxAttempt *syntax_try; // the syntax macro case that is running
    struct Obj *macro_prog;          // The compiled comptime program, kept so a
                                     // live session can regenerate its code
    bool comptime_on_live_stack;     // Run comptime on top of the paused stack
    bool macro_code_stale;           // gen() has overwritten the comptime code
    bool       session_comptime;     // A REPL unit or reload is in progress
    CcCodeMark session_comptime_mark; // Its copy of the comptime code
    // Holds a copy of the hashmap_snapshot taken by compile_macro_program.
    // The snapshot is heap-allocated and must survive a longjmp exit.
    // cc_destroy frees it when has_macro_snapshot is true; normal paths
    // call hashmap_restore and clear the flag before returning.
    bool    has_macro_snapshot;
    HashMap macro_snapshot_backup;
    bool    any_block_type; // Set by block_type(); never cleared
    bool    no_comptime; // --no-comptime: skip entire comptime/macro phase (for
                         // TUs that don't use comptime)
    HashMap *macro_scope_stack;   // Snapshot stack for per-comptime-fn macro
                                  // isolation (#283)
    int      macro_scope_stack_len;
    int      macro_scope_stack_cap;
    // #889: depth counter incremented around the recursive preprocess2() call
    // eval_const_expr makes to evaluate a #if/#elif expression. defined(...)
    // and __has_include(...) splice in synthetic tokens minted via a fresh
    // File* (new_num_token); while evaluating those, comptime/emit block
    // interception must not run its by-pointer File* comparison, or it
    // mistakes the fresh File for "the block's file has ended" and silently
    // auto-closes an open #pragma cccc comptime/emit block.
    int     pp_const_expr_depth;
    HashMap cli_macro_snapshot;     // -D/-U state before the primary file is
                                    // preprocessed; each later translation unit
                                    // starts from it
    bool    has_cli_macro_snapshot; // True once cli_macro_snapshot has been
                                    // initialized
    int     macro_recursion_limit;  // 0 = unlimited, default = 256
    Token  *macro_call_tok;         // Active macro invocation token
    ExpansionFrame
          *expansion_stack;         // Live comptime expansion backtrace (#966);
                            // pushed/popped by execute_macro_fn (src/cccc/macros.c)
    Node **macro_vararg_nodes;     // Active inline macro variadic AST args
    char **macro_vararg_strs;      // Active global macro variadic string args
    int    macro_vararg_count;     // Number of active variadic args
    bool macro_vararg_string_mode; // True when varargs are char* token strings
    Scope *macro_context_scope; // Parser scope produced by compiling the macro
                                // program
    StringArray
        comptime_dropped_globals; // #893: names of initialized globals that the
                                  // demand-driven declaration index (below)
                                  // declined to splice into the comptime
                                  // program (non-constant initializer, or not
                                  // in the primary file); used to give the
                                  // undefined-variable error at parse.c a
                                  // targeted hint instead of a bare message
    // #894: demand-driven declaration index, replacing an earlier eager,
    // file-scoped snapshot. Built once from the preprocessed runtime
    // streams; entries are token ranges, resolved into the comptime program
    // lazily on a lookup miss during the comptime parse (is_typename/
    // find_tag/primary()'s hooks in src/parse.c, calling back into
    // src/cccc/macros.c's cc_comptime_index_* / cc_comptime_resolve_* functions).
    HashMap
        comptime_decl_index; // name (ordinary namespace) -> ComptimeDecl* chain
    HashMap comptime_tag_index; // name (tag namespace: struct/union/enum) ->
                                // ComptimeDecl* chain
    bool    operator_first[256]; // first characters of user operator spellings
    struct OperatorDef *operator_attrs; // parsed, not yet bound to a function
    HashMap comptime_decl_ends; // last token of an indexed decl -> ComptimeDecl*
    bool    has_comptime_decl_index; // True once the index above has been built
    bool    indexing_session; // the index being built is a REPL session's
    // Each REPL unit that succeeded, preprocessed: the session's input, which
    // a comptime rebuild indexes as a build indexes its files.
    Token **session_inputs;
    int     session_input_count, session_input_cap;
    // Runtime functions the comptime program calls whose bodies hold a syntax
    // macro use, each waiting for the expansion walk to reach its end.
    struct ComptimePending *comptime_pending;
                                     // for this compile
    Scope *macro_file_scope; // #894: the comptime program's own file scope, so
                             // a demand-driven splice lands its declaration
                             // there rather than in whatever scope the comptime
                             // parser happens to be in when the miss occurs
    // #894: true for the duration of a demand-driven splice's own reentrant
    // parse (cc_parse_splice_range, src/parse.c) or a Quote()/QuoteN()
    // template parse (quote_core, src/cccc/reflection.c) triggered from comptime
    // *execution* -- i.e. after compile_macro_program already reset
    // in_macro_mode to false. is_typename()/find_tag()/primary()'s splice
    // hooks check (in_macro_mode || comptime_splice_active) so a name
    // referenced only from inside such a reentrant parse can still trigger
    // further splicing. Deliberately NOT folded into in_macro_mode itself:
    // that flag also gates primary()'s macro-vs-ordinary-call dispatch and
    // the #887 stale-global guard, and forcing it broadly during Quote()
    // was found (#894 testing) to wrongly route macro-to-macro calls
    // written inside a Quote() template through the ordinary-call path.
    bool comptime_splice_active;
    Obj *macro_globals; // Globals defined by inline macros (injected into
                        // the final program before codegen)
    bool reload_file_scope_calls; // File-scope calls run by a reload: the live
                                  // Objs they generated earlier may be redone
    EmitEvent *emit_events_head;  // Ordered generated-output events
    EmitEvent *emit_events_tail;
    bool macro_emit_recording;    // True while a macro call records generated
                                  // output

    // #embed directive limits
    size_t embed_limit;      // Soft limit for #embed size (default: 10MB)
    size_t embed_hard_limit; // Secondary warning threshold (default: 50MB)
    bool   embed_hard_error; // If true, exceeding limit is a hard error

    // Warning configuration
    uint64_t warnings;          // Enabled CCCCWarning categories
    uint64_t warning_errors;    // Categories promoted by -Werror=<name>
    uint64_t warning_no_errors; // Categories demoted after global -Werror

    // #pragma GCC diagnostic push/pop stack
    uint64_t *diag_stack_warnings; // saved warnings bitmasks
    uint64_t *diag_stack_werror;   // saved warning_errors bitmasks
    int       diag_stack_depth;    // current stack depth
    int       diag_stack_cap;      // allocated capacity

    // #pragma pack(N)/push/pop stack (#1173). pack_cur is the alignment cap
    // in effect right now (0 = none); pack_stack/pack_stack_names hold saved
    // values for pack(push[, N])/pack(pop), mirroring diag_stack_* above.
    // pack_stack_names[i] is strdup'd (or NULL for an unnamed push) so
    // pack(pop, ident) can find the matching frame by name, as GCC/MSVC do.
    int    pack_cur;
    int   *pack_stack;
    char **pack_stack_names;
    int    pack_stack_depth;
    int    pack_stack_cap;

    // `#pragma GCC visibility push/pop`: the region in effect and the saved
    // ones (CCCC_VIS_*).
    unsigned char  visibility_cur;
    unsigned char *visibility_stack;
    int            visibility_depth;
    int            visibility_cap;

    // `#pragma GCC push_options/pop_options`: the options in effect and the
    // saved ones.
    const PragmaOpt  *gcc_opts_cur;
    const PragmaOpt **gcc_opts_stack;
    int               gcc_opts_depth;
    int               gcc_opts_cap;

    // `#pragma STDC` at file scope, and the body pragmas waiting for the next
    // token. pp_brace_depth is the preprocessor's nesting at the pragma.
    unsigned char  stdc_cur;
    PendingPragma *pending_pragmas;
    int            pp_brace_depth;

    // Diagnostic output format
    bool diagnostic_json; // --json (general JSON output flag)

    const char *builtin_include_dir; // Path of CCCC's own header dir

    // Tokenization state
    File  *current_file; // Input file
    File **input_files;  // A list of all input files
    File *primary_file; // Top-level source file (set in cc_preprocess; used for
                        // auto-emit capture)
    // #1002 (investigation): set of every path passed on the command line as
    // an input .c/.h file, keyed by the exact path string main.c handed to
    // cc_preprocess() (new_file() stores that same string verbatim as
    // File.name, so a straight strcmp-equivalent lookup works). Unlike
    // primary_file -- pinned to the *first* input file only (cc_preprocess,
    // linker.c) -- this covers every command-line input, which is what
    // "was this Obj written in one of the files the user asked to compile,
    // as opposed to a header any of them #included" actually needs to ask
    // (see file_is_command_line_input,
    // src/core/serialize_program.c). Keys are borrowed --
    // main.c's input_files[] strings outlive the VM, so no copy is taken and
    // no separate teardown beyond hashmap_deinit_borrowed is required.
    HashMap command_line_inputs;

    bool    at_bol;    // True if at beginning of line
    bool    has_space; // True if follows a space character
    int     file_no; // Next real-input file index (indexes input_files); was a
                     // function-local static in tokenize_file, which corrupted
                     // input_files across multiple VMs in one process (#181)
    File *commented_files, *commented_tail; // files with line_comments
    int embedded_file_no; // Next embedded/in-memory file counter (negative file
                          // numbers); was a function-local static in
                          // tokenize_string (#181)
    HashMap input_file_slots; // path -> input_files index + 1; a path read
                              // again (a reload) reuses its slot

    // Include graph (--watch): root file realpath -> HashMap* (a set) of the
    // realpaths of the non-system files its preprocessing read.
    HashMap  tu_deps;
    HashMap  tu_inputs;    // command-line input realpath -> its input + 1
    HashMap *dep_set;      // set being filled by the running preprocess
    HashMap *dep_replaced; // set the latest install replaced, for rollback

    // Parser state
    Obj   *locals;    // All local variable instances during parsing
    Obj   *globals;   // Global variables accumulated list
    Obj    error_var; // Error placeholder variable for recovery (per-VM;
                      // was a shared static Obj across all instances, #706).
                      // .name/.ty set in cc_init_parser/parse().
    Scope *scope;     // Current scope
    Obj   *initializing_var;   // Variable being initialized (for const
                               // initialization)
    bool   in_const_gvar_init; // True while parsing a global/static variable's
                               // initializer expression (see gvar_initializer);
                               // forces a nested compound literal to resolve to
                               // an anonymous constant global even when the
                               // literal itself has no storage-class specifier
                               // and lexical scope is not file scope (#720).
    bool   in_bitfield_width;  // True while parsing a bit-field width: a "[["
                               // then starts an attribute, not a subscript.
    struct RangeScope *range;  // Set under a range designator
    Obj   *current_fn;         // Function being parsed
    bool   body_edited;        // A node setter changed the tree a pass is on
    int    proto_params; // >0 while parsing a parameter list (`[*]` is legal)
    PendingMemberAttrs *pending_member_attrs; // FIFO head; tail via _tail
    PendingMemberAttrs *pending_member_attrs_tail;
    PendingParamAttrs  *pending_param_attrs;
    struct Type       **incomplete_copies; // struct/union copies to complete
    int                 incomplete_copies_len, incomplete_copies_cap;
    Token *type_name_candidate; // an identifier shaped like a type name
    Token *substatement_tok;    // start of an if/switch/loop body
    bool                draining_member_attrs;
    int  fn_nesting_depth;  // Current function nesting depth (0 = top-level)
    bool in_type_lookahead; // Parsing a declarator only to classify it
    bool  in_generic_assoc;     // Parsing the type-name of a _Generic
                                // association: a C23 `enum E : T` underlying
                                // type may not be spelled here -- the `:`
                                // belongs to the association (#1223). Consulted
                                // by enum_specifier(); saved/restored around
                                // each association so nested _Generic composes.
    int   dead_code_depth; // >0 while parsing a statically-dead branch (counter
                           // so nesting composes: if(0){ if(1){ f(); } })
    bool  saw_diag_attr;   // true once any error/warning attribute is seen in
                           // this TU; gates all deadness computation so normal
                           // compiles pay no extra overhead
    Node *gotos;           // Goto statements in current function
    Node *labels;          // Labels in current function
    struct DeferredUnusedLabel
        *deferred_unused_labels; // #1255: "unused label" candidates held
                                 // until cc_flush_deferred_unused_labels()
    struct ObjSizeQuery
        *objsize_queries;        // Pending __builtin_object_size(ptr,...)
                          // queries on malloc-tracked pointers in current
    // function; resolved by resolve_objsize_queries (#642)
    char *brk_label;           // Current break jump target
    char *cont_label;          // Current continue jump target
    int   cleanup_scope_depth; // number of active cleanup scopes (blocks with
                               // cleanup vars)
    CleanupChainNode *cur_cleanup_chain; // innermost active cleanup scope
                                         // (ancestry for goto LCA)
    int   cleanup_seq;        // cleanup vars declared so far (Obj.cleanup_seq)
    int   brk_cleanup_depth;  // cleanup_scope_depth when current brk_label was
                              // established
    int   cont_cleanup_depth; // cleanup_scope_depth when current cont_label was
                              // established
    Node *current_switch;     // Switch statement being parsed (NULL if none)
    Obj  *builtin_alloca;     // Builtin alloca function
    Obj  *builtin_strlen;     // Builtin strlen (forwarded to libc)
    Obj  *builtin_strcmp;     // Builtin strcmp (forwarded to libc)
    Obj  *builtin_memset;     // Builtin memset (forwarded to libc, #1144)
    Obj  *builtin_memcpy;     // Builtin memcpy (forwarded to libc, #1144)
    Obj  *builtin_memmove;    // Builtin memmove (forwarded to libc, #1144)
    Obj  *builtin_memcmp;     // Builtin memcmp (forwarded to libc, #1144)
    Obj  *builtin_malloc;     // __builtin_malloc (forwarded to libc)
    Obj  *builtin_bfree;      // __builtin_free (forwarded to libc)
    Obj  *builtin_libm[CCCC_LIBM_BUILTINS]
                      [3];    // __builtin_fabs etc.: [row][d,f,l]
    Obj  *builtin_setjmp;                 // Builtin setjmp function
    Obj  *builtin_longjmp;                // Builtin longjmp function
    Obj  *builtin__setjmp;   // Builtin _setjmp (POSIX alias, same semantics as
                             // setjmp)
    Obj  *builtin__longjmp;  // Builtin _longjmp (POSIX alias, same semantics as
                             // longjmp)
    Obj  *builtin_signal;     // VM-managed signal() registration
    Obj  *builtin_raise;      // VM-managed raise() delivery
    Obj  *builtin_dlopen;     // VM-managed dlopen
    Obj  *builtin_dlsym;      // VM-managed dlsym
    Obj  *builtin_dlclose;    // VM-managed dlclose
    Obj  *builtin_dlerror;    // VM-managed dlerror
    Obj  *builtin_block_copy; // Block_copy() heap-duplication helper
                              // (__cccc_block_copy_impl)
    Obj  *builtin_free; // free() prototype so Block_release always resolves
                        // (#458)
    Obj  *builtin_pc_to_name;   // __builtin_pc_function_name: (void*) -> const
                                // char*
    Obj  *builtin_pc_to_source; // __builtin_pc_source_location: (void*, const
                                // char**, int*) -> int
    TypeNameRecord *type_names; // Persistent typedef/tag declarations for -m

    // Arena allocator for parser frontend (tokens, AST, preprocessor state)
    Arena             parser_arena; // Fast bump-pointer allocator
    Token            *token_free;   // Recycled Tokens the preprocessor dropped
    const TokenState *token_state_cur; // state the last stamped token shares

    StringArray       include_paths;   // Quote include search paths
    HashMap     include_cache;          // Cache for search_include_paths
    StringArray file_buffers; // Track allocated file buffers for cleanup

    // URL include cache (only used when CCCC_HAS_CURL is enabled)
    char   *url_cache_dir; // Directory for caching downloaded headers
    int     url_timeout;   // curl fetch timeout in seconds (default 30)
    size_t  url_max_size;  // Cap on any fetched URL payload (default
                           // 10MB), independent of the #embed limits
    bool    allow_url;     // --allow-url: URL includes may hit the network
    bool    url_denied;    // last fetch refused for want of --allow-url
    HashMap url_to_path;   // Maps URLs to cached file paths
    // #1324: true once any URL #include/#embed has been mirrored into
    // <url_cache_dir> under a URL-shaped path (fetch_url_to_cache(),
    // src/cccc/url_fetch.c) -- lets a directive reached only through an ordinary
    // project header (never auto-captured, so #1313's emit_include_paths
    // rewrite never sees it) still resolve as-written against a forwarded
    // `-idirafter <url_cache_dir>` (src/cccc/main.c) / a banner naming that flag
    // (-m/--lowered, src/core/serialize_program.c).
    bool        url_mirror_used;
    StringArray emit_directives;    // Preprocessor directives to prepend to
                                    // serialized output
    int *emit_directives_tu_starts; // #1305/#1306: per-command-line-input
                                    // starting index into emit_directives
                                    // (one entry per TU, set once in main.c's
                                    // per-TU loop, sized to
                                    // input_files_count) -- lets a dedup pass
                                    // tell "this TU's own #define/#undef"
                                    // apart from one merely captured earlier
                                    // by an unrelated TU/header. Read by
                                    // push_emit_directive() (preprocess.c,
                                    // #1305) via its last entry (the TU
                                    // currently being preprocessed) and by
                                    // cc_serialize_program()'s own #1292
                                    // canonical-path dedup (serialize_
                                    // program.c, #1306) to resolve any index
                                    // to its owning TU.
    int  emit_directives_tu_starts_count;
    bool emit_generated_only;       // --lowered (not -m alone): narrows
                              // auto-capture so only the primary input's own
                              // unrouted directives are replayed. Additional
                              // command-line inputs are comptime-support
                              // modules whose runtime code never reaches the
                              // output, so neither does their scaffolding --
                              // put a directive in an emit or shared block
                              // to opt one in from such a file.
    StringArray comptime_pending_includes; // includes in comptime/shared blocks
                                           // filenames queued for comptime pass
    StringArray
        pragma_link_libs; // Library names queued by #pragma cccc link(...)
                          // (#357), merged into the -l/--library list before
                          // FFI resolution. NOT queued by a literal "#pragma
                          // comment(lib, ...)" written in guest source --
                          // that spelling is emit-only, re-emitted from this
                          // array as "#pragma cccc link(...)" instead (#1149)

    // #896: files whose contents use cccc-only pragma blocks
    // (#pragma cccc comptime/shared/emit) -- never valid to hand to a
    // downstream system compiler as raw text -- plus the plain #include edges
    // needed to find such a file transitively (a re-emitted #include of an
    // untainted file that itself #includes a tainted one has the same problem
    // once the system compiler opens it). See cc_file_is_cccc_only() /
    // mark_cccc_only_file() / record_include_edge() in preprocess.c and
    // cc_native_build's re-emission filter (native.c).
    HashMap cccc_only_files;  // filename -> (void*)1
    HashMap include_children; // filename -> StringArray* of #include'd child
    HashMap cccc_only_cache;  // filename -> 1 (no) / 2 (yes); see
                              // cc_file_is_cccc_only filenames
    // #1096: files whose declarations came from one of CCCC's own bundled
    // headers (get_std_header()'s embedded table, resolved either via the
    // embedded fallback or an on-disk `-I./include` hit) -- as opposed to a
    // real host header reached transitively through a replayed #include.
    // The distinction matters for the bodiless-declaration prototype pass
    // (serialize_program.c, #901): a declaration sourced from a *real* host
    // header is genuinely supplied once that header's own #include is replayed,
    // but one sourced from CCCC's bundled chain (a bundled header's own
    // quoted #include of a sibling bundled header) is not -- the replayed
    // `#include <hdr.h>` resolves to the *host's* hdr.h under
    // a native build, which may not declare it. See
    // cc_file_is_cccc_bundled()/mark_cccc_bundled_file() in preprocess.c.
    HashMap cccc_bundled_files; // filename/embedded-key -> (void*)1
    // #1143: user-supplied `-I`/`-isystem` directory strings (the exact
    // argv text cc_include()/cc_system_include() stored, no
    // canonicalization -- same no-canonicalization contract as
    // cc_file_is_command_line_input()) that search_include_paths()
    // resolved one of CCCC's own bundled std headers from. run_native_
    // backend() (main.c) uses this to demote exactly those entries to
    // `-idirafter` instead of `-I`/`-isystem` when forwarding to the host
    // compiler: a user -I that happens to also contain CCCC's own guest-
    // side polyfills (this repo's own test harness's `-I./include` is
    // exactly that) must never shadow the real host headers the
    // #include_next hand-offs transitively reach -- confirmed to otherwise
    // collide (struct lconv/locale_t redefinitions). See
    // cc_include_dir_is_cccc_bundled() in preprocess.c.
    HashMap cccc_bundled_include_dirs; // -I/-isystem dir string -> (void*)1
    HashMap
        emit_include_paths; // auto-captured #include directive line text ->
                            // resolved on-disk path, so cc_native_build's
                            // re-emission filter can test
    // cc_file_is_cccc_only() against the path a line in
    // emit_directives actually resolved to
    // #1297: the full set of resolved include paths whose text the host
    // compiler will actually see -- a superset of emit_include_paths'
    // values (every directly auto-captured target), plus a CCCC bundled
    // header reached one hop through a captured, non-bundled, non-cccc-only
    // includer (e.g. a user header's own `#include <locale.h>`). Lets
    // path_is_captured() (serialize_type.c) recognize that a declaration
    // sourced from such a bundled header is already supplied once the
    // includer's own #include is replayed, without widening the fallback-
    // prototype suppression to a bundled header reached through *another*
    // bundled header (#1096's own fcntl.h -> "unistd.h" case, and
    // test_sys_mount_statfs.c, both need to keep re-deriving/replaying as
    // before). Keys go through cc_canonical_path_key() on every get and put
    // -- same contract as pragma_once/captured_paths -- see
    // mark_include_target_captured() in preprocess.c.
    HashMap captured_include_targets;

    // cc_canonical_path_key()'s successful realpath() results (raw path ->
    // canonical key), valid while canon_path_epoch matches cc_cwd_epoch().
    HashMap  canon_path_memo;
    unsigned canon_path_epoch;

    // #1299: true once some ac_transitive_capture-reached header (a
    // captured, ordinary project header that itself contains `#include
    // <setjmp.h>`, e.g. src/cccc.h) has been seen this run -- narrower than
    // (and NOT derivable from) captured_include_targets above, which also
    // records a plain top-level `#include <setjmp.h>` that
    // cc_serialize_program's own directive-replay loop always suppresses
    // regardless. Set by mark_transitive_include_target() (preprocess.c),
    // read by serialize_synth_setjmp_decls() (serialize_program.c) to skip
    // its own void*-shaped extern declarations when the real ones are
    // already reachable this way.
    bool setjmp_h_reached_transitively;

    // #1050: Obj -> host-header records for libc functions a comptime
    // reflection-API builder called (e.g. memcpy()/strlen() via the
    // Memcpy()/Strlen()/Strcmp() macros) without the TU #include-ing
    // the declaring header itself. a native build has no #include to auto-
    // capture for these, so serialize_program.c emits the header on demand for
    // whichever entries are actually called, keyed off this registry
    // rather than a prototype (which could conflict with the real
    // declaration the header would bring in elsewhere in the same TU).
    SynthLibcDeclArray synth_libc_decls;

    // Code generation state
    int label_counter; // For generating unique labels
    int local_offset;  // Current local variable offset

    // Heap-allocated, grow-on-demand patch tables (initial capacity 256,
    // doubles on overflow).  The four tables share the same shape: a pointer
    // to the entries, a count, and a capacity.  No hard ceiling; very large
    // translation units (e.g. minilua 31k lines) grow gracefully.
    struct {
        Pc     location; // Location in text segment to patch
        Obj   *function; // Function to call
        Token *tok;      // Call site
    }  *call_patches;
    int num_call_patches;
    int call_patches_cap;

    // Discarded wrappers with later code above them (cc_code_discard).
    CcCodeMark *dead_marks;
    int         num_dead_marks, dead_marks_cap;

    // Reclaimed text below live code, sorted, non-adjacent (cc_code_release).
    TextHole *text_holes;
    int       num_text_holes, text_holes_cap;
    Pc text_limit; // 0, or the word emit may not reach (compile into a hole)

    // Reclaimed data below live data, sorted, non-adjacent (cc_code_release).
    DataHole *data_holes;
    int       num_data_holes, data_holes_cap;

    // Function address patches for function pointers
    struct {
        Pc     location; // Location of IMM operand to patch
        Obj   *function; // Function whose address to use
        Token *tok;      // Use site
    }  *func_addr_patches;
    int num_func_addr_patches;
    int func_addr_patches_cap;

    struct {
        long long data_offset;    // Pointer slot offset in data segment
        long long target_offset;  // Target offset in text/data segment
        long long addend;         // Byte addend applied to target
        int       target_segment; // 0 = data, 1 = text
    }  *data_relocs;
    int num_data_relocs;
    int data_relocs_cap;

    // TLS pointer relocations: same shape as data_relocs but the pointer
    // slot lives in tls_template, not data_seg.  Serialised with the
    // bytecode so tls_template can be re-materialized after .c4 load (#493).
    struct {
        long long tls_offset;     // Pointer slot offset in tls_template
        long long target_offset;  // Target offset in data segment (text NYI)
        long long addend;         // Byte addend applied to target
        int       target_segment; // 0 = data (only supported value currently)
    }         *tls_relocs;
    int        num_tls_relocs;
    int        tls_relocs_cap;

    LabelEntry label_table[MAX_LABELS];
    int        num_labels;
    GotoPatch  goto_patches[MAX_LABELS];
    int        num_goto_patches;

    // Switch statement code generation
    void *current_switch_cases;       // Codegen-owned SwitchCasePatch array
    int   current_switch_num;         // Number of case entries
    Pc    current_switch_table_start; // Dense jump table start, or invalid
    long  current_switch_min;         // Minimum case value for dense switches
    long  current_switch_size;        // Jump table size for dense switches
    Node *current_switch_default;     // Default case node
    Pc    current_default_patch;      // Patch location for default case jump

    // Inline assembly callback
    AsmCallback asm_callback;  // User-provided callback for asm statements
    ParseSiteFn parse_site;    // Comptime handler for parse sites (cc_init)
    MemberHook *member_hooks;  // registered member-call hooks
    int         num_member_hooks; // in use
    int         member_hooks_cap; // allocated
    Obj       **passes[2];     // registered passes, by PASS_FUNCTION/PASS_UNIT
    int         num_passes[2]; // in use
    int         passes_cap[2]; // allocated
    void       *asm_user_data; // User-provided context for callback
    bool        asm_passthru;  // --asm-passthru flag: compile asm via native CC
    char       *asm_passthru_src;   // thunks awaiting cc_asm_passthru_flush
    size_t      asm_passthru_len;   // bytes used in asm_passthru_src
    int         asm_passthru_count; // thunks generated so far (names them)

    // Foreign Function Interface (FFI)
    ForeignFunc *ffi_table;    // Registry of foreign C functions
    int          ffi_count;    // Number of registered functions
    int          ffi_capacity; // Capacity of ffi_table array
    FfiSig     **ffi_sigs;     // calls with by-value slots, indexed from 1
    int          ffi_sig_count;
    int          ffi_sig_capacity;
    FfiCifCache  ffi_cifs;     // prepared cifs by call shape (ffi_cif_cache.c)
    FfiCallback *ffi_callbacks; // interned callback prototypes (ffi_aggr.c)
    HashMap      ffi_closures;  // guest functions made host-callable
                                // (ffi_closure.c)
    HashMap      ffi_closure_codes; // the same closures by code address

    // Host data objects bound to undefined extern globals (LDHA3)
    HostData *cdata_table;
    int       cdata_count;
    int       cdata_capacity;
    // Static initialisers taking the address of a placeholder, patched once
    // its library is loaded.
    HostDataReloc *cdata_relocs;
    int            cdata_reloc_count;
    int            cdata_reloc_capacity;

    // Current function being compiled (for VLA cleanup)
    Obj *current_codegen_fn;

    // Struct/union return buffer pool (copy-before-return approach)
    char *return_buffer_pool[RETURN_BUFFER_POOL_SIZE]; // Pool of return buffers
    long long
        return_buffer_offsets[RETURN_BUFFER_POOL_SIZE]; // Data-segment
                                                        // offset of each slot
    int return_buffer_count; // Number of active return buffers
    int return_buffer_index; // Current buffer index (rotates 0-7)
    int return_buffer_size;  // Size of each buffer (1024 bytes)

    // Linked programs for extern offset propagation
    Obj **link_progs;      // Array of original program lists
    int   link_prog_count; // Number of programs

    // #957: (alias, canonical) pairs recorded by cc_link_progs for every
    // non-static global declaration Obj that was superseded by a canonical
    // Obj of the same name from another translation unit. Global references
    // compile to a data-segment offset baked into the Obj at codegen time
    // (gen_addr), and cc_link_progs drops non-canonical Objs from its merged
    // list, so without this array a declaration-only Obj left behind in a
    // non-canonical TU's own AST (e.g. `extern int g;` in a TU that never
    // defines it) would never have its offset filled in -- gen() propagates
    // canonical->offset onto every alias right after the data-segment
    // allocation loop, see codegen.c.
    struct {
        Obj *alias;
        Obj *canonical;
    }  *global_aliases;
    int global_aliases_count;
    int global_aliases_cap;

    // #957: per-translation-unit name -> Obj* map for canonicalizing global
    // variable (not function) declarations within a single TU. Reset at the
    // start of every parse() call (alongside vm->compiler.globals = NULL) so
    // it never leaks across TUs or into the persistent-scope-chain hazard
    // that ruled out reusing find_var() for this (parse() re-enters without
    // a matching leave_scope, so file scopes from prior TUs remain reachable
    // via the scope chain -- see global_variable() in parse.c). hashmap_put
    // copies the key, so this is safe to deinit/reset independently of the
    // parser arena.
    HashMap global_decl_map;

    // Per-instance state (moved from static globals for thread-safety)
    int unique_name_counter;  // Counter for new_unique_name()
    int macro_gensym_counter; // Counter for __cccc_gensym()
    int counter_macro_value;  // __COUNTER__ macro value

    bool        native_mode;       // True when compile_format == COMPILE_NATIVE
    bool        serializes_output; // a native build, -m or --lowered: the AST is
                                   // emitted as C, not run by the VM
    const char *vm_flags_ignored_in; // "a native build" and the like: the mode
                                     // that makes #pragma cccc config a no-op
    uint32_t    cli_flags_mask; // safety bits the command line named; the
                                // pragma leaves them alone
    int   unevaluated;    // inside sizeof/_Alignof/typeof operand

    // Tail-call context (used during codegen for return f(args) TCO)
    bool tail_calls;          // Emit CALLT for eligible return f(args). Always
                              // true after cc_init; deep-recursion correctness
                              // depends on it (host stack does not grow).
    bool emitting_tail_call;  // Set in ND_RETURN; cleared immediately in
                              // ND_FUNCALL
    Obj *pending_tail_callee; // Callee recorded by ND_FUNCALL; NULL if
                              // inlined/elided

    // ENT3 stack patching for inlined locals
    Pc  ent3_stack_loc;   // PC of ENT3 stack_size low word (for patching)
    Pc  frame_enter_loc;  // PC of FRMENT's operand word (epoch-push bits)
    // This function's body emits STKTAG for an escaping aggregate / a recorded
    // LEA3 for an escaping scalar, so its frame must push an epoch.
    bool frame_has_esc_agg;
    bool frame_has_esc_scalar;
    bool in_union_member_access; // generating a union member access (types)
    int  scope_id_counter;      // Next scope id (--safety=stack)
    int  function_scope_id;     // The function being generated
    int ent3_base_stack;  // Original stack_size before inlining additions
    int ent3_extra_stack; // Additional scratch stack slots

    // Scalar local promotion: the hottest loop locals of the function being
    // generated live in callee-saved S0-S3 / FS0-FS3 instead of their frame
    // slot. The prologue saves the registers, the epilogue restores them.
#define PROMOTE_MAX_INT 4
#define PROMOTE_MAX_FP  4
    Obj *promoted_locals[PROMOTE_MAX_INT];
    int  promoted_regs[PROMOTE_MAX_INT];
    int  promoted_save_offsets[PROMOTE_MAX_INT];
    int  promoted_count;
    Obj *fp_promoted_locals[PROMOTE_MAX_FP];
    int  fp_promoted_regs[PROMOTE_MAX_FP];
    int  fp_promoted_save_offsets[PROMOTE_MAX_FP];
    int  fp_promoted_count;

    // C language standard selection
    CStdVersion    c_std; // Selected standard version (default: CCCC_STD_C23)
    bool           c_std_gnu;   // True for gnuXX variants (gnu17, gnu11, …)
    bool           ms_extensions; // -fms-extensions

    // Custom entry point name (NULL means "main")
    char *entry_name;

    // __attribute__((constructor)) / ((destructor)) — functions to run
    // before/after main(), sorted by priority in gen() (codegen.c). Each
    // entry's code_addr indexes vm->text_seg once codegen completes.
    // Populated by gen(); consumed by cc_run() in vm.c.
    CCCCInitEntry *ctor_list;
    int     ctor_count;
    int     ctor_capacity;
    CCCCInitEntry *dtor_list;
    int            dtor_count;
    int            dtor_capacity;

    // Fuzzing / compile-only mode
    bool compile_only; // If true, compile to bytecode but do not require main()
                       // or execute (used by AFL++ and other fuzzers)
    bool allow_fn_redefinition; // REPL/cc_redefine_function: a second function
                                // definition reloads the first
} Compiler;

// Heap-reclamation mark stack: one entry per HMRK (block-scoped VLA storage) or
// ENT3 (frame-scoped, depth == -1), truncated/released by HREL, LEV3, and
// LONGJMP. Per-thread (ExecState carries each thread's copy). Each mark is the
// length of the thread's FrameAllocs when it was pushed. Indexed by (bp, depth)
// because a block's mark must survive sibling blocks at the same depth within
// one frame (loop iterations, re-entry via a backward goto) without being
// confused for each other -- see heap_marks_push's truncate-then-push behavior
// in src/core/ops.c.
typedef struct {
    long long **bps;    // parallel array: bp identifying the owning frame
    int        *depths; // parallel array: -1 == the frame's own ENT3 entry;
                        // >= 0 == a block's nesting depth (HMRK's operand)
    int        *marks;  // parallel array: FrameAllocs.count when pushed
    int         count;
    int         capacity;
} HeapMarks;

// Saved bp and return address of each live frame a thread entered under
// comptime, outermost first, kept outside VM memory so guest stores cannot
// forge them.
typedef struct {
    struct ComptimeFrame {
        long long *bp;
        long long  saved_bp;
        long long  ret_addr;
    } *v;
    int len;
    int cap;
    int base; // records below belong to an outer vm_eval
} ComptimeFrames;

// The alloca and VLA blocks a thread has live, oldest first. Released by
// heap_marks_* when their frame or block ends.
typedef struct {
    void **ptrs;
    int    count;
    int    capacity;
} FrameAllocs;

// Opcode counts for one profiled phase (program run or comptime).
typedef struct {
    uint64_t counts[OP_COUNT];
    uint64_t total;
    // Transitions, indexed as bigram_counts[prev * OP_COUNT + cur].
    uint64_t bigram_counts[OP_COUNT * OP_COUNT];
    uint64_t bigram_total;
    int      prev_op;
    bool     bigram_started;
    // Heap-allocated OP_COUNT^3 array; NULL when allocation failed.
    uint64_t *trigram_counts;
    uint64_t  trigram_total;
    int       prev2_op;
    bool      trigram_started;
} VmProfileCounts;

/*!
 @brief Encapsulates all state for the CCCC compiler and virtual
           machine. Instances are independent and support embedding.
 @details The structure contains registers, memory segments, frontend
             state (preprocessor, tokenizer, parser) and codegen/VM
             bookkeeping. All public API functions accept an
             `CCCC *` as the first parameter.
*/
struct VirtualMachine {
    // VM Registers (pure register-based architecture)
    long long regs[32];  // General-purpose register file (NUM_REGS)
    FReg      fregs[32]; // Flat-double floating-point register file
    Pc        pc;        // Program counter (instruction index)
    long long *bp;       // Base pointer (frame pointer)
    long long *sp;       // Stack pointer
    long long  cycle;    // Instruction cycle counter

    // Exit detection (for returning from main)
    long long *initial_sp; // Initial stack pointer (for exit detection)
    long long *initial_bp; // Initial base pointer (for exit detection)

    // Stack bounds checking
    long long *stack_base; // Lower bound of stack (stack_seg start)

    // Memory Segments
    InstrWord *text_seg;     // Text segment (32-bit bytecode words)
    Pc         text_ptr;     // Current write position (for code generation)
    long long *stack_seg;    // Stack segment
    InstrWord *old_text_seg; // Backup of original text segment pointer
    char      *data_seg;     // Data segment (global variables/constants)
    char      *data_ptr;     // Current write position in data segment
    // Thread-local storage
    char  *tls_template; // Canonical init image for TLS variables (written by
                         // gen())
    size_t tls_template_size; // Byte length of tls_template
    size_t tls_template_cap;  // Allocated capacity of tls_template
    char  *current_tls_seg;   // Active thread's private TLS copy (updated on
                              // context switch)
    size_t current_tls_size;  // Bytes valid at current_tls_seg
    char  *main_tls_seg;      // The main thread's copy, reserved so it can grow
    size_t tls_live_size;     // Bytes of it initialized from tls_template
    // Comptime code's thread-locals, apart from the program's: the same
    // template / main-copy pair, current while comptime code runs.
    char  *ct_tls_template;
    size_t ct_tls_template_size;
    size_t ct_tls_template_cap;
    char  *ct_tls_seg;
    size_t ct_tls_live_size;
    int    unsized_slots;     // Headroom slots taken from the top of data_seg
    char  *heap_seg;          // Heap segment (for VM malloc/free)
    char  *heap_end;          // End of heap segment
    HeapAlloc *heap_alloc;    // Allocator over [heap_seg, heap_end)

    // The running thread's alloca/VLA blocks and the marks that release them
    // (swapped with ExecState).
    HeapMarks   heap_marks;
    FrameAllocs frame_allocs;

    // Segment growth tracking (reserve-and-commit scheme)
    size_t text_committed;  // committed bytes in text segment
    size_t data_committed;  // committed bytes in data segment
    size_t stack_committed; // committed bytes in stack segment
    size_t heap_committed;  // committed bytes in heap segment

    // Configuration
    int poolsize; // Initial committed element count per segment (256K default)
    int poolsize_max; // Maximum element count for the reserved virtual range
    int debug_vm;     // Enable debug output during execution

    // Runtime flags (bitwise combination of CCCCFlags)
    uint32_t  flags; // CCCCFlags bitfield for all safety and runtime features
    long long stack_canary; // Canary written by the stack and heap canaries
    int in_vm_alloc; // Reentrancy guard: prevents HashMap from triggering VM
                     // heap recursion

    long long stack_high_water; // Maximum stack usage tracking

    // Codegen: VLAs allocated in the open scopes, the depth operand of
    // HMRK/HREL.
    int vla_depth;

    // Struct return buffer runtime state (runtime rotation for clean chained
    // calls)
    int    runtime_return_buffer_index; // Runtime rotating index for return
                                        // buffers

    char **ffi_allow_list;
    int    ffi_allow_count;
    int    ffi_allow_capacity;
    char **ffi_deny_list;
    int    ffi_deny_count;
    int    ffi_deny_capacity;
    int    disable_all_ffi;
    int    ffi_errors_fatal;
    int    enable_ffi_type_checking;

    // Comptime native-call policy: classes granted by --comptime-allow
    // (ComptimeClass bits) and how many comptime vm_eval calls the running
    // thread is inside (saved with its ExecState; a thread comptime code
    // starts begins at its creator's depth).
    unsigned               comptime_allow;
    int                    comptime_depth;
    // The comptime depth of a thread that failed with an error or fault: the
    // run at that depth stops (0 when none has).
    int                    comptime_failed_level;
    const ComptimeVmHooks *comptime_hooks;
    const VmDebugHooks    *debug_hooks;
    const IncludeResolver *include_resolver;
    void
        *comptime_registry; // handle and host-pointer maps, see comptime_args.c
    // The running thread's; saved with its ExecState.
    ComptimeFrames comptime_frames;

    // VM opcode execution profiling (--vm-profile). Comptime execution is
    // counted in vm_profile_comptime while vm_profile_in_comptime is set.
    bool             vm_profile_enabled;
    bool             vm_profile_in_comptime;
    VmProfileCounts *vm_profile_run;
    VmProfileCounts *vm_profile_comptime;

    // Debugger state (enable via CCCC_ENABLE_DEBUGGER flag)
    DebuggerState   dbg;

    DynamicLibrary *dynlibs;
    int             dynlib_count;
    int             dynlib_capacity;
    DynamicSymbol  *dynsyms;
    int             dynsym_count;
    int             dynsym_capacity;
    int             dyn_next_token;
    char           *dyn_error;

    // Compiler state (preprocessor, parser, codegen)
    Compiler compiler;

    // VM-managed signal table
    SigSlot vm_sigslots[CCCC_NSIG];
    // #787: currently-blocked signal mask (bit = signo-1) + the handler
    // return-detection stack that unwinds it -- see SigFrame above.
    unsigned int sig_blocked;
    SigFrame     sig_frames[CCCC_SIG_FRAME_MAX];
    int          sig_depth;
    // #877: register-snapshot save area for async delivery, lazily
    // malloc'd to CCCC_SIG_FRAME_MAX slots on first use -- see AsyncRegSave
    // and the SigFrame comment above.
    AsyncRegSave *async_reg_saves;

    // VM-managed atexit()/at_quick_exit() handler lists (#738). These hold
    // guest function-pointer values (byte offsets or FFI tokens), NOT raw
    // pointers handed to the host's real atexit()/at_quick_exit() -- a guest
    // value passed straight through would crash the moment the host's libc
    // exit sequence actually invoked it as machine code. Drained in LIFO
    // (reverse registration) order by wrap_exit/wrap_quick_exit (stdlib.c)
    // and by cc_run's normal-return path (vm.c), each via a mechanism
    // appropriate to whether the GIL is held at that point -- see the
    // comment above cccc_call_guest_callback in internal.h.
    long long *atexit_handlers;
    int        atexit_count;
    int        atexit_cap;
    long long *at_quick_exit_handlers;
    int        at_quick_exit_count;
    int        at_quick_exit_cap;

    // #680: run __attribute__((destructor)) functions on an explicit guest
    // exit() call too, not only on normal return from main() -- matching GCC
    // ("destructors run after main completes or exit() is called") and ISO C
    // (_Exit()/quick_exit()/abort() deliberately run neither atexit handlers
    // nor destructors, so those three are untouched). run_started gates the
    // drain so -t/--testing and -r/--repl -- which never call cc_run(), so
    // constructors never ran either -- stay symmetric: no ctors in, no dtors
    // out. dtors_drained is the idempotence guard: wrap_exit (stdlib.c) sets
    // it *before* running the dtor_list loop, so a destructor that itself
    // calls exit() re-enters wrap_exit, sees the flag already set, skips the
    // drain, and falls straight through to the real host exit() -- host
    // exit() never returns, so cc_run's own end-of-function drain is
    // unreachable after that point and needs no further coordination.
    bool run_started;
    bool dtors_drained;

    // Called once by an explicit guest exit() after atexit handlers and
    // destructors, before the host exit(); main.c uses it to print the
    // --vm-profile report.
    void (*on_guest_exit)(struct VirtualMachine *vm, void *ctx);
    void *on_guest_exit_ctx;

    // GIL-backed pthread runtime state. Concrete pthread objects are kept
    // internal so the public CCCC struct does not expose host pthread ABI
    // types.
    void *gil_mutex;
    int   gil_initialized;
    int   gil_depth;        // recursive levels held by the GIL owner
    unsigned gil_takes;     // times a thread has taken the free GIL
    ThreadRecord     *active_thread;
    ThreadRecord     *thread_records;
    SyncHandle       *sync_handles; // live host mutex/cond handles
    PthreadKeyRecord *pthread_keys;
    int               pthread_next_key;
    PthreadState     *pthread_state;
    // --testing: the running test (stamped on new guest threads) and the
    // abandoned one (0 when none). See cccc_pthread_should_abandon.
    volatile unsigned thread_epoch;
    volatile unsigned abandon_epoch;
    void             *main_snapshot; // MainSnapshot, src/stdlib/pthread.c
    ThreadRecord     *test_threads;  // guest threads made during a test
    // Host library threads given a stack to run callbacks on (pthread.c), and
    // the gate counting those inside the VM now (ffi_closure.c).
    ThreadRecord        *adopted_threads;
    struct CallbackGate *callback_gate;
    bool                 callbacks_orphaned; // teardown gave up on one
    int                  teardown_stop; // other threads stop at their next instruction
    int                  exit_started;       // guest exit() is running
    // exit, _Exit, quick_exit and abort end the run (cc_run returns the
    // status) instead of the process; a nested VM run sets it.
    bool                 exit_ends_run;
    bool                 run_ended;     // an exit call has ended the run
    int                  run_end_status; // the first such call's status

    // Threading safety diagnostics (CCCC_THREAD_SAFETY)
    // Lock graph for lock-order inversion detection: parallel arrays of
    // (from_lock, to_lock) edges meaning "someone held from_lock when acquiring
    // to_lock". Guarded by the GIL (only one VM thread runs at a time).
    void **lock_graph_from;
    void **lock_graph_to;
    int    lock_graph_size;
    int    lock_graph_cap;
    // Race detection shadow map: address -> last thread that wrote without a
    // lock. Value is ThreadRecord* for worker threads or (void*)1 for main
    // thread.
    HashMap provenance; // pointer -> ProvenanceInfo (--safety=provenance)

    // --safety=stack: declared variables by (scope, offset), the variables of
    // each scope, and the activations currently live keyed by bp+offset.
    HashMap    stack_var_meta;
    HashMap    stack_var_active;
    ScopeVars *scope_vars;
    int        scope_vars_capacity;

    // --safety=uninit: stack slots written so far, keyed by address.
    HashMap init_state;

    // --safety=uaf: freed blocks held back from reuse, oldest first.
    struct {
        void  **ptrs;
        size_t  head, count, cap;
        size_t  bytes;
    } quarantine;

    // --safety=types: one TypeKind byte per heap and global byte (0 = no
    // effective type yet), allocated on first use.
    unsigned char *heap_shadow;
    unsigned char *data_shadow;

    // --safety=dangling: the running thread's frame epochs (swapped with
    // ExecState). stack_ptr_epochs maps a recorded &local to its frame's epoch;
    // live_epochs holds the epoch of every frame still on the stack.
    unsigned long long frame_epoch_counter;
    FrameEpochs        frame_epochs;
    ShadowStack        cfi_shadow;
    HashMap            live_epochs;
    HashMap            stack_ptr_epochs;
    StackIntervals     stack_intervals;
    HashMap race_shadow;
    // Atomic shadow map: address -> thread id that last accessed it atomically.
    // Used by check_race_access to detect non-atomic access to
    // atomically-tagged addresses (mixed atomic/non-atomic access). Tags set by
    // ALDR/ASTR/AXCHG/ACAS.
    HashMap atomic_shadow;

    // #1013: runtime safety-violation trap tracking. An opcode handler
    // signals a fatal safety violation (uninitialized read, bounds error,
    // UAF, ...) by returning nonzero from cccc_vm_eval_dispatch's per-op
    // epilogue (vm.c); the return value alone can't tell a real trap apart
    // from a guest function that legitimately returns -1, so this is a
    // persistent marker set at the one dispatch choke point, mirroring the
    // existing dbg.host_fault_signal precedent for a *host* signal. Cleared
    // at the start of every cc_run_at_regs cycle so each run starts clean;
    // set just before VM_TRAP_OR_RETURN propagates the fault, and cleared
    // again if the crash-debug REPL resumes execution (the user continued,
    // so it's no longer an unhandled trap). Consumed by --testing
    // (src/cccc/testing.c) to fail a test whose body was silently aborted mid-run
    // instead of reporting it "ok".
    bool        runtime_fault;    // An opcode handler aborted execution.
    const char *runtime_fault_op; // Opcode name that aborted, or NULL.
    Pc          runtime_fault_pc; // PC of the aborting instruction.

    // Error handling (setjmp/longjmp for exception-like behavior)
    jmp_buf
         *error_jmp_buf; // Jump buffer for error handling (NULL = use exit())
    char *error_message; // Last error message (when using longjmp)
    char *error_text;    // Its bare message, moved into CompileError.text
    CompileError *pending_notes; // #966: expansion-backtrace notes for the
                                 // diagnostic that just produced error_message;
                                 // consumed (and reset to NULL) by the same
                                 // collect block that consumes error_message.

    // Error collection (for reporting multiple errors)
    CompileError *errors;        // Linked list of collected errors
    CompileError *errors_tail;   // Tail pointer for O(1) append
    int           error_count;   // Number of errors collected
    int           warning_count; // Number of warnings collected
    int           max_errors;    // Maximum errors before stopping (default: 20)
    bool          collect_errors;     // Enable error collection mode
    bool          warnings_as_errors; // Treat warnings as errors (--Werror)
};

// A VirtualMachine lives on the stack; gcc on aarch64 emits wrong unwind
// info for frames this large and a host backtrace crashes.
_Static_assert(sizeof(VirtualMachine) <= 65536, "VirtualMachine too large");

/*!
 @brief Initialize an CCCC instance.
 @details The caller should allocate an `CCCC` struct (usually on the
             stack) and pass its pointer to this function. This sets up
             memory segments, default include paths, and other runtime
             defaults.
 @param vm Pointer to an uninitialized CCCC struct to initialize.
 @param flags Bitwise combination of CCCCFlags to enable features (0 for none).
*/
void cc_init(VirtualMachine *vm, uint32_t flags);

/*!
 @brief Free resources owned by an CCCC instance.
 @details Does not free the `CCCC` struct itself; the caller is
             responsible for the memory of the struct if it was
             dynamically allocated.
 @param vm The CCCC instance to destroy.
*/
void cc_destroy(VirtualMachine *vm);

/*!
 @brief Check if any errors have been collected.
 @param vm The CCCC instance.
 @return True if errors exist, false otherwise.
*/
bool cc_has_errors(VirtualMachine *vm);

/*!
 @brief Clear all collected errors and warnings.
 @details Useful for reusing a VM instance across multiple compilations.
 @param vm The CCCC instance.
*/
void cc_clear_errors(VirtualMachine *vm);

/*!
 @brief Print all collected errors and warnings to stderr.
 @param vm The CCCC instance.
*/
void cc_print_all_errors(VirtualMachine *vm);

/*!
 @brief Print stack instrumentation statistics and report.
 @details Outputs stack usage statistics including high water mark,
             variable access counts, and scope information. Only useful
             when stack instrumentation is enabled.
 @param vm The CCCC instance.
*/

/*!
 @brief Add a directory to the compiler's header search paths.
 @details This adds the path to the list of directories searched for
             "..." includes (quote includes).
 @param vm The CCCC instance.
 @param path Filesystem path to add to include search.
*/
void cc_include(VirtualMachine *vm, const char *path);

/*!
 @brief Define or override a preprocessor macro for the given VM.
 @param vm The CCCC instance.
 @param name Macro identifier (NUL-terminated).
 @param buf Macro replacement text (NUL-terminated).
*/
void cc_define(VirtualMachine *vm, char *name, char *buf);

/*!
 @brief Remove a preprocessor macro definition from the VM.
 @param vm The CCCC instance.
 @param name Macro identifier to remove.
*/
void cc_undef(VirtualMachine *vm, char *name);

/*!
 @brief Register a callback invoked for `asm("...")` statements.
 @param vm The CCCC instance.
 @param callback Callback function pointer, or NULL to unregister.
 @param user_data Optional user context pointer passed to the callback.
*/
void cc_set_asm_callback(VirtualMachine *vm, AsmCallback callback,
                         void *user_data);

/*!
 @brief Add a native function name to the FFI allow list.
 @details When the allow list is non-empty, only listed names may be called
             through registered FFI or runtime dynamic symbols.
*/
void cc_ffi_allow(VirtualMachine *vm, const char *name);

/*!
 @brief Add a native function name to the FFI deny list.
 @details The deny list is checked only when the allow list is empty.
*/
void cc_ffi_deny(VirtualMachine *vm, const char *name);

/*!
 @brief Remove all names from the FFI allow list.
*/
void cc_ffi_clear_allow_list(VirtualMachine *vm);

/*!
 @brief Remove all names from the FFI deny list.
*/
void cc_ffi_clear_deny_list(VirtualMachine *vm);

/*!
 @brief Register a native C function to be callable from VM code via FFI.
 @param vm The CCCC instance.
 @param name Function name (must match declarations in C source).
 @param func_ptr Pointer to the native C function.
 @param num_args Number of arguments the function expects.
 @param returns_double Return type: 0 = long long, 1 = double, 2 = float (#406).
 @details Registered functions can be called from C code compiled to VM
             bytecode. The CALLF instruction handles argument marshalling.
             All integer types are passed/returned as long long, doubles as
 double, and `float`-returning functions use returns_double=2.
*/
void cc_register_cfunc(VirtualMachine *vm, const char *name, void *func_ptr,
                       int num_args, int returns_double);

/*!
 @brief Bind an `extern` global to host storage.
 @param vm The CCCC instance.
 @param name Variable name (must match the extern declaration).
 @param addr Address of the host object.
 @param size Size of the host object in bytes.
 @return 0 on success, -1 on a NULL argument.
 @details A global the program declares and uses but never defines resolves
             to `addr`. A definition in the program wins. A declaration larger
             than `size` is a compile error.
*/
int cc_register_cdata(VirtualMachine *vm, const char *name, void *addr,
                      size_t size);

/*!
 @brief Bind an `extern` global to VM-owned storage reset at each run start.
 @param init Value copied into the slot at registration and at each run start
             (NULL for zeroes).
 @return The slot's address, or NULL on failure.
*/
void *cc_register_cdata_owned(VirtualMachine *vm, const char *name, size_t size,
                              const void *init);

/*! @brief Address registered for `name`, or NULL. */
void *cc_cdata_addr(VirtualMachine *vm, const char *name);

/*!
 @brief Reserve an `extern` global for a symbol of a library loaded later.
 @details `cc_dlopen` fills the address with dlsym. A name already registered
          keeps its binding.
 @return 0 on success, -1 on a NULL argument.
*/
int cc_register_cdata_placeholder(VirtualMachine *vm, const char *name);

/*! @brief Store resolved placeholder addresses into static initialisers. */
void cc_patch_cdata_relocs(VirtualMachine *vm);

// Queue a static-initialiser slot for cc_patch_cdata_relocs.
void cc_add_cdata_reloc(VirtualMachine *vm, HostDataReloc reloc);

/*!
 @brief Register a C function with detailed argument type information for
 correct FFI calling conventions.
 @param vm The CCCC instance.
 @param name Function name (must match declarations in C source).
 @param func_ptr Pointer to the native C function.
 @param num_args Total number of arguments.
 @param returns_double Return type: 0 = long long, 1 = double, 2 = float (#406).
 @param double_arg_mask Bitmask indicating which arguments are doubles. Bit N
 corresponds to argument N (0-indexed). For example: 0b11 = both args 0 and 1
 are doubles (e.g., pow(double, double)). 0b01 = only arg 0 is double (e.g.,
 ldexp(double, int)).
 @details Use this function instead of cc_register_cfunc() for functions that
 take multiple double arguments or mix double and integer arguments. The bitmask
 ensures correct calling conventions on all platforms. For functions with only
 integer arguments or single double arguments, cc_register_cfunc() is
 sufficient. Note: float-typed arguments are tracked separately via
 the per-call-site float_arg_mask computed in codegen; this registration-time
 mask only needs to flag double-typed arguments.
*/
void cc_register_cfunc_ex(VirtualMachine *vm, const char *name, void *func_ptr,
                          int num_args, int returns_double,
                          uint64_t double_arg_mask);

/*!
 @brief Register a variadic native C function to be callable from VM code via
 FFI.
 @param vm The CCCC instance.
 @param name Function name (must match declarations in C source).
 @param func_ptr Pointer to the native C variadic function.
 @param num_fixed_args Number of fixed arguments before the ... (e.g., printf
 has 1: format string).
 @param returns_double Return type: 0 = long long, 1 = double, 2 = float (#406).
 @details Variadic functions accept a variable number of arguments after the
 fixed arguments. CCCC uses platform native inline-assembly to call variadic
 functions. Example: printf has 1 fixed arg (format), fprintf has 2 (stream,
 format).
*/
void cc_register_variadic_cfunc(VirtualMachine *vm, const char *name,
                                void *func_ptr, int num_fixed_args,
                                int returns_double);

/*!
 @brief Register all standard library functions available via FFI.
 @param vm The CCCC instance.
 @details Automatically registers 50+ standard library functions including:
             - Memory: malloc, free, calloc, realloc, memcpy, memmove, memset,
 memcmp
             - String: strlen, strcpy, strncpy, strcat, strcmp, strncmp, strchr,
 strstr
             - I/O: puts, putchar, getchar, fopen, fclose, fread, fwrite, fgetc,
 fputc
             - Math: sin, cos, tan, sqrt, pow, exp, log, floor, ceil, fabs
             - Conversion: atoi, atol, atof, strtol, strtod
             - System: exit, abort, system, open, close, read, write

             This function is automatically called by cc_init(), but can be
 called manually if you want to reset the FFI registry or initialize it
 separately.
*/
void cc_load_stdlib(VirtualMachine *vm);

/*!
 @brief Update an existing registered FFI function's pointer by name.
 @param vm The CCCC instance.
 @param name Function name to update.
 @param func_ptr New function pointer to assign.
 @param num_args Expected number of arguments (must match registered function).
 @param returns_double Expected return type (must match registered function);
 0 = long long, 1 = double, 2 = float (#406).
 @return 0 on success, -1 on error (function not found or signature mismatch).
 @details This function is useful for updating function pointers after
 loading a dynamic library, or for redirecting calls to different
 implementations. The function must already be registered via cc_register_cfunc
 or cc_register_variadic_cfunc.
*/
int cc_dlsym(VirtualMachine *vm, const char *name, void *func_ptr, int num_args,
             int returns_double);

/*!
 @brief Load a dynamic library and resolve all registered FFI functions.
 @param vm The CCCC instance.
 @param lib_path Path to the dynamic library (.so, .dylib, .dll) or NULL for
 default libraries.
 @return 0 on success, -1 on error.
 @details This function opens a dynamic library and attempts to resolve all
 currently registered FFI functions. Functions that cannot be resolved will
 print warnings but won't fail the entire operation. If lib_path is NULL, the
 function searches in default system libraries.

             Platform-specific behavior:
             - Unix: Uses dlopen/dlsym to load .so/.dylib files
             - Windows: Uses LoadLibrary/GetProcAddress to load .dll files

             The library handle is not closed after loading to keep function
 pointers valid.
*/
int cc_dlopen(VirtualMachine *vm, const char *lib_path);

/*!
 @brief Load the platform's standard C library and resolve FFI functions.
 @param vm The CCCC instance.
 @return 0 on success, -1 on error.
 @details This function automatically detects and loads the correct C library
 for the current platform:
             - macOS: /usr/lib/libSystem.dylib
             - Linux: /lib64/libc.so.6 (or /lib/libc.so.6 on 32-bit)
             - FreeBSD: /lib/libc.so.7
             - Windows: msvcrt.dll
             This is useful when you want to load stdlib functions dynamically
 instead of registering them with explicit function pointers.
*/
int cc_load_libc(VirtualMachine *vm);

/*!
 @brief Run the preprocessor on a C source file and return a token stream.
 @param vm The CCCC instance.
 @param path Path to the source file to preprocess.
 @return Head of the token stream (linked Token list). Caller owns tokens.
*/
Token *cc_preprocess(VirtualMachine *vm, const char *path);

/*!
 @brief Parse a preprocessed token stream into an AST and produce
           a linked list of top-level Obj declarations.
 @param vm The CCCC instance.
 @param tok Head of the preprocessed token stream.
 @return Linked list of top-level Obj representing globals and functions.
*/
Obj *cc_parse(VirtualMachine *vm, Token *tok);

/*!
 @brief Parse a single C expression from token stream.
 @param vm The CCCC instance.
 @param rest Pointer to receive the remaining tokens after parsing.
 @param tok Head of the token stream to parse.
 @return AST node representing the parsed expression.
*/
Node *cc_parse_expr(VirtualMachine *vm, Token **rest, Token *tok);

/*!
 @brief Parse a single C statement from token stream.
 @param vm The CCCC instance.
 @param rest Pointer to receive the remaining tokens after parsing.
 @param tok Head of the token stream to parse.
 @return AST node representing the parsed statement.
*/
Node *cc_parse_stmt(VirtualMachine *vm, Token **rest, Token *tok);

/*!
 @brief Match ND_GOTO / ND_LABEL_VAL refs against ND_LABEL definitions by name.
 @details Operates on the goto_next-linked ranges [refs, refs_end) and
             [labels, labels_end) (both newest-first; a NULL *_end means "to the
             end of the list"). A matched ref receives the label's unique_label
             (by pointer). Shared by resolve_goto_labels() and the hygienic
             in-template pass in quote_core().
 @param set_cleanup_depth Compute cleanup_target_depth for matched ND_GOTOs.
 @param diagnose_undeclared Emit "use of undeclared label" for an unmatched ref.
 @return true iff every ref in the range matched a label.
*/
bool cc_match_goto_labels(VirtualMachine *vm, Node *refs, Node *refs_end,
                          Node *labels, Node *labels_end,
                          bool set_cleanup_depth, bool diagnose_undeclared);

/*!
 @brief Bind any still-unresolved ND_GOTO / ND_LABEL_VAL refs in a function
             body against the ND_LABEL definitions physically present in that
             body.
 @details Post-macro-expansion pass: a label reference produced inside a
             Quote() template and spliced into `fn` is resolved
             here against a label the enclosing function defines. An unmatched
             ref is a hard "use of undeclared label" error. Idempotent.
*/
void cc_resolve_body_label_refs(VirtualMachine *vm, Obj *fn);

// Makes `body` (wrapped in a block if it is not one) the body of `fn`: types
// it and binds spliced label references.
void cc_install_function_body(VirtualMachine *vm, Obj *fn, Node *body);

/*!
 @brief Emit the -Wunused "unused label" warnings deferred by
             resolve_goto_labels() (#1255).
 @details When comptime macros are present, a host label's only goto may be
             spliced in from a Quote() template and bound by
             cc_resolve_body_label_refs() after parsing. Call this once every
             such binding has run (end of cc_expand_macros); it warns only for
             labels still unused, then clears the list.
*/
void cc_flush_deferred_unused_labels(VirtualMachine *vm);

int64_t cc_eval(VirtualMachine *vm, Node *node);
bool cc_is_const_expr(VirtualMachine *vm, Node *node);
double cc_eval_double(VirtualMachine *vm, Node *node);
void cc_init_parser(VirtualMachine *vm);

/*!
 @brief Classification result from cc_parse_repl_unit (ticket #661).
*/
typedef enum {
    REPL_UNIT_EMPTY, // line was empty/whitespace-only after tokenizing
    REPL_UNIT_DECL,  // one or more declarations were added to
                     // vm->compiler.globals
    REPL_UNIT_EXPR,  // *out_expr holds a parsed+typed expression Node
    REPL_UNIT_MIXED, // both of the above
} ReplUnitKind;

/*!
 @brief Parse and classify one top-level unit typed at the REPL prompt.
 @param vm The CCCC instance. vm->compiler.scope must already hold a
           persistent global scope (see parse()) -- this function does not
           enter/leave scope or reset vm->compiler.globals; declarations
           accumulate across calls, exactly like typing more source into an
           already-open translation unit.
 @param tok Head of the tokenized (and pp-converted) line/block.
 @param out_expr Receives the unit's expressions, joined by the comma
           operator, when the return value is REPL_UNIT_EXPR or
           REPL_UNIT_MIXED; set to NULL otherwise.
 @return A ReplUnitKind.
 @details Each declaration or expression is classified by its first token
             with the predicate used to distinguish a block-scope declaration
             from a statement (is_decl_start, which consults the persistent
             typedef/keyword table) so `a * b;` parses as a declaration when
             `a` is a typedef and as an expression otherwise. A parse or type error calls
             error_tok(), which longjmps via vm->error_jmp_buf if the caller
             installed one -- this function does not itself catch errors; the
             caller is responsible for snapshotting/rolling back scope state
             around the call (see cc_run_repl in src/cccc/repl.c).
*/
ReplUnitKind cc_parse_repl_unit(VirtualMachine *vm, Token *tok,
                                Node **out_expr);

/*!
 @brief Execute file-scope calls to global-generation comptime macros.
 @details Compiles and executes every file-scope call to a non-inline
             [[cccc::comptime]] macro before the main parse begins (the
             function's name is a legacy misnomer — inline/call-site macros
             run during macro expansion, after parsing, not here). Each call
             runs at its position in the preprocessed token stream; side-effect
             definitions are drained into vm->compiler.macro_globals and
             synthetic forward declarations are prepended to every input token
             stream so the parser can resolve generated functions and globals
             without manual forward declarations. Must be called after all
             preprocessing and before cc_parse.
 @param vm The CCCC instance.
 @param input_tokens Array of preprocessed token streams (one per source file).
 @param count Number of token streams in the array.
*/
void cc_execute_inline_macros(VirtualMachine *vm, Token **input_tokens,
                              int count);
bool cc_is_dropped_comptime_global(VirtualMachine *vm, const char *name,
                                   int len);                         // #893
bool cc_file_is_cccc_only(VirtualMachine *vm, const char *filename); // #896
bool cc_file_is_cccc_bundled(VirtualMachine *vm,
                             const char     *filename);              // #1096
bool cc_include_dir_is_cccc_bundled(VirtualMachine *vm,
                                    const char     *dir);            // #1143
char *find_cccc_bundled_header_path(VirtualMachine *vm,
                                    const char *basename); // #1143 regression
bool cc_file_is_command_line_input(VirtualMachine *vm,
                                   const char     *name);  // #1006
void cc_reject_pragma_operators(VirtualMachine *vm, Token *toks);
// macros.c: the registry seed for input `fi`, or NULL when none was made.
PreparseSeed *cc_preparse_seed(VirtualMachine *vm, int fi);
// #1292: realpath()-canonicalizes a path key (falls back to the literal
// string when realpath() can't resolve it, e.g. a synthetic "<embedded>/..."
// path). Originally private to preprocess.c's `#pragma once`/include-guard
// maps; exported so serialize_type.c/serialize_program.c's
// captured_paths/emit_include_paths keys go through the identical
// canonicalization -- see this function's own doc comment in preprocess.c.
const char *cc_canonical_path_key(VirtualMachine *vm, const char *path);
// A relative path resolves against the process-wide cwd, so every successful
// chdir()/fchdir() must call cc_cwd_changed() to drop the memoized keys.
void cc_cwd_changed(void);
void cc_reset_preprocessor_state_for_next_tu(VirtualMachine *vm); // #1001

// The preprocessor state a file reload swaps out.
typedef struct CcPreprocessorState {
    HashMap macros, pragma_once, include_guards, included_headers, guard_macros;
    CondIncl *cond_incl;
    int       ctx_stack_len, suite_stack_len;
} CcPreprocessorState;
// A saved state ends in exactly one of restore or discard.
CcPreprocessorState cc_preprocessor_save(VirtualMachine *vm);
void cc_preprocessor_restore(VirtualMachine *vm, CcPreprocessorState saved);
void cc_preprocessor_discard(CcPreprocessorState *saved);
CcPreprocessorState cc_preprocessor_begin_reload(VirtualMachine *vm);
// The live table takes the macros `reread` (a table a reload of the file at
// real path `path` ended with) defines there, and loses the ones that file
// defined before and no longer does.
void cc_preprocessor_merge_file(VirtualMachine *vm, HashMap *reread,
                                const char *path);
Token *cc_expand_macros_only(VirtualMachine *vm, Token *tok);
void cc_record_emit_source(VirtualMachine *vm, const char *source);
void cc_record_emit_object(VirtualMachine *vm, Obj *obj);

// #1249: exposed here (defined in src/core/parse_core.c, otherwise declared only
// in the parse_*.c-private src/core/parse_internal.h) so src/cccc/reflection.c's
// MakeWhile/MakeFor/MakeDoWhile builders can hand a builder loop node the
// same kind of unique brk_label/cont_label pointer the ordinary parser path
// does.
char *new_unique_name(VirtualMachine *vm);

// #894: demand-driven comptime declaration index. Defined in src/cccc/macros.c
// (which owns the index's data structures); cc_parse_splice_range is
// defined in src/parse.c (which owns the reentrant declaration parser) and
// called back into from macros.c's resolvers below. See "Pre-parse macro
// declaration context" in docs/macros.md.
bool cc_parse_splice_range(VirtualMachine *vm, Token *tok);
bool cc_comptime_resolve_typename(VirtualMachine *vm, Token *name_tok);
bool cc_comptime_resolve_tag(VirtualMachine *vm, Token *name_tok);
bool cc_comptime_resolve_var(VirtualMachine *vm, Token *name_tok);
bool cc_comptime_resolve_type_name(VirtualMachine *vm, const char *name,
                                   int len);
bool cc_comptime_resolve_value_name(VirtualMachine *vm, const char *name,
                                    int len);
// Whether a runtime object called `name` is static or constexpr.
bool cc_comptime_names_internal_object(VirtualMachine *vm, const char *name);
// Declares `ext` in the runtime unit's file scope for code built before the
// parse.
Obj *cc_declare_runtime_extern(VirtualMachine *vm, Obj *ext);

/*!
 @brief Expand all macro calls in the AST.
 @details Walks the AST and replaces ND_MACRO_CALL nodes with the
             generated AST from executing the corresponding macro function.
             Must be called after cc_parse and before cc_compile.
 @param vm The CCCC instance.
 @param prog Linked list of top-level Obj returned by cc_parse.
*/
void cc_expand_macros(VirtualMachine *vm, Obj *prog);

/*!
 @brief Expand the comptime calls in the definitions a live session just
        parsed (those from `old_head` to the head of the globals list).
 @details Runs the macros on top of the live stack, between
          cc_session_comptime_begin and cc_session_comptime_end. Longjmps on an
          error.
 @param expr An expression outside any definition holding comptime calls, or
        NULL. It is replaced and retyped; new temporaries join the locals.
 @return true on success or when there is nothing to expand.
*/
bool cc_session_expand_macros(VirtualMachine *vm, Obj *old_head, Node **expr);

/*!
 @brief Tokenize and preprocess one piece of session text (a REPL line, a
        debugger expression) against the session's live macro table.
 @param name The file name diagnostics show.
 @param line The line of that file the text starts on.
*/
Token *cc_session_preprocess(VirtualMachine *vm, const char *name,
                             const char *text, int line);

/*!
 @brief Let comptime code run during a REPL unit or reload.
 @details The comptime code is generated above the live code the first time any
          of it runs, and runs on top of the live stack.
*/
void cc_session_comptime_begin(VirtualMachine *vm);

/*!
 @brief Give that code back. Call before compiling the unit and before undoing a
        failed one. Safe to call twice.
*/
void cc_session_comptime_end(VirtualMachine *vm);

/*!
 @brief What a reload needs to undo a rebuild of the comptime program.
*/
typedef struct CcComptimeReload {
    bool          rebuilt; /**< The comptime program was rebuilt. */
    Obj          *prog;    /**< The comptime program before the rebuild. */
    Scope        *context_scope;
    MacroFn     **fn_nodes;
    MacroFn      *fn_saved;
    int           fn_count;
    ComptimeVar **var_nodes;
    ComptimeVar  *var_saved;
    int           var_count;
    char         *data_ptr; /**< Data segment top before fresh storage. */
    int pending_len;        /**< Queued comptime includes before the reload. */
    bool compiled_before;   /**< macro_fns_compiled before the reload. */
    CcCodeMark code;        /**< The rebuild's code above the live code. */
} CcComptimeReload;

/*!
 @brief Apply the comptime functions and variables a reload just
        re-registered.
 @details Unchanged ones are dropped. If any changed or is new, the comptime
          program is built again: variables and statics that still match keep
          their storage and value, a variable whose declaration changed and a
          new one are initialized, and the code is generated above the live
          code only for the initializers and then given back. A first build
          sits on the current file scope.
 @param old_fns Head of the function list before the file was preprocessed.
 @param old_vars Head of the variable list before the file was preprocessed.
 @param old_pending Number of queued comptime includes before the file was
        preprocessed.
 @param path The reloaded file, or NULL for a REPL line (no per-name notes,
        and errors without "reload:").
 @param tok The reloaded file's tokens, or the REPL line's; comptime code may
        name their runtime globals and functions, as in a build. In a REPL
        session the session's earlier input (session_inputs) is indexed too.
 @return false, with the session unchanged and the reason printed, if the
         rebuild fails. Longjmps after the same cleanup on a compile error.
*/
bool cc_comptime_reload(VirtualMachine *vm, MacroFn *old_fns,
                        ComptimeVar *old_vars, int old_pending,
                        CcComptimeReload *st, const char *path,
                        Token *tok);

/*!
 @brief Release what a rebuilt comptime program replaced, once the reload is
        past the point where it can be undone.
*/
void cc_comptime_reload_commit(CcComptimeReload *st);

/*!
 @brief Add a REPL unit that succeeded, preprocessed, to the session's input.
*/
void cc_session_add_input(VirtualMachine *vm, Token *tok);

/*!
 @brief Put back the comptime program that cc_comptime_reload replaced.
*/
void cc_comptime_reload_rollback(VirtualMachine *vm, CcComptimeReload *st);

/*!
 @brief Find a call to a comptime function in a token range.
 @param from First token to look at.
 @param to Last token to look at, or NULL to stop at the end of the stream.
 @return The call's name token, or NULL.
*/
Token *cc_find_comptime_call(VirtualMachine *vm, Token *from, Token *to);

/*!
 @brief Run the file-scope comptime calls of a token stream in a live session.
 @details Removes the calls from the stream and prepends declarations of what
          they generate. A call that fails longjmps to the caller's error
          handler, which must restore vm->compiler.macro_globals.
 @return The definitions the calls generate, or NULL.
*/
Obj *cc_run_file_scope_calls(VirtualMachine *vm, const char *path,
                             Token **tok);

/*!
 @brief Expand the syntax macros and pragma handlers of a token stream in a
        live session, as a build does before its parse.
 @param input The input the stream's registrations were made under.
 @param own The first registration the stream made (NULL: none). Those before
        it that apply to `input` are active from the stream's start.
 @return The definitions the handlers' AST builders generate, or NULL.
*/
Obj *cc_session_expand_syntax(VirtualMachine *vm, const char *path, int input,
                              Token **tok, SyntaxReg *own);

/*! @brief The syntax macro and pragma handler registrations so far. */
typedef struct {
    SyntaxReg  *syntax, *pragma; // the last of each list
    PragmaMiss *misses;
} CcSyntaxMark;

CcSyntaxMark cc_syntax_mark(VirtualMachine *vm);
/*! @brief The first syntax macro registration made after `m`, or NULL. */
SyntaxReg   *cc_syntax_since(VirtualMachine *vm, const CcSyntaxMark *m);
/*! @brief Drop the registrations made after `m`. */
void         cc_syntax_rollback(VirtualMachine *vm, const CcSyntaxMark *m);

/*! @brief What a file re-read by a reload had registered. */
typedef struct {
    SyntaxReg  *syntax, *pragma;
    PragmaMiss *misses; // the whole list before
    HashMap     table;  // the input's macro table for handler output
    int         input;
    bool        whole;  // the whole input's, `table` included
} CcSyntaxReplaced;

/*!
 @brief Take out the registrations a file made under `input`, before it is read
        again: those in `path` (a real path), or with `path` NULL the whole
        input's, whose macro table for handler output goes too.
*/
void cc_syntax_replace_begin(VirtualMachine *vm, int input, const char *path,
                             CcSyntaxReplaced *old);
/*!
 @brief The input the file at real path `path` was read as. `*root` is set when
        it is a command-line input itself rather than a header of one. A file
        of no input belongs to the session (CC_SESSION_INPUT).
*/
int  cc_reload_input(VirtualMachine *vm, const char *path, bool *root);
/*!
 @brief The macros of the input `fn` was compiled in, as they stood at its end,
        or NULL (a session's function: the live table applies).
*/
HashMap *cc_fn_input_macros(VirtualMachine *vm, Obj *fn);
/*! @brief Keep the new registrations. */
void cc_syntax_replace_commit(CcSyntaxReplaced *old);
/*! @brief Drop the registrations made since `since` and put `old` back. */
void cc_syntax_replace_rollback(VirtualMachine *vm, CcSyntaxReplaced *old,
                                const CcSyntaxMark *since);

/*!
 @brief Expand a single ND_MACRO_CALL node using the already-compiled macros.
 @details Called from cc_finalize_macro_gvar_inits while in_macro_expansion is
 true. Must only be called after compile_all_macros has run (i.e. from within
             cc_expand_macros or cc_finalize_macro_gvar_inits).
 @param vm The CCCC instance.
 @param node The node to expand; must be non-NULL.
 @return The expanded (replacement) node, or the original node if not
 ND_MACRO_CALL.
*/
Node *cc_eager_expand_macro_call(VirtualMachine *vm, Node *node);

/*!
 @brief True if any node in the expression tree is an ND_MACRO_CALL.
*/
bool cc_expr_contains_macro_call(Node *node);

/*!
 @brief Expand the comptime macro calls in an expression the parser needs as a
 constant (case label, enumerator value, array length, _Static_assert).
 @details Compiles the macro program on first use, then runs the calls now
 instead of in the post-parse pass.
 @return The expanded node, or `node` unchanged if it has no macro call.
*/
Node *cc_expand_const_macro_calls(VirtualMachine *vm, Node *node);

/*!
 @brief Finalize global variable initializers that were deferred due to macro
 calls.
 @details During cc_parse, gvar initializers containing ND_MACRO_CALL are
 deferred (their has_pending_macro_init flag is set and the Initializer tree
 stored in constexpr_init). This function, called from cc_expand_macros after
 macros are compiled and expanded, processes those deferred initializers: it
 expands the macro calls via transform_node and then serializes the result to
 .data.
 @param vm The CCCC instance.
 @param prog Linked list of top-level Obj returned by cc_parse.
*/
void cc_finalize_macro_gvar_inits(VirtualMachine *vm, Obj *prog);

/*!
 @brief Serialize a program AST back to C source code.
 @details Used with -m/--dump-expanded and --lowered to output
             macro-expanded source that can be compiled with gcc or other
             C compilers.
 @param f Output file stream.
 @param vm The CCCC instance.
 @param prog Program AST to serialize.
 @param generated_only If true, only serialize objects created by pragma macros
                       (those with is_macro_generated set). Used with
 --lowered.
 @param emit_test_harness If true, additionally emit a standalone TAP test
                          harness (assert runtime, test table, main()) for
                          the program's [[cccc::test]] functions. Used with
                          --testing=native (#1033); ignored when
                          generated_only is true.
 @param no_emit_tests If true, [[cccc::test]] function bodies are dropped
                      entirely instead of being emitted inert (#1272).
                      [[cccc::build]]/[[cccc::build_target]] bodies are
                      always dropped regardless of this flag -- their
                      __builtin_build_* calls have no native lowering.
*/
void cc_serialize_program(FILE *f, VirtualMachine *vm, Obj *prog,
                          bool generated_only, bool emit_test_harness,
                          bool no_emit_tests);

/*!
 @brief Link multiple parsed programs (Obj lists) into a single program.
 @details Takes an array of Obj* programs and combines them into one
             linked list. This allows multiple source files to be compiled
             together into a single program. The function handles duplicate
             definitions by preferring definitions over declarations.
 @param vm The CCCC instance.
 @param progs Array of Obj* programs (linked lists from cc_parse).
 @param count Number of programs in the array.
 @return A single merged Obj* linked list containing all objects.
*/
Obj *cc_link_progs(VirtualMachine *vm, Obj **progs, int count);

/*!
 @brief Compile the parsed program (Obj list) into VM bytecode.
 @param vm The CCCC instance.
 @param prog Linked list of top-level Obj returned by cc_parse.
*/
void cc_compile(VirtualMachine *vm, Obj *prog);

/*!
 @brief Incrementally compile only the globals prepended to
           vm->compiler.globals since `old_head` -- for the REPL (ticket #661).
 @param vm The CCCC instance. On first call this lazily allocates VM segments
           the same way cc_compile does.
 @param old_head The value of vm->compiler.globals captured *before* the new
           unit was parsed/synthesized. Everything from vm->compiler.globals
           up to (but not including) old_head is treated as new.
 @details Unlike cc_compile/gen(), this never resets or re-lays-out
             already-compiled globals or functions: their code_addr, data
             offsets, and current runtime contents are left untouched, so
             prior REPL evaluations' side effects (mutated globals, pointers
             into the data/text segment) remain valid. New function calls may
             still target any previously-compiled function.
*/
void cc_repl_compile_new(VirtualMachine *vm, Obj *old_head);

/*!
 @brief cc_repl_compile_new that records what it appended in `mark` (NULL:
 none).
*/
void cc_repl_compile_new_marked(VirtualMachine *vm, Obj *old_head,
                                CcCodeMark *mark);

/*!
 @brief Start recording a compile in `mark` (hole fields set beforehand are
        kept).
*/
void cc_code_mark_begin(VirtualMachine *vm, CcCodeMark *mark);

/*!
 @brief Finish the compile recorded by cc_code_mark_begin.
 @param new_fns Functions the compile added.
 @param new_vars Globals the compile added.
*/
void cc_code_mark_end(VirtualMachine *vm, CcCodeMark *mark, int new_fns,
                      int new_vars);

/*!
 @brief Give back the code and data of a throw-away wrapper compile.
 @details Text at the top is rolled back; text below later code becomes a
          hole (filled with HOLE words) that cc_text_hole_find offers to the
          next compile, and data does the same (cc_data_hole_find). Text is
          kept when the compile added any function besides the wrapper or a
          global label, and data when it added a global (a string literal, a
          static), unless `mark->confined` says no address escaped. A compile
          that never finished (`!mark->ended`) gives back whatever it emitted.
 @return 1 if the text was given back (or the compile emitted none), 0 if
         it must wait (condition wrappers are running), -1 if the text must
         stay.
*/
int cc_code_release(VirtualMachine *vm, CcCodeMark *mark);

/*!
 @brief cc_code_release, and if code was compiled after the wrapper, remember
        it and retry whenever a later release succeeds.
*/
void cc_code_discard(VirtualMachine *vm, CcCodeMark *mark);

/*!
 @brief Find the smallest reclaimed text hole of at least `words` words.
 @return true and its word range [*start, *end) if there is one.
*/
bool cc_text_hole_find(VirtualMachine *vm, Pc words, Pc *start, Pc *end);

/*!
 @brief Find the smallest reclaimed data hole of at least `bytes` bytes.
 @return true and its range [*start, *end) if there is one.
*/
bool cc_data_hole_find(VirtualMachine *vm, size_t bytes, char **start,
                       char **end);

/*!
 @brief Can no address `wrapper` makes outlive its run?
 @details True when the wrapper (and the block literals in it) store only to
          its own locals, call no user function, pass pointers or blocks only
          to FFI functions that keep none, and either return a non-pointer or
          `result_dropped`. Run it on the wrapper after the compile and set
          CcCodeMark::confined from it.
*/
bool cc_wrapper_is_confined(VirtualMachine *vm, Obj *wrapper,
                            bool result_dropped);

/*! @brief Retry the discarded wrappers that were waiting on later code. */
void cc_code_retry_dead(VirtualMachine *vm);

/*!
 @brief Allocate the RETBUF rotating pool (struct/union/wide-_BitInt
        by-value returns) at the current end of the data segment.
 @param vm The virtual machine.
 @discussion Idempotent -- guarded on slot 0 being unset -- so it is safe to
             call from gen()'s whole-program pass, cc_repl_compile_new()'s
             incremental pass, and compile_macro_program()'s comptime pass
             without double-allocating.
*/
void cc_alloc_return_buffer_pool(VirtualMachine *vm);

// A global with no initial value, which a definition completes in place.
typedef struct {
    Obj    *obj;
    Obj     saved;
    ObjAttr attr; // contents of saved.ext_attr
    ObjInit init; // contents of saved.ext_init
} CcSavedGlobal;

/*!
 @brief Captured compiler scope/globals/locals state, taken before parsing
           or synthesizing a one-off expression (REPL line or debugger
           condition) so a failed attempt can be rolled back without
           disturbing earlier, successful state. Implemented in src/cccc/repl.c;
           shared by the REPL (src/cccc/repl.c) and the debugger's conditional
           breakpoint evaluator (src/cccc/debugger.c, ticket 113).
*/
typedef struct {
    bool                  in_type_lookahead, in_const_gvar_init,
                          in_bitfield_width, in_generic_assoc;
    int                   proto_params, dead_code_depth, fn_nesting_depth,
                          cleanup_scope_depth, brk_cleanup_depth,
                          cont_cleanup_depth;
    Obj                  *initializing_var;
    struct RangeScope    *range;
    bool                  draining_member_attrs;
    Token                *type_name_candidate;
    PendingMemberAttrs   *pending_member_attrs, *pending_member_attrs_tail;
    PendingParamAttrs    *pending_param_attrs;
    Node                 *current_switch, *gotos, *labels;
    char                 *brk_label, *cont_label;
    CleanupChainNode     *cur_cleanup_chain;
} CcParseTransient;

typedef struct {
    CcParseTransient transient;
    HashMap       var_map_snap;
    HashMap       tag_map_snap;
    VarScopeNode *vars_head;
    TagScopeNode *tags_head;
    Obj          *globals_head;
    Obj          *locals_head;
    Obj         **bodiless; // prototypes, which a definition completes in place
    int           num_bodiless;
    CcSavedGlobal *uninit;
    int            num_uninit;
    size_t         tls_size;
    int            unsized_slots;
} CcExprSnapshot;

/*!
 @brief Capture the current scope/globals/locals state.
 @param vm The CCCC instance. vm->compiler.scope must be non-NULL.
*/
CcExprSnapshot cc_expr_snapshot(VirtualMachine *vm);
CcParseTransient cc_parse_transient_save(VirtualMachine *vm);
CcParseTransient cc_parse_transient_reset(VirtualMachine *vm);
void cc_parse_transient_restore(VirtualMachine *vm, const CcParseTransient *t);

/*!
 @brief Free the bucket-array copies taken by cc_expr_snapshot, for a unit
           that succeeded and whose state should be kept as-is.
*/
void cc_expr_snapshot_discard(CcExprSnapshot *snap);

/*!
 @brief Roll vm->compiler.scope/globals/locals back to a prior
           cc_expr_snapshot, discarding anything a failed unit added.
           Obj/Node/scope-entry memory the failed unit allocated is
           arena-allocated and simply becomes unreachable rather than freed.
*/
void cc_expr_snapshot_restore(VirtualMachine *vm, CcExprSnapshot *snap);

/*!
 @brief Run a compiled zero-argument wrapper function once on the
           persistent VM and read its result, mirroring the save/reset/run/
           restore pattern execute_macro_fn (src/cccc/macros.c) uses for comptime
           macro bodies -- but reading the *runtime* return registers
           (REG_A0 / FREG_A0) rather than a comptime AST-node result.
 @param vm The CCCC instance.
 @param fn The compiled wrapper function to execute.
 @param out_i Receives REG_A0 (integer/pointer result). May be NULL.
 @param out_f Receives FREG_A0.f64 (float/double result). May be NULL.
*/
void cc_expr_exec_wrapper(VirtualMachine *vm, Obj *fn, long long *out_i,
                          double *out_f);

/*!
 @brief Execute the compiled program within the VM.
 @param vm The CCCC instance containing compiled bytecode.
 @param argc Argument count to pass to the program's main().
 @param argv Argument vector (NUL-terminated array of strings).
 @return Program exit code returned by main().
*/
int cc_run(VirtualMachine *vm, int argc, char **argv);

/*!
 @brief Execute the compiled program starting at a specific bytecode address.
 @param vm The CCCC instance containing compiled bytecode.
 @param entry Program counter (instruction index) to start execution from.
 @param argc Argument count to pass to the program.
 @param argv Argument vector.
 @return Program exit code.
*/
int cc_run_at(VirtualMachine *vm, Pc entry, int argc, char **argv);

/*!
 @brief Print a token stream to stdout (useful for debugging the
           preprocessor and tokenizer).
 @param tok Head of the token stream to print.
*/
void cc_print_tokens(Token *tok);

/*!
 @brief Disassemble the compiled bytecode to stdout.
 @param vm The CCCC instance containing compiled bytecode.
*/
void cc_disassemble(VirtualMachine *vm);

/*!
 @brief Output C header declarations as JSON for FFI wrapper generation.
 @details Serializes function signatures, struct/union definitions, enum
             declarations, and global variables from the parsed AST to JSON
             format. The output includes full type information with recursive
             expansion of pointers, arrays, and aggregate types. Storage class
             specifiers (static, extern) are included. Function bodies are not
             serialized - only signatures.

             The JSON output format is:
             {
               "functions": [...],
               "structs": [...],
               "unions": [...],
               "enums": [...],
               "variables": [...]
             }
 @param f Output file stream (e.g., stdout or file opened with fopen).
 @param prog Head of the parsed AST object list (from cc_parse).
*/
void cc_output_json(FILE *f, Obj *prog);

/*!
 @brief Output source map as JSON to a file for debugging tools.
 @details Outputs source maps in JSON format, mapping bytecode PC offsets
             to source locations with file, line, and column information.
 @param vm The CCCC instance with source map data.
 @param f Output file stream.
*/
void cc_output_source_map_json(VirtualMachine *vm, FILE *f);

/*!
 @brief Add a breakpoint at a specific program counter.
 @param vm The CCCC instance.
 @param pc Instruction-word index where breakpoint should be set.
 @return Breakpoint index (an existing one at `pc` is reused), or -1 when
           every slot is taken.
*/
int cc_add_breakpoint(VirtualMachine *vm, Pc pc);

/*!
 @brief Remove a breakpoint by index.
 @param vm The CCCC instance.
 @param index Breakpoint index to remove.
 @return 0, or -1 when no breakpoint has that index.
*/
int cc_remove_breakpoint(VirtualMachine *vm, int index);

/*!
 @brief Enter interactive debugger REPL (Read-Eval-Print Loop).
 @param vm The CCCC instance.
 @details Provides an interactive shell for debugging with commands like:
             - break/b: Set breakpoint
             - continue/c: Continue execution
             - step/s: Single step
             - next/n: Step over
             - finish/f: Step out
             - print/p: Print registers
             - stack/st: Print stack
             - help/h: Show help
*/
void cc_debug_repl(VirtualMachine *vm);

/*!
 @brief Number of call frames the debugger can address, innermost first.
 @details Frames end at the root of the current vm_eval (main, a host
             callback or a signal handler). A function paused at its entry
             counts as frame 0 before its frame exists.
 */
int cc_debug_frame_count(VirtualMachine *vm);

/*!
 @brief Selects the frame that `print` and `return` use; resets to 0 whenever
           execution resumes.
 @return 0 on success, nonzero if `frame` is out of range.
 */
int cc_debug_select_frame(VirtualMachine *vm, int frame);

/*!
 @brief Schedules popping `frame` as if it returned `expr`.
 @param expr C expression converted to the function's return type, evaluated
               in `frame`'s scope; NULL leaves the return registers as they
               are. Struct results are returned through the callee's return
               buffer.
 @return 0 on success (applied when execution resumes), nonzero with a
           diagnostic on stderr if rejected (after a host fault, outside the
           frame range, or `expr` fails to compile).
 @param run_cleanups Run the `[[cleanup]]` handlers the popped frames still
               owe, innermost frame first. A handler that fails rejects the
               call. False skips them with a warning.
 @details Does not undo other side effects of the popped frames.
 */
int cc_debug_return(VirtualMachine *vm, int frame, const char *expr,
                    bool run_cleanups);

/*!
 @brief Schedules re-entering `frame`'s function from the start with its
           original arguments.
 @param run_cleanups As for cc_debug_return, for `frame` and the frames
               inside it.
 @return 0 on success (applied when execution resumes), nonzero with a
           diagnostic on stderr if rejected. Needs an explicit -g: frames are
           snapshotted at entry. Re-enters the newest body of a redefined
           function (cc_redefine_function).
 */
int cc_debug_restart(VirtualMachine *vm, int frame, bool run_cleanups);

/*!
 @brief Replaces the function `name` with the definition in `src` while the
           program is paused or running.
 @return 0 on success, nonzero with a diagnostic on stderr if `name` is not a
           function of the last file, `src` fails to compile or does not
           define `name`, or after a host fault.
 @details Wraps cc_redefine_function and moves breakpoints that pointed into
             the replaced body onto the new one (dropping those whose line is
             gone). Frames already running the old body finish in it; combine
             with cc_debug_restart to run the new body from the start of the
             current call. The new source's lines belong to the file
             `<repl>`.
 */
int cc_debug_fix(VirtualMachine *vm, const char *name, const char *src);

/*!
 @brief Run an interactive top-level read-eval-print loop on a VM.
 @param vm The CCCC instance. Must already be initialized via cc_init and
            configured (flags, entry name, FFI policy, etc.) exactly as for
            a normal compile; cc_run_repl does not call cc_init itself.
 @details Distinct from cc_debug_repl (src/cccc/debugger.c), which is scoped to
             breakpoint-time inspection of an already-running program.
             cc_run_repl instead drives a persistent top-level session: it
             reads C source a line (or multi-line block) at a time, classifies
             each unit as a declaration (persisted into the session's global
             scope) or an expression (compiled into a synthetic wrapper
             function and executed on the VM, with the typed result printed),
             and supports session commands (:help, :quit, :type, :load).
             A failed parse rolls back the session's symbol-table state
             rather than corrupting it. Returns when the session ends
             (:quit or EOF on stdin), unless a guest thread is still running,
             when the process exits with status 0.
 @param startup Units run before the first prompt, such as `#include` lines.
 @return 0, or 1 without starting the session when a startup unit fails.
*/
int cc_run_repl(VirtualMachine *vm, const char *const *startup,
                int startup_count);

/*!
 @brief Sets up a persistent REPL session on `vm` (global scope, segments,
           stack) without reading any input, so an embedder can drive it with
           cc_repl_eval() and cc_redefine_function().
 @details Declared function definitions may be redefined for the rest of the
             session.
 */
void cc_repl_init(VirtualMachine *vm);

/*!
 @brief Hot-reloads functions: compiles the declarations in `src`, where a
           function that is already defined is replaced by the new definition.
 @return 0 on success. Nonzero if `src` fails to parse or type-check, is not a
           declaration, or redefines a function with a different signature; the
           diagnostic is printed to stderr and the session is left unchanged.
 @details VM-only. Later calls, function pointers taken earlier and FFI
             callbacks reach the new body; frames already running the old body
             finish in it. Block-scope statics keep their storage when the new
             body declares one of the same name and type. Callable from inside
             running guest code.
 */
int cc_redefine_function(VirtualMachine *vm, const char *src);

/*!
 @brief Reloads a source file of the running program: re-reads it, redefines
           the functions whose bodies changed and adds its new definitions.
 @return 0 on success. Nonzero if the file cannot be read, does not parse, is
           not a file of the program, or changes a function signature, a type's
           layout or a global's type; the diagnostic is printed to stderr and
           the session is left unchanged.
 @details VM-only. Unchanged functions are not compiled again, and globals and
             file-scope statics keep their storage and values without running
             their initializers again. Definitions removed from the file stay.
             Frames already running an old body finish in it.
 */
int cc_debug_reload(VirtualMachine *vm, const char *path);

/*!
 @brief Evaluates one expression (or declaration) in a REPL session.
 @param result Receives the integer value of an expression; may be NULL.
 @return 0 on success, nonzero on a recoverable error (diagnostic printed).
 */
int cc_repl_eval(VirtualMachine *vm, const char *expr, long long *result);

/*!
 @brief Reads the declarations and expressions of a file into a REPL session
           (the `:load` command). Its definitions belong to that file, so
           cc_debug_reload() can reload it.
 @return 0 if the file was read, nonzero if it could not be opened.
 */
int cc_repl_load_file(VirtualMachine *vm, const char *path);

/*!
 @brief Add a watchpoint at a specific memory address.
 @param vm The CCCC instance.
 @param address Memory address to watch.
 @param size Size of memory region to watch (in bytes).
 @param type Watchpoint type flags (WATCH_READ | WATCH_WRITE | WATCH_CHANGE).
 @param expr Original expression string (for display purposes).
 @return Watchpoint index, or -1 if failed (too many watchpoints).
*/
int cc_add_watchpoint(VirtualMachine *vm, void *address, int size, int type,
                      const char *expr);

/*!
 @brief Map a program counter to the name of the enclosing function.
 @param vm The CCCC instance.
 @param pc Instruction-word index (as returned by __builtin_return_address).
 @return The C function name string if the PC falls within a known function's
         code range, or NULL if not found. The returned pointer is owned by the
         VM and remains valid for the lifetime of the vm. This function does
         NOT require the debugger / -g to be enabled.
*/
const char *cc_pc_to_name(VirtualMachine *vm, Pc pc);

/*!
 @brief Map a program counter to a source file name and line number.
 @param vm The CCCC instance.
 @param pc Instruction-word index (as returned by __builtin_return_address).
 @param out_file On success, receives a pointer to the source file name string
                 (owned by the VM). Set to NULL on failure.
 @param out_line On success, receives the 1-based line number. Set to 0 on
                 failure.
 @return 1 if the source location was found, 0 if not. Requires the program to
         have been compiled with -g (debugger/source-map enabled); without -g
         this always returns 0 with out_file=NULL, out_line=0.
*/
int cc_pc_to_source(VirtualMachine *vm, Pc pc, const char **out_file,
                    int *out_line);

/*!
 @brief Get source file location for a given program counter.
 @param vm The CCCC instance.
 @param pc Instruction-word index.
 @param out_file Pointer to receive the source File pointer (can be NULL).
 @param out_line Pointer to receive the line number (can be NULL).
 @return 1 if location found, 0 if not found.
*/
int cc_get_source_location(VirtualMachine *vm, Pc pc, File **out_file,
                           int *out_line, int *out_col);

/*!
 @brief Find program counter index for a given source location.
 @param vm The CCCC instance.
 @param file Source file (NULL to search in any file).
 @param line Line number to find.
 @return Program counter index, or CCCC_INVALID_PC if not found.
*/
Pc cc_find_pc_for_source(VirtualMachine *vm, File *file, int line);

/*!
 @brief Find program counter index for a function entry point by name.
 @param vm The CCCC instance.
 @param name Function name to find.
 @return Program counter index, or CCCC_INVALID_PC if not found.
*/
Pc cc_find_function_entry(VirtualMachine *vm, const char *name);

/*!
 @brief Look up a debug symbol by name in current scope.
 @param vm The CCCC instance.
 @param name Symbol name to look up.
 @return Pointer to DebugSymbol if found, NULL otherwise.
*/
DebugSymbol *cc_lookup_symbol(VirtualMachine *vm, const char *name);

//
// CLI driver support -- used by src/cccc/main.c (the `cccc` command-line front
// end) and defined by the source file named in each comment. Not part of
// the embedding API surface proper, but exposed here (rather than
// internal.h) because their only caller outside their own definer is
// main.c.
//

// tokenize.c
void cc_output_preprocessed(FILE *f, VirtualMachine *vm, Token *tok);

// preprocess.c
void init_mode_macros(VirtualMachine *vm);

// vm.c
void cc_vm_profile_print(VirtualMachine *vm, FILE *f, bool include_run);
int cc_vm_profile_write_json(VirtualMachine *vm, FILE *f, const char *mode,
                             const char *input_name, bool include_run);

// host_backtrace.c
/*!
 @brief Initialise libbacktrace state and warm up DWARF/Mach-O caches.
 @param argv0 Used to locate the running binary.
 @details Must be called once at process startup (not in a signal
 handler) before cc_host_backtrace_install_fatal().
*/
void cc_host_backtrace_init(const char *argv0);

/*!
 @brief Install top-level crash handlers (SIGSEGV/SIGBUS/SIGFPE/SIGILL)
 that print a host C backtrace to stderr then re-raise the signal so the
 process dies with the original signal/exit code.
 @details No-op when CCCC_HAS_BACKTRACE is off or on Windows.
*/
void cc_host_backtrace_install_fatal(void);

// dump_ast.c
void cc_dump_ast(FILE *f, Obj *prog, int verbose);
void cc_dump_ast_json(FILE *f, Obj *prog, int verbose);

// testing.c / debugger.c
void cc_load_test_runtime(VirtualMachine *vm);
void cc_load_symbolize_runtime(VirtualMachine *vm);
/*!
 @brief Run all [[cccc::test]] functions in a compiled program.
 @param vm The CCCC instance.
 @param prog The compiled program (from cc_parse/cc_compile).
 @param opts Test selection/output options; see CcTestOptions.
 @return Process exit code (0 on all tests passing).
*/
int cc_run_tests(VirtualMachine *vm, Obj *prog, const CcTestOptions *opts);

// exec.c
char *make_tmp_path(const char *suffix);

// Native compile flags extracted from a CCCC vm instance, forwarded to
// a native build and --build target compiles.
typedef struct {
    const char **inc_paths;
    int          inc_paths_count;
    const char **lib_paths;
    int          lib_paths_count;
    const char **libs;
    int          libs_count;
    const char **defines;
    int          defines_count;
    const char **undefs;
    int          undefs_count;
    const char  *std_arg;
} CcNativeCompileArgs;

// build.c (--build mode)
typedef struct {
    const char *entry_name;  // --build-entry override, or NULL
    const char **target_names; // --build-target names; target_count == 0 builds all
    int          target_count;
    const char *out_dir;     // -O/--build-out-dir, or NULL (default "build")
    int         verbose;     // -v (also enables host-runner verbose output)
    int build_verbose; // --build-verbose: per-target headers + command lines
    int quiet;         // --build-quiet: suppress per-step command lines
    int keep_going;    // --build-keep-going: continue past target failures
    int dry_run;       // --build-dry-run: print commands, run nothing
    int jobs; // --build-jobs=N: parallel source compile slots (0/1 = serial)
    const CcNativeCompileArgs
                *defaults;   // CLI -I/-D/-U/--std forwarded to each target
    const char **tool_allow; // --build-tool-allow names (NULL = allow-all)
    int          tool_allow_count;
    int list_targets;    // --build-list-targets: print factory names and exit
    const char *profile; // --build-profile=NAME:
                         // debug|release|relwithdebinfo|minsizerel
    const char *cross_triple; // --build-triple=TRIPLE: clang-style cross target
                              // triple (#547)
    const char
        *cross_cc; // --build-cc=COMPILER: override CC binary globally (#547)
    const char *build_cache; // --build-cache[=PATH]: NULL=off, ""=default path,
                             // else given path (#546)
    const char **build_options; // --build-option=key=value strings (#559)
    int          build_options_count;
    int  build_install; // --build-install: copy artifacts after build (#560)
    bool watch;         // --watch: register the build's inputs with the watcher
    const char **user_args; // positional args after -- on the CLI (#558)
    int          user_args_count;
    const char  *argv0;     // the cccc process's own argv[0]; cc_run_build
                            // resolves it to an absolute path and uses it as
                            // the compiler for CcccExecutable targets (#1133)
} CcBuildOptions;

void cc_load_build_runtime(VirtualMachine *vm);
/*!
 @brief Run a [[cccc::build]] script's build graph.
 @param vm The CCCC instance.
 @param prog The compiled build script (from cc_parse/cc_compile).
 @param opts Build target/output options; see CcBuildOptions.
 @return Process exit code (0 on success).
*/
int cc_run_build(VirtualMachine *vm, Obj *prog, const CcBuildOptions *opts);

#ifdef __cplusplus
}
#endif
#endif
