#pragma once

#include "ops.h"
#include "cccc.h"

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

// A `#line` directive: the raw line it is on, and what it makes of the rest.
typedef struct LineMarker {
    int                line_no, delta;
    const char        *name;
    struct LineMarker *prev;
} LineMarker;

typedef struct File {
    const char *name;     /**< Original filename string. */
    int         file_no;  /**< Unique numeric id for the file. */
    char       *contents; /**< File contents as a NUL-terminated buffer. */

    // For #line directive
    const char
        *display_name; /**< Optional name emitted by a `#line` directive. */
    int  line_delta;   /**< Line number delta applied for `#line` handling. */
    int  first_line;   // the number of the first line of `contents`
    LineMarker *markers; // the last one first

    bool is_system_header;   // true when included via <...> from system search
                             // paths
    bool is_cccc_api;        // one of cccc's own comptime headers (cccc/...)
    const struct File *included_by; // the file whose #include read it first
    struct Token *quoted_by; // the comptime call whose Quote() this text is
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

typedef enum {
    CC_QUEUED_TEXT, // a declaration or directive
    CC_QUEUED_FUNCTION,
    CC_QUEUED_VARIABLE,
} ComptimeKind;

// What is queued for the comptime pass, in the order it is written.
typedef struct {
    ComptimeKind    kind;
    char           *text;   // of CC_QUEUED_TEXT
    const char     *name;   // of a function or variable
    struct HashMap *macros; // those in force where it is written
    struct HashMap *outer;  // the file's, outside a block
    const char     *source; // the file it was written in, resolved
    int             input;  // the input whose preprocessing queued it
} ComptimeText;

typedef struct {
    ComptimeText *data;
    int           len, capacity;
} ComptimeQueue;

/*!
 @brief One entry per libc Obj a reflection-API comptime builder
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
// which operator a folded layout constant re-materializes as.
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
    // set alongside value (enum-specifier parsing, parse_types.c)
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
    TK_MACRO_SCOPE_PUSH, // Synthetic: push macro-table snapshot; never
                         // from lexer
    TK_MACRO_SCOPE_POP,  // Synthetic: pop/restore macro-table snapshot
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

// A named region a token is written in, as a comptime library marks them. One
// entry per name; `id` tells one marked stretch from another.
typedef struct CcRegion {
    const struct CcRegion *next;
    const char            *name;
    unsigned               id;
    bool                   on;
} CcRegion;

// Diagnostic, pack and region state stamped on a token.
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
    const CcRegion      *regions;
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
    bool big_escape : 1; // an escape that its character type cannot hold
    bool bad_utf8   : 1;
    bool multichar  : 1;
    bool long_char  : 1; // more characters than int holds
    bool u8_char    : 1; // u8'x' before C23
    bool line_final : 1; // line_no and filename have `#line` applied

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
    EXPANSION_DEFINITION,   // a function an error names; call_tok is its definition
    EXPANSION_NOTE,         // text a comptime function gave; call_tok is where
} ExpansionKind;

/*!
 @brief One frame of the comptime expansion backtrace: "this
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
typedef struct TssKey TssKey;
typedef struct ThreadState     ThreadState;

typedef enum {
    CCCC_EMIT_SOURCE,
    CCCC_EMIT_OBJECT,
} EmitEventKind;

typedef struct EmitEvent {
    struct EmitEvent *next;
    EmitEventKind     kind;
    bool              in_body; // a line inside braces: nothing goes before it
    bool              guarded; // its file hides it from the host
    const char       *file;    // where an emit block's line is written
    struct EmitRange *range;   // the emit block of the line, or NULL
    bool              printed; // --lowered output is past it
    char             *source;
    Obj              *obj;
} EmitEvent;

// The lines of an emit block.
typedef struct EmitRange {
    struct EmitRange *next;
    const char       *file;
    int               first, last;
    bool              types_declared; // in --lowered output
} EmitRange;

// A directive read in a header that nothing had marked cccc-only yet. It is
// replayed if the header is marked by the end, because the header's own
// #include is not replayed then.
typedef struct PendingDirective {
    struct PendingDirective *prev;
    const char              *header;
    char                    *line;
    const char              *path; // what an #include names, else NULL
    int                      directive_pos; // index into emit_directives
    EmitEvent               *event_pos;     // goes after this one, or first
} PendingDirective;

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
    bool        constructed; // `T(...)` built a literal, so no @ctor may follow
} TypeAgg;

// An attribute cccc does not act on, as the source text a native build prints.
typedef struct OpaqueAttr OpaqueAttr;
struct OpaqueAttr {
    const char *text;
    OpaqueAttr *next;
};

// Declaration attributes carrying a payload.
// One __attribute__((malloc(fn, pos))): `fn` releases the function's result
// through its argument `pos`.
typedef struct DeallocAttr DeallocAttr;
struct DeallocAttr {
    DeallocAttr *next;
    struct Obj  *fn;
    char        *builtin; // `__builtin_free`, which has no Obj
    int          pos;     // 1-based
};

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
    const DeallocAttr *deallocs;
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
    // On a parameter's pointer type: the length its `[]` gave, for comptime.
    Node *param_bound;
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
    int          param_align; // aligned(N) on the parameter, 0 for none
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

    // an *explicit* aligned(N)/_Alignas(N) request on this member's
    // own declarator (0 if none). `align` above already folds this in for
    // the common (non-packed) case, but under a packed aggregate an
    // explicit request must still survive while every *implicit* (natural)
    // alignment is suppressed -- `align` alone can't tell those apart (an
    // explicit aligned(N) equal to the member's natural alignment looks
    // identical to no request at all). See explicit_decl_align()
    // (parse_types.c) and struct_decl()/union_decl()'s mem_align locals.
    int explicit_align;
    bool is_packed; // `packed` on the member itself: no implicit alignment
    // A bit-field its container's alignment does not hold for (packed,
    // `#pragma pack`, a type of lowered alignment). `offset` is then the byte of
    // its first bit, and only the bytes it occupies are accessed.
    bool is_tight;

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
                   // __builtin_atomic_signal_fence(order). lhs = the
                   // memory-order expr (evaluated for side effects only,
                   // never read by the VM); val = 1 for the signal fence, 0
                   // for the thread fence; ty = void. No opcode -- see
                   // codegen_expr.c's ND_FENCE case for why.
    ND_VA_NAMED_COUNT =
        62, // An int that va_start takes from the frame: val = 0 for the
            // offset of the first variadic argument spilled from a register,
            // 1 for that of the first one on the stack, 2 for the number of
            // spilled ones. Codegen fills it in from the enclosing function's
            // parameters, so it is right in quoted and built bodies.
    ND_VECTOR_OP = 63, // Lane-wise vector operation, native output only; val =
                       // the scalar operation's kind (ND_ADD, ND_LT, ...) or
                       // ND_CAST to keep the bits, rhs = NULL when unary; or
                       // a VectorBuiltin
} NodeKind;

// `val` of an ND_VECTOR_OP that is a call to a host builtin.
typedef enum {
    VECTOR_SHUFFLE = 1000, // args = the constant indices
    VECTOR_CONVERT,        // ty = the type written
} VectorBuiltin;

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
    int                  order;  // of the variable's declaration
    bool                 reopen; // closed by an early exit, reopens after it
} CleanupRange;

// A cleanup scope (while parsing) or variable (in codegen) and those around it.
// The parent chain tells what a jump and its label share from siblings of the
// same depth.
typedef struct CleanupChainNode {
    int depth; // 1 for the outermost
    struct CleanupChainNode
        *parent; // enclosing one (NULL at fn level)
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
    // A switch on more than 64 bits, whose condition picks a case by number:
    // the value switched on and, in each case, the bounds of its label.
    struct Obj *switch_value;
    uint64_t   *wide_bounds;
    // A block-scope `_Static_assert` parses to an otherwise-empty ND_BLOCK; its
    // condition and message are kept here so the serializer can re-emit it.
    Node *static_assert_cond;
    char *static_assert_msg;
    int   static_assert_msg_len;
    // An otherwise-empty ND_BLOCK standing for a `#pragma` written in a body:
    // the serializer prints it as `_Pragma` where it was.
    char *pragma_text;
    // ND_GOTO: how many cleanup variables stay alive across the jump. Set by
    // resolve_cleanup_jumps() in codegen.
    int               cleanups_kept;
    CleanupChainNode *cleanup_chain; // ND_GOTO/ND_LABEL: innermost active
                                     // cleanup scope while parsing
    // The last node of a cleanup var's declaration (its initializer, or the
    // marker when there is none): codegen opens the var's CleanupRange once it
    // has emitted this node.
    struct Obj *cleanup_open;
    // ND_BLOCK: cleanup vars declared in this scope (declaration order);
    // codegen emits LIFO
    CleanupVar *cleanup_vars;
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
    bool  snan; // __builtin_nans*: fval is the quiet NaN with the same number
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
    // The argument a `$k` of a quote template stands for, until the finished
    // template takes it.
    struct Node *quoted_arg;
} NodeMisc;

/*!
 @brief Represents a node in the parser's abstract syntax tree.
*/
struct Node {
    NodeKind kind; /**< Node kind (see NodeKind). */
    // Comptime list builtins: who owns this node's ->next (0 free, 1 pending
    // NodeList chain, 2 linked into a list); see reflect_link().
    uint8_t list_link;
    // Memory order of an __atomic_* builtin (ND_ALOAD/ASTORE/EXCH/CAS/FENCE), stored
    // as order + 1 so zero means seq_cst; the serializer emits it, the VM
    // uses it for -fthread-safety only. A CAS failure order and the weak flag ride along.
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
    bool call_prelude    : 1; // ND_COMMA `(argument temporaries, call)`
    bool is_user_comma   : 1; // ND_COMMA written as `a, b` in source: an rvalue
    bool is_operator_seq : 1; // ND_COMMA `(t = lhs, f(t, rhs))` that fixes a
                              // bound operator's operand order
    bool is_quote_placed : 1; // a finished quote template holds this argument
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
    int           scope_depth;    // local: depth of the block epoch that tags
                                  // its address, while codegen is inside it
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
    struct EarlyAttr *early_attrs;
    // The closing brace, while the check for reaching it waits for comptime
    // calls in the body to expand.
    Token *unchecked_end;
    Token    *gen_site; // file-scope comptime call that generated this Obj
    int       gen_input;   // index of the input whose call generated this Obj
    Token    *attr_origin; // the attribute use whose handler generated this Obj
    // The custom attributes written on any declaration of the function itself.
    struct CustomAttrUse *custom_attrs;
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

// The member that initialized the union at `offset` of a global.
typedef struct UnionInit {
    struct UnionInit *next;
    Member           *mem;
    int               offset;
} UnionInit;

// Global variable initializer data.
typedef struct ObjInit {
    Relocation *rel;
    UnionInit  *unions, *last_union; // by offset, but for designators
    Node       *init_expr; // For constexpr: AST of initializer expression
    void
        *constexpr_init;   // For constexpr: private Initializer tree; also used
                         // temporarily for pending macro-init Initializer trees
    struct Initializer *written; // static storage's, kept for comptime passes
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
    bool passes_ran        : 1; // passes have seen this body or initializer
    bool init_added        : 1; // an earlier line's variable, initialized now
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
    // Declared here and defined by another file of the program.
    bool is_defined_elsewhere : 1;
    bool is_builtin_alloca : 1; // the builtin alloca() used to lower VLAs
    bool is_constexpr      : 1;
    bool align_set         : 1; // aligned(N) on the declaration: `align` is the
                                // request, may lower
    bool is_implicit : 1; // synthesized by an implicit function declaration
    bool is_hidden_builtin  : 1; // synthesized prototype not yet on the globals
                                 // list
    bool is_macro_generated    : 1; // created by a #pragma macro via
                                    // MakeFunction/GlobalVar
    bool params_restart        : 1; // the next FnAddParam replaces them
    bool is_splice_placeholder : 1; // $@k var synthesised by quote_core
    // Created by new_gvar() while vm->compiler.comptime.in_macro_mode is set: its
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
    bool holds_misaligned    : 1; // temporary pointer to a misaligned _Atomic
    // The lowered C cleans up this local through a guard declared after its
    // initializer, not through an attribute of its own.
    bool cleanup_guarded     : 1;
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
