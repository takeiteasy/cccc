#pragma once

#include "common.h"
#include "bytecode.h"

// Where a diagnostic against `tok` points: a macro body token maps to the
// outermost invocation in user code.
Token *cc_diag_site_tok(Token *tok);
void cc_stamp_token_state(VirtualMachine *vm, Token *tok);
void obj_set_asm_label(VirtualMachine *vm, Obj *o, char *value);
void obj_set_deprecated_msg(VirtualMachine *vm, Obj *o, char *value);
void obj_set_rel(VirtualMachine *vm, Obj *o, Relocation *value);// `ty` without its address space: the type of a private temporary that holds a
// value read from global/local/constant memory.
// The type of an rvalue: `ty` without const/volatile/restrict/_Atomic or an
// address space. NULL, error and array types come back unchanged.
Type *unqualified(VirtualMachine *vm, Type *ty);
// A flexible struct initialised by a global/static is realized as a clone whose
// tail has a concrete length; this returns the declared `T tail[]` type.
Type *flexible_declared_type(Type *ty);
Type *pointer_to(VirtualMachine *vm, Type *base);
Type *func_type(VirtualMachine *vm, Type *return_ty);
bool  type_is_incomplete(Type *ty);
Type *array_of(VirtualMachine *vm, Type *base, int size);
int type_alignof(Type *ty);
Node *promote_operand(VirtualMachine *vm, Node *n);
// Reports `msg` at `n` when it is a source-level comma, a call result or a cast
// (or a member of one): a value, not an lvalue.
void reject_rvalue(VirtualMachine *vm, Node *n, const char *msg);
enum { LV_NO_BITFIELD = 1, LV_TEMP_COMMA = 2, LV_NO_ARRAY = 4 };
bool node_is_lvalue(Node *n, int flags);
Type *vla_of(VirtualMachine *vm, Type *base, Node *expr);
// true if ty is TY_VLA, or a chain of TY_PTR/TY_ARRAY whose
// eventual base is TY_VLA (e.g. `int (*)[n]`) -- used to detect a local
// whose C declarator reads a runtime-only variable and so can't be hoisted
// to the top of its function. See Obj.deferred_vla_ptr_init (cccc.h).
bool type_contains_vla(Type *ty);
bool type_vla_extent_impure(Type *ty);
Type *default_promoted(Type *p);
int knr_unpromoted_param(Type *proto, Type *def);
Type *knr_param_passed_type(Obj *fn, Type *def_ty, Obj *param,
                            Type *call_param);
bool type_has_unspecified_vla(Type *ty);
Type *enum_type(VirtualMachine *vm);
Type *struct_type(VirtualMachine *vm);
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
Type *complex_type_for(VirtualMachine *vm, Type *base);
void  complete_type_copies(VirtualMachine *vm, Type *ty);
Type *bitint_type(VirtualMachine *vm, Token *tok, int width, bool is_unsigned);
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

//
// codegen.c
//

void gen_function(VirtualMachine *vm, Obj *fn);
void cc_free_local_sets(VirtualMachine *vm, Obj *prog);
void gen(VirtualMachine *vm, Obj *prog);
// Note: gen_expr is now static in codegen.c with signature:
// static void gen_expr(VirtualMachine *vm, Node *node, int dest_reg);
