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

// Shared declarations for the src/parse_*.c translation units
// split of the former monolithic src/parse.c, itself originally part of
// chibicc by Rui Ueyama (MIT), https://github.com/rui314/chibicc). Nothing
// in here is public API; it exists only to let the split files call into
// each other.
//
// Together, src/parse_*.c contain a recursive descent parser for C.
//
// Most functions are named after the symbols they are supposed to read
// from an input token list. For example, stmt() is responsible for
// reading a statement from a token list. The function then constructs
// an AST node representing a statement.
//
// Each function conceptually returns two values, an AST node and
// remaining part of the input tokens. Since C doesn't support
// multiple return values, the remaining tokens are returned to the
// caller via a pointer argument.
//
// Input tokens are represented by a linked list. Unlike many recursive
// descent parsers, we don't have the notion of the "input token stream".
// Most parsing functions don't change the global state of the parser.
// So it is very easy to lookahead arbitrary number of tokens in this
// parser.
#ifndef CCCC_PARSE_INTERNAL_H
#define CCCC_PARSE_INTERNAL_H

#include "bytecode.h"
#include "lang.h"
#include <pthread.h> // pthread_once_t (see typename_map_once below)

#ifndef MAX
#define MAX(x, y) ((x) < (y) ? (y) : (x))
#endif
#ifndef MIN
#define MIN(x, y) ((x) < (y) ? (x) : (y))
#endif

// Scope for local variables, global variables, typedefs
// or enum constants
typedef struct {
    Obj    *var;
    Type   *type_def;
    Type   *enum_ty;
    int64_t enum_val;
    bool    is_deprecated;
    char   *deprecated_msg;
    // mirrors EnumConstant.layout_ty/layout_is_align (compiler_types.h)
    // copied here (enum-specifier parsing, parse_types.c) so that a later
    // *use* of the enumerator (an ND_NUM primary() synthesizes from this
    // scope entry) also carries the provenance, and flows through
    // own ND_NUM re-materialization in serialize_expr exactly like a bare
    // sizeof/_Alignof would. Without this, the enum body would print
    // "N = sizeof(struct statfs)" while every *use* of N still printed the
    // guest-folded literal -- the exact internal inconsistency own
    // ticket warns about, just between the body and its uses instead of
    // between a declaration and its initializer.
    Type *enum_layout_ty;
    LayoutOp enum_layout_is_align;
    // A block-scope function declaration's type, visible only in its block;
    // NULL means var->ty.
    Type *fn_ty;
    struct Node *quoted; // the argument a `$k` stands for in a quote
    Token *tok; // a typedef's or enumerator's name; a variable has its Obj's
    // every field above must appear in VarScopeNode (compiler_types.h), same
    // order, as a leading prefix -- push_scope() (parse_core.c) allocates a
    // VarScopeNode and callers cast it to VarScope*. See VarScopeNode's own
    // doc comment for the corruption this drifted into once before.
} VarScope;

// Variable attributes such as typedef or extern.
typedef struct VarAttr {
    bool           is_typedef;
    bool           is_static;
    bool           is_extern;
    bool           is_inline;
    bool           is_tls;
    bool           is_constexpr;
    bool           is_block_var; // __block storage qualifier (Apple blocks)
    bool           is_auto; // C23 type inference (auto without explicit type)
    bool           is_gnu_auto_type; // spelled __auto_type (implies is_auto)
    bool           is_maybe_unused;
    bool           is_deprecated;
    bool           is_noreturn;
    bool           is_nodiscard;
    bool           is_fallthrough;
    Token         *assume_args; // `(` of a [[gnu::assume(e)]] statement
    bool           stmt_attrs;  // parsed in statement position
    bool           is_pure;
    bool           is_func_const;
    bool           is_gnu_inline;
    char          *deprecated_msg;
    char          *nodiscard_msg;
    char          *attr_error_msg;   // __attribute__((error("msg")))
    char          *attr_warning_msg; // __attribute__((warning("msg")))
    Token         *attribute_tok;
    CustomAttrUse *custom_attrs;
    OpaqueAttr    *opaque;
    char          *alias_target;
    bool           is_weak;
    Token         *mode; // the m of mode(m)
    Token         *vector_tok;   // the vector_size attribute
    long long      vector_bytes; // its argument
    bool           may_alias;
    Token         *transparent_union; // where it was written
    int            align;            // _Alignas(N): an assignment, can lower
    Token         *alignas_tok;
    int gnu_align; // __attribute__((aligned(N))) / [[gnu::aligned(N)]]
                   // seen in declspec position: a floor, never lowers
    bool   is_packed; // the `packed` attribute, for a member
    // `@packed` and `@aligned(N)`, which before a definition apply to its type
    Token *own_packed;
    int    own_align;


    // Format string validation
    int format_style;         // 0=none/unvalidated, 1=printf, 2=scanf
    int format_string_index;  // 1-based index of format string arg
    int format_fmt_first_arg; // 1-based index of first variadic arg to check


    // Nonnull argument / return checking
    bool     nonnull_all;
    uint64_t nonnull_mask;
    bool     returns_nonnull;

    // NULL-terminated variadic argument check (__attribute__((sentinel[(N)])))
    bool is_sentinel;
    int  sentinel_pos;

    // __attribute__((alloc_size(n[,m]))) / __attribute__((malloc))
    int  alloc_size_idx;
    int  alloc_size_idx2;
    bool is_malloc;
    const DeallocAttr *deallocs; // __attribute__((malloc(fn, pos)))
    bool is_register;
    Token *auto_tok; // the `auto`; with is_auto it infers the type

    // __attribute__((cleanup(fn)))
    Obj   *cleanup_fn;
    Token *cleanup_tok;

    // __attribute__((constructor[(priority)])) / ((destructor[(priority)]))
    bool is_constructor;
    bool is_destructor;
    int  init_priority; // CCCC_NO_INIT_PRIORITY if not explicitly given

    Token *decl_start; // first token of the declaration (function source span)
    Token *for_init;   // set when declaring a 'for' loop's init clause

    struct OperatorDef *operators; // [[cccc::operator]] on this declaration

    // Declared inside a struct/union member list, where a bare `struct S;`
    // keeps referring to the visible tag instead of redeclaring it.
    bool in_member_list;

    // The specifier defined a struct/union/enum body (`struct S { ... }`).
    bool defines_tag;
    // ... and it was an untagged struct or union, so with no declarator it is
    // an anonymous member.
    bool anon_aggregate;
    // The specifier named a tag or an enum, so a declarator is optional.
    bool declares_tag;
    // A struct, union or typedef name, not `typeof`: -fms-extensions takes it
    // as a member.
    bool ms_member_spec;
    bool   after_fn_declarator; // see attr_function_property()
    Token *pure_tok;            // the `pure` or `const` attribute
} VarAttr;

// For a declaration with no declarator, `tok` .. `end` (the `;`).
void warn_empty_declaration(VirtualMachine *vm, Token *tok, Token *end,
                            Type *basety, const VarAttr *attr);

// An expression under a range designator, parsed once and shared by the
// elements it initializes.
typedef struct RangeValue RangeValue;
struct RangeValue {
    Token      *tok, *end;
    Node       *expr;
    Obj        *tmp;  // Holds the value while a local is initialized
    int         uses; // Elements initialized with it
    bool        bad;  // Rejected for its element's type
};

typedef struct RangeScope {
    HashMap values; // RangeValue by its first token
} RangeScope;

// This struct represents a variable initializer. Since initializers
// can be nested (e.g. `int x[2][2] = {{1, 2}, {3, 4}}`), this struct
// is a tree data structure.
typedef struct Initializer Initializer;
struct Initializer {
    Initializer *next;
    Type        *ty;
    Token       *tok;
    bool         is_flexible;
    bool touched; // this slot or one inside it has been initialized
    // The earlier contents were dropped, which matters inside a whole value.
    bool replaced;

    // A scalar's value, or a struct or union's whole value, which designators
    // in `children` then partly override.
    Node *expr;

    // If it's an initializer for an aggregate type (e.g. array or struct),
    // `children` has initializers for its children.
    Initializer **children;

    RangeValue *range; // Stale unless range->expr is still `expr`

    // Slots used and allocated by an array that is still `is_flexible`.
    int len, cap;

    // Only one member can be initialized for a union.
    // `mem` is used to clarify which member is initialized.
    Member *mem;
};

// For local variable initializer.
typedef struct InitDesg InitDesg;
struct InitDesg {
    InitDesg *next;
    int       idx;
    Member   *member;
    Obj      *var;
};

// __builtin_object_size helpers. Used from parse_analysis.c (the resolver
// functions) and parse_postfix.c (primary()'s __builtin_object_size call
// site).
typedef struct {
    int base_size;   // sizeof(base object); -1 = unknown
    int base_offset; // byte offset from start of base
    int sub_size;    // sizeof(nearest surrounding subobject); -1 = unknown
    int sub_offset;  // byte offset from start of nearest subobject
} ObjSizeInfo;

// constant malloc-family allocation tracking for __builtin_object_size.
// A pending query on a malloc-tracked pointer var, resolved after the whole
// function body has been parsed (see resolve_objsize_queries) so that a
// reassignment or address-of appearing anywhere in the function -- including
// after the query textually, e.g. inside a loop back-edge -- can poison it.
// `offset` is the compile-time-constant byte delta of an interior
// pointer expression (`p + k`, peeled from the builtin argument at
// registration time) into the tracked allocation; 0 for the original bare-var
// case. `var`'s poisoning (reassignment/address-of) still governs the whole
// query since the offset is measured from `var`'s own allocation. Used from
// parse_analysis.c and parse_decl.c/parse_postfix.c (registration sites).
struct ObjSizeQuery {
    Node *node;   // the ND_NUM node to (maybe) upgrade with the real size
    Obj  *var;    // the tracked pointer variable
    int   offset; // byte offset of the queried pointer into var's allocation
    struct ObjSizeQuery *next;
};

// Keyword-lookup table backing is_typename() (parse_stmt.c), lazily built by
// init_typename_map() (parse_init.c) via pthread_once -- see is_typename()'s
// own comment for why this is looked up through a hashmap rather than a
// switch. Defined in parse_init.c, used from parse_stmt.c.
extern HashMap        typename_map;
extern pthread_once_t typename_map_once;

// Types used in a cross-file function prototype below, so they must be
// visible here rather than staying local to their one natural home file.

typedef enum {
    DK_NONE = 0,
    // Storage class
    DK_TYPEDEF,
    DK_STATIC,
    DK_EXTERN,
    DK_INLINE,
    DK_TLS,
    DK_CONSTEXPR,
    DK_BLOCK_VAR,
    // Qualifiers
    DK_CONST,
    DK_VOLATILE,
    // Ignored
    DK_AUTO,
    DK_AUTO_TYPE,
    DK_REGISTER,
    DK_RESTRICT,
    DK_NORETURN,
    // Special
    DK_ATOMIC,
    DK_ALIGNAS,
    // Composite
    DK_STRUCT,
    DK_UNION,
    DK_ENUM,
    DK_TYPEOF,
    DK_TYPEOF_UNQUAL,
    // Built-in types
    DK_VOID,
    DK_BOOL,
    DK_CHAR,
    DK_SHORT,
    DK_INT,
    DK_LONG,
    DK_FLOAT,
    DK_DOUBLE,
    DK_COMPLEX,
    DK_IMAGINARY,
    DK_SIGNED,
    DK_UNSIGNED,
    // C23 types
    DK_BITINT,
    DK_DECIMAL32,
    DK_DECIMAL64,
    DK_DECIMAL128,
    DK_FLOAT16,
    // GNU 128-bit integers (mapped onto _BitInt(128))
    DK_INT128,
} DeclKw;

// ========== Cross-file forward declarations ==========
//
// Every function below is used from at least one parse_*.c file other
// than the one that defines it, so each lost its `static` and gained a
// prototype here.

void reject_type_name_attrs(VirtualMachine *vm, Token *tok);
Type *abstract_declarator(VirtualMachine *vm, Token **rest, Token *tok,
                          Type *ty);
int align_down(int n, int align);
int align_to(int n, int align);
int effective_decl_align(VirtualMachine *vm, Token *tok, Type *ty,
                         VarAttr *attr);
int explicit_decl_align(VirtualMachine *vm, Token *tok, Type *ty,
                        VarAttr *attr);
int var_align_request(VirtualMachine *vm, Token *tok, Type *ty, VarAttr *attr,
                      int suffix);
void set_var_align(VirtualMachine *vm, Obj *var, Token *tok, Type *ty,
                   VarAttr *attr, int suffix);
CustomAttrUse *append_custom_attr(VirtualMachine *vm, CustomAttrUse **list, Token *ns,
                        Token *name_tok, Node *args, int arg_count);
// The attributes of a declaration that concern its symbol.
Type *apply_type_flags(VirtualMachine *vm, Type *ty, VarAttr *attr);
void  make_transparent_union(VirtualMachine *vm, Type *ty, Token *tok);
// Moves the symbol attributes riding on `ty` to `obj`, so a later use of the
// type (typeof) does not carry them.
void obj_take_linkage(VirtualMachine *vm, Obj *obj, Type *ty);
void clear_linkage(VirtualMachine *vm, Type *ty);
// Drops them from where no symbol is declared, with a warning.
void ignore_linkage(VirtualMachine *vm, Type *ty, const VarAttr *attr,
                    Token *tok, const char *where);
void obj_add_linkage(VirtualMachine *vm, Obj *obj, const OpaqueAttr *opaque,
                     bool weak, char *alias_target);
void append_custom_attr_list(CustomAttrUse **dst, CustomAttrUse *src);
CustomAttrUse *clone_custom_attr_list(VirtualMachine *vm, CustomAttrUse *src);
void queue_member_attrs(VirtualMachine *vm, Member *mem, Type *owner);
void run_pending_attrs(VirtualMachine *vm);
void mark_struct_function_files(VirtualMachine *vm, Token *tok);
void note_struct_functions(VirtualMachine *vm, PendingStruct *p);
Token *cc_operator_params(Token *tok);
bool cc_operators_included(VirtualMachine *vm);
void cc_mark_keyed_arg_files(VirtualMachine *vm, Token *tok);
void cc_mark_construction_files(VirtualMachine *vm, Token *tok);
void cc_mark_operator_files(VirtualMachine *vm, Token *tok);
void cc_mark_unreadable_file(VirtualMachine *vm, const Token *tok);
Token *skip_group(Token *tok);
Token *skip_attribute(Token *tok);
void name_pending_struct(VirtualMachine *vm, Type *ty, Token *name);
void region_function(VirtualMachine *vm, Obj *fn, Type *decl_ty, Token *tok);
void queue_type_name_attrs(VirtualMachine *vm, Type *ty);
void refuse_alignas(VirtualMachine *vm, const VarAttr *attr, const char *where);
void queue_region_attr(VirtualMachine *vm, CustomAttrUse *use,
                       AttrTargetKind kind, char *name, Type *ty, Obj *obj,
                       Token *tok, Member *mem, Type *owner, int param_index);
void queue_param_attrs(VirtualMachine *vm, Type *fn, Token *tok);
void check_bound_names(VirtualMachine *vm, Type *params);
Type *func_params(VirtualMachine *vm, Token **rest, Token *tok, Type *ty);
void create_param_lvars(VirtualMachine *vm, Type *param, bool unnamed);
Node *param_vla_init_stmts(VirtualMachine *vm, Obj *params);
void prepend_stmts(Node *body, Node *stmts);
void claim_param_attrs(VirtualMachine *vm, Obj *fn, Type *decl_ty);
bool has_unhandled_attrs(CustomAttrUse *list);
void queue_local_attrs(VirtualMachine *vm, Obj *var, CustomAttrUse *attrs);
void resolve_type_attr_args(VirtualMachine *vm, Type *ty);
void resolve_member_attr_args(VirtualMachine *vm, Member *members);
Type *merge_decl_type_attrs(VirtualMachine *vm, Type *into, Type *from,
                            const char *what, const char *name);
Type *with_custom_attrs(VirtualMachine *vm, Type *ty, CustomAttrUse *list);
void run_param_custom_attrs(VirtualMachine *vm, Obj *fn, Type *decl_ty);
bool attr_handler_has(const MacroFn *handler, const char *option);
void run_early_fn_attrs(VirtualMachine *vm, Obj *fn, Type *decl_ty,
                        VarAttr *attr, Token *name);
void run_fn_custom_attrs(VirtualMachine *vm, Obj *fn, Type *decl_ty,
                         VarAttr *attr, Token *name);
void resolve_attr_args(VirtualMachine *vm, CustomAttrUse *use);
void run_fn_type_attrs(VirtualMachine *vm);
Type *apply_var_attrs_to_type(VirtualMachine *vm, Type *ty, VarAttr *attr);
Token *asm_label(VirtualMachine *vm, Token *tok, char **label);
Node *assign(VirtualMachine *vm, Token **rest, Token *tok);
Token *attribute_list(VirtualMachine *vm, Token *tok, Type *ty, VarAttr *attr);
Type *auto_deduced_type(VirtualMachine *vm, Type *ty);
Type *undecayed_type(Node *node);
bool same_struct(Type *a, Type *b); // one definition, copies included
void cc_reject_bitfield_operand(VirtualMachine *vm, Token *tok, Node *node,
                                const char *op);
void check_auto_same_type(VirtualMachine *vm, VarAttr *attr, Type **first,
                          Type *deduced, int depth, Token *name);
int check_auto_declarator(VirtualMachine *vm, VarAttr *attr, Type *ty,
                          Token *name, bool is_extra_declarator);
Type *auto_declared_type(VirtualMachine *vm, Type *decl, Type *deduced);
Node *block_literal(VirtualMachine *vm, Token **rest, Token *tok);
Token *c23_attribute_list(VirtualMachine *vm, Token *tok, Type *ty,
                          VarAttr *attr);
Token *c23_attribute_list_ex(VirtualMachine *vm, Token *tok, Type *ty,
                             VarAttr *attr, bool allow_ty_align);
Node *cast(VirtualMachine *vm, Token **rest, Token *tok);
void check_may_return_null_summaries(VirtualMachine *vm);
void check_nonnull_flow(VirtualMachine *vm, Obj *fn);
void check_kernel_subset(VirtualMachine *vm);
void claim_kernel_local(VirtualMachine *vm, Obj *var, Token *tok);
void cc_drop_nested_bodies(VirtualMachine *vm, Obj *fn);
int64_t classify_type_code(Type *ty);
Node *compound_stmt(VirtualMachine *vm, Token **rest, Token *tok,
                    Token **close_tok);
Node *compute_vla_size(VirtualMachine *vm, Type *ty, Token *tok);
Node *vla_size_node(VirtualMachine *vm, Type *ty, Token *tok);
Node *conditional(VirtualMachine *vm, Token **rest, Token *tok);
Node        *constexpr_expr_for_node(Node *node);
Initializer *constexpr_init_for_node(Node *node);
bool consume_end(Token **rest, Token *tok);
int count_auto_ptr_depth(Type *ty);
int count_ptr_depth(Type *ty);
Node *declaration(VirtualMachine *vm, Token **rest, Token *tok, Type *basety,
                  VarAttr *attr);
// The identifier a declarator declares, and where it would sit when omitted.
typedef struct {
    Token *tok;
    Token *pos;
    int    align; // the largest aligned(N) after the declarator, 0 if none
    bool   is_packed; // `packed` after the declarator
    Token *own_packed; // where, for `@packed`
} DeclName;

void warn_unused_packed(VirtualMachine *vm, Token *packed);
// `dn` (optional) receives the declared name; it is never stored on `ty`.
Type *declarator(VirtualMachine *vm, Token **rest, Token *tok, Type *ty,
                 DeclName *dn);
Type *object_declspec(VirtualMachine *vm, Token **rest, Token *tok,
                      VarAttr *attr);
Type *object_declarator(VirtualMachine *vm, Token **rest, Token *tok,
                        Type *basety, DeclName *dn, const VarAttr *attr);
Type *declspec(VirtualMachine *vm, Token **rest, Token *tok, VarAttr *attr);
DeclKw declspec_kw(Token *tok);
Scope *new_scope(VirtualMachine *vm); // zeroed, freed with the vm
void enter_scope(VirtualMachine *vm);
int64_t eval(VirtualMachine *vm, Node *node);
int64_t eval2(VirtualMachine *vm, Node *node, char ***label);
void eval_decimal(VirtualMachine *vm, Node *node, int w, void *out);
double eval_double(VirtualMachine *vm, Node *node);
double round_to_real_type(Type *ty, double value);
// Compile-time fold of a _Complex constant expression. *re / *im
// receive the two parts as host doubles (a `long double _Complex` element
// carries only 8 meaningful bytes everywhere in this compiler, matching
// eval_double for TY_LDOUBLE). Mirrors gen_complex_expr's naive textbook
// arithmetic (src/core/codegen_addr.c) so a global initializer and the
// identical expression in a local fold to the same bits.
void eval_complex(VirtualMachine *vm, Node *node, double *re, double *im);
// True if a constant expression is nonzero (a float or complex one by value,
// not truncated to an integer first).
bool eval_truthy(VirtualMachine *vm, Node *node);
// False if the constant needs more than 64 bits; `*value` is then the nearest
// end of int64_t. `*is_large`: `*value` holds the bits of one above LLONG_MAX.
bool eval_int64(VirtualMachine *vm, Node *node, int64_t *value, bool *is_large);
// Compile-time fold of a constant expression at arbitrary integer width
//. ty->size bytes are written to dst (little-endian words); ty must
// be an integer type. Reuses the src/stdlib/wide_bitint.c runtime helpers so
// the fold is bit-identical to the VM's own wide-_BitInt arithmetic.
void eval_wide(VirtualMachine *vm, Node *node, Type *ty, uint64_t *dst);
// The order of two values of integer type `ty` that eval_wide() wrote.
long long wide_cmp(Type *ty, const uint64_t *a, const uint64_t *b);
Node *expr(VirtualMachine *vm, Token **rest, Token *tok);
MacroFn *find_macro_fn(VirtualMachine *vm, Token *tok);
TestFnRecord *find_neg_test_record(VirtualMachine *vm, const char *name);
void check_test_params(VirtualMachine *vm, const char *name, Type *ty,
                       File *file, Token *tok);
void resolve_test_returns(VirtualMachine *vm, const char *name,
                          Type *return_ty);
Type *find_tag(VirtualMachine *vm, Token *tok);
Type *find_tag_in_current_scope(VirtualMachine *vm, Token *tok);
Type *find_typedef(VirtualMachine *vm, Token *tok);
VarScope *find_var(VirtualMachine *vm, Token *tok);
VarScope *scope_find_var(Scope *sc, char *name, int name_len);
// The emit block that `tok` is written in, or NULL.
EmitRange *cc_emit_range(VirtualMachine *vm, const Token *tok);
VarScope *find_var_in_current_scope(VirtualMachine *vm, char *name,
                                    int name_len);
Token *function(VirtualMachine *vm, Token *tok, Type *basety, VarAttr *attr);
void reject_fn_initializer(VirtualMachine *vm, Type *ty, DeclName dn,
                           Token *tok);
typedef enum {
    DECL_OBJECT, // no linkage: a local, static or not
    DECL_EXTERN_OBJECT,
    DECL_FUNCTION,
    DECL_NESTED_FUNCTION, // a definition inside a function
} DeclKind;
void check_redeclaration(VirtualMachine *vm, Token *name, DeclKind kind);
VarScope *find_var_in_declaring_scope(VirtualMachine *vm, char *name,
                                      int name_len);
void declare_function_prototype(VirtualMachine *vm, Type *ty, DeclName dn,
                                VarAttr *attr, Token *tok);
char *get_ident(VirtualMachine *vm, Token *tok);
Member *get_struct_member(Type *ty, Token *tok);
int get_vm_size(Type *ty);
Token *global_variable(VirtualMachine *vm, Token *tok, Type *basety,
                       VarAttr *attr);
void gvar_initializer(VirtualMachine *vm, Token **rest, Token *tok, Obj *var);
bool has_custom_attrs(Type *ty, VarAttr *attr);
void init_typename_map(void);
bool is_attr_name(Token *tok, char *name);
bool is_compound_literal_head(VirtualMachine *vm, Token *tok);
bool is_const_expr(VirtualMachine *vm, Node *node);
void require_const_comma_lhs(VirtualMachine *vm, Node *comma);
bool is_decl_start(VirtualMachine *vm, Token *tok);
bool is_type_name_start(VirtualMachine *vm, Token *tok);
bool is_end(Token *tok);
bool is_lone_function(VirtualMachine *vm, Token *tok, Type *basety);
bool is_typename(VirtualMachine *vm, Token *tok);
bool names_type_method(VirtualMachine *vm, Token *tok);
bool is_typename_ex(VirtualMachine *vm, Token *tok, bool allow_splice);
void leave_scope(VirtualMachine *vm);
void free_scope_maps(Scope *sc); // buckets only; the Scope is arena-owned
Node *lvar_initializer(VirtualMachine *vm, Token **rest, Token *tok, Obj *var);
void mark_addr_escapes(Node *node, Obj *fn);
// Why no array can have elements of type `ty`, or NULL.
const char *cc_element_type_error(Type *ty);
void mark_nested_captures(Obj *fn, Node *node);
void  reject_vector(VirtualMachine *vm, Node *node, Token *tok);
Node *new_add(VirtualMachine *vm, Node *lhs, Node *rhs, Token *tok);
Node *new_element_add(VirtualMachine *vm, Node *lhs, Node *rhs, Token *tok);
Node *addr_of_operand(VirtualMachine *vm, Node *n, Token *tok);
void cc_mark_live(VirtualMachine *vm, Obj *var);
void mark_function_referenced(VirtualMachine *vm, Obj *fn);

bool arith_operand_ok(Type *ty, bool integer_only);

// vector.c. The operator functions return NULL when no operand is a vector.
Type *vector_of(VirtualMachine *vm, Type *elem, int lanes);
Node *vector_binary(VirtualMachine *vm, int op, const char *sym, Node *lhs,
                    Node *rhs, Token *tok);
Node *vector_unary(VirtualMachine *vm, int op, const char *sym, Node *operand,
                   Token *tok);
Node *vector_operation(VirtualMachine *vm, int op, Node *lhs, Node *rhs,
                       Token *tok);
Node *vector_cast(VirtualMachine *vm, Node *expr, Type *to, Token *tok);
Node *vector_shuffle(VirtualMachine *vm, Node *a, Node *b, Node *indices,
                     Token *tok);
Node *vector_convert(VirtualMachine *vm, Node *vec, Type *to, Token *tok);
void vector_element_type(VirtualMachine *vm, Node *vec, Node *elem);
Node *vector_subscript(VirtualMachine *vm, Node *vec, bool *rvalue, Token *tok);
Obj *new_anon_gvar(VirtualMachine *vm, Type *ty);
Node *new_binary(VirtualMachine *vm, NodeKind kind, Node *lhs, Node *rhs,
                 Token *tok);
Node *new_complex_node(VirtualMachine *vm, Node *real, Node *imag, Type *ty,
                       Token *tok);
Obj *new_gvar(VirtualMachine *vm, char *name, int name_len, Type *ty);
// The `_at` variants name the object after `tok`, the declared identifier.
Obj *new_gvar_at(VirtualMachine *vm, Token *tok, Type *ty);
void link_gvar(VirtualMachine *vm, Obj *var);
void link_hidden_builtin(VirtualMachine *vm, Obj *fn);
void claim_cleanup(VirtualMachine *vm, Obj *var, VarAttr *attr);
void drop_cleanup_attr(VirtualMachine *vm, Type *ty, VarAttr *attr, Token *tok);
void cleanup_on_type(VirtualMachine *vm, Token *tok);
Obj *new_implicit_function(VirtualMachine *vm, Token *tok);
Initializer *new_initializer(VirtualMachine *vm, Type *ty, bool is_flexible);
Node *new_long(VirtualMachine *vm, int64_t val, Token *tok);
Obj *new_lvar(VirtualMachine *vm, char *name, int name_len, Type *ty);
Obj *new_lvar_at(VirtualMachine *vm, Token *tok, Type *ty);
Node *new_node(VirtualMachine *vm, NodeKind kind, Token *tok);
Node *new_num(VirtualMachine *vm, int64_t val, Token *tok);
Obj *new_private_func_obj(VirtualMachine *vm, const char *name, Type *ty);
Obj *new_string_literal(VirtualMachine *vm, char *p, Type *ty);
Node *new_sub(VirtualMachine *vm, Node *lhs, Node *rhs, Token *tok);
Node *new_ulong(VirtualMachine *vm, long val, Token *tok);
Node *new_unary(VirtualMachine *vm, NodeKind kind, Node *expr, Token *tok);
char *new_unique_name(VirtualMachine *vm);
Obj *new_var(VirtualMachine *vm, char *name, int name_len, Type *ty);
Node *new_var_node(VirtualMachine *vm, Obj *var, Token *tok);
Node *new_cleanup_decl(VirtualMachine *vm, Obj *var, Token *tok);
void cleanup_open_after(VirtualMachine *vm, Obj *var, Node *marker, Node *last);
Node *new_vla_ptr(VirtualMachine *vm, Obj *var, Token *tok);

// parse_operator.c
typedef enum { OP_INFIX, OP_PREFIX, OP_POSTFIX } OperatorFixity;
typedef enum { OP_LEFT, OP_RIGHT, OP_NONASSOC } OperatorAssoc;
typedef enum {
    OP_CALL_FUNCTION,
    OP_CALL_MACRO,
} OperatorCallee;

typedef struct OperatorDef {
    struct OperatorDef *next;
    const char         *spelling;
    OperatorFixity      fixity;
    OperatorAssoc       assoc;
    int                 level; // infix binding level; higher binds tighter
    OperatorCallee      callee;
    Obj                *fn;
    MacroFn            *macro;
    Token              *tok; // for diagnostics
    struct OperatorDef *attr_next, *pending;
    bool                bound;
    const char         *overloads; // the C operator, when it is one
} OperatorDef;

// The `(spec)` of a [[cccc::operator]]; cc_bind_operators() takes it from `attr`.
Token *cc_parse_operator_attr(VirtualMachine *vm, Token *tok,
                              const AttrSite *site, VarAttr *attr);
// Registers the operators `attr` binds to `fn`.
void cc_bind_operators(VirtualMachine *vm, Obj *fn, VarAttr *attr);
// Rejects operator attributes parsed after `since` that bound nothing.
void cc_check_operator_attrs(VirtualMachine *vm, struct OperatorDef *since);
Token             *cc_parse_operator_bind(VirtualMachine *vm, Token *tok);
const OperatorDef *cc_operator_at(VirtualMachine *vm, Token *tok,
                                  OperatorFixity fixity, Token **rest);
Node *cc_operator_use(VirtualMachine *vm, const OperatorDef *def, Node *lhs,
                      Node *rhs, Token *tok);
Node *cc_new_operator_call(VirtualMachine *vm, Obj *fn, Node *args, Token *tok);

// parse_overload.c: C operators on structs and unions. The builders return NULL
// when no function applies.
const char *cc_overloadable_operator(const char *s);
void cc_bind_overload(VirtualMachine *vm, Obj *fn, const char *sym, Token *tok);
Node *cc_overloaded_binary(VirtualMachine *vm, const char *sym, Node *lhs,
                           Node *rhs, Token *tok);
Node *cc_overloaded_unary(VirtualMachine *vm, const char *sym, Node *operand,
                          Token *tok);
Node *cc_overloaded_subscript(VirtualMachine *vm, Node *base, Node *index,
                              Token *tok);
bool cc_overload_pending(VirtualMachine *vm, Node *lhs, Node *rhs);
Node *cc_unary_not(VirtualMachine *vm, Node *operand, Token *tok);

Node *cc_new_macro_call(VirtualMachine *vm, MacroFn *pm, Token *tok, Node *args,
                        int arg_count);
Node *cc_reflect_name(VirtualMachine *vm, Token *name);
Node *new_comparison(VirtualMachine *vm, const char *sym, NodeKind kind,
                     bool swap, Node *lhs, Node *rhs, Token *tok);
bool node_has_side_effects(Node *n);
Node *clone_expr_node(VirtualMachine *vm, Node *n);
bool nodes_structurally_equal(Node *a, Node *b);
char *obj_display_name(Obj *var);
bool objsize_alloc_from_call(VirtualMachine *vm, Node *rhs, int *out);
bool objsize_peel_offset_chain(VirtualMachine *vm, Node *node, Obj **out_base,
                               int *out_offset, int member_type);
bool objsize_resolve_ptr(VirtualMachine *vm, Node *node, ObjSizeInfo *r);
bool objsize_resolve_subobject(VirtualMachine *vm, Node *node, Member **mem,
                               Node **base, Node **offset);
typedef struct KeyedArg {
    Token           *key;
    Node            *value;
    struct KeyedArg *next;
} KeyedArg;

bool  cc_is_default_handler(const MacroFn *handler);
bool  cc_keyed_arg(VirtualMachine *vm, Token **rest, Token *tok,
                   KeyedArg **keyed);
void  cc_reject_keyed_arg(VirtualMachine *vm, Token *tok, const char *why);
void  cc_check_param_defaults(VirtualMachine *vm, Type *params);
Node *cc_fill_arguments(VirtualMachine *vm, CallCheck *cc, Node *head,
                        Node **tail, KeyedArg *keyed, bool direct, Token *tok);
// `x` in `@default(x)` or `T m = x;`, parsed by `parse` at file scope.
typedef void (*DefaultParser)(VirtualMachine *vm, Token **rest, Token *tok,
                              void *into);
void cc_parse_default(VirtualMachine *vm, CustomAttrUse *use, Obj **temps,
                      int pos, Token *tok, DefaultParser parse, void *into);
bool cc_same_name(const Token *a, const Token *b);
bool cc_is_keyed_arg(Token *tok);
Token         *cc_copy_tokens(VirtualMachine *vm, Token *first, Token *last);
CustomAttrUse *cc_default_of(CustomAttrUse *uses);

// T(...) (construct.c).
bool   cc_constructors_included(VirtualMachine *vm);
bool   cc_is_construction(VirtualMachine *vm, Token *tok);
bool   cc_is_construction_stmt(VirtualMachine *vm, Token *tok);
Obj   *cc_begin_construction(VirtualMachine *vm, Token *tok, Type *ty);
void   cc_construct_members(VirtualMachine *vm, Token **rest, Token *tok,
                            Initializer *init);
Token *cc_member_default(VirtualMachine *vm, Token *tok, Member *mem);
void   cc_check_member_defaults(VirtualMachine *vm, const Member *members);

bool initializer2(VirtualMachine *vm, Token **rest, Token *tok,
                  Initializer *init);
void whole_initializer(VirtualMachine *vm, Token **rest, Token *tok,
                       Initializer *init);
bool string_inits(VirtualMachine *vm, Type *ty, Token *tok);
bool is_init_splice_expr(Node *expr);
Token *parse_custom_attr_args(VirtualMachine *vm, Token *name_tok, Token *tok,
                              Node **args, int *arg_count);
void merge_param_names(Obj *fn, Type *decl_ty);
bool   node_assigns(const Node *n);
Token *parse_typedef(VirtualMachine *vm, Token *tok, Type *basety,
                     VarAttr *attr, Node **cur);
VarScope *push_scope(VirtualMachine *vm, char *name, int name_len);
void push_tag_scope(VirtualMachine *vm, Token *tok, Type *ty);
void record_type_name(VirtualMachine *vm, Type *ty, char *name, int name_len,
                      bool is_tag, Token *decl_tok);
void mark_last_type_name_as_definition(VirtualMachine *vm, Type *ty);
void walk_to_file_scope(VirtualMachine *vm);
Node *cc_objsize_query(VirtualMachine *vm, Node *ptr, int64_t type,
                       bool dynamic, Token *start);
void resolve_objsize_queries(VirtualMachine *vm, Node *body);
void run_decl_custom_attrs(VirtualMachine *vm, Type *ty, VarAttr *attr,
                           AttrTargetKind kind, char *name, Type *target_ty,
                           Obj *obj, Token *tok);
Token *skip_to_decl_boundary(VirtualMachine *vm, Token *tok);
Token *skip_to_stmt_end(VirtualMachine *vm, Token *tok);
Token *static_assert_decl(VirtualMachine *vm, Token *tok, Node **out_cond,
                          char **out_msg, int *out_msg_len);
int static_branch_value(VirtualMachine *vm, Node *cond);
// Warns when control can reach the end `tok` of fn's body, and appends a
// `return` of zero there.
void cc_check_function_end(VirtualMachine *vm, Obj *fn, Token *tok);
Node *stmt(VirtualMachine *vm, Token **rest, Token *tok);
Node *to_assign(VirtualMachine *vm, Node *binary);
Node *to_assign_post(VirtualMachine *vm, Node *binary);
Type *type_after_deprecated_use(VirtualMachine *vm, Type *ty);
bool type_has_restrict(Type *ty);
Type *typename(VirtualMachine *vm, Token **rest, Token *tok);
Type *return_typename(VirtualMachine *vm, Token **rest, Token *tok);
Node *unary(VirtualMachine *vm, Token **rest, Token *tok);
void validate_nonnull_call(VirtualMachine *vm, Type *func_ty, Node *args);
void validate_sentinel_call(VirtualMachine *vm, Token *tok, Type *func_ty,
                            Node *args);
void warn_deprecated_use(VirtualMachine *vm, Token *tok, char *name,
                         char *message);
void warn_if_shadowing(VirtualMachine *vm, Token *tok);

#endif // CCCC_PARSE_INTERNAL_H
