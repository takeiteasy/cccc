#pragma once

#include "ast.h"

/*!
 @brief Stack entry used to track nested #if/#elif/#else processing
           during preprocessing.
*/
typedef struct CondIncl {
    struct CondIncl *next;
    enum { IN_THEN, IN_ELIF, IN_ELSE } ctx;
    Token *tok;
    bool   included;
    bool   by_cccc; // the host may decide it differently: it names __CCCC__
    bool   within_cccc; // it, or one around it, is by_cccc
    bool   settled; // left out of --emit=lowered: cccc has decided it
} CondIncl;

// One #include of a file.
typedef struct IncludedFrom {
    struct IncludedFrom *next;
    const char          *file;    // the file with the #include
    bool                 guarded; // that file hides it from the host
    struct EmitEvent    *after;   // the last event recorded before it
} IncludedFrom;

typedef struct CustomAttrUse CustomAttrUse;
struct CustomAttrUse {
    char          *name;
    Token         *tok;
    Node          *args;
    int            arg_count;
    CustomAttrUse *next;
    Token         *args_tok; // argument list not parsed yet, else NULL
    Token         *raw; // the argument tokens, for a handler that takes tokens
    bool           handled;  // the handler already ran, on a typedef
    bool           is_default; // the @default of <cccc/arguments.h>
    bool           expanding;  // its value is being parsed for a call
    Type          *params;     // is_default: the list whose names it may use
};

typedef enum {
    ATTR_TARGET_TYPEDEF  = 1,
    ATTR_TARGET_TYPE     = 2,
    ATTR_TARGET_FUNCTION = 3,
    ATTR_TARGET_GLOBAL   = 4,
    ATTR_TARGET_MEMBER   = 5,
    ATTR_TARGET_PARAM    = 6,
    ATTR_TARGET_LOCAL    = 7,
    ATTR_TARGET_RETURN   = 8,
    ATTR_TARGET_TYPE_NAME = 9,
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
    Token *raw;           // the argument tokens, for a handler taking tokens
} AttrTarget;

// A parameter list carrying custom attributes, queued by func_params() until
// the function declaration it belongs to claims it (see
// run_param_custom_attrs). One still queued at the end of a file-scope
// declaration sits on something that is not a function declaration.
typedef struct PendingParamAttrs {
    struct PendingParamAttrs *next;
    Type                     *fn; // the function type the list was written in
    Token                    *tok;
} PendingParamAttrs;

// A member or local variable carrying custom attributes, queued until the
// enclosing file-scope declaration is complete (see run_pending_attrs).
typedef struct PendingAttrs {
    struct PendingAttrs *next;
    Member              *mem;
    Type                *owner;
    Obj                 *local;
    CustomAttrUse       *local_attrs;
    CustomAttrUse       *region; // a region handler for the target below
    Type                *prototype; // a block-scope declaration of `obj`
    AttrTargetKind       kind;
    char                *name;
    Type                *ty;
    Obj                 *obj;
    Token               *tok;
    int                  param_index;
} PendingAttrs;

// One function written in a struct or union body.
typedef struct StructFn {
    struct StructFn *next;
    Token           *start;  // up to `name`: what comes before the name
    Token           *name;   // `operator` for an operator
    Token           *params; // the "("
    Token           *body;   // its "{", or the ";" of a prototype
    Token           *end;    // the token after the declaration
} StructFn;

// The functions of one struct or union, queued until the declaration that holds
// it is complete (see run_struct_functions).
typedef struct PendingStruct {
    struct PendingStruct *next;
    Type                 *owner;
    Token                *typedef_name;
    StructFn             *fns, **fns_end;
    Token                *out[2]; // from the handler: declarations, bodies
} PendingStruct;

// One declaration or definition the struct_functions handler wrote.
typedef struct StructFnDecl {
    Type *owner;
    bool  is_body;
    bool  has_body; // a declaration whose definition follows
} StructFnDecl;

// A before_body mark whose handler ran on a function of a struct.
typedef struct EarlyAttr {
    struct EarlyAttr *next;
    Token            *tok;
    Type             *owner;
} EarlyAttr;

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
    bool takes_struct_functions; // [[cccc::comptime(struct_functions)]]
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
    SITE_STRUCT_FNS, // fn, tok (the type's name), owner -> owner->out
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
    PendingStruct *owner; // SITE_STRUCT_FNS
    Obj          *hook;   // SITE_MEMBER_CALL: registered hook function
    bool          done;   // out: handled (resolvers: spliced, retry the lookup)
    const char   *name;   // SITE_NOTE_SIGNATURE: function name
    const Type   *ty;     // SITE_NOTE_SIGNATURE: its function type
    const char   *file;   // SITE_NOTE_SIGNATURE: the declaring file
    const void   *ptr;    // SITE_NOTE_HANDLE: the compiler object
    int           handle_kind; // SITE_NOTE_HANDLE: a CC_H_* kind
} ParseSite;

// What calls of a name that is no member of the struct or union `ty` (the root
// of its origin chain) mean: a comptime function that builds the call, or a
// method, called with the receiver as its first argument.
typedef struct MemberHook {
    Type       *ty;
    const char *name;
    Obj        *fn;
    bool        is_method;
    bool        is_static; // a method without a receiver
} MemberHook;

// An operator or method a generator looked for on `ty` and did not find. Defining
// it later is an error, since what was generated does without it.
typedef struct MissedLookup {
    struct MissedLookup *next;
    Type                *ty;
    const char          *name;
    Token               *tok; // where it was looked for
    bool                 is_static;
} MissedLookup;

typedef void (*ParseSiteFn)(VirtualMachine *vm, ParseSite *site);
extern ParseSiteFn cc_parse_site_default; // installed by the comptime engine

struct CcExprSnapshot;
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
    // Stops compilation when comptime may not call or load `name`; `func_ptr`
    // is the callee, or NULL for a data object.
    void (*enforce)(VirtualMachine *vm, const void *func_ptr,
                    const char *name);
    // True for a function of the comptime API, which skips the --ffi flags.
    bool (*is_builtin)(const void *func_ptr);
    // True for a host API outside the --ffi flags (the build runner's natives).
    bool (*is_host_api)(const char *name);
    // Before a native call at comptime: -1 after a diagnostic.
    int (*ffi_check)(VirtualMachine *vm, const void *func_ptr, const char *name,
                     long long *args, int nargs);
    // After a native call returning an integer; may rewrite `*result`.
    void (*ffi_result)(VirtualMachine *vm, const void *func_ptr,
                       const char *name, long long *args, int nargs,
                       long long *result);
    // An evaluated `$k` of a quote template: the node to parse on with.
    struct Node *(*quoted_arg_use)(VirtualMachine *vm, struct Node *use);

    // The comptime side of adding a unit of source to a live program, in the
    // order cc_compile_more calls it. `unit` is what unit_begin returned;
    // commit or rollback frees it.
    void *(*unit_begin)(VirtualMachine *vm, const char *name);
    // Builds the unit's comptime code; returns the tokens to parse.
    struct Token *(*unit_tokens)(VirtualMachine *vm, void *unit,
                                 struct Token *tok);
    // Adds what expansion generated; returns whether there was any.
    bool (*unit_parsed)(VirtualMachine *vm, void *unit,
                        const struct CcExprSnapshot *snap);
    void (*unit_expand)(VirtualMachine *vm, struct Obj *old_globals);
    void (*unit_end)(VirtualMachine *vm); // no more comptime; may repeat
    void (*unit_commit)(VirtualMachine *vm, void *unit, struct Token *tok);
    // After an error: abort, end, the caller drops the code, rollback.
    void (*unit_abort)(VirtualMachine *vm, void *unit);
    void (*unit_rollback)(VirtualMachine *vm, void *unit);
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
    File *file;        // where the attribute is
    char
        *display_name; // human-readable name from name = "..."; NULL = use name
    char *suite;       // NULL if no suite assigned
    char *error_pat;   // expected error substring; NULL = normal test
    bool  error_pat_negate; // true = error must NOT contain error_pat
    int   neg_passed;       // 1=passed, 0=no error produced, -1=wrong error
    char  neg_actual[256];  // first actual error for failure diagnostics
    long  timeout_ms; // per-test timeout in ms (0 = use global --test-timeout)
    bool
        expect_compile_error; // true = any compile error passes the test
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
    // Per-test warning delta
    uint64_t test_warn_or;            // CCCCWarning bits to enable
    uint64_t test_warn_mask;          // CCCCWarning bits explicitly named
    uint64_t test_warn_errors_or;     // warning_errors bits to enable
    uint64_t test_warn_errors_mask;   // warning_errors bits explicitly named
    bool     test_warn_as_errors;     // -Werror (global) given
    bool     test_warn_as_errors_set; // any -Werror variant present
    // Per-test ffi-allow list
    char **test_ffi_allow;       // NULL or names to allow; heap-allocated
    int    test_ffi_allow_count; // number of entries
    // Per-test output assertions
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
    File *file;        // where the attribute is
    char *name_pat;    // NULL = all tests; fnmatch glob on test display name
    char *suite;       // NULL = all suites; exact suite name to match
    bool  once;        // run once at suite boundary (suite) or first/last match
                       // (name_pat)
    bool  is_teardown; // false = setup, true = teardown
    bool
        inherit; // if true, hook applies to sub-suites via suite_matches
    TestSetupRecord *next;
};

// A bodyless `[[cccc::comptime]] ret name(params);` declaration.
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

// a file-scope `_Static_assert`/`static_assert` -- unlike the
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

// A factory function marked [[cccc::build]]. The runner invokes it by name and
// builds the target it returns.
typedef struct BuildTargetFnRecord BuildTargetFnRecord;
struct BuildTargetFnRecord {
    char                *name; // C function name
    bool                 is_default; // @build("default")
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
    Token *expanded;    // decl_tokens under the macros where it is written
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
          through it. Added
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
    // mirrors VarScope.enum_layout_ty/enum_layout_is_align
    // exactly -- see this struct's own doc comment above.
    Type    *enum_layout_ty;
    LayoutOp enum_layout_is_align;
    Type    *fn_ty; /**< Block-scope function declaration's own type (NULL means
                       var->ty). */
    struct Node *quoted; /**< The argument a `$k` stands for in a quote. */
    Token       *tok;    /**< Name of a typedef or enumerator. */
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
    struct OverloadDef *overloads; // the same; parse_overload.c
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
