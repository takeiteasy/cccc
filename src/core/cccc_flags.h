#pragma once

#include <stdint.h>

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
                          // (-ftrap-fp-divzero); IEEE-754 semantics (+-Inf/NaN)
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

    // lower-priority / safety-overlap flags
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
     (uint64_t)CCCC_WARN_INT_CONVERSION |                                      \
     (uint64_t)CCCC_WARN_DISCARDED_QUALIFIERS |                                \
     (uint64_t)CCCC_WARN_COMPARE_DISTINCT_POINTER_TYPES |                      \
     (uint64_t)CCCC_WARN_DESIGNATED_INIT |                                     \
     (uint64_t)CCCC_WARN_EMPTY_DECLARATION |                                   \
     (uint64_t)CCCC_WARN_TENTATIVE_DEFINITION_ARRAY)
#define CCCC_WARN_ERROR_BY_DEFAULT                                             \
    ((uint64_t)CCCC_WARN_INCOMPATIBLE_POINTER_TYPES |                          \
     (uint64_t)CCCC_WARN_INT_CONVERSION)
