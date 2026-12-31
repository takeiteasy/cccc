/*
 CCCC: Comprehensive C Compiler Companion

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

/*!
 @file cccc.h
 @brief The public API: compile C source and run it in the VM from a host
        program. See docs/embedding.md.
*/

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The shared library exports these declarations and hides the rest.
#if defined(__GNUC__)
#pragma GCC visibility push(default)
#endif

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
    CCCC_FLOAT_CAST_CHECKS  = (1 << 8),
    CCCC_DANGLING_DETECT    = (1 << 9),
    CCCC_ALIGNMENT_CHECKS   = (1 << 10),
    CCCC_INVALID_ARITH      = (1 << 12),
    CCCC_FORMAT_STR_CHECKS  = (1 << 13),
    CCCC_MEMORY_POISONING   = (1 << 15),
    CCCC_UAF_KEEP           = (1 << 16), // uaf never reuses a freed block
    CCCC_VM_HEAP            = (1 << 17), // 0x00020000 - Force VM-managed heap
    CCCC_ENABLE_DEBUGGER = (1 << 20), // 0x00100000 - Interactive debugger
    CCCC_THREAD_SAFETY = (1 << 21), // 0x00200000 - Threading safety diagnostics
    CCCC_NO_DEBUG_ON_CRASH =
        (1 << 22),        // 0x00400000 - Suppress auto-debugger-on-crash
    CCCC_FMA = (1 << 23), // 0x00800000 - FMA fusion codegen (--fma)
    CCCC_FFI_ERRORS_FATAL =
        (1 << 24),        // 0x01000000 - Fatal FFI errors (--ffi-errors-fatal)
    CCCC_TRAP_FP_DIVZERO =
        (1 << 25),        // 0x02000000 - Abort on float division by zero
                          // (-ftrap-fp-divzero); IEEE-754 semantics (+-Inf/NaN)
                          // are the default and are not UB, so this is opt-in

    CCCC_POINTER_SANITIZER =
        (CCCC_BOUNDS_CHECKS | CCCC_UAF_DETECTION | CCCC_TYPE_CHECKS),
    CCCC_POINTER_CHECKS = (CCCC_UAF_DETECTION | CCCC_BOUNDS_CHECKS |
                           CCCC_DANGLING_DETECT),
    // Every detector; the VM heap is not one.
    CCCC_SAFETY_DETECTORS = 0x0003B7FF & ~CCCC_VM_HEAP,
    // The VM heap is switched on by these (their metadata lives in it).
    CCCC_VM_HEAP_TRIGGERS =
        (CCCC_VM_HEAP | CCCC_HEAP_CANARIES | CCCC_MEMORY_LEAK_DETECT |
         CCCC_UAF_DETECTION | CCCC_BOUNDS_CHECKS | CCCC_TYPE_CHECKS),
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

    // lower-priority / safety-overlap flags
    CCCC_WARN_DIV_BY_ZERO =
        (1ULL << 25), // integer `/` or `%` by a constant zero; on by default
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

    // pointer safety, cast quality, and prototype flags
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

    // misc analysis flags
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
                      // -Wall/-Wextra
    CCCC_WARN_SENTINEL =
        (1ULL << 57), // missing/non-literal NULL terminator in a call to a
                      // sentinel-marked variadic function
    CCCC_WARN_DESIGNATED_INIT =
        (1ULL << 58), // positional member initializer of a struct declared
                      // __attribute__((designated_init)); on by default
    CCCC_WARN_INT_CONVERSION =
        (1ULL << 59), // implicit integer <-> pointer conversion with no cast
    CCCC_WARN_NATIVE_NAME_COLLISION =
        (1ULL << 60), // -m/a native build/--lowered: a colliding name reaches the
                      // serializer's rename passes but can't be renamed (e.g. a
                      // header-exposed enumerator vs. a file-scope identifier,
                      //)
    CCCC_WARN_EXCESS_INIT =
        (1ULL << 61), // brace initializer supplies more elements than the
                      // fixed-size array/struct holds, or an
                      // over-long string initializer; part of -Wall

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
        CCCC_WARN_POINTER_SIGN | CCCC_WARN_COMPARE_DISTINCT_POINTER_TYPES |
        CCCC_WARN_DIV_BY_ZERO,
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
     (uint64_t)CCCC_WARN_INT_CONVERSION |                                      \
     (uint64_t)CCCC_WARN_DISCARDED_QUALIFIERS |                                \
     (uint64_t)CCCC_WARN_COMPARE_DISTINCT_POINTER_TYPES |                      \
     (uint64_t)CCCC_WARN_DESIGNATED_INIT |                                     \
     (uint64_t)CCCC_WARN_EMPTY_DECLARATION |                                   \
     (uint64_t)CCCC_WARN_TENTATIVE_DEFINITION_ARRAY |                          \
     (uint64_t)CCCC_WARN_DIV_BY_ZERO)
#define CCCC_WARN_ERROR_BY_DEFAULT                                             \
    ((uint64_t)CCCC_WARN_INCOMPATIBLE_POINTER_TYPES |                          \
     (uint64_t)CCCC_WARN_INT_CONVERSION)

/*!
 @brief An embedded compiler and VM.
 @details The layout is private: make one with cc_new, free it with cc_free.
*/
typedef struct VirtualMachine VirtualMachine;

/*! @brief A position in the VM's code segment. */
typedef uint32_t Pc;

/*!
 @brief Callback invoked when an `asm("...")` statement is encountered
           during code generation.
 @param vm The VM.
 @param asm_str The asm string literal content.
 @param user_data User-provided context pointer (set via cc_set_asm_callback).
 @details The callback may emit custom bytecode into the VM's text
             segment, perform logging, or otherwise handle the asm string.
*/
typedef void (*AsmCallback)(VirtualMachine *vm, const char *asm_str,
                            void *user_data);

/*!
 @brief A static initialiser slot holding the address of a placeholder bound
        with cc_register_cdata_placeholder.
*/
typedef struct HostDataReloc {
    int       cdata;
    long long slot;
    long long addend;
    bool      tls;
} HostDataReloc;

/*!
 @brief Arguments for cc_call, laid out as a guest call places them.
 @details The first 8 positions go in integer or float registers by class,
          positions 8 and up as raw words (a float as its 32 bits) in `stack`.
*/
typedef struct CcArgs {
    long long        ints[8];
    double           flts[8];
    bool             f32[8];
    const long long *stack;
    int              nints, nflts, nstack;
} CcArgs;

/*!
 @brief An error or warning of the last compile.
 @details The strings belong to the VM and last until cc_free.
*/
typedef struct CcDiagnostic {
    const char *message;  // the text alone, without position or source line
    const char *file;     // NULL when the error has no position
    int         line;     // from 1; 0 without a position
    int         column;   // from 1; 0 without a position
    int         severity; // 0 for an error, 1 for a warning
} CcDiagnostic;

typedef enum CcDeclarationKind {
    CC_DECLARATION_FUNCTION   = 0,
    CC_DECLARATION_VARIABLE   = 1,
    CC_DECLARATION_TYPEDEF    = 2,
    CC_DECLARATION_TAG        = 3, // struct, union or enum
    CC_DECLARATION_ENUMERATOR = 4,
    CC_DECLARATION_MACRO      = 5,
} CcDeclarationKind;

typedef enum CcTypeKind {
    CC_TYPE_OTHER    = 0, // _Complex, _BitInt, vectors, blocks and so on
    CC_TYPE_VOID     = 1,
    CC_TYPE_BOOL     = 2,
    CC_TYPE_INTEGER  = 3, // enums too
    CC_TYPE_FLOAT    = 4,
    CC_TYPE_POINTER  = 5,
    CC_TYPE_ARRAY    = 6,
    CC_TYPE_STRUCT   = 7,
    CC_TYPE_UNION    = 8,
    CC_TYPE_FUNCTION = 9,
} CcTypeKind;

/*! @brief A C type; read it with cc_get_type and cc_get_member. */
typedef struct CcType CcType;

/*!
 @brief A name at file scope, or a macro.
 @details Everything it points to belongs to the VM and lasts until cc_free.
*/
typedef struct CcDeclaration {
    const char   *name;
    const char   *file;   // where it is declared
    const char   *symbol; // of asm("symbol"), as written; else NULL
    const CcType *type;   // of a macro: NULL when it is no constant
    long long     integer; // value of an enumerator or integer macro
    double        real;    // value of a floating macro
    const char   *string;  // value of a string macro; else NULL
    int           line;    // from 1
    int           kind;    // CcDeclarationKind
    bool          has_body; // defined, not only declared
    bool          is_static;
    bool          is_function_like; // a macro with parameters
} CcDeclaration;

/*! @brief What a type is. The strings last until cc_free. */
typedef struct CcTypeInfo {
    const char *name;    // struct, union or enum: its tag or typedef; or NULL
    const CcType *base;  // pointed to, element or result type; else NULL
    long long size;      // in bytes; 0 when unknown
    int       align;
    int       count;     // members, parameters or elements; -1 when unknown
    int       kind;      // CcTypeKind
    bool      is_unsigned;
    bool      is_char;   // plain char, neither signed char nor unsigned char
    bool      is_const;
    bool      is_variadic;
    bool      is_complete; // false for a struct that is only declared
} CcTypeInfo;

/*! @brief A struct or union member, or a parameter. */
typedef struct CcMember {
    const char   *name; // NULL without a name
    const CcType *type;
    long long     offset;     // in bytes, of the unit that holds a bit-field
    int           bit_offset; // from the lowest bit
    int           bit_width;  // 0 unless a bit-field
} CcMember;

/*! @brief cc_call's result when the guest code ended itself, as with exit. */
#define CC_CALL_EXITED 1
/*! @brief cc_call's result when cc_interrupt ended it. */
#define CC_CALL_INTERRUPTED 2

/*!
 @brief Decides what cc_interrupt does to the running code.
 @details It runs on the thread that made the call, with all guest code paused,
          and may use cc_call and cc_compile_string on the same VM.
 @return 0 to go on where the code was, anything else to end the call.
*/
typedef int (*CcInterruptHandler)(VirtualMachine *vm, void *user);

/*!
 @brief Interrupt the running cc_call or cc_run.
 @details Safe in a signal handler and from any thread, as long as the VM lives.
          The guest code stops at its next instruction; a function of the host
          or of a library that it is in returns first. Then the handler of
          cc_set_interrupt_handler decides; without one the call ends. Nothing
          happens when no call is running.
 @param vm The VM.
*/
void cc_interrupt(VirtualMachine *vm);

/*!
 @brief Set the function that decides about an interrupt.
 @param vm The VM.
 @param handler The function, or NULL to end the call.
 @param user Passed to it.
*/
void cc_set_interrupt_handler(VirtualMachine *vm, CcInterruptHandler handler,
                              void *user);

/*!
 @brief Let a signal, such as SIGINT, interrupt the call that runs on the
        thread it arrives at.
 @details The handler that was there runs too. Without one, the signal keeps its
          default action while no call is running. Call it again after something
          else has set a handler.
 @param sig The signal.
 @return 0 on success, -1 on failure and on Windows.
*/
int cc_interrupt_on_signal(int sig);

/*!
 @brief Make and initialise a VM on the heap.
 @details Guest code that calls exit, _Exit, quick_exit or abort ends the
          cc_run or cc_call it is in, not the process (see
          cc_set_exit_ends_process).
 @param flags Bitwise combination of CCCCFlags (0 for none).
 @return The VM, or NULL when allocation fails or `flags` names a feature
         this library was built without (a minimal library has no safety
         detectors and no debugger; a message goes to stderr). Release it
         with cc_free.
*/
VirtualMachine *cc_new(uint32_t flags);

/*!
 @brief Destroy a VM made by cc_new and free it.
 @param vm The VM.
*/
void cc_free(VirtualMachine *vm);

/*!
 @brief Read what the program declares: functions, variables, types,
        enumerators and macros, with what its headers declare.
 @details A macro has a value when it expands to a string, or to a constant
          expression of numbers, types and enumerators, and holds no pragma or
          __LINE__, __COUNTER__ and the like. cccc's own macros,
          those of the command line and include guards are left out.
 @param vm The VM.
 @return How many there are; the next compile changes it.
*/
int cc_declaration_count(VirtualMachine *vm);

/*!
 @brief Read one declaration.
 @param vm The VM.
 @param index From 0: the names in the order of the source, then the macros in
        no order.
 @param out Filled in on success.
 @return False when there is no such declaration.
*/
bool cc_get_declaration(VirtualMachine *vm, int index, CcDeclaration *out);

/*!
 @brief Read what a type is.
 @return False when type is NULL.
*/
bool cc_get_type(VirtualMachine *vm, const CcType *type, CcTypeInfo *out);

/*!
 @brief Read one member of a struct or union, or one parameter of a function.
 @param index From 0, in the order of the source.
 @return False when there is no such member.
*/
bool cc_get_member(VirtualMachine *vm, const CcType *type, int index,
                   CcMember *out);

/*!
 @brief Choose what exit, _Exit, quick_exit and abort in guest code do.
 @param vm The VM.
 @param on True to end the whole process, as in a compiled program; false, the
        default after cc_new, to end the running cc_run or cc_call.
*/
void cc_set_exit_ends_process(VirtualMachine *vm, bool on);

/*!
 @brief Preprocess, parse and compile one C source file into the VM.
 @details Nothing runs, and the source needs no main. Another call adds to the
          program: it sees the types, macros, functions and variables of the
          earlier ones and may define a function again, with the same
          signature, for the earlier callers too.
 @param vm The VM.
 @param path The source file.
 @return 0, or -1 on any error; cc_get_diagnostic says which. A failed call
         adds nothing. When it is the first, the VM compiles nothing more, and
         cc_call and cc_run return -1.
*/
int cc_compile_file(VirtualMachine *vm, const char *path);

/*!
 @brief Preprocess, parse and compile C source held in memory.
 @param vm The VM.
 @param name The name diagnostics report for the source; copied.
 @param source The source text (NUL-terminated); copied.
 @return As cc_compile_file.
*/
int cc_compile_string(VirtualMachine *vm, const char *name, const char *source);

/*!
 @brief Make a VM for writing its program as C for another compiler.
 @details Call it before the only source is compiled. The program cannot run.
 @param vm The VM.
*/
void cc_set_native_output(VirtualMachine *vm);

/*!
 @brief Write the program as GNU C11, comptime code expanded.
 @param vm A VM that cc_set_native_output was called for and that has a program.
 @param path The file to write.
 @return 0, or -1 on any error; cc_get_diagnostic says which.
*/
int cc_write_native_c(VirtualMachine *vm, const char *path);

/*!
 @brief Read one flag that the compiler of that C needs.
 @details Call it after cc_write_native_c, which can add flags.
 @param vm The VM.
 @param index From 0.
 @return Such as "-fwrapv", or NULL after the last. It lasts as long as the VM.
*/
const char *cc_native_flag(VirtualMachine *vm, int index);

/*!
 @brief Initialise a VM in memory the caller provides.
 @details For code that sees the private layout; a host program uses cc_new.
 @param vm The memory to initialise.
 @param flags Bitwise combination of CCCCFlags to enable features (0 for none).
*/
void cc_init(VirtualMachine *vm, uint32_t flags);

/*!
 @brief Release what a VM set up with cc_init owns, but not `vm` itself.
 @param vm The VM.
*/
void cc_destroy(VirtualMachine *vm);

/*!
 @brief Check if any errors have been collected.
 @param vm The VM.
 @return True if errors exist, false otherwise.
*/
bool cc_has_errors(VirtualMachine *vm);

/*!
 @brief How many errors and warnings the last compile gave.
 @param vm The VM.
*/
int cc_diagnostic_count(VirtualMachine *vm);

/*!
 @brief Read one error or warning of the last compile.
 @param vm The VM.
 @param index From 0, in the order they were found.
 @param out Filled in on success.
 @return False when there is no such diagnostic.
*/
bool cc_get_diagnostic(VirtualMachine *vm, int index, CcDiagnostic *out);

/*!
 @brief The report of the last fault, such as a division by zero or a crash.
 @details For a VM made with cc_new, which prints no such report itself.
 @param vm The VM.
 @return The text, or "" when the last cc_run or cc_call had no fault. It lasts
         until the next one.
*/
const char *cc_fault_message(VirtualMachine *vm);

/*!
 @brief Clear all collected errors and warnings.
 @details Useful for reusing a VM instance across multiple compilations.
 @param vm The VM.
*/
void cc_clear_errors(VirtualMachine *vm);

/*!
 @brief Print all collected errors and warnings to stderr.
 @param vm The VM.
*/
void cc_print_all_errors(VirtualMachine *vm);

/*!
 @brief Add a directory to the compiler's header search paths.
 @details This adds the path to the list of directories searched for
             "..." includes (quote includes).
 @param vm The VM.
 @param path Filesystem path to add to include search.
*/
void cc_include(VirtualMachine *vm, const char *path);

/*!
 @brief Add a directory that is searched for headers after all others.
 @details A header that cccc has itself, such as <stdio.h>, is never taken
          from it, so this suits a system's own directory.
 @param vm The VM.
 @param path The directory.
*/
void cc_include_after(VirtualMachine *vm, const char *path);

/*!
 @brief Define or override a preprocessor macro for the given VM.
 @param vm The VM.
 @param name Macro identifier (NUL-terminated).
 @param buf Macro replacement text (NUL-terminated).
*/
void cc_define(VirtualMachine *vm, char *name, char *buf);

/*!
 @brief Remove a preprocessor macro definition from the VM.
 @param vm The VM.
 @param name Macro identifier to remove.
*/
void cc_undef(VirtualMachine *vm, char *name);

/*!
 @brief Register a callback invoked for `asm("...")` statements.
 @param vm The VM.
 @param callback Callback function pointer, or NULL to unregister.
 @param user_data Optional user context pointer passed to the callback.
*/
void cc_set_asm_callback(VirtualMachine *vm, AsmCallback callback,
                         void *user_data);

/*!
 @brief Add a native function name to the FFI allow list.
 @details When the allow list is non-empty, only listed names may be called
             through registered FFI or runtime dynamic symbols.
 @param vm The VM.
 @param name The function to allow.
*/
void cc_ffi_allow(VirtualMachine *vm, const char *name);

/*!
 @brief Add a native function name to the FFI deny list.
 @details The deny list is checked only when the allow list is empty.
 @param vm The VM.
 @param name The function to deny.
*/
void cc_ffi_deny(VirtualMachine *vm, const char *name);

/*!
 @brief Remove all names from the FFI allow list.
 @param vm The VM.
*/
void cc_ffi_clear_allow_list(VirtualMachine *vm);

/*!
 @brief Remove all names from the FFI deny list.
 @param vm The VM.
*/
void cc_ffi_clear_deny_list(VirtualMachine *vm);

/*!
 @brief Register a native C function to be callable from VM code via FFI.
 @param vm The VM.
 @param name Function name (must match declarations in C source).
 @param func_ptr Pointer to the native C function.
 @param num_args Number of arguments the function expects.
 @param returns_double Return type: 0 = long long, 1 = double, 2 = float.
 @details Registered functions can be called from C code compiled to VM
             bytecode. The CALLF instruction handles argument marshalling.
             All integer types are passed/returned as long long, doubles as
 double, and `float`-returning functions use returns_double=2.
*/
void cc_register_cfunc(VirtualMachine *vm, const char *name, void *func_ptr,
                       int num_args, int returns_double);

/*!
 @brief Bind an `extern` global to host storage.
 @param vm The VM.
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
 @param vm The VM.
 @param name Variable name (must match the extern declaration).
 @param size Size of the object in bytes.
 @param init Value copied into the slot at registration and at each run start
             (NULL for zeroes).
 @return The slot's address, or NULL on failure.
*/
void *cc_register_cdata_owned(VirtualMachine *vm, const char *name, size_t size,
                              const void *init);

/*!
 @brief The address registered for a host variable.
 @param vm The VM.
 @param name The variable.
 @return The address, or NULL.
*/
void *cc_cdata_addr(VirtualMachine *vm, const char *name);

/*!
 @brief Reserve an `extern` global for a symbol of a library loaded later.
 @details `cc_dlopen` fills the address with dlsym. A name already registered
          keeps its binding.
 @param vm The VM.
 @param name The variable.
 @return 0 on success, -1 on a NULL argument.
*/
int cc_register_cdata_placeholder(VirtualMachine *vm, const char *name);

/*!
 @brief Store resolved placeholder addresses into static initialisers.
 @param vm The VM.
*/
void cc_patch_cdata_relocs(VirtualMachine *vm);

/*!
 @brief Queue a static initialiser slot for cc_patch_cdata_relocs.
 @param vm The VM.
 @param reloc The slot.
*/
void cc_add_cdata_reloc(VirtualMachine *vm, HostDataReloc reloc);

/*!
 @brief Register a C function with detailed argument type information for
 correct FFI calling conventions.
 @param vm The VM.
 @param name Function name (must match declarations in C source).
 @param func_ptr Pointer to the native C function.
 @param num_args Total number of arguments.
 @param returns_double Return type: 0 = long long, 1 = double, 2 = float.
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
 @param vm The VM.
 @param name Function name (must match declarations in C source).
 @param func_ptr Pointer to the native C variadic function.
 @param num_fixed_args Number of fixed arguments before the ... (e.g., printf
 has 1: format string).
 @param returns_double Return type: 0 = long long, 1 = double, 2 = float.
 @details Variadic functions accept a variable number of arguments after the
 fixed arguments. CCCC uses platform native inline-assembly to call variadic
 functions. Example: printf has 1 fixed arg (format), fprintf has 2 (stream,
 format).
*/
void cc_register_variadic_cfunc(VirtualMachine *vm, const char *name,
                                void *func_ptr, int num_fixed_args,
                                int returns_double);

/*!
 @brief Register every standard library function up front.
 @param vm The VM.
 @details A program that includes a standard header gets that header's
          functions without this call.
*/
void cc_load_stdlib(VirtualMachine *vm);

/*!
 @brief Update an existing registered FFI function's pointer by name.
 @param vm The VM.
 @param name Function name to update.
 @param func_ptr New function pointer to assign.
 @param num_args Expected number of arguments (must match registered function).
 @param returns_double Expected return type (must match registered function);
 0 = long long, 1 = double, 2 = float.
 @return 0 on success, -1 on error (function not found or signature mismatch).
 @details This function is useful for updating function pointers after
 loading a dynamic library, or for redirecting calls to different
 implementations. The function must already be registered via cc_register_cfunc
 or cc_register_variadic_cfunc.
*/
int cc_dlsym(VirtualMachine *vm, const char *name, void *func_ptr, int num_args,
             int returns_double);

/*!
 @brief Add a directory where cc_link_library looks for libraries.
 @param vm The VM.
 @param path The directory. The system's own places come last.
*/
void cc_library_dir(VirtualMachine *vm, const char *path);

/*!
 @brief Let the source compiled from now on use a shared library.
 @details A function or variable that the source declares and nothing defines
          is the library's; no cc_register_cfunc is needed. `#pragma cccc
          link("name")` in the source does the same.
 @param vm The VM.
 @param name `z` for libz.dylib or libz.so, a file name, or a path.
 @return 0 on success, -1 when no such library loads. It stays loaded.
*/
int cc_link_library(VirtualMachine *vm, const char *name);

/*!
 @brief Load a dynamic library and resolve the functions registered so far.
 @param vm The VM.
 @param lib_path Path of the library, or NULL to search what the process has
        already loaded.
 @return 0 on success, -1 when the library cannot be loaded.
 @details A function the library does not have is not an error here. The
          library stays loaded.
*/
int cc_dlopen(VirtualMachine *vm, const char *lib_path);

/*!
 @brief Resolve the functions registered so far in the host's C library.
 @param vm The VM.
 @return 0 on success, -1 on error.
*/
int cc_load_libc(VirtualMachine *vm);

/*!
 @brief Let the programs of VMs made from now on use comptime code.
 @details Needs the engine: link libcccc_comptime.a before libcccc_core.a, or
          use a shared library built with it. Call it before cc_new.
 @return False when this program does not have the engine.
*/
bool cc_enable_comptime(void);

/*!
 @brief Let comptime code call functions outside the safe set.
 @param vm The VM, made after cc_enable_comptime.
 @param classes A comma-separated list as for the command's --comptime-allow,
                such as "fs,process". It adds to what is allowed.
 @return False, changing nothing, for an unknown class or a VM without comptime.
*/
bool cc_comptime_allow(VirtualMachine *vm, const char *classes);

/*!
 @brief Execute the compiled program within the VM.
 @param vm The VM, holding compiled bytecode.
 @param argc Argument count to pass to the program's main().
 @param argv Argument vector (NUL-terminated array of strings).
 @return Program exit code returned by main() or given to exit(), or -1 when
         there is no main() or a runtime error stopped any part of the program:
         main(), a callback, a thread, a constructor or an atexit handler.
*/
int cc_run(VirtualMachine *vm, int argc, char **argv);

/*!
 @brief Execute the compiled program starting at a specific bytecode address.
 @param vm The VM, holding compiled bytecode.
 @param entry Program counter (instruction index) to start execution from.
 @param argc Argument count to pass to the program.
 @param argv Argument vector.
 @return Program exit code.
*/
int cc_run_at(VirtualMachine *vm, Pc entry, int argc, char **argv);

/*!
 @brief Call a compiled function by name, as a top-level run or from a host
          function that guest code called.
 @details First runs the constructors that have not run yet: all of them on the
          first call, the new ones after a later compile. Destructors and
          atexit handlers do not run.
 @param vm The VM, holding compiled bytecode.
 @param name The function to call.
 @param args Its arguments, or NULL for none.
 @param ret Receives the integer return value, or the exit status; may be NULL.
 @param fret Receives the floating return value; may be NULL.
 @return 0, CC_CALL_EXITED when the guest code ended itself,
         CC_CALL_INTERRUPTED when cc_interrupt ended it, or -1 when the
         function is missing or the call faults.
*/
int cc_call(VirtualMachine *vm, const char *name, const CcArgs *args,
            long long *ret, double *fret);

#if defined(__GNUC__)
#pragma GCC visibility pop
#endif

#ifdef __cplusplus
}
#endif
