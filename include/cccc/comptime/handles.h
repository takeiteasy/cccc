/*! @file
 * @brief Opaque handle types and enums shared by the parts.
 *
 * Part of cccc/reflection.h, which includes every part.
 */

#pragma once

#ifdef __CCCC__
#pragma cccc comptime
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

// Forward declarations (opaque types for comptime functions)

// Reserved tag spellings keep these handles from colliding with a user's own
// `struct Node`, `union Type`, ... in the comptime scope. cccc's own sources
// define __CCCC_TAG(n) as `n` to match their internal struct names.
#ifndef __CCCC_TAG
#define __CCCC_TAG(n) __cccc_##n
#endif

/*! @brief Opaque compiler/VM instance. Macro authors never see or pass this;
 *           functions that need it read it internally from a process-global
 *           set for the duration of macro execution. */
typedef struct __CCCC_TAG(VirtualMachine) VirtualMachine;

/*! @brief Opaque compiler type descriptor (primitive, pointer, array,
 *           function, struct/union, or enum). Inspect it with the
 *           @c TypeKind / @c Type* family of macros. */
typedef struct __CCCC_TAG(Type) Type;

/*! @brief Opaque AST node (expression, statement, or literal). Built with
 *           the @c Make* family of macros and spliced into the compiled
 *           program by returning it from a comptime function or via
 * PublishNode. */
typedef struct __CCCC_TAG(Node) Node;

/*! @brief Opaque global symbol (a function or global variable). Created by
 *           @c MakeFunction / @c GlobalVar, or looked up with @c FindGlobal /
 *           @c GlobalAt. */
typedef struct __CCCC_TAG(Obj) Obj;

/*! @brief Opaque struct/union member descriptor, returned by
 *           @c StructMemberAt / @c StructMemberFind and inspected with the
 *           @c Member* family of macros. */
typedef struct __CCCC_TAG(Member) Member;

/*! @brief Opaque enum constant descriptor, returned by @c EnumAt / @c EnumFind
 *           and inspected with @c EnumConstantName / @c EnumConstantValue. */
typedef struct __CCCC_TAG(EnumConstant) EnumConstant;

/*! @brief Opaque source-location handle attached to AST nodes for
 *           diagnostics. Obtained via @c CurrentToken / @c SyntheticToken /
 *           @c TokenFromNode and attached with @c SetToken. */
typedef struct __CCCC_TAG(Token) Token;

/*! @brief Opaque read position in a token list, made by @c TokOpen. */
typedef struct __CCCC_TAG(TokCursor) TokCursor;
/*! @brief Opaque list of token lists: what a repeated capture of a syntax
 *           macro matched. Read with @c TokSeqLen and @c TokSeqAt. */
typedef struct __CCCC_TAG(TokenSeq) TokenSeq;
/*! @brief The running reader call, passed to a reader function. */
typedef struct __CCCC_TAG(Reader) Reader;

/*! @brief Opaque handle to the declaration a custom @c \@attribute handler
 *           was invoked on. Inspected with the @c AttrTarget* family of
 *           macros inside a function registered via
 *           @c [[cccc::comptime(attribute("..."))]]. */
typedef struct __CCCC_TAG(AttrTarget) AttrTarget;

#ifndef CCCC_REFLECTION_PROTOTYPES_ONLY
/*! @brief Discriminates the kind of a Type: primitive, pointer, array,
 *           function, struct/union, or enum.
 * @details Mirrors the subset of the compiler's internal @c TypeKind relevant to
 *             comptime functions. Query it via @c TypeKind(ty). */
typedef enum {
    TK_VOID    = 0,
    TK_BOOL    = 1,
    TK_CHAR    = 2,
    TK_SHORT   = 3,
    TK_INT     = 4,
    TK_LONG    = 5,
    TK_FLOAT   = 6,
    TK_DOUBLE  = 7,
    TK_LDOUBLE = 8,
    TK_ENUM    = 9,
    TK_PTR     = 10,
    TK_FUNC    = 11,
    TK_ARRAY   = 12,
    TK_VLA     = 13,
    TK_STRUCT  = 14,
    TK_UNION   = 15,
    TK_BLOCK   = 17,
    TK_COMPLEX = 18,
    TK_NULLPTR = 19,
    TK_BITINT  = 20, // _BitInt(N) and __int128
    TK_FLOAT16 = 25,
} TypeKind;

/*! @brief Discriminates the operator/statement kind of a Node, e.g. as passed
 *           to @c MakeBinary / @c MakeUnary, returned by @c NodeKind, or
 *           matched against a node's @c ->kind field.
 * @details Mirrors the compiler's internal @c ND_* node kinds one for one; the
 *             numeric values are identical. */
typedef enum {
    NK_NULL_EXPR      = 0,
    NK_ADD            = 1,
    NK_SUB            = 2,
    NK_MUL            = 3,
    NK_DIV            = 4,
    NK_NEG            = 5,
    NK_MOD            = 6,
    NK_BITAND         = 7,
    NK_BITOR          = 8,
    NK_BITXOR         = 9,
    NK_SHL            = 10,
    NK_SHR            = 11,
    NK_EQ             = 12,
    NK_NE             = 13,
    NK_LT             = 14,
    NK_LE             = 15,
    NK_ASSIGN         = 16,
    NK_COND           = 17,
    NK_COMMA          = 18,
    NK_MEMBER         = 19,
    NK_ADDR           = 20,
    NK_DEREF          = 21,
    NK_NOT            = 22,
    NK_BITNOT         = 23,
    NK_LOGAND         = 24,
    NK_LOGOR          = 25,
    NK_RETURN         = 26,
    NK_IF             = 27,
    NK_FOR            = 28, /* also `while` */
    NK_DO             = 29,
    NK_SWITCH         = 30,
    NK_CASE           = 31,
    NK_BLOCK          = 32,
    NK_GOTO           = 33,
    NK_GOTO_EXPR      = 34,
    NK_LABEL          = 35,
    NK_LABEL_VAL      = 36,
    NK_FUNCALL        = 37,
    NK_EXPR_STMT      = 38,
    NK_STMT_EXPR      = 39,
    NK_VAR            = 40,
    NK_VLA_PTR        = 41,
    NK_NUM            = 42,
    NK_CAST           = 43,
    NK_MEMZERO        = 44,
    NK_ASM            = 45,
    NK_CAS            = 46,
    NK_EXCH           = 47,
    NK_FRAME_ADDR     = 48,
    NK_BLOCK_LITERAL  = 49,
    NK_BLOCK_CALL     = 50,
    NK_MACRO_CALL     = 51,
    NK_COMPLEX        = 52,
    NK_UNREACHABLE    = 53,
    NK_BITOP          = 54,
    NK_OVERFLOW_ARITH = 55,
    NK_INIT_SPLICE    = 56,
    NK_ALOAD          = 57,
    NK_ASTORE         = 58,
    NK_RETURN_ADDR    = 59,
    NK_DYNOBJ_SIZE    = 60,
    NK_FENCE          = 61,
    NK_VA_NAMED_COUNT = 62,
    NK_VECTOR_OP      = 63,
} NodeKind;

/*! @brief Which statement an NK_GOTO node came from, returned by
 *           @c GotoJumpKind(node). */
typedef enum {
    AST_JUMP_GOTO     = 1,
    AST_JUMP_BREAK    = 2,
    AST_JUMP_CONTINUE = 3,
} AstJumpKind;

/*! @brief The operation of an NK_BITOP node, returned by @c BitopOp(node). */
typedef enum {
    AST_BITOP_CLZ      = 1,
    AST_BITOP_CTZ      = 2,
    AST_BITOP_POPCOUNT = 3,
    AST_BITOP_PARITY   = 4,
    AST_BITOP_FFS      = 5,
    AST_BITOP_BSWAP    = 6,
} AstBitop;

/*! @brief The operation of an NK_OVERFLOW_ARITH node, returned by
 *           @c OverflowOp(node). */
typedef enum {
    AST_OVERFLOW_ADD = 1,
    AST_OVERFLOW_SUB = 2,
    AST_OVERFLOW_MUL = 3,
} AstOverflowOp;

/*! @brief Discriminates the kind of declaration an AttrTarget refers to,
 *           returned by @c AttrTargetKind(target) inside a custom
 *           @c \@attribute handler. */
typedef enum {
    ATTR_TARGET_TYPEDEF  = 1,
    ATTR_TARGET_TYPE     = 2,
    ATTR_TARGET_FUNCTION = 3,
    ATTR_TARGET_GLOBAL   = 4,
    ATTR_TARGET_MEMBER   = 5,
    ATTR_TARGET_PARAM    = 6,
    ATTR_TARGET_LOCAL    = 7,
    ATTR_TARGET_RETURN   = 8,
    ATTR_TARGET_TYPE_NAME = 9, ///< a type name: a cast, `sizeof`, `typeof`
} AttrTargetKind;

#endif // CCCC_REFLECTION_PROTOTYPES_ONLY

#ifdef __cplusplus
}
#endif
