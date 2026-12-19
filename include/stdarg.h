/*
 * stdarg.h - Variable Argument Lists
 * CCCC C Compiler - Standard C Library Header
 *
 * Implements C99/C11 variable argument list support for the CCCC VM.
 *
 * Stack Layout for Variadic Functions (after ENT3):
 *   Stack Args      (call args 8+, caller's frame)
 *   [arg9]          ← bp[+3]
 *   [arg8]          ← bp[+2]   (first stack-passed arg)
 *   [ret_addr]      ← bp[+1]
 *   [old_bp]        ← bp[+0]   (base pointer points here)
 *   ---- callee frame below ----
 *   [param0]        ← bp[-1]   (spilled from REG_A0)
 *   [param1]        ← bp[-2]   (spilled from REG_A1)
 *   ...
 *   [param7]        ← bp[-8]   (spilled from REG_A7, last register arg)
 *   [locals...]     ← bp[-9] and below
 *
 * Register-based calling: first 8 args in REG_A0-A7, spilled by ENT3.
 * Args 9+ are pushed to stack before CALL. ENT3 copies fixed stack-passed
 * parameters into callee local slots; va_arg reads the remaining variadic tail
 * from the caller's stack area.
 *
 * va_list is a struct that tracks position in both regions and knows
 * when to switch from the register-spill area to the stack args area.
 */

// The guard is outermost so the comptime preprocess, which clears detected
// guards, reads this header again.
#ifndef __CCCC_STDARG_H
#define __CCCC_STDARG_H

/*
 * va_list type: struct tracking position in two memory regions
 * - reg_ptr: current position in spilled register area (bp[-1...-8])
 * - stack_ptr: current position in stack args area (bp[+2...])
 * - reg_count: number of register-spill slots remaining before switching
 *
 * The fields total 24 bytes. A native build folds sizeof(va_list) against this
 * layout but compiles against the host's, which is 8 bytes on macOS arm64 and
 * 32 on glibc x86_64 and aarch64; `__reserved` pads the struct to 64 bytes so
 * the folded size always over-allocates.
 */
struct __cccc_va_list {
    char *reg_ptr;        /* Current position in register spill area */
    char *stack_ptr;      /* Current position in stack overflow area */
    int   reg_count;      /* Remaining slots in register spill area */
    char  __reserved[40]; /* headroom for the real host va_list size */
};
typedef struct __cccc_va_list va_list;

/*
 * va_start(ap, last) / va_start(ap) - Initialize va_list
 * @ap:   va_list to initialize
 * @last: name of the last fixed parameter before '...'; optional in C23 and
 *        never evaluated. C23 ignores any further arguments.
 *
 * Computes:
 * - reg_ptr: address of the first variadic arg's register-spill slot
 * - stack_ptr: address of the first stack variadic arg
 * - reg_count: how many varargs fit in the remaining register spill slots
 *
 * Stack geometry: ENT3 spills the 8 argument registers to bp[-1-canary]
 * downward, so named parameter i lives at bp[-(i+1)-canary] and the first
 * variadic one at bp[-(N+1)-canary] for N named parameters. Params past the
 * eighth are copied into local slots by ENT3; the first stack variadic arg
 * follows them in the caller's frame.
 *
 * N comes from __cccc_va_named_count(), which codegen replaces with the length
 * of the enclosing function's parameter list (the list ENT3 spills), so the
 * geometry never depends on where `last` itself ended up.
 * __builtin_frame_address compiles to LEA 0, which gives bp. With
 * stack-canaries, FRMENT reserves bp[-1] for the canary and shifts everything
 * one slot lower; __cccc_va_canary_slots() is 1 then, else 0.
 *
 * a native build: __cccc_va_start() (src/core/parse_postfix.c) wraps this expansion as
 * its trailing argument and stamps `ap`/`last` onto it as serializer
 * annotation (Node.va_form, src/cccc.h). VM codegen sees only this expansion;
 * the serializer (serialize_stmt, src/serialize.c) prints the real host
 * `va_start(ap, last)` instead of walking it.
 */
#define __CCCC_VA_START_IMPL(ap)                                                 \
    ({                                                                           \
        long long *__bp    = (long long *)__builtin_frame_address(0);            \
        int        __named = __cccc_va_named_count();                            \
        (ap).reg_ptr   = (char *)(__bp - __named - 1 - __cccc_va_canary_slots()); \
        (ap).reg_count = __named < 8 ? 8 - __named : 0;                          \
        (ap).stack_ptr = (char *)(__bp + 2 + (__named > 8 ? __named - 8 : 0));   \
        (void)0;                                                                 \
    })

#if __STDC_VERSION__ >= 202311L
/* C23: arguments after the first one following `ap` are ignored. */
#define __CCCC_VA_FIRST(last, ...) last
#define va_start(ap, ...)                                                      \
    __cccc_va_start(ap __VA_OPT__(, __CCCC_VA_FIRST(__VA_ARGS__)),             \
                    __CCCC_VA_START_IMPL(ap))
#else
#define va_start(ap, last) __cccc_va_start(ap, last, __CCCC_VA_START_IMPL(ap))
#endif

/*
 * va_arg(ap, type) - Retrieve next argument
 * @ap:   va_list to read from
 * @type: type of the argument to retrieve
 *
 * If reg_count > 0: read from reg_ptr, decrement both reg_ptr and reg_count
 * Else: read from stack_ptr, increment stack_ptr
 *
 * For floating-point types, we cast to double* to get correct IEEE 754 value.
 *
 * The fp vs non-fp split uses __builtin_choose_expr (not a runtime "?:") so
 * that each arm has a single, consistent element type.  A plain conditional
 * would fuse the double and 'type' arms via the usual arithmetic conversions
 * and mistype the result (e.g. typing va_arg(ap,int*) as double), which then
 * breaks a dereference or member access on the result.
 *
 * A _Complex, struct or union value is a third case, checked via
 * __builtin_classify_type(*(type *)0) == 9, 12 or 13. The operand is never
 * evaluated -- like sizeof(expr), only its type is inspected -- so the null
 * dereference is compile-time only. Unlike a scalar, such an argument does NOT
 * live directly in its 8-byte slot: the call site always passes it BY POINTER to a
 * caller-frame scratch copy (see gen_complex_arg_ptr in
 * src/core/codegen_addr.c), so it always occupies exactly one slot and never
 * straddles the register/stack boundary. The arm therefore reads the slot as
 * a pointer and derefs it, one extra level of indirection versus the scalar
 * arms.
 *
 * __cccc_va_arg (src/core/parse_postfix.c) parses `ap` and `type` a
 * second, independent time to stamp them as serializer annotation onto
 * the returned impl node -- the __builtin_choose_expr chain below is
 * parsed and returned completely unchanged (already reduced to a single
 * arm by the time __cccc_va_arg sees it, since __builtin_choose_expr
 * itself discards its unchosen arm at parse time), so VM codegen is
 * unaffected; only the serializer prints the real host `va_arg(ap, type)`
 * form using the annotation instead of walking this subtree.
 */
#define va_arg(ap, type)                                                       \
    __cccc_va_arg(                                                             \
        ap, type,                                                              \
        __builtin_choose_expr(                                                 \
            __builtin_types_compatible_p(type, double) ||                      \
                __builtin_types_compatible_p(type, float),                     \
            (((ap).reg_count > 0)                                              \
                 ? (--((ap).reg_count),                                        \
                    (*(double *)(((ap).reg_ptr) -= 8, ((ap).reg_ptr) + 8)))    \
                 : (*(double *)(((ap).stack_ptr) += 8,                         \
                                ((ap).stack_ptr) - 8))),                       \
            __builtin_choose_expr(                                             \
                __builtin_classify_type(*(type *)0) == 9 ||                    \
                    __builtin_classify_type(*(type *)0) == 12 ||               \
                    __builtin_classify_type(*(type *)0) == 13,                 \
                (((ap).reg_count > 0)                                          \
                     ? (--((ap).reg_count),                                    \
                        (*(type *)(*(void **)(((ap).reg_ptr) -= 8,             \
                                              ((ap).reg_ptr) + 8))))           \
                     : (*(type *)(*(void **)(((ap).stack_ptr) += 8,            \
                                             ((ap).stack_ptr) - 8)))),         \
                (((ap).reg_count > 0)                                          \
                     ? (--((ap).reg_count),                                    \
                        (*(type *)(((ap).reg_ptr) -= 8, ((ap).reg_ptr) + 8)))  \
                     : (*(type *)(((ap).stack_ptr) += 8,                       \
                                  ((ap).stack_ptr) - 8))))))

/*
 * va_end(ap) - Cleanup va_list
 * @ap: va_list to cleanup
 *
 * No-op in this implementation. Included for C standard compliance.
 *
 * still a no-op VM-side (__cccc_va_end just stamps the
 * annotation and returns ((void)0) unchanged) -- the real host va_end()
 * is also a no-op on every supported host, but the serializer prints it
 * anyway for source fidelity, in case a future host ever needs it to do
 * real work.
 */
#define va_end(ap) __cccc_va_end(ap, ((void)0))

/*
 * va_copy(dest, src) - Copy va_list (C99)
 * @dest: destination va_list
 * @src:  source va_list
 *
 * Struct assignment copies all fields.
 *
 * __cccc_va_copy stamps the annotation; the struct assignment
 * itself is unchanged.
 */
#define va_copy(dest, src) __cccc_va_copy(dest, src, ((dest) = (src)))

/*
 * __builtin_va_* aliases
 *
 * GCC exposes these alternative names for the va_arg family.  They are aliased
 * to the corresponding va_* macros here so that code using either form works
 * identically when <stdarg.h> is included.
 *
 * Note: the preprocessor defines __builtin_va_list and __gnuc_va_list as
 * 'struct __cccc_va_list' (preprocess.c), so system headers' own va_list
 * typedefs name this same struct.
 */
#if __STDC_VERSION__ >= 202311L
#define __builtin_va_start(ap, ...) va_start(ap __VA_OPT__(, ) __VA_ARGS__)
#else
#define __builtin_va_start(ap, last) va_start(ap, last)
#endif
#define __builtin_va_end(ap)         va_end(ap)
#define __builtin_va_copy(d, s)      va_copy(d, s)
#define __builtin_va_arg(ap, type)   va_arg(ap, type)

#endif /* __CCCC_STDARG_H */
