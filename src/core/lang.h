#pragma once

#include "common.h"
#include "bytecode.h"

//
// tokenize.c
//

noreturn void error(char *fmt, ...) __attribute__((cold, format(printf, 1, 2)));
extern _Thread_local VirtualMachine *cc_embed_vm;
bool cccc_warning_is_known(const char *name);
// 0 for a name nothing reports.
uint64_t cccc_warning_mask_for_name(const char *name);
bool cccc_warning_is_group_name(const char *name);
// One accepted -W name per line, group names followed by a tab and "group".
void cccc_print_warning_names(FILE *out);
noreturn void error_at(VirtualMachine *vm, char *loc, char *fmt, ...)
    __attribute__((cold, format(printf, 3, 4)));
noreturn void error_tok(VirtualMachine *vm, Token *tok, char *fmt, ...)
    __attribute__((cold, format(printf, 3, 4)));
noreturn void error_vm(VirtualMachine *vm, char *fmt, ...)
    __attribute__((cold, format(printf, 2, 3)));
bool error_tok_recover(VirtualMachine *vm, Token *tok, char *fmt, ...)
    __attribute__((cold, format(printf, 3, 4)));
// Gives up if errors were collected since there were `before` of them.
void cc_stop_after_errors(VirtualMachine *vm, int before);
void warn_at(VirtualMachine *vm, char *loc, CCCCWarning category, char *fmt,
             ...) __attribute__((cold, format(printf, 4, 5)));
// Prints a warning's full text, unless an earlier compile of the same files
// showed it. Returns whether it was printed.
bool cc_print_warning(VirtualMachine *vm, const char *text);
void warn_tok(VirtualMachine *vm, Token *tok, CCCCWarning category, char *fmt,
              ...) __attribute__((cold, format(printf, 4, 5)));
const char *cccc_warning_name(CCCCWarning warning);
bool node_is_stmt_kind(Node *n);
// Comptime list builtins: claims each node of a chain a macro result or splice
// is about to link; errors on one another list already holds.
void cc_claim_spliced_chain(VirtualMachine *vm, Node *head);
bool equal(Token *tok, const char *op);
bool cc_tokens_same(const Token *a, const Token *b);
// Frees the tables no queued entry holds.
void cc_comptime_macros_sweep(VirtualMachine *vm);
// A copy of `view` for the comptime pass: without include guards and system
// function-like macros, and with `overlay`, what only comptime code defines.
HashMap cc_comptime_macros(const HashMap *view, HashMap *overlay);
// Moves what the last entry read changed (vm->compiler.macro_log) into
// `overlay`. `view` and `outer` are the file's tables where it was written and
// outside its block.
void cc_comptime_macros_record(VirtualMachine *vm, const HashMap *view,
                               const HashMap *outer, HashMap *overlay);
// `had` with what `reread` now defines in the file `path`.
HashMap *cc_comptime_macros_reread(VirtualMachine *vm, const HashMap *had,
                                   const HashMap *reread, const char *path);
// Gives a header read on its own the macros in force where the comptime code
// queued from it was written.
void cc_preprocessor_seed(VirtualMachine *vm, const char *path);
// Adds the live macros `tokens` reaches to `uses`; returns the name of one
// `uses` holds with another definition.
const char *cc_macro_uses(VirtualMachine *vm, Token *tokens, HashMap *uses,
                          bool *grew);
// The token after the file-scope declaration that starts at `tok`.
Token *cc_decl_end(Token *tok);
Token *skip(VirtualMachine *vm, Token *tok, char *op);
bool consume(VirtualMachine *vm, Token **rest, Token *tok, char *str);
void convert_pp_tokens(VirtualMachine *vm, Token *tok);
// Diagnostics the tokenizer only marks, so that skipped text raises none.
void cc_report_deferred(VirtualMachine *vm, Token *tok);
// Warns once for each file's first pre-C99 `//` comment outside skipped text.
void cc_warn_line_comments(VirtualMachine *vm);
// Forgets the comments of `file` between `from` and `to`.
void cc_skip_line_comments(File *file, char *from, char *to);
// A TK_STRAY that opens an unmatched quote.
bool cc_is_stray_quote(const Token *tok);
// For a plain literal that joins a u8 one.
void cc_require_utf8(VirtualMachine *vm, Token *tok);
// A header cccc ships, from disk, the embedded table or an injected copy.
bool cc_file_is_own_header(VirtualMachine *vm, const char *filename);
// The passes the parser's token stream gets after macro expansion.
void cc_finish_pp_tokens(VirtualMachine *vm, Token *tok);
// Whether a number token is an integer constant, converted or not.
bool cc_pp_number_is_int(VirtualMachine *vm, Token *tok);
File *new_file(VirtualMachine *vm, const char *name, int file_no, char *contents);
Token *tokenize_string_literal(VirtualMachine *vm, Token *tok, Type *basety);
Token *tokenize(VirtualMachine *vm, File *file);
// The call `#pragma cccc reader NAME "path"` stands for.
Token *cc_reader_file_token(VirtualMachine *vm, Token *name, Token *path,
                            char *resolved);
Token *tokenize_file(VirtualMachine *vm, char *filename, bool allow_shebang);
Token *cc_token_alloc(VirtualMachine *vm);
void cc_token_release(VirtualMachine *vm, Token *first, Token *last);
Token *tokenize_string(VirtualMachine *vm, const char *name, const char *contents);
Token *tokenize_string_at(VirtualMachine *vm, const char *name,
                          const char *contents, int first_line);
// Where a diagnostic says a token is, before or after `#line` is applied to it.
int         cc_tok_line(Token *tok);
const char *cc_tok_file(Token *tok);
void        cc_finalize_line(Token *tok);
// The file name of a line typed at a REPL prompt.
#define CCCC_REPL_UNIT "<repl>"
// The file name of the forced_includes lines.
#define CCCC_PRELUDE_FILE "<prelude>"
unsigned char *read_binary_file(VirtualMachine *vm, char *path,
                                size_t *out_size);

#undef unreachable
#define unreachable() error("internal error at %s:%d", __FILE__, __LINE__)

//
// preprocess.c
//

char *cccc_path_find_executable(const char *name);
char *cccc_find_native_cc(void);
char *cccc_find_build_cc(
    void); // cccc build's own compiler, separate from a native build's
void define_std_macros(VirtualMachine *vm);
const char *get_std_header(const char *filename);
// A tool's own headers, injected by name and not includable from user source.
void        cc_register_private_header(const char *name, const char *src);
const char *get_private_header(const char *name);
const char *get_private_header_name(int i);
bool        cc_name_is_cccc_header(const char *name);
// A library header defines comptime functions of its own, so it is read like
// any other file instead of queued for the comptime pass.
void        cc_register_library_header(const char *name, const char *src);
bool        cc_name_is_library_header(const char *name);
// A tool's synthetic file tag; `own_header` is false for user code under a tag.
void cc_register_private_tag(const char *tag, bool own_header);
bool cc_private_tag(const char *tag, bool *own_header);
const char *get_stdlib_reg_fn_name(const char *header);
const char *get_std_header_name(int i);
char *search_include_paths(VirtualMachine *vm, char *filename, int filename_len,
                           bool is_system);
void cc_scan_source_for_mode_attrs(const char *path, bool *wants_test,
                                   bool *wants_build);
void init_macros(VirtualMachine *vm);
void define_macro(VirtualMachine *vm, char *name, char *buf);
void undef_macro(VirtualMachine *vm, char *name);
// Replacement text of the defined object-like macro `name`, or NULL.
char *cc_object_macro_text(VirtualMachine *vm, const char *name);
// Names of the system-header macros that expand to a member path ending in
// their own name, sorted, NULL-terminated (arena-allocated).
char **cc_member_alias_macro_names(VirtualMachine *vm);
Token *preprocess(VirtualMachine *vm, Token *tok);
bool is_compiler_owned_header(const char *name);
bool try_extract_attr_macro(VirtualMachine *vm, Token **tok_ptr,
                            bool emit_scan);
// The user [[cccc::comptime(attribute(...))]] handler for [[ns::name]], or NULL.
MacroFn *find_attribute_macro(VirtualMachine *vm, Token *ns, Token *name);
// The same in comptime code, where no handler runs.
MacroFn *declared_attribute_macro(VirtualMachine *vm, Token *ns, Token *name);
// The attribute registry (src/core/attr_registry.c).
typedef enum { ATTR_CCCC, ATTR_STD, ATTR_GNU } AttrCategory;
enum {
    ATTR_OUT_GNU = 1, // a cccc attribute GCC shares: preprocessed output prints
                      // it as GNU
    ATTR_KEYWORD_ALIAS = 4, // also spelled `__name` / `__name__` outside [[ ]]
    ATTR_OUT_NO_GNU = 8, // a standard attribute with no GNU form: dropped from
                         // GNU-spelled output
    ATTR_OUT_KEEP       = 32, // a cccc attribute preprocessed output keeps
    ATTR_OUT_GNU_VENDOR = 16, // the `gnu::`/`clang::`/`__attribute__`
                              // spellings print as GNU; the cccc ones stay
                              // cccc
};
// The `[[ns::name]]` namespaces a row accepts; `__attribute__` needs none.
enum {
    ATTR_NS_NONE  = 1, // unscoped `[[name]]`
    ATTR_NS_GNU   = 2, // `gnu::` / `__gnu__::`
    ATTR_NS_CLANG = 4, // `clang::` / `__clang__::`
    ATTR_NS_CCCC  = 8, // `cccc::`
};
// A name the preprocessor consumes structurally instead of the parser.
typedef enum {
    ATTR_MARK_NONE,
    ATTR_MARK_COMPTIME,
    ATTR_MARK_TEST,
    ATTR_MARK_TEST_SETUP,
    ATTR_MARK_TEST_TEARDOWN,
    ATTR_MARK_BUILD,
} AttrMarker;
typedef struct VarAttr VarAttr;
struct AttrDef;
// Where an attribute was written.
typedef struct {
    const struct AttrDef *def; // the registry row being applied
    Token *attr_tok;           // first token: the namespace when there is one
    Token *name_tok;           // the attribute name
    Token *ns;                 // the `[[ns::name]]` namespace, or NULL
    Token *shown_tok;      // where an unknown-attribute warning's name starts
    bool   c23;            // `[[ ]]` form, whose namespace must match the row
    bool   quiet_if_known; // a name __has_attribute reports is not warned about
    bool   allow_ty_align; // packed/aligned may change `ty`; see
                           // c23_attribute_list_ex()
} AttrSite;
// Applies one attribute to `ty` and/or `attr`. `tok` is the token after the
// name; the token after the attribute is returned.
typedef Token *AttrApplyFn(VirtualMachine *vm, Token *tok, const AttrSite *site,
                           Type *ty, VarAttr *attr);
typedef struct AttrDef {
    const char  *name;
    AttrCategory cat;
    bool         has_attr;
    long         date; // __has_c_attribute value
    unsigned     ns;   // ATTR_NS_* accepted
    const char  *out_ns; // "gnu::" or "clang::": the `[[ ]]` spelling suggested
    unsigned     flags;
    AttrApplyFn *apply; // NULL: not applied by the parser
    AttrMarker   marker;
    const char  *gnu_name; // a standard attribute's GNU name, when it differs
} AttrDef;
// The preprocessor leaves `<marker>(spec) name;` where a
// [[cccc::comptime(operator(...))]] function was; its `loc` is this array, which
// no source text can be.
extern const char cc_operator_bind_text[];
bool              cc_is_operator_bind(Token *tok);
bool              cc_is_comptime_operator(VirtualMachine *vm, Token *tok);

// The token after the attribute group or asm label at `tok`, or `tok` when none
// starts there.
Token *cc_skip_declarator_suffix(Token *tok);

// The list `a` followed by what `b` adds to it; neither is modified.
OpaqueAttr *cc_opaque_merge(VirtualMachine *vm, OpaqueAttr *a,
                            const OpaqueAttr *b);
// The tokens from `start` up to `end`, as source.
void cc_print_token_run(FILE *f, Token *start, Token *end);
// True for a weak symbol nothing defines, whose address is null.
bool cc_is_weak_undefined(VirtualMachine *vm, Obj *obj);
void cc_reject_nested_value(VirtualMachine *vm, Obj *fn, Token *tok);
#define CC_BLOCK_CALLS_NESTED                                                  \
    "a block cannot call nested function '%s', which is defined outside it"
// Points every use of an alias at its target and drops the alias from `prog`.
Obj *cc_resolve_aliases(VirtualMachine *vm, Obj *prog);
Node *addressed_lvalue(Node *ptr);
// The parse-time handlers the registry rows name (src/core/parse_types.c).
AttrApplyFn attr_optimize, attr_cleanup, attr_packed, attr_aligned,
    attr_nonnull, attr_returns_nonnull, attr_sentinel, attr_alloc_size,
    attr_malloc, attr_constructor, attr_destructor,
    attr_format, attr_error, attr_warning, attr_warn_unused_result,
    attr_noreturn, attr_nodiscard, attr_fallthrough, attr_no_unique_address,
    attr_pure, attr_const, attr_function_property, attr_gnu_inline, attr_designated_init, attr_unused,
    attr_deprecated, attr_unavailable, attr_assume, attr_operator, attr_opaque,
    attr_weak, attr_alias,
    attr_mode, attr_may_alias, attr_transparent_union, attr_vector_size;
// The attribute `name` (or its `__name__` spelling), or NULL.
const AttrDef *lookup_attr(const char *name, size_t len);
// True when `[[ns::name]]` names `a`; `ns` NULL is the unscoped form. `cccc`
// has every name.
bool attr_in_ns(const AttrDef *a, const char *ns, size_t len);
// True for an attribute no other compiler has, whose name no handler can take.
bool attr_is_ccccs_own(const AttrDef *a);
// True for a vendor spelling: `__attribute__` (`bracketed` false) or a
// `gnu::`/`clang::`/`cccc::` namespace.
bool attr_is_vendor_spelling(bool bracketed, const char *ns, size_t len);
// True when `a` has a `[[ ]]` spelling in some namespace.
bool attr_has_c23_spelling(const AttrDef *a);
// The namespace a warning suggests for `a`: "cccc::", "gnu::", "clang::" or
// "" (standard).
const char *attr_spelling_ns(const AttrDef *a);
// True when __has_attribute(name) reports the GNU attribute as recognized.
bool cc_has_attribute(const char *name, int len);
// A builtin name the parser accepts.
typedef struct {
    const char *name;
    bool        native_only; // the VM refuses it, so __has_builtin says no
} BuiltinDef;
// True when __has_builtin(name) is supported by cccc.
bool cc_has_builtin(const char *name, size_t len);
// `list` with the entries of `more` it lacks.
const DeallocAttr *merge_deallocs(VirtualMachine *vm, const DeallocAttr *list,
                                  const DeallocAttr *more);
// The sorted builtin table, for tests.
const BuiltinDef *builtin_table(size_t *n);
// The AttrCategory whose spelling preprocessed output uses, or -1 if unknown.
int attr_output_home(const char *name, size_t len);

//
// parse.c
//

bool is_flonum(Type *ty);
bool is_struct_or_union(Type *ty);
// Setting and clearing `is_atomic` also changes the layout. atomic_value() is
// the type of the value inside an _Atomic object, or `ty` itself.
void set_atomic(Type *ty);
void clear_atomic(Type *ty);
const Type *atomic_value(const Type *ty);
// Whether an atomic access to `ty` is one integer load, store, exchange or
// compare-exchange.
bool atomic_in_register(Type *ty);

// The VM lowers these to opcodes: none is bound to a native unless an embedder
// registers one. A pointer to one holds a stub running the opcode, emitted at
// the start of the text segment.
bool cc_is_vm_intrinsic(const char *name);
void cc_emit_intrinsic_stubs(VirtualMachine *vm);
Pc   cc_intrinsic_stub_addr(VirtualMachine *vm, Obj *target);

// Whether the C library defines `name`.
bool cc_libc_has(const char *name);

// Binds the functions and data `prog` leaves undefined to the symbols libc has
// (`#pragma cccc link("c")`); a name libc lacks stays undefined.
int  cc_bind_extern(VirtualMachine *vm, Obj *fn);
// Registers the guest's own exit, _exit, _Exit, quick_exit or abort, which end
// the run. False for any other name.
bool cc_register_exit_function(VirtualMachine *vm, const char *name);
void cc_bind_externs(VirtualMachine *vm, Obj *prog, Obj *stop);
// Opens the libraries that `#pragma cccc link` queued, and binds `prog` to the
// linked ones. For a host's compile; the cccc command loads its own.
void cc_link_program(VirtualMachine *vm, Obj *prog);

// What a refused unit linked and bound, to be undone.
typedef struct {
    int  pragma_libs, opened_libs, linked_libs;
    int  functions, data, data_relocs;
    bool rebind;
} CcLinkState;
CcLinkState cc_link_state(VirtualMachine *vm);
// Patches the slots from `first` on: the program may have changed older ones.
void        cc_patch_new_cdata_relocs(VirtualMachine *vm, int first);
void        cc_link_restore(VirtualMachine *vm, CcLinkState saved);
void cc_external_definitions(HashMap *names, Obj *prog);
Node *new_cast(VirtualMachine *vm, Node *expr, Type *ty);
void  cc_reject_dependent(VirtualMachine *vm, Node *node);
Node *cc_find_dependent_call(Node *node);
// `val` of an ND_CAST to ty_comptime: unary `+` when zero.
enum { CC_OPEN_PROMOTE = 1, CC_OPEN_FLOATING };
// `val` of an ND_ADD to ty_comptime that a subscript made.
enum { CC_OPEN_ELEMENT = 1 };
// `val` of an ND_LT or ND_LE to ty_comptime that `>` or `>=` made.
enum { CC_OPEN_SWAPPED = 1 };
Node *cc_retype(VirtualMachine *vm, Node *node);
Node *cc_stmt_expr_body(VirtualMachine *vm, Node *blk);
bool cc_call_is_noreturn(VirtualMachine *vm, Node *call);
Node *cc_unary_plus(VirtualMachine *vm, Node *operand, Token *tok);
Node *cc_unary_negate(VirtualMachine *vm, Node *operand, Token *tok);
Node *cc_unary_deref(VirtualMachine *vm, Node *operand, Token *tok);
Node *cc_unary_bitnot(VirtualMachine *vm, Node *operand, Token *tok);
Node *cc_member_ref(VirtualMachine *vm, Node *node, Token *tok);
void require_complete_value(VirtualMachine *vm, Node *node);
void require_value(VirtualMachine *vm, Node *node);
// Refuses a void, struct, union or vector operand of a condition, `!`, `&&` or
// `||`, and a `switch` on anything but an integer.
void check_condition_operands(VirtualMachine *vm, Node *node);
char *cc_type_spelling(VirtualMachine *vm, Type *ty); // for a diagnostic
bool  is_vector_compare(int op);
const char *vector_op_symbol(int op); // NULL for no lane-wise operation
bool  adopt_mask_type(VirtualMachine *vm, Node *value, Type *to);
// Matches __builtin_<libm name>[f|l]; sets *row (table index) and *variant
// (0 double, 1 float, 2 long double), returns the argument count or 0.
int libm_builtin_lookup(const char *name, int len, int *row, int *variant);
// Folds a constant-argument call; false when it must stay a run-time call
// (domain/range error, signaling NaN).
bool libm_builtin_fold(int row, int variant, const double *args,
                       long double *out);
int64_t const_expr(VirtualMachine *vm, Token **rest, Token *tok);
// A value outside the range of int becomes INT_MIN or INT_MAX, for the caller's
// own range check.
int const_int_expr(VirtualMachine *vm, Token **rest, Token *tok);
// const_expr's own body, but surfacing sizeof/_Alignof-of-a-
// from_include-type provenance (Node.layout_ty/layout_is_align) to
// the caller instead of discarding it with the node -- see
// node_layout_const()/const_expr_layout()'s own comments (parse_analysis.c).
bool node_layout_const(Node *node, Type **out_ty, LayoutOp *out_align);
int64_t const_expr_layout(VirtualMachine *vm, Token **rest, Token *tok,
                          Type **out_ty, LayoutOp *out_align);
// As const_expr_layout, also giving the expression.
int64_t const_expr_typed(VirtualMachine *vm, Token **rest, Token *tok,
                         Type **out_ty, LayoutOp *out_align, Node **expr);
// shared duplicate/overlapping case-label check -- used by the
// switch-statement epilogue here and by the comptime reflection switch
// builders in reflection.c.
void check_case_conflict(VirtualMachine *vm, Type *cond_ty, Node *chain,
                         Node *c);
// A case label as the controlling expression's register holds it: converted to
// the promoted type, then sign- or zero-extended to 64 bits. Only an unsigned
// 64-bit switch (case_unsigned) orders its labels as unsigned.
long case_value(Type *cond_ty, int64_t v);
bool case_unsigned(Type *cond_ty);
static inline bool case_lt(bool is_unsigned, long a, long b) {
    return is_unsigned ? (unsigned long)a < (unsigned long)b : a < b;
}
bool node_int_const_fits(VirtualMachine *vm, Node *expr, Type *to);
Obj *parse(VirtualMachine *vm, Token *tok);
Scope *cc_parse_file_isolated(VirtualMachine *vm, Token *tok);
void debugger_reresolve_breakpoints(VirtualMachine *vm);
Obj *reuse_root(Obj *obj); // codegen_regalloc.c
void cc_leave_top_file_scope(VirtualMachine *vm); // parse_core.c
void cc_note_builtin_signature(VirtualMachine *vm, const char *name,
                               const Type *fn_ty, const char *file);
void cc_note_comptime_handle(VirtualMachine *vm, const void *p, int kind);
void cc_check_macro_arity(VirtualMachine *vm, MacroFn *pm, Token *tok,
                          int arg_count);
MacroFn *cc_struct_functions_handler(VirtualMachine *vm);
void     cc_mark_cccc_only_file(VirtualMachine *vm, const char *filename);
// Runs the handler on the functions in `owner`, called `name`.
void cc_struct_function_decls(VirtualMachine *vm, PendingStruct *owner,
                              Token *name);
void cc_execute_attribute_macro(VirtualMachine *vm, MacroFn *pm, Token *tok,
                                AttrTarget *target, Node *args, int arg_count);
// NULL when added, else the entry that has the name.
MemberHook *cc_add_member_hook(VirtualMachine *vm, MemberHook hook);
MemberHook *cc_find_member_hook(VirtualMachine *vm, Type *ty,
                                const Token *name);
// The function that is the operator `sym` for two operands of the struct or union
// `ty`, or its method `name`; NULL is noted, and defining one later is an error,
// unless `tok` is NULL.
Obj  *cc_type_operator(VirtualMachine *vm, Type *ty, const char *sym,
                       Token *tok);
Node *cc_member_default_value(VirtualMachine *vm, Member *mem, Token *tok);
Obj  *cc_type_method(VirtualMachine *vm, Type *ty, const char *name,
                     bool is_static, Token *tok);
void  cc_note_missed_lookup(VirtualMachine *vm, Type *ty, const char *name,
                            bool is_static, Token *tok);
void  cc_check_missed_lookup(VirtualMachine *vm, Type *ty, const char *name,
                             bool is_static, Token *tok);
#define CONSTRUCTOR_HOOK "()"
MemberHook *cc_find_constructor(VirtualMachine *vm, Type *ty);
bool       *cc_constructed(VirtualMachine *vm, Type *ty);
Node *cc_member_hook_call(VirtualMachine *vm, Obj *hook, Node *recv, Node *args,
                          int argc, Token *name);
void cc_apply_attr_to_fn(VirtualMachine *vm, Obj *fn, const char *attr_text,
                         Token *site_tok);
// Expand a deferred ND_INIT_SPLICE node into positional ND_ASSIGN chains.
// Called by quote_substitute in relfection.c after the splice chain is
// resolved.
Node *node_expand_init_splice(VirtualMachine *vm, Node *splice, Node *chain);
// Compile-time constant evaluators (wrappers around the static
// eval/eval_double).
int64_t cc_eval(VirtualMachine *vm, Node *node);
bool cc_is_const_expr(VirtualMachine *vm, Node *node);
double cc_eval_double(VirtualMachine *vm, Node *node);

//
// type.c
//

extern Type *ty_void;
extern Type *ty_bool;
extern Type *ty_nullptr_t;

extern Type *ty_char;
extern Type *ty_short;
extern Type *ty_int;
extern Type *ty_long;

extern Type *ty_uchar;
extern Type *ty_schar;
extern Type *ty_ushort;
extern Type *ty_uint;
extern Type *ty_wchar;
extern Type *ty_ulong;

// TY_LONG with is_long_long set: `long long`, same size as ty_long/ty_ulong
// but a distinct type.
extern Type *ty_llong;
extern Type *ty_ullong;

extern Type *ty_float;
extern Type *ty_double;
extern Type *ty_ldouble;
extern Type *ty_fcomplex;
extern Type *ty_dcomplex;
extern Type *ty_ldcomplex;

extern Type *ty_float16;
extern Type *ty_decimal32;
extern Type *ty_decimal64;
extern Type *ty_decimal128;

extern Type *ty_auto; // C23 type-inference sentinel

extern Type *ty_error;
extern Type *ty_comptime;

bool is_integer(Type *ty);
bool bitfield_is_unsigned(Type *ty);
bool promotes_like(const Node *n, Type *ty);
// The bytes a bit-field occupies, from its offset.
int bitfield_span(const Member *mem);
int  integer_width(Type *ty);
bool is_floating(const Type *ty); // real or complex, not _Decimal
bool is_bool_valued(Type *ty); // _Bool, or an enum that has it underneath
// The value of a bit-field of at most 64 bits, and storing one.
long long read_bitfield(const void *aggregate, const Member *mem);
void write_bitfield(void *aggregate, const Member *mem, uint64_t value);
bool is_complex(Type *ty);
bool is_numeric(Type *ty);
bool is_float16(Type *ty);
bool is_null_ptr_const(VirtualMachine *vm, Node *n);
// Hard error for any _Float16 value use (see TY_FLOAT16).
bool is_decimal(Type *ty);
bool type_native_only(Type *ty); // decimal or _BitInt(N>128): lowered, not run
int dec_width_code(Type *ty);  // 0/1/2 for _Decimal32/64/128, else -1
bool is_error_type(Type *ty);
bool is_dependent(const Type *ty);
bool is_wide_bitint(Type *ty); // _BitInt(N), N > 64 -- multi-word storage
int  cc_int_width(const Type *ty);
// Whether native output computes an ND_OVERFLOW_ARITH in __cccc_native_overflow.
bool cc_overflow_is_call(Node *node);
                               // (defined in codegen_emit.c; also declared
                               // in codegen_internal.h for the codegen TU
                               // group)

// Wide _BitInt(N>64) runtime helpers (src/stdlib/wide_bitint.c). Little-
// endian word arrays, "words" = ceil(N/64), "width" = exact bit count N.
// Shared here (rather than duplicated per call site) so both the VM
// interpreter fast path (ops.c) and the parser's compile-time constant
// folder (parse_analysis.c) link against one declaration set.
void __cccc_bitint_trunc(uint64_t *dst, int words, int width);
void __cccc_bitint_add(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                       int words, int width);
void __cccc_bitint_sub(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                       int words, int width);
void __cccc_bitint_mul(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                       int words, int width);
void __cccc_bitint_sdiv(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                        int words, int width);
void __cccc_bitint_udiv(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                        int words, int width);
void __cccc_bitint_smod(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                        int words, int width);
void __cccc_bitint_umod(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                        int words, int width);
void __cccc_bitint_shl(uint64_t *dst, const uint64_t *a, long long shift,
                       int words, int width);
void __cccc_bitint_sshr(uint64_t *dst, const uint64_t *a, long long shift,
                        int words, int width);
void __cccc_bitint_ushr(uint64_t *dst, const uint64_t *a, long long shift,
                        int words, int width);
void __cccc_bitint_and(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                       int words, int width);
void __cccc_bitint_or(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                      int words, int width);
void __cccc_bitint_xor(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                       int words, int width);
void __cccc_bitint_not(uint64_t *dst, const uint64_t *a, int words, int width);
void __cccc_bitint_neg(uint64_t *dst, const uint64_t *a, int words, int width);
int __cccc_bitint_nonzero(const uint64_t *a, int words);
long long __cccc_bitint_cmp(const uint64_t *a, const uint64_t *b, int words,
                            int width, int is_signed);
void __cccc_bitint_extend(uint64_t *dst, const uint64_t *src, int words_src,
                          int width_src, int words_dst, int width_dst,
                          int is_signed_src);
void __cccc_bitint_from_i64(uint64_t *dst, long long val, int words, int width);
void __cccc_bitint_from_u64(uint64_t *dst, unsigned long long val, int words,
                            int width);
void __cccc_bitint_from_str(uint64_t *dst, const char *str, int base, int words,
                            int width);
long long __cccc_bitint_to_i64(const uint64_t *a, int words, int width,
                               int is_signed);
long long __cccc_bitint_to_double(const uint64_t *a, int words, int width,
                                  int is_signed);
void __cccc_bitint_from_double(uint64_t *dst, long long val_bits, int words,
                               int width, int is_signed);
// byte-granular bitfield access for a wide _BitInt storage unit
// see src/stdlib/wide_bitint.c's own comment for why the scalar
// shift/mask idiom can't represent this.
void __cccc_bitfield_extract(uint64_t *dst, const unsigned char *base,
                             long long bit_off, int width, int words,
                             int is_signed);
void __cccc_bitfield_insert(unsigned char *base, const uint64_t *src,
                            long long bit_off, int width);

bool is_compatible(Type *t1, Type *t2);
bool is_compatible_qualified(Type *t1, Type *t2);
bool is_compatible_ignoring_atomic(Type *t1, Type *t2);
bool is_compatible_qualified_strict(Type *t1, Type *t2);
bool is_compatible_fn_redecl(Type *old_ty, bool old_def, Type *new_ty,
                             bool new_def);
bool token_is_from_include(VirtualMachine *vm, Token *tok);
bool types_same_layout(Type *a, Type *b);
Type *copy_type(VirtualMachine *vm, Type *ty);
// The tag identifier of a struct, union or enum Type, else NULL.
Token *type_tag_token(const Type *ty);
void type_assign(VirtualMachine *vm, Type *dst, const Type *src);
void node_assign(VirtualMachine *vm, Node *dst, const Node *src);
Node *node_clone(VirtualMachine *vm, const Node *src);
void obj_assign(VirtualMachine *vm, Obj *dst, const Obj *src);
void token_assign(VirtualMachine *vm, Token *dst, const Token *src);
bool is_keyword_name(const char *name, int len);

// Rewrites each bare backtick token of the comptime program into the call that
// builds its Token list.
Token *cc_lower_token_quotes(VirtualMachine *vm, Token *tok);
// Merges adjacent backtick pieces, as the preprocessor does for source.
void cc_join_adjacent_raw_text(VirtualMachine *vm, Token *tok);

struct TokCursor;
// The expansion pass adds each declaration to the comptime index.
void cc_comptime_index_decl(VirtualMachine *vm, Token *start, Token *last,
                            Token *eq_tok, bool is_definition);
void cc_comptime_index_body(VirtualMachine *vm, Token *brace, Token *close);
// Syntax macros: snapshot an input's macros when it is preprocessed, then
// expand the uses in every input before the parse.
void     cc_syntax_end_input(VirtualMachine *vm, int input, Token *first);
void     cc_expand_syntax_macros(VirtualMachine *vm, Token **input_tokens,
                                 int count);
// Expands one session unit or reloaded file. The registrations before `own`,
// its first (NULL: it made none), that apply to `input` are active from its
// start.
void     cc_expand_syntax_session(VirtualMachine *vm, int input, Token **tok,
                                  SyntaxReg *own);
// The common scope and one per input for what pre-parse comptime code declares.
void cc_ensure_preparse_seeds(VirtualMachine *vm, int count);
typedef struct {
    Obj   *globals;
    Scope *scope;
    bool   recording;
} CcGeneration;
void   cc_generation_begin(VirtualMachine *vm, CcGeneration *g);
Token *cc_generation_end(VirtualMachine *vm, const CcGeneration *g,
                         Token *site);
const char   *cc_syntax_what(SyntaxReg *reg);
ExpansionKind cc_syntax_expansion(SyntaxReg *reg);
MacroFn *cc_syntax_case_fn(VirtualMachine *vm, SyntaxReg *reg);
// Captures of a compiled pattern, in the order written; names have no '$'.
int         cc_syntax_capture_count(struct SyntaxPattern *p);
const char *cc_syntax_capture_name(struct SyntaxPattern *p, int index);
int         cc_syntax_capture_index(struct SyntaxPattern *p, Token *name);
int         cc_syntax_capture_depth(struct SyntaxPattern *p, int index);
Token   *cc_run_syntax_case(VirtualMachine *vm, MacroFn *pm, SyntaxReg *reg,
                            Token *site, long long *args, int count);
// The innermost guest callback running on this thread, to compare.
const void *cc_callback_frame(void);
// Joins adjacent string literals and backtick pieces, as preprocessing does.
void cc_join_adjacent_literals(VirtualMachine *vm, Token *tok);
bool is_reflect_struct(const Type *ty, const char *name);

//
// parse_postfix.c: the call checker shared by the parser, MakeFuncCall and the
// Quote() splice recheck
//

typedef struct CallCheck {
    Type *fn_ty;
    Type *param_ty; // next unconsumed parameter
    int   index;    // 1-based number of the next argument, for diagnostics
    bool  deferred; // a $@k splice placeholder defers the rest
} CallCheck;

Type *call_fn_type(Node *fn);
void call_check_begin(CallCheck *cc, Type *fn_ty);
Node *call_check_arg(VirtualMachine *vm, CallCheck *cc, Node *arg, Token *tok);
void call_check_end(VirtualMachine *vm, CallCheck *cc, Token *tok, Node *tail);
void call_validate(VirtualMachine *vm, Node *fn, Type *ty, Node *args,
                   Token *tok);
void cc_validate_call(VirtualMachine *vm, Node *call);
// Finishes a classification builtin whose argument was a comptime call.
Node *cc_retype_fpclass(VirtualMachine *vm, Node *call);
// parse_tgmath.c
Node *parse_builtin_tgmath(VirtualMachine *vm, Token **rest, Token *tok);
Node *cc_retype_tgmath(VirtualMachine *vm, Node *call);
Node *call_finish(VirtualMachine *vm, Node *fn, Type *ty, Node *args,
                  Token *tok, bool deferred, bool ret_buffer);

//
// unicode.c
//

int encode_utf8(char *buf, uint32_t c);
bool try_decode_utf8(char **new_pos, char *p, uint32_t *out);
bool is_ident1(uint32_t c);
bool is_ident2(uint32_t c);
void cc_asm_passthru_flush(VirtualMachine *vm);
void cc_asm_passthru_add_file_asm(VirtualMachine *vm, const char *text);
int display_width(VirtualMachine *vm, char *p, int len);
int caret_padding(VirtualMachine *vm, char *line, int len, char *buf, int cap);

//
// arena.c
//

void arena_init(Arena *arena, size_t default_block_size);
void *arena_alloc(Arena *arena, size_t size);
void arena_destroy(Arena *arena);

//
// hashmap.c
//

void *hashmap_get(HashMap *map, const char *key);
void *hashmap_get2(HashMap *map, const char *key, int keylen);
void hashmap_put(HashMap *map, const char *key, void *val);
void hashmap_put2(HashMap *map, const char *key, int keylen, void *val);
void hashmap_delete(HashMap *map, const char *key);
void hashmap_delete2(HashMap *map, const char *key, int keylen);

// Borrowed key HashMap functions (keys are NOT copied; caller must ensure
// lifetime)
void hashmap_put2_borrowed(HashMap *map, const char *key, int keylen,
                           void *val);
void hashmap_put_borrowed(HashMap *map, const char *key, void *val);
void hashmap_delete_borrowed(HashMap *map, const char *key);

// Deinitialize a HashMap: free all owned string keys and the bucket array.
// The HashMap struct itself is NOT freed.
void hashmap_deinit(HashMap *map);
void hashmap_deinit_borrowed(HashMap *map);

// Snapshot/restore: deep-clone a HashMap's bucket array and owned string
// keys so it can be rolled back after a sub-pass that must not leak #define
// changes. Values are shared with the original (arena-allocated). Restore
// (and discard the pass's additions) with hashmap_restore().
HashMap hashmap_snapshot(const HashMap *map);
void hashmap_restore(HashMap *map, HashMap snapshot);
// The same for a map with borrowed keys (hashmap_put_borrowed), such as a
// scope's: only the bucket array is copied and freed.
HashMap hashmap_snapshot_borrowed(const HashMap *map);
void hashmap_restore_borrowed(HashMap *map, HashMap snapshot);
void hashmap_discard_borrowed(HashMap *snapshot);

// Integer key HashMap functions (avoid overhead of snprintf/strdup)
void *hashmap_get_int(HashMap *map, long long key);
void hashmap_put_int(HashMap *map, long long key, void *val);
void hashmap_delete_int(HashMap *map, long long key);
// HashMap iteration
// Callback function type for iteration
// Return 0 to continue iteration, non-zero to stop
typedef int (*HashMapIterator)(char *key, int keylen, void *val,
                               void *user_data);

void hashmap_foreach(HashMap *map, HashMapIterator iter, void *user_data);

//
// generate_stdlib.c
//

long long wrap_strlen(long long s);
long long wrap_strcmp(long long s1, long long s2);
long long wrap_strncmp(long long s1, long long s2, long long n);
long long wrap_memcmp(long long s1, long long s2, long long n);
long long wrap_fread(long long ptr, long long size, long long nmemb,
                     long long stream);
long long wrap_fwrite(long long ptr, long long size, long long nmemb,
                      long long stream);

// preprocess.c — parse a whitespace-separated CLI-flag string (as allowed in
// Parses a whitespace-separated CLI-flag string from
// [[cccc::test(flags="...")]] into a CcTestFlagsDelta.  Supports safety
// presets, -O levels, safety check flags, -W*/-Werror* warning flags, and
// -f/-fno- optimisation-pass flags. Unknown or malformed flags are reported via
// error_tok() at src_tok's source location and terminate compilation.
void cc_parse_test_flags(VirtualMachine *vm, Token *src_tok,
                         const char *flags_str, const char *test_name,
                         CcTestFlagsDelta *out);

// Include graph (src/core/preprocess.c): cc_preprocess records the files each
// root reads in vm->compiler.deps.tu_deps. A re-preprocess of the same root keeps
// the set it replaced until it is committed or rolled back.
HashMap *cc_deps_begin(VirtualMachine *vm, const char *root);
void cc_deps_install(VirtualMachine *vm, const char *root, HashMap *outer);
void cc_deps_add_comptime(VirtualMachine *vm, HashMap *outer);
void cc_deps_commit(VirtualMachine *vm);
void cc_deps_rollback(VirtualMachine *vm, const char *root);
void cc_deps_abort(VirtualMachine *vm, HashMap *outer);
void cc_deps_free_all(VirtualMachine *vm);

/* Comparison helpers for test attribute assertions (CmpOp). */
static inline const char *cmp_op_str(CmpOp op) {
    switch (op) {
        case CMP_EQ:
            return "=";
        case CMP_NE:
            return "!=";
        case CMP_LT:
            return "<";
        case CMP_LE:
            return "<=";
        case CMP_GT:
            return ">";
        case CMP_GE:
            return ">=";
        default:
            return "?";
    }
}

static inline bool apply_cmp_op_i64(CmpOp op, int64_t a, int64_t b) {
    switch (op) {
        case CMP_EQ:
            return a == b;
        case CMP_NE:
            return a != b;
        case CMP_LT:
            return a < b;
        case CMP_LE:
            return a <= b;
        case CMP_GT:
            return a > b;
        case CMP_GE:
            return a >= b;
        default:
            return false;
    }
}

static inline bool apply_cmp_op_f64(CmpOp op, double a, double b, double eps) {
    switch (op) {
        case CMP_EQ: {
            double d = a - b;
            return d < eps && d > -eps;
        }
        case CMP_NE: {
            double d = a - b;
            return !(d < eps && d > -eps);
        }
        case CMP_LT:
            return a < b;
        case CMP_LE:
            return a <= b;
        case CMP_GT:
            return a > b;
        case CMP_GE:
            return a >= b;
        default:
            return false;
    }
}

// Comptime reflection builtins: CC_BUILTIN(fn, nargs) goes directly above the
// definition (prototype comes from include/cccc/reflection.h, or driver.h for
// the driver API) and registers it
// as an FFI function. nargs counts fixed arguments for _VARIADIC.
typedef struct CcBuiltin CcBuiltin;
typedef enum {
    CC_RET_HANDLE = 0, // integer or opaque compiler handle
    CC_RET_CSTR,       // host C string; comptime gets a VM-heap copy
    CC_RET_NODES,      // host Node * array of macro_vararg_count elements
} CcBuiltinRet;
// Kinds of the opaque compiler handles a builtin takes or returns. CC_H_ARRAY
// marks an array of handles (`Node **nodes, int count`); with CC_H_STR it is an
// array of C strings (`const char **names, int n`).
typedef enum {
    CC_H_NONE = 0,
    CC_H_NODE,
    CC_H_TYPE,
    CC_H_MEMBER,
    CC_H_OBJ,
    CC_H_TOKEN,
    CC_H_ENUM_CONSTANT,
    CC_H_ATTR_TARGET,
    CC_H_TOK_CURSOR,
    CC_H_READER,
    CC_H_STR,
    CC_H_UNIT,
    CC_H_PROGRAM,
    CC_H_TOKEN_SEQ,
    CC_H_KIND_MASK = 0x0f,
    CC_H_ARRAY     = 0x10,
} CcHandleKind;

// Where a diagnostic against `tok` points: a macro body token maps to the
// outermost invocation in user code.
Token *cc_diag_site_tok(Token *tok);
void cc_stamp_token_state(VirtualMachine *vm, Token *tok);

// Named regions (region.c).
bool cc_region_on(const Token *tok, const char *name);
// The file a token is used in: a macro's expansion belongs to the use.
File *cc_token_used_in(const Token *tok);
unsigned cc_region_id(const Token *tok, const char *name);
// Marks [first, end) on or off, replacing only the tokens whose region has the
// id `ref`, with `site` only those used in its file, and with `block` none of
// the headers that file includes.
void cc_region_stamp(VirtualMachine *vm, Token *first, const Token *end,
                     const char *name, bool on, unsigned ref,
                     const Token *site, const Token *block);
// `state` carrying `regions`.
const TokenState *cc_region_state(VirtualMachine *vm, const TokenState *state,
                                  const CcRegion *regions);
// Gives the tokens of [first, end) the regions of `site` they lack.
void cc_region_inherit(VirtualMachine *vm, Token *first, const Token *end,
                       const Token *site);
// The region the attribute `ns::name` marks, its value in `on`; NULL if none.
const char *cc_region_attr(VirtualMachine *vm, const Token *ns,
                           const Token *name, bool *on);
// Marks the declaration or block at `tok` as its region attributes say.
void cc_apply_region_attrs(VirtualMachine *vm, Token *tok);
bool cc_has_region_handlers(VirtualMachine *vm);
// Queues the region handlers for a declaration named or started by `tok`.
void cc_region_declaration(VirtualMachine *vm, AttrTargetKind kind, char *name,
                           Type *ty, Obj *obj, Token *tok, Member *mem,
                           Type *owner, int param_index);
void obj_set_asm_label(VirtualMachine *vm, Obj *o, char *value);
void obj_set_deprecated_msg(VirtualMachine *vm, Obj *o, char *value);
void obj_set_rel(VirtualMachine *vm, Obj *o, Relocation *value);

// `ty` without its address space: the type of a private temporary that holds a
// value read from global/local/constant memory.
// The type of an rvalue: `ty` without const/volatile/restrict/_Atomic or an
// address space. NULL, error and array types come back unchanged.
Type *unqualified(VirtualMachine *vm, Type *ty);
Type *atomic_value_type(VirtualMachine *vm, Type *obj);
// A flexible struct initialised by a global/static is realized as a clone whose
// tail has a concrete length; this returns the declared `T tail[]` type.
Type *flexible_declared_type(Type *ty);
Type *pointer_to(VirtualMachine *vm, Type *base);
Type *func_type(VirtualMachine *vm, Type *return_ty);
bool  type_is_incomplete(Type *ty);
Type *array_of(VirtualMachine *vm, Type *base, int size);
Type *array_completed(VirtualMachine *vm, Type *unsized, int len);
bool  type_takes_object_attrs(const Type *ty);
int type_alignof(Type *ty);
Node *promote_operand(VirtualMachine *vm, Node *n);
// Reports `msg` at `n` when it is a source-level comma, a call result or a cast
// (or a member of one): a value, not an lvalue.
void reject_rvalue(VirtualMachine *vm, Node *n, const char *msg);
// The left side of an assignment, or the operand of `++` or `--`.
void check_assignable(VirtualMachine *vm, Node *n);
enum { LV_NO_BITFIELD = 1, LV_TEMP_COMMA = 2, LV_NO_ARRAY = 4 };
bool node_is_lvalue(Node *n, int flags);
// Why ND_ADDR or ND_ASSIGN (`kind`) cannot apply to `operand`, or NULL.
const char *cc_lvalue_problem(NodeKind kind, Node *operand);
Type *vla_of(VirtualMachine *vm, Type *base, Node *expr);
// true if ty is TY_VLA, or a chain of TY_PTR/TY_ARRAY whose
// eventual base is TY_VLA (e.g. `int (*)[n]`) -- used to detect a local
// whose C declarator reads a runtime-only variable and so can't be hoisted
// to the top of its function. See Obj.deferred_vla_ptr_init (ast.h).
bool type_contains_vla(Type *ty);
bool type_vla_extent_impure(Type *ty);
Type *default_promoted(Type *p);
int knr_unpromoted_param(Type *proto, Type *def);
Type *knr_param_passed_type(Obj *fn, Type *def_ty, Obj *param,
                            Type *call_param);
bool type_has_unspecified_vla(Type *ty);
Type *enum_type(VirtualMachine *vm);
Type *struct_type(VirtualMachine *vm);
Type *cc_va_list_type(VirtualMachine *vm);
bool  type_is_cccc_va_list(Type *ty);
Type *union_type(VirtualMachine *vm);
Type *block_type(VirtualMachine *vm, Type *return_ty, Type *params);
// size-aware block descriptor layout. A capture's slot is 8 bytes
// (a scalar value, a __block heap-box pointer, or a TY_VLA's placeholder
// pointer) or align_to(cap->ty->size, 8) for a wider by-value aggregate --
// no longer a flat one-slot-per-capture array. codegen.c uses these
// instead of re-deriving the layout so parse.c's descriptor-local size and
// codegen.c's slot addressing can never drift apart.
long cc_block_capture_offset(Obj *block_fn, int idx);
long cc_block_desc_size(Obj *block_fn);
void cc_block_add_capture(VirtualMachine *vm, Node *lit, Obj *var);
void cc_block_capture_locals(VirtualMachine *vm, Node *lit, Obj *locals);
Type *complex_type_for(VirtualMachine *vm, Type *base);
void  complete_type_copies(VirtualMachine *vm, Type *ty);
Type *bitint_type(VirtualMachine *vm, Token *tok, int width, bool is_unsigned);
bool cc_has_const_member(Type *ty);
void add_type(VirtualMachine *vm, Node *node);

typedef enum {
    AGGR_ASSIGN,
    AGGR_INIT,
    AGGR_RETURN,
    AGGR_CAST,
    AGGR_ARG, // only through cc_defer_conversion
} AggrConv;

// `from` may convert to `to` when neither is a struct or union, or both are
// and the two are compatible. An unexpanded macro call passes: its type is a
// placeholder.
bool aggregate_compatible(VirtualMachine *vm, Node *from, Type *to);
// Reports the diagnostic and returns false when it may not.
bool check_aggregate_conversion(VirtualMachine *vm, Node *from, Type *to,
                                Token *tok, AggrConv conv);
void warn_implicit_conversion(VirtualMachine *vm, Node *expr, Type *to,
                              Token *tok);
// A comptime call is converted and checked only once it expands: this returns
// `expr` unchanged unless it is dependent, and cc_settle_conversion finishes.
Node *cc_defer_conversion(VirtualMachine *vm, Node *expr, Type *to,
                          AggrConv conv, int arg);
Node *cc_settle_conversion(VirtualMachine *vm, Node *cast);
