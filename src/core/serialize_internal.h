// AST to source code serialization
// Converts AST nodes back to C source text for -M pragma macro expansion output
//
// Shared declarations for the src/serialize_*.c translation units (ticket
// split of the former monolithic src/serialize.c). Nothing in here is
// public API; it exists only to let the split files call into each other.
#ifndef CCCC_SERIALIZE_INTERNAL_H
#define CCCC_SERIALIZE_INTERNAL_H

#include "bytecode.h"
#include "ast_walk.h"

typedef struct {
    Obj **data;
    int   len;
    int   cap;
} ObjVec;

typedef struct {
    Type **data;
    int    len;
    int    cap;
} TypeVec;

typedef struct {
    Type *ty;
    char *name;
    int   name_len;
    Obj  *owner_fn;
    // mirrors TypeNameRecord.from_include/always_emit (vm_types.h) -- used
    // in !generated_only mode (a native build, -m without --lowered) to avoid
    // re-emitting a definition the consumer's own #include already provides.
    bool from_include;
    bool always_emit;
    struct EmitRange *emit_range; // TypeNameRecord.emit_range
    bool used; // --lowered: a typedef that generated code spells
    // mirrors TypeNameRecord.file_path -- used in generated_only mode
    // to tell whether this type's declaring header was actually captured
    // into the output.
    const char *file_path;
    // mirrors TypeNameRecord.defines_type -- see that field's comment
    // (vm_types.h) and find_tag_name_for_provenance() below.
    bool defines_type;
    // Synthesized tag for a tagless aggregate (synthesize_anon_aggregate_tags,
    // hoist_local_type_to_file_scope). Never matches a type that has a tag of
    // its own, see tag_rec_mismatch().
    bool synth_tag;
    Type *body_ty; // the tagless body printed under this name
} TypeName;

// pairs a lifted block function (Obj.is_block) with the name of the
// environment struct serialize_block_preamble() emitted for it, so
// serialize_expr's ND_BLOCK_LITERAL/ND_BLOCK_CALL cases and ND_VAR's
// captured-variable lookup can find it again without re-deriving it. Built
// once in serialize_block_preamble(), read-only afterward.
typedef struct {
    Obj  *block_fn;
    char *env_struct_name; // includes the leading "struct " keyword
} BlockEnvEntry;

// the native-serializer mirror of a GNU nested function's static
// link. One entry per function that directly parents at least one
// Obj.is_nested function -- even a function whose own locals are never
// referenced by a descendant still needs an entry (with an empty upvars
// list) purely to carry `__up` for an intervening level of a multi-level
// nest. `upvars` holds `owner_fn`'s own locals/params that some nested
// descendant (at any depth) reads or writes, in first-seen order -- that
// order is also each var's field index (`__uv<index>`). Built once in
// serialize_nested_preamble(), read-only afterward; mirrors BlockEnvEntry/
// serialize_block_preamble()'s shape exactly, just keyed by the parent
// function instead of the block literal.
typedef struct {
    Obj  *owner_fn;
    char *env_struct_name; // includes the leading "struct " keyword
    Obj **upvars;
    int   upvars_len;
    int   upvars_cap;
} NestedEnvEntry;

// one function-local `static` (or block-scope compound literal)
// whose initializer takes a label's address (`&&label`, GNU labels-as-
// values) and so cannot be hoisted to file scope the way rename_anon_
// globals() ordinarily hoists an anonymous global -- labels-as-values are
// only legal inside the function that defines the label (verified directly
// against real clang/GCC). Emitted instead inside owner_fn's own body by
// serialize_function(), right after the flat local-declaration hoist. See
// collect_deferred_static_labels()'s own comment.
typedef struct {
    Obj *var;
    Obj *owner_fn;
} DeferredStaticLabel;

// one `ND_LABEL` reachable from some function's body, recording both
// spellings a Relocation might need to resolve against: `unique_label` (a
// `.L..N` string, matched by pointer identity -- resolve_goto_labels(),
// parse_decl.c, hands the identical pointer to a label and to every
// reference that resolves against it, exactly like SerJumpFrame's
// brk_label/cont_label matching above) and `label` (the real source
// spelling a `&&L0` reference must print).
typedef struct {
    char *unique_label;
    char *label;
    Obj  *owner_fn;
} LabelOwner;

// break/continue lower to an ND_GOTO with only `unique_label` set (a
// non-C-identifier ".L..N" string, parse.c's new_unique_name()) -- a source
// `goto` sets `label` instead. Serializing such an ND_GOTO back to a literal
// `break;`/`continue;` needs to know, at the point it's printed, which
// enclosing construct `unique_label` refers to. This mirrors NNJumpTarget/
// nn_find_target (parse.c's null-neighbor analysis) exactly, including its
// pointer-identity matching rule: new_unique_name() hands the identical
// string pointer to both a construct's brk_label/cont_label and to every
// break/continue targeting it, so `==` (not strcmp) is correct and cheap.
typedef struct SerJumpFrame {
    struct SerJumpFrame *parent;
    char *brk_label;  // NULL if this construct isn't a break target
    char *cont_label; // NULL for switch -- parse.c's switch parsing only
                      // saves/restores brk_label, never cont_label, so a
                      // `continue` inside a switch inside a loop must skip
                      // over the switch frame and resolve to the loop.
} SerJumpFrame;

// one renamed enumerator, keyed by the enum Type it belongs to (via
// same_type_strong()) plus its original spelling -- see the ctx->
// enum_renames doc comment on SerializeContext for why this is a table
// rather than an in-place EnumConstant.name mutation.
typedef struct {
    Type *rep;
    char *orig;
    char *new_name;
} EnumConstRename;

typedef struct {
    int         offset;
    Relocation *rel;
} RelocPatch;

typedef struct {
    TypeVec   seen;
    TypeVec   defs;
    HashMap   collected_aggs; // aggregate Type pointers collect_type() resolved
    TypeName *tags;
    int       tags_len;
    int       tags_cap;
    TypeName *typedefs;
    int       typedefs_len;
    int       typedefs_cap;
    Obj      *current_fn;
    bool generated_only; // skip header typedefs; output is consumed alongside
                         // normal headers
    int  anon_local_counter; // names compiler-synthesized temps (e.g. ++/--
                             // desugaring)
    int anon_global_counter; // names non-string-literal `.L..N` globals
    int anon_tag_counter; // names synthesized `__cccc_anon<N>` aggregate tags
    bool aligned_bodies; // a TypeName.body_ty has a typedef's alignment
    // Origin root of a header's struct, union or enum -> its first typedef's
    // index + 1. See header_body_typedef().
    HashMap header_bodies;
    int     header_bodies_scanned;
    // resolved paths of headers actually auto-captured into
    // generated_only (--lowered) output -- built once in
    // cc_serialize_program from vm->compiler.emit_include_paths. Only
    // consulted in generated_only mode; see serialize_type_defs_for_owner.
    // A VLA's length is an expression node, so serializing its declarator
    // (serialize_type_decl, which has no vm parameter) needs the vm the
    // expression serializer takes. Set once in cc_serialize_program.
    VirtualMachine *vm;
    char          **captured_paths;
    int             captured_paths_len;
    // Indices of the `fenv_t` entries of typedefs, rebuilt when typedefs_len
    // changes (find_fenv_t_typedef()).
    int *fenv_typedefs;
    int  fenv_typedefs_n, fenv_typedefs_scanned;
    // Every function a tag or typedef record has named as its owner, built
    // from the records scanned so far (a hoist only clears an owner).
    HashMap record_owners;
    int     owners_seen_tags, owners_seen_typedefs;
    // name -> Obj* for every entry of vm->compiler.globals, and
    // name -> 1 for every file-scope (owner_fn == NULL) ctx->typedefs
    // entry -- both lazily built on first use (built_global_names /
    // built_typedef_names guard a one-time populate, see
    // ensure_global_name_index()/ensure_file_typedef_name_index() in
    // serialize_decl.c) so a program that hits neither collision class
    // pays nothing beyond the guard check. Consulted by serialize_
    // function's hoisted-local collision loop (the do-while) to
    // catch a hoisted local's name colliding with a global or file-scope
    // typedef that the same function still references outside the
    // local's original (narrower, pre-hoist) scope -- see that loop's own
    // comment.
    HashMap global_names;
    HashMap file_typedef_names;
    bool    built_global_names;
    bool    built_file_typedef_names;
    // block-literal env structs -- see BlockEnvEntry and
    // serialize_block_preamble().
    BlockEnvEntry *block_envs;
    int            block_envs_len;
    int            block_envs_cap;
    // nested-function env structs -- see NestedEnvEntry and
    // serialize_nested_preamble(). Built (and every illegal non-call
    // reference to a nested function rejected) entirely during that one
    // preamble pass, before any function body is actually emitted -- so
    // serialize_expr's own ND_VAR/ND_FUNCALL arms never need to re-derive
    // "is this reference legal", only "what does a known-legal one print
    // as".
    bool            atomic_library; // CCCC_SHIM_atomic_library is printed
    ObjVec          guarded_cleanups; // cleanup functions with a guard
    NestedEnvEntry *nested_envs;
    int             nested_envs_len;
    int             nested_envs_cap;
    // every ND_LABEL reachable from any function's body (built by
    // collect_deferred_static_labels()), and the anonymous globals whose
    // relocations resolve against that table -- see DeferredStaticLabel/
    // LabelOwner's own comments.
    LabelOwner          *label_owners;
    int                  label_owners_len;
    int                  label_owners_cap;
    DeferredStaticLabel *deferred_label_statics;
    int                  deferred_label_statics_len;
    int                  deferred_label_statics_cap;
    // types promoted from function-local to file scope (a block
    // capture's own struct/union/enum type declared inside a function,
    // needed because its lifted environment struct is emitted at file
    // scope). Doubles as the post-order seen-set during promotion and as
    // the skip-set serialize_type_defs_for_owner uses to avoid re-emitting
    // a definition the preamble already wrote out.
    TypeVec hoisted;
    int     hoisted_type_counter; // names renamed/synthesized hoisted tags,
                                  // parallel to anon_global_counter
    // struct/union/enum bodies actually printed so far, across BOTH
    // emitters that can print one -- the usage-driven ctx->defs loop in
    // serialize_type_defs_for_owner() and the typedef-dependency-driven
    // emit_typedef_and_deps() below (an anonymous aggregate whose only
    // spelling is a typedef alias, e.g. `typedef struct { int a[2]; } P,
    // *Pp;`, is never pushed into ctx->defs at all when P itself is never
    // used by value -- see emit_typedef_and_deps's own comment). Shared
    // dedup set so neither emitter re-prints what the other already did.
    TypeVec emitted_defs;
    // Which file-scope typedefs are already printed, shared by the file-scope
    // serialize_type_defs_for_owner() pass and prelude_declare_types() (a
    // typedef hoisted ahead of a replayed #include is not printed again).
    bool *file_typedef_done;
    int   file_typedef_done_len;
    bool  lowered_types_begun; // --lowered: the ones text declares are marked
    // current break/continue target stack (innermost first) and the
    // innermost enclosing ND_SWITCH (for ND_CASE to test default_case
    // against) -- both NULL outside any loop/switch, pushed/popped around
    // ND_FOR/ND_DO/ND_SWITCH bodies in serialize_stmt.
    SerJumpFrame *jumps;
    Node         *cur_switch;
    // Break/continue labels whose target is not the innermost C loop or
    // switch around the jump. They print as a goto to a label placed after
    // the construct (break) or at the end of the loop body (continue); the C
    // keyword would bind to the wrong construct. Filled per function by
    // serialize_collect_outer_jumps().
    HashMap outer_jumps;
    // set by rename_colliding_type_tags iff it actually renamed a
    // colliding struct/union/enum tag -- gates find_tag_name()'s extra
    // completeness-preferring scan so a program with no collision is
    // unaffected (byte-identical output).
    bool tag_renamed;
    // colliding-enumerator rename table, built by
    // rename_colliding_enum_constants() (right after rename_colliding_
    // type_tags()). Deliberately a print-time lookup table, not a mutation
    // of EnumConstant.name -- same_type_or_origin()'s TY_ENUM arm compares
    // enumerators by strcmp, and every consumer of it (collect_type,
    // type_vec_contains/find, find_tag_name) runs after this pass; mutating
    // one Type's enumerator and not a structurally-identical sibling's
    // would break that equality and re-introduce the collision as a
    // full-definition dup instead. Consulted only by serialize_enum_def via
    // enum_const_spelling().
    EnumConstRename *enum_renames;
    int              enum_renames_len;
    int              enum_renames_cap;
    // bumped once per va_list-forwarding call-site shim emitted (see
    // ND_FUNCALL below) so nested/repeated occurrences in one TU each get
    // their own __cccc_va_fwd_N local instead of shadowing.
    int va_fwd_seq;
    int seq_seq; // names the `__cccc_sN` evaluation-order temporaries
    int seq_pure; // >0 while printing a subtree with no side effects
    HashMap seq_effects; // Node * -> 1 (no side effects) or 2 (has them)
    // true only while serialize_type_decl is emitting the
    // declarator for a local, or a global with no byte-image initializer
    // (var->init_data == NULL) -- the two shapes where re-materializing a
    // host-owned sizeof/_Alignof array dimension (Type.array_len_layout_ty)
    // can't disagree with anything else CCCC also emits for the same
    // object. False everywhere else on purpose: a struct/union MEMBER's
    // array dimension must stay folded (the containing aggregate's layout,
    // and every other member's offset, is computed from that folded value
    // -- re-materializing would desync them, the same reasoning that rules
    // out bitfield widths, see docs/native.md), an INITIALIZED global's
    // dimension must stay folded (serialize_init_bytes' own byte image is
    // still sized off the folded value -- re-materializing only the
    // dimension would make the array declaration and its initializer
    // disagree), and a typedef/cast/type-name spelling must stay folded
    // (reused across every context, including the two excluded above).
    bool allow_layout_dims;
    // A pointer whose extent names a parameter (`int (*a)[n]`) only has a
    // spelling inside a parameter list: by name in a definition's, `*` in any
    // other. Everywhere else it is a `void *`.
    bool name_proto_params;
    int  proto_depth; // >0 while spelling a parameter list
    //(a): set by collect_type the moment any TY_DECIMAL32/64/128
    // is reached during the pre-emission collection walk (cc_serialize_
    // program's collect_obj_types()/collect_static_assert_types() loop) --
    // a global/local declaration, a struct member, or a decimal literal's
    // own node->ty all funnel through collect_type() before any real
    // output is written, so this is known before the preamble is printed.
    // Read once by serialize_decimal_native_guard() (serialize_program.c)
    // to decide whether to emit the guarded #error preamble; see that
    // function's own comment for why gcc must not be affected.
    bool saw_decimal;
    // The program has a constructor/destructor with an explicit priority, so
    // every constructor/destructor is spelled through the __CCCC_CTOR/_DTOR
    // macros and called by a dispatcher where the host cc has no priorities.
    bool init_dispatch;
    // bumped once per wide-_BitInt (N>128) statement-expression
    // lowering emitted (serialize_expr.c) so nested/repeated occurrences in
    // one TU each get their own __cccc_bi_<n> temporaries instead of
    // shadowing -- same reasoning as va_fwd_seq above, and for the same
    // reason (these constructs nest: e.g. a masked cast of a binop result).
    int wide_bitint_seq;
    // Pointer relocations of the global being printed that
    // serialize_opaque_init could not place in an initializer;
    // serialize_var_definition emits a startup constructor storing them.
    // Where the last lookup in a global's union notes ended.
    const Obj       *union_var;
    const UnionInit *union_at;
    RelocPatch *patches;
    int         patches_len;
    int         patches_cap;
    int         patch_seq;
    // --lowered: template instances and their hidden constants that
    // generated code reaches.
    // Names a replayed header's static is renamed from, wrapped around that
    // header's `#include` as `#define old new` ... `#undef old`.
    struct HeaderRename {
        const char *path_key;
        const char *old_name;
        const char *new_name;
    } *header_renames;
    int header_renames_len;
    // _Atomic types whose layout differs between hosts.
    Type **atomic_guards;
    int    atomic_guards_len;
    int    atomic_guards_cap;
} SerializeContext;

// ========== Cross-file forward declarations ==========
//
// Every function below is used from at least one serialize_*.c file
// other than the one that defines it, so each lost its `static` and
// gained a prototype here (split of the former monolithic
// src/serialize.c).

bool atomic_serializable_pointee(Node *addr);
void note_wide_atomic(VirtualMachine *vm, Type *ty);
void serialize_atomic_object_load(FILE *f, VirtualMachine *vm,
                                  SerializeContext *ctx, Node *node);
void serialize_atomic_object_store(FILE *f, VirtualMachine *vm,
                                   SerializeContext *ctx, Node *node);
void serialize_atomic_guards(FILE *f, SerializeContext *ctx);
int  atomic_array_align(const Type *ty);

// The __ATOMIC_* name for a node's atomic_mo, weakened or raised to an order
// the builtin accepts (kind: 0 load, 1 store, 2 read-modify-write).
const char *atomic_mo_name(uint8_t mo, int kind);
// The success and failure names of a compare-and-swap; the failure order is
// never stronger than the success order.
void atomic_cas_mo_names(Node *cas, const char **succ, const char **fail);
// An error at `tok`, or with no location when there is none.
#define serialize_fail(vm, tok, ...)                                           \
    ((tok) ? error_tok(vm, tok, __VA_ARGS__) : error_vm(vm, __VA_ARGS__))

bool function_is_header_supplied(VirtualMachine *vm, SerializeContext *ctx,
                                 Obj *obj);
bool gnu_inline_needs_body(Obj *fn);
void ensure_global_name_index(VirtualMachine *vm, SerializeContext *ctx);
bool global_is_header_supplied(VirtualMachine *vm, SerializeContext *ctx,
                               Obj *obj);
// gcc has no tentative TLS definitions, so a `static _Thread_local` global is
// emitted once, as its definition, with no forward declaration.
static inline bool global_is_static_tls(Obj *obj) {
    return obj->is_static && obj->is_tls;
}
bool is_noop_expr(Node *node);
bool nested_upvar_is_deferred(Obj *var);
bool nested_var_is_own(Obj *fn, Obj *var);
bool obj_vec_contains(ObjVec *vec, Obj *obj);
bool path_basename_is(const char *path, const char *name);
bool path_is_captured(SerializeContext *ctx, const char *path);
bool same_type_strong(Type *a, Type *b);
bool serialize_flonum_special(FILE *f, long double v, const char *suf,
                              bool snan);
bool fp_bits_signaling(const void *p, size_t n);
void serialize_float16_literal(FILE *f, double v);
bool cast_is_float_to_int(const Node *node);
bool serialize_layout_const(FILE *f, SerializeContext *ctx, Type *layout_ty,
                            LayoutOp is_align);
bool serialize_signed_layout_const(FILE *f, SerializeContext *ctx,
                                   Type *layout_ty);
bool type_has_tag_for_owner(SerializeContext *ctx, Type *ty, Obj *owner_fn);
bool type_is_complete_tagged(Type *ty);
bool type_layout_is_host_owned(SerializeContext *ctx, Type *ty, int depth);

// Is the header-supplied type `tn` already visible, or made so by printing an
// #include to `f` (NULL: check only)?
typedef bool (*PreludeTypeVisible)(void *user, FILE *f, TypeName *tn);
// Prints whatever `ty` needs declared at this point -- tag forward
// declarations, input typedefs and struct/enum bodies -- and returns true;
// false (nothing printed) when it names a type that cannot be declared yet.
// `f` NULL checks only.
bool prelude_declare_types(FILE *f, SerializeContext *ctx, Type *ty,
                           bool by_value, PreludeTypeVisible visible,
                           void *user);
// What --lowered output still has to print where a type is declared early.
typedef struct {
    bool include, block;
} EmitLater;
// Prints the file-scope types that `name`, a word in an emit block, stands for,
// and what they need, unless the --lowered output has them already or one needs
// something in `later`.
void declare_type_named(FILE *f, SerializeContext *ctx, char *name, int len,
                        EmitLater later);
bool type_needs_anon_aggregate(SerializeContext *ctx, Type *ty);
bool type_vec_contains(TypeVec *vec, Type *ty);
void synthesize_anon_aggregate_tags(VirtualMachine *vm, SerializeContext *ctx);
Obj *type_local_owner(SerializeContext *ctx, Type *ty);
bool typedef_alias_header_suppressed(SerializeContext *ctx, TypeName *alias);
bool var_is_deferred_label_static(SerializeContext *ctx, Obj *var);
const char *enum_const_spelling(SerializeContext *ctx, Type *ty,
                                const char *name);
const char *find_block_env(SerializeContext *ctx, Obj *block_fn);
const LabelOwner *find_label_owner(SerializeContext *ctx, const char *name);
int block_capture_index(Obj *block_fn, Obj *var);
Obj *serialize_find_global(VirtualMachine *vm, const char *name);
void serialize_forget_globals(void);
void serialize_rename_global(Obj *obj, char *new_name);
void serialize_shim_fns_invalidate(void);
TypeName *find_fenv_t_typedef(SerializeContext *ctx, Type *ty);
Type *nested_upvar_field_type(VirtualMachine *vm, Obj *var);
bool nested_upvar_is_untyped(Obj *var);
TypeName *find_typedef_name(SerializeContext *ctx, Type *ty);
TypeName *find_typedef_name_exact(SerializeContext *ctx, Type *ty);
TypeName *find_typedef_name_exact_vis(SerializeContext *ctx, Type *ty,
                                      bool require_visible);
TypeName *find_generated_uncaptured_typedef(SerializeContext *ctx,
                                            Type             *ty);
unsigned __int128 decode_wide_digits(const char *digits, int base);
void serialize_nested_env_arg(FILE *f, VirtualMachine *vm,
                              SerializeContext *ctx, Obj *callee);
void serialize_misaligned_atomics(FILE *f, VirtualMachine *vm,
                                  SerializeContext *ctx, Obj *fn);
void serialize_cleanup_guards(FILE *f, VirtualMachine *vm, SerializeContext *ctx,
                              Obj *fn);
void collect_generated_call_targets(Node *node, ObjVec *out);
void collect_obj_types(SerializeContext *ctx, Obj *obj);
void collect_static_assert_types(SerializeContext *ctx, Node *cond);
void collect_scope_names(SerializeContext *ctx, VirtualMachine *vm);
void format_float_literal(char *buf, size_t cap, double v);
void format_double_literal(char *buf, size_t cap, double v);
void format_ldouble_literal(char *buf, size_t cap, long double v);
void hoist_local_type_to_file_scope(FILE *f, VirtualMachine *vm,
                                    SerializeContext *ctx, Type *ty);
void obj_vec_push(ObjVec *vec, Obj *obj);
void print_indent_level(FILE *f, int indent);
void serialize_line_marker(FILE *f, VirtualMachine *vm, Token *tok);
void reorder_defs_by_byval_deps(SerializeContext *ctx);
void serialize_alignas_if_needed(FILE *f, Obj *var);
void serialize_atomic_addr(FILE *f, VirtualMachine *vm, SerializeContext *ctx,
                           Node *addr);
void serialize_canonical_const_shims(FILE *f, VirtualMachine *vm, Obj *prog);
void serialize_expr(FILE *f, VirtualMachine *vm, SerializeContext *ctx,
                    Node *node, int parent_prec);
// like serialize_expr, but for a value-discarding position (an
// expression statement, a for-loop update clause). If `node` is the ND_CAST
// new_inc_dec() tags with is_inc_dec_result, emits only the underlying
// `(tmp = &A, *tmp = *tmp + 1)` store -- dropping the cast and the dead
// `+ -addend` term that otherwise trips -Wunused-value. Any other node is
// forwarded to serialize_expr() unchanged. A discarded `_Atomic`
// read-modify-write loses its trailing value read the same way.
void serialize_discard_expr(FILE *f, VirtualMachine *vm, SerializeContext *ctx,
                            Node *node, int parent_prec);
void serialize_function(FILE *f, VirtualMachine *vm, SerializeContext *ctx,
                        Obj *fn);
void serialize_collect_outer_jumps(SerializeContext *ctx, Node *body);
// give a fresh source spelling to each duplicate ND_LABEL a hygienic
// Quote() template produced in `body`, rewriting references keyed by
// unique_label. Called once per function body before it is emitted.
void serialize_dedupe_function_labels(VirtualMachine *vm, Node *body);
void serialize_opaque_attrs(FILE *f, Obj *obj);
// ` __asm__("symbol")` after a declarator, when `obj` has a label.
void serialize_asm_label(FILE *f, Obj *obj);
void serialize_function_signature(FILE *f, SerializeContext *ctx, Obj *fn,
                                  bool with_asm_label);
void serialize_global_var(FILE *f, VirtualMachine *vm, SerializeContext *ctx,
                          Obj *var);
void serialize_dlfcn_shims(FILE *f, VirtualMachine *vm, Obj *prog);
void serialize_native_accessor_shims(FILE *f, Obj *prog);
void serialize_c23_math_shims(FILE *f, VirtualMachine *vm, Obj *prog);
void serialize_c23_mem_shims(FILE *f, VirtualMachine *vm, Obj *prog);
void serialize_int_ub_shims(FILE *f, VirtualMachine *vm);
void serialize_overflow_shim(FILE *f, VirtualMachine *vm);
void serialize_atomic_shims(FILE *f, VirtualMachine *vm);
bool seq_pair_needs_order(SerializeContext *ctx, Node *a, Node *b);
void serialize_c23_strtol_shims(FILE *f, VirtualMachine *vm, Obj *prog);
void serialize_c23_wcstol_shims(FILE *f, VirtualMachine *vm, Obj *prog);
// emits the __cccc_biK container typedef(s) and the wide-_BitInt
// (N>128) runtime helper functions whenever any are reachable from `prog` --
// see the function's own comment (src/core/serialize_shims.c) for the collection
// pass. Unlike its neighbours above, deliberately NOT !generated_only-gated:
// this is a language lowering (needed for --lowered too), not a libc
// replacement tied to the replayed #include pass.
void serialize_wide_bitint_preamble(FILE *f, Obj *prog);
// wraps a wide-_BitInt(N>128) `node` with __cccc_bitint_nonzero
// wherever C expects a scalar truth value -- a raw __cccc_biK struct value
// can't appear there directly. Prints nothing and returns false when `node`
// isn't wide; caller falls back to its own plain serialize_expr() call.
// Defined in serialize_expr.c; also used by serialize_stmt.c's if/while/
// do-while/for condition sites.
bool serialize_wide_bitint_truth(FILE *f, VirtualMachine *vm,
                                 SerializeContext *ctx, Node *node);
// serialize_expr() for a struct/union value read: a flexible-struct global
// whose storage is the initialised clone is copied through a temporary of the
// declared size, since gcc copies the whole object otherwise. Used for
// assignment, return, comma, `?:` and call arguments.
void serialize_value_expr(FILE *f, VirtualMachine *vm, SerializeContext *ctx,
                          Node *node, int prec);
void serialize_static_assert(FILE *f, VirtualMachine *vm, SerializeContext *ctx,
                             Node *cond, const char *msg, int msg_len,
                             Token *tok, int indent);
void serialize_stmt(FILE *f, VirtualMachine *vm, SerializeContext *ctx,
                    Node *node, int indent);
void serialize_stmt_list_item(FILE *f, VirtualMachine *vm,
                              SerializeContext *ctx, Node *node, int indent);
void serialize_string_n(FILE *f, const char *str, int len);

typedef void (*AsmOperandWriter)(FILE *f, Node *arg, int idx, void *ud);
void serialize_asm_stmt(FILE *f, VirtualMachine *vm, SerializeContext *ctx,
                        Node *node, AsmOperandWriter writer, void *ud);
void serialize_threads_shims(FILE *f, VirtualMachine *vm, Obj *prog);
void serialize_type(FILE *f, SerializeContext *ctx, Type *ty);
// dumps same_type_or_origin call-cost counters to stderr when
// CCCC_TYPE_STATS is set; no-op otherwise. Called once at the end of
// cc_serialize_program().
void serialize_type_stats_report(SerializeContext *ctx);
// free the type-name candidate index and re-read its env toggles.
// Called after the rename passes and at the end of cc_serialize_program().
void serialize_type_index_reset(void);

#define SERIALIZE_CAND_CAP 1024

// Fill `buf` (SERIALIZE_CAND_CAP ints) with the ascending indices of the
// ctx->tags / ctx->typedefs records that may be the same type as `ty`. Returns
// the count, or -1 when the caller has to scan every record.
int serialize_tag_cands(SerializeContext *ctx, Type *ty, int *buf);
int serialize_typedef_cands(SerializeContext *ctx, Type *ty, int *buf);

// A set of types numbered by the caller, answering which of them may be the
// same type as another. The result is a superset of the members for which
// same_type_or_origin() holds, in no particular order. Zero-initialise, add,
// query, free.
typedef struct {
    HashMap by_root, by_tag, by_fp;
    int    *stamp, *out;
    int     cap;
    int     epoch;
} TypeGroupIndex;
void type_group_index_add(TypeGroupIndex *ix, Type *rep, int id);
int type_group_index_cands(TypeGroupIndex *ix, Type *ty, const int **ids);
void type_group_index_free(TypeGroupIndex *ix);
// the same_type_or_origin (a, b)-result memo. Live for the whole
// serialize pass: begin() before collect_scope_names(), clear() after the
// rename passes (they mutate struct_tag), end() at each cleanup path.
// CCCC_TYPE_SAME_MEMO_DISABLE keeps it off entirely.
void same_type_memo_begin(void);
void same_type_memo_clear(void);
void same_type_memo_end(void);
bool type_has_proto_vla(Type *ty);
void serialize_type_decl(FILE *f, SerializeContext *ctx, Type *ty,
                         const char *name);
bool type_needs_opaque_storage(Type *ty);
typedef struct {
    int *off;
    int  n;
} OpaqueSlots;
OpaqueSlots opaque_pointer_slots(Type *ty);
bool type_needs_reloc_patch(Type *ty);
Type *serialize_global_decl_type(VirtualMachine *vm, Obj *var);
void serialize_local_var_type_decl(FILE *f, SerializeContext *ctx, Type *ty,
                                   const char *name);
Type *hoist_mutable_type(VirtualMachine *vm, Type *ty);
void serialize_hoisted_local_decl(FILE *f, VirtualMachine *vm,
                                  SerializeContext *ctx, Obj *var);
bool serialize_aliased_ptr_type_decl(FILE *f, SerializeContext *ctx, Type *ty,
                                     const char *name);
void serialize_type_defs_for_owner(FILE *f, SerializeContext *ctx,
                                   Obj *owner_fn);
void serialize_uchar_shims(FILE *f, VirtualMachine *vm, Obj *prog);
void type_vec_push(TypeVec *vec, Type *ty);

#endif // CCCC_SERIALIZE_INTERNAL_H
