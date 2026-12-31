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

// Serialization: statements.
#include "./serialize_internal.h"
#include "lang.h"

// Forward declaration
// serialize_expr's actual switch-on-node->kind body, renamed so the
// public serialize_expr can wrap it with the _BitInt width-mask check below
// without recursing into itself.
// matches CCCC's own struct va_list structurally (defined
// further down, near its own long comment) -- forward-declared here so
// ND_FUNCALL (inside serialize_expr's own switch, above the definition
// textually) can call it too.
// does `var` belong to `fn`'s own locals list? Defined near
// serialize_nested_preamble() (with the rest of the nested-function-upvar
// machinery); forward-declared here so ND_BLOCK_LITERAL's capture-copy
// (serialize_expr, above that machinery in file order) can reuse it.
// defined near serialize_global_var (with the rest of the
// declaration-printing machinery); forward-declared here so the hoisted-local
// declarator (serialize_function, above that machinery in file order) can
// reuse it too.
// defined near the other include-provenance predicates (with
// global_is_header_supplied); forward-declared here so
// rename_colliding_static_names() (above that machinery in file order) can
// share the exact same "does this definition actually reach the output"
// test the emitter itself uses, instead of a hand-rolled paraphrase that can
// drift out of sync with it.
// mutually recursive with serialize_stmt -- see the comment on its
// definition, near ND_BLOCK below.

static void serialize_cleanup_attr(FILE *f, VirtualMachine *vm,
                                   SerializeContext *ctx, Obj *var) {
    if (!obj_attr(var)->cleanup_fn || var->cleanup_guarded)
        return;
    Node fn = {.kind = ND_VAR,
               .var  = obj_attr(var)->cleanup_fn,
               .ty   = obj_attr(var)->cleanup_fn->ty,
               .tok  = var->tok};
    fprintf(f, " __attribute__((cleanup(");
    serialize_expr(f, vm, ctx, &fn, 0);
    fprintf(f, ")))");
}

static void note_jump(Node *node, void *found) {
    if (node->kind == ND_GOTO || node->kind == ND_GOTO_EXPR ||
        node->kind == ND_RETURN)
        *(bool *)found = true;
}

typedef struct {
    FILE             *f;
    VirtualMachine   *vm;
    SerializeContext *ctx;
} GuardWalk;

static bool needs_cleanup_guard(Node *opening) {
    Obj *var = node_ctl(opening)->cleanup_open;
    if (!var || obj_attr(var)->cleanup_fn->is_nested)
        return var != NULL;
    bool jump = false;
    // Such a pointer is declared together with its initializer.
    if (!obj_size(var)->deferred_vla_ptr_init)
        serialize_ast_walk(opening->lhs, note_jump, &jump);
    return jump;
}

static void note_cleanup_guard(Node *node, void *walk) {
    if (node->kind == ND_FOR && node_ctl(node)->init &&
        node_ctl(node)->init->kind == ND_BLOCK) {
        // Its variables are all declared ahead of the first initializer, so one
        // guard among them would run out of order.
        bool any = false;
        for (Node *s = node_ctl(node)->init->body; s; s = s->next)
            any |= needs_cleanup_guard(s);
        for (Node *s = node_ctl(node)->init->body; s && any; s = s->next)
            if (node_ctl(s)->cleanup_open)
                node_ctl(s)->cleanup_open->cleanup_guarded = true;
    }
    Obj *var = node_ctl(node)->cleanup_open;
    if (!var)
        return;
    GuardWalk        *w       = walk;
    SerializeContext *ctx     = w->ctx;
    Obj              *handler = obj_attr(var)->cleanup_fn;
    bool              nested  = handler->is_nested;
    var->cleanup_guarded |= needs_cleanup_guard(node);
    if (!var->cleanup_guarded ||
        obj_vec_contains(&ctx->guarded_cleanups, handler))
        return;
    if (!ctx->guarded_cleanups.len)
        fprintf(w->f, "struct __cccc_guard { void *var, *env; };\n");
    obj_vec_push(&ctx->guarded_cleanups, handler);
    Node callee = {.kind = ND_VAR,
                   .var  = handler,
                   .ty   = handler->ty,
                   .tok  = var->tok};
    fprintf(w->f,
            "static void __cccc_guard_%s(struct __cccc_guard *guard) {\n    ",
            handler->name);
    serialize_expr(w->f, w->vm, ctx, &callee, 0);
    fprintf(w->f, "(%sguard->var);\n}\n\n", nested ? "guard->env, " : "");
}

// Some variables cannot carry the host's cleanup attribute, and get a guard
// after them whose cleanup calls theirs:
// - A nested function takes its parent's frame as a hidden first argument.
// - A variable is declared before the statement that initializes it, and the
//   host would clean it up when that initializer jumps away.
// Prints what the guards in `fn` need at file scope.
void serialize_cleanup_guards(FILE *f, VirtualMachine *vm, SerializeContext *ctx,
                              Obj *fn) {
    if (!obj_fn(fn)->body || !fn_has_any_cleanup_vars(fn))
        return;
    GuardWalk walk = {f, vm, ctx};
    serialize_ast_walk(obj_fn(fn)->body, note_cleanup_guard, &walk);
}

static void serialize_cleanup_guard(FILE *f, VirtualMachine *vm,
                                    SerializeContext *ctx, int indent,
                                    Obj *var) {
    Obj *handler = obj_attr(var)->cleanup_fn;
    print_indent_level(f, indent);
    fprintf(f,
            "struct __cccc_guard __cccc_guard_of_%s "
            "__attribute__((cleanup(__cccc_guard_%s))) = {(void *)&%s, ",
            var->name, handler->name, var->name);
    if (handler->is_nested)
        serialize_nested_env_arg(f, vm, ctx, handler);
    else
        fprintf(f, "0");
    fprintf(f, "};\n");
}

// `var` just came into existence at its own in-place declaration
// (the VLA/pointer-to-VLA sites below, `ctx->current_fn` is `var`'s owning
// function throughout its body). If some nested descendant reads `var`
// across a static link, its env field couldn't be filled at the top of the
// function the way an ordinary upvar's is (nested_upvar_is_deferred()) --
// fill it here instead, now that `&var` is finally valid.
//
// Two things that look like bugs and aren't: a sibling nested function
// sharing this same env may be called before this assignment runs, and the
// field goes stale once a block containing `var` exits. Both are safe for
// the same reason -- a nested function that cannot see `var` in its own
// lexical scope can never reach a call that would read this field, either
// before it's first assigned or after `var`'s scope ends.
static void emit_deferred_nested_upvar_store(FILE *f, VirtualMachine *vm,
                                             SerializeContext *ctx, int indent,
                                             Obj *var) {
    for (int i = 0; i < ctx->nested_envs_len; i++) {
        NestedEnvEntry *e = &ctx->nested_envs[i];
        if (e->owner_fn != ctx->current_fn)
            continue;
        for (int j = 0; j < e->upvars_len; j++) {
            if (e->upvars[j] != var)
                continue;
            print_indent_level(f, indent);
            fprintf(f, "__cccc_nenv.__uv%d = (", j);
            serialize_type_decl(f, ctx, nested_upvar_field_type(vm, var), "");
            fprintf(f, ")&%s;\n", var->name);
            return;
        }
    }
}

// Writes `__asm__ [quals] ("tpl" : outs : ins : clobbers : labels)` without
// indent or terminator. `writer` (if set) prints each operand expression;
// -fasm-passthru uses it to rebind operands to its thunk arguments.
void serialize_asm_stmt(FILE *f, VirtualMachine *vm, SerializeContext *ctx,
                        Node *node, AsmOperandWriter writer, void *ud) {
    fprintf(f, "__asm__");
    if (node->asm_flags & ASM_VOLATILE)
        fprintf(f, " __volatile__");
    if (node->asm_flags & ASM_INLINE)
        fprintf(f, " __inline__");
    if (node->asm_flags & ASM_GOTO)
        fprintf(f, " goto");
    fprintf(f, node->asm_flags & (ASM_VOLATILE | ASM_INLINE | ASM_GOTO)
                   ? " ("
                   : "(");
    if (node_asm(node)->asm_str)
        serialize_string_n(f, node_asm(node)->asm_str,
                           (int)strlen(node_asm(node)->asm_str));
    else
        fprintf(f, "\"\"");
    if (node->asm_flags & ASM_EXTENDED) {
        int   n_out = node_asm(node)->asm_n_outputs;
        int   n_ops = n_out + node_asm(node)->asm_n_inputs;
        Node *arg   = node->args;
        // Both operand sections are always emitted, even if empty.
        for (int section = 0; section < 2; section++) {
            fprintf(f, " :");
            int lo = section ? n_out : 0;
            int hi = section ? n_ops : n_out;
            for (int i = lo; i < hi; i++, arg = arg->next) {
                if (!arg)
                    error_tok(vm, node->tok,
                              "internal error: asm operand count "
                              "mismatch");
                if (i > lo)
                    fprintf(f, ",");
                if (node_asm(node)->asm_ops[i].name)
                    fprintf(f, " [%s]", node_asm(node)->asm_ops[i].name);
                fprintf(f, " ");
                serialize_string_n(
                    f, node_asm(node)->asm_ops[i].constraint,
                    (int)strlen(node_asm(node)->asm_ops[i].constraint));
                fprintf(f, " (");
                if (writer)
                            writer(f, arg, i, ud);
                        else
                            serialize_expr(f, vm, ctx, arg, 2);
                fprintf(f, ")");
            }
        }
        if (node_asm(node)->asm_n_clobbers || node_asm(node)->asm_labels) {
            fprintf(f, " :");
            for (int i = 0; i < node_asm(node)->asm_n_clobbers; i++) {
                fprintf(f, i ? ", " : " ");
                serialize_string_n(
                    f, node_asm(node)->asm_clobbers[i],
                    (int)strlen(node_asm(node)->asm_clobbers[i]));
            }
        }
        if (node_asm(node)->asm_labels) {
            fprintf(f, " :");
            for (Node *l = node_asm(node)->asm_labels; l; l = l->next)
                fprintf(f, "%s %s", l == node_asm(node)->asm_labels ? "" : ",",
                        node_ctl(l)->label);
        }
    }
    fprintf(f, ")");
}

// Serialize a statement
// A break/continue whose target is not the innermost C construct jumps to a
// label spelled from its ".L..N" unique name.
static bool is_outer_jump(SerializeContext *ctx, const char *label) {
    return label && hashmap_get(&ctx->outer_jumps, label);
}

static void print_jump_label(FILE *f, const char *label) {
    fprintf(f, "__cccc_jmp_%s", label + (strncmp(label, ".L..", 4) ? 0 : 4));
}

// `continue` target: the end of the loop body.
static void serialize_loop_body(FILE *f, VirtualMachine *vm,
                                SerializeContext *ctx, Node *node,
                                int indent) {
    SerJumpFrame frame = {ctx->jumps, node_ctl(node)->brk_label,
                          node_ctl(node)->cont_label};
    ctx->jumps         = &frame;
    if (is_outer_jump(ctx, node_ctl(node)->cont_label)) {
        print_indent_level(f, indent);
        fprintf(f, "{\n");
        serialize_stmt(f, vm, ctx, node_ctl(node)->then, indent + 1);
        print_jump_label(f, node_ctl(node)->cont_label);
        fprintf(f, ": ;\n");
        print_indent_level(f, indent);
        fprintf(f, "}\n");
    } else {
        serialize_stmt(f, vm, ctx, node_ctl(node)->then, indent + 1);
    }
    ctx->jumps = frame.parent;
}

// `break` target: just after the construct.
static void serialize_break_label(FILE *f, SerializeContext *ctx,
                                  const char *label, int indent) {
    if (!is_outer_jump(ctx, label))
        return;
    print_indent_level(f, indent);
    print_jump_label(f, label);
    fprintf(f, ": ;\n");
}

// A case label as a host C constant of the switch's own type, so a value that
// does not fit in `long` (or is LONG_MIN) reads back the same.
static void serialize_case_value(FILE *f, SerializeContext *ctx, long v) {
    Type *cond_ty =
        ctx->cur_switch ? node_ctl(ctx->cur_switch)->cond->ty : NULL;
    if (case_unsigned(cond_ty))
        fprintf(f, "%luULL", (unsigned long)v);
    else if (v == LONG_MIN)
        fprintf(f, "(-9223372036854775807LL - 1)");
    else
        fprintf(f, "%ld", v);
}

static bool init_needs_block(Node *init) {
    if (!init || block_defines_vla(init))
        return init != NULL;
    if (init->kind == ND_BLOCK)
        for (Node *s = init->body; s; s = s->next) {
            Obj *opened = node_ctl(s)->cleanup_open;
            if (opened && opened->cleanup_guarded)
                return true;
        }
    return false;
}

static bool block_declares_cleanup_var(Node *blk) {
    for (Node *s = blk->body; s; s = s->next)
        if (node_is_cleanup_decl(s))
            return true;
    return false;
}

// A declaration group that declares a VLA or cleanup var in place is emitted
// unbraced, so the declaration stays in scope for the statements after it.
static bool flattens_into_block(Node *node) {
    return node && node->kind == ND_BLOCK &&
           (block_defines_vla(node) ||
            (node->is_decl_group && block_declares_cleanup_var(node)));
}

// A label's declaration stays in scope too. The empty statement is for host
// compilers that reject a label before a declaration.
static void serialize_labelled(FILE *f, VirtualMachine *vm,
                               SerializeContext *ctx, Node *body, int indent) {
    if (flattens_into_block(body)) {
        print_indent_level(f, indent);
        fprintf(f, ";\n");
    }
    serialize_stmt_list_item(f, vm, ctx, body, indent);
}

// Under --emit=cbmc: where the user wrote `tok`, or the call that made it.
void serialize_line_marker(FILE *f, VirtualMachine *vm, Token *tok) {
    if (!vm->compiler.emit_cbmc || !tok)
        return;
    tok = cc_diag_site_tok(tok);
    for (ExpansionFrame *fr = tok_rare(tok)->expansion; fr; fr = fr->parent)
        if (fr->call_tok)
            tok = cc_diag_site_tok(fr->call_tok);
    const char *file = cc_tok_file(tok);
    int         line = cc_tok_line(tok);
    if (!file || line < 1)
        return;
    fprintf(f, "#line %d \"", line);
    for (const char *p = file; *p; p++)
        fprintf(f, *p == '"' || *p == '\\' ? "\\%c" : "%c", *p);
    fprintf(f, "\"\n");
}

void serialize_stmt(FILE *f, VirtualMachine *vm, SerializeContext *ctx,
                    Node *node, int indent) {
    if (!node)
        return;
    if (node->kind != ND_BLOCK &&
        !(node->kind == ND_EXPR_STMT && is_noop_expr(node->lhs)))
        serialize_line_marker(f, vm, node->tok);

    switch (node->kind) {
        case ND_RETURN:
            print_indent_level(f, indent);
            fprintf(f, "return");
            if (node->lhs) {
                fprintf(f, " ");
                serialize_value_expr(f, vm, ctx, node->lhs, 0);
            }
            fprintf(f, ";\n");
            break;

        case ND_EXPR_STMT:
            if (node_is_cleanup_decl(node)) {
                // Declared at its deferred initializer below.
                if (obj_size(node->var)->deferred_vla_ptr_init)
                    break;
                print_indent_level(f, indent);
                serialize_hoisted_local_decl(f, vm, ctx, node->var);
                serialize_cleanup_attr(f, vm, ctx, node->var);
                fprintf(f, ";\n");
                emit_deferred_nested_upvar_store(f, vm, ctx, indent, node->var);
                break;
            }
            if (is_noop_expr(node->lhs))
                break;
            if (node->var && node->var->vla_extent_impure) {
                print_indent_level(f, indent);
                serialize_discard_expr(f, vm, ctx, node->lhs, 0);
                fprintf(f, ";\n");
                print_indent_level(f, indent);
                serialize_alignas_if_needed(f, node->var);
                serialize_type_decl(f, ctx, node->var->ty, node->var->name);
                fprintf(f, " = __cccc_p_%s;\n", node->var->name);
                break;
            }
            // `v = alloca(tmp)` is declaration's lowering of a VLA
            // local
            // -- re-emitting it literally would diverge from VM semantics
            // (alloca in a loop body is not freed per iteration the way a real
            // VLA is, so a loop declaring a VLA would grow the host stack
            // unboundedly) and the assignment target isn't a valid C lvalue
            // once `v` is a genuine array. Emit a real declaration in its place
            // instead; serialize_stmt_list_item() keeps the enclosing block
            // unbraced so it stays visible to later statements.
            if (node_is_vla_ptr_assign(node->lhs)) {
                Obj *var = node->lhs->lhs->var;
                print_indent_level(f, indent);
                serialize_type_decl(f, ctx, var->ty, var->name);
                serialize_cleanup_attr(f, vm, ctx, var);
                fprintf(f, ";\n");
                emit_deferred_nested_upvar_store(f, vm, ctx, indent, var);
                break;
            }
            // the initializer of a pointer-to-VLA local (see
            // Obj.deferred_vla_ptr_init, ast.h) was skipped by the hoist loop
            // above -- this is its recorded in-place declaration site. Emit a
            // real declaration with the initializer attached instead of a bare
            // assignment to an as-yet-undeclared name. Identity (not shape)
            // comparison: node->lhs is a plain ND_ASSIGN like any reassignment
            // of the same variable would produce, so only the exact node
            // recorded at parse time is treated as the declaration.
            if (node_is_deferred_vla_ptr_init(node->lhs)) {
                Node *init = deferred_vla_ptr_init_of(node->lhs);
                Obj  *var  = init->lhs->var;
                print_indent_level(f, indent);
                serialize_type_decl(f, ctx, var->ty, var->name);
                serialize_cleanup_attr(f, vm, ctx, var);
                fprintf(f, " = ");
                //(b): this `=` is printed manually, outside
                // serialize_expr's own ND_ASSIGN case (which already protects
                // its rhs via node_prec + 1) -- an unparenthesized top-level
                // ND_COMMA here would bind looser than `=` and initialize the
                // declaration with the comma's first operand instead of its
                // value.
                serialize_expr(f, vm, ctx, init->rhs, 2);
                fprintf(f, ";\n");
                emit_deferred_nested_upvar_store(f, vm, ctx, indent, var);
                break;
            }
            // A rewritten one: declare it here, then run what replaced the
            // initializer, which assigns it.
            if (stmt_deferred_vla_ptr(node)) {
                Obj  *var      = node->var;
                Type *ty       = copy_type(vm, var->ty);
                ty->is_const   = false;
                print_indent_level(f, indent);
                serialize_type_decl(f, ctx, ty, var->name);
                serialize_cleanup_attr(f, vm, ctx, var);
                fprintf(f, ";\n");
                emit_deferred_nested_upvar_store(f, vm, ctx, indent, var);
            }
            // An atomic store written as its own statement (the usual case)
            // discards its value, so hand it to the ND_ASTORE statement case
            // and emit the plain void-returning call rather than the
            // value-producing statement expression.
            if (node->lhs && node->lhs->kind == ND_ASTORE) {
                serialize_stmt(f, vm, ctx, node->lhs, indent);
                break;
            }
            print_indent_level(f, indent);
            // a bare `A++;`/`A--;` statement discards its value -- emit
            // the underlying store without the dead value-reconstruction term
            // that otherwise trips -Wunused-value.
            serialize_discard_expr(f, vm, ctx, node->lhs, 0);
            fprintf(f, ";\n");
            break;

        case ND_BLOCK:
            // a block-scope _Static_assert/static_assert parses to
            // an otherwise-empty ND_BLOCK with its condition/message
            // stashed on it (static_assert_decl(), parse_stmt.c) -- emit
            // the real assert here instead of an empty `{}` when it
            // qualifies (see serialize_static_assert's own gate); an
            // unqualifying one is left as the pre-existing empty block,
            // same as before this ticket.
            if (node_ctl(node)->static_assert_cond) {
                serialize_static_assert(
                    f, vm, ctx, node_ctl(node)->static_assert_cond,
                    node_ctl(node)->static_assert_msg,
                    node_ctl(node)->static_assert_msg_len, node->tok, indent);
                break;
            }
            if (node_ctl(node)->pragma_text) {
                print_indent_level(f, indent);
                fprintf(f, "_Pragma(\"");
                for (const char *c = node_ctl(node)->pragma_text; *c; c++) {
                    if (*c == '"' || *c == '\\')
                        fputc('\\', f);
                    fputc(*c, f);
                }
                fprintf(f, "\")\n");
                break;
            }
            print_indent_level(f, indent);
            fprintf(f, "{\n");
            for (Node *s = node->body; s; s = s->next) {
                serialize_stmt_list_item(f, vm, ctx, s, indent + 1);
            }
            print_indent_level(f, indent);
            fprintf(f, "}\n");
            break;

        case ND_IF:
            print_indent_level(f, indent);
            fprintf(f, "if (");
            // a wide-_BitInt cond can't appear bare here.
            if (!serialize_wide_bitint_truth(f, vm, ctx, node_ctl(node)->cond))
                serialize_expr(f, vm, ctx, node_ctl(node)->cond, 0);
            fprintf(f, ")\n");
            serialize_stmt(f, vm, ctx, node_ctl(node)->then, indent + 1);
            if (node_ctl(node)->els) {
                print_indent_level(f, indent);
                fprintf(f, "else\n");
                serialize_stmt(f, vm, ctx, node_ctl(node)->els, indent + 1);
            }
            break;

        case ND_FOR: {
            // A VLA and a cleanup guard are real declarations, which an init
            // clause of comma-joined expressions can't hold: emit the whole
            // init in order inside a block that scopes them to the loop.
            bool own_block = init_needs_block(node_ctl(node)->init);
            if (own_block) {
                print_indent_level(f, indent++);
                fprintf(f, "{\n");
                for (Node *s = node_ctl(node)->init->body; s; s = s->next)
                    serialize_stmt(f, vm, ctx, s, indent);
            }
            print_indent_level(f, indent);
            fprintf(f, "for (");
            // a declaration-form init (`for (int i = 0;...)`) parses as
            // an ND_BLOCK whose body is one ND_EXPR_STMT per declarator
            // (declaration(), parse.c) -- not an expression, so handing it to
            // serialize_expr fell through to its default case and silently
            // dropped the initialization (loop variable left uninitialized;
            //c has since turned that default case into a hard error, so
            // this exact failure mode can no longer reach the host compiler
            // silently -- this ND_FOR handling avoids it in the first place by
            // never calling serialize_expr on the ND_BLOCK at all). The
            // declarations themselves
            // are already hoisted to the top of the function by
            // serialize_function(); only the initializing assignment(s) belong
            // in the init clause, comma-joined for a multi-declarator init
            // (`for (int i = 0, j = 1; ...)`). A no-initializer declaration
            // (`for (int i; ...)`) has an empty body -- emit nothing, matching
            // a bare `for (;;)`-style empty init clause. A non-declaration init
            // (`for (i = 0; ...)`) is a bare ND_EXPR_STMT (expr_stmt(),
            // parse.c) and serializes the same way.
            if (node_ctl(node)->init) {
                if (own_block) {
                    // Already emitted above.
                } else if (node_ctl(node)->init->kind == ND_BLOCK) {
                    bool first_init = true;
                    for (Node *s = node_ctl(node)->init->body; s; s = s->next) {
                        if (s->kind != ND_EXPR_STMT || is_noop_expr(s->lhs))
                            continue;
                        if (!first_init)
                            fprintf(f, ", ");
                        first_init = false;
                        //(b): this loop already comma-joins multiple
                        // declarator inits itself (the ", " above) -- an
                        // unparenthesized ND_COMMA inside one declarator's own
                        // initializer would be indistinguishable from another
                        // separator comma.
                        serialize_expr(f, vm, ctx, s->lhs, 2);
                    }
                } else if (node_ctl(node)->init->kind == ND_EXPR_STMT) {
                    if (!is_noop_expr(node_ctl(node)->init->lhs))
                        serialize_expr(f, vm, ctx, node_ctl(node)->init->lhs,
                                       0);
                } else {
                    serialize_expr(f, vm, ctx, node_ctl(node)->init, 0);
                }
            }
            fprintf(f, "; ");
            // a wide-_BitInt cond can't appear bare here.
            if (node_ctl(node)->cond &&
                !serialize_wide_bitint_truth(f, vm, ctx, node_ctl(node)->cond))
                serialize_expr(f, vm, ctx, node_ctl(node)->cond, 0);
            fprintf(f, "; ");
            if (node_ctl(node)->inc)
                // the update clause discards its value -- drop the dead
                // `+ -1` term a postfix `i++` would otherwise leave here.
                serialize_discard_expr(f, vm, ctx, node_ctl(node)->inc, 0);
            fprintf(f, ")\n");
            // a jump frame lets a break/continue in the body resolve
            // back to this loop -- see the ND_GOTO arm below.
            serialize_loop_body(f, vm, ctx, node, indent);
            if (own_block) {
                print_indent_level(f, --indent);
                fprintf(f, "}\n");
            }
            serialize_break_label(f, ctx, node_ctl(node)->brk_label, indent);
            break;
        }

        case ND_DO:
            print_indent_level(f, indent);
            fprintf(f, "do\n");
            serialize_loop_body(f, vm, ctx, node, indent);
            print_indent_level(f, indent);
            fprintf(f, "while (");
            // a wide-_BitInt cond can't appear bare here.
            if (!serialize_wide_bitint_truth(f, vm, ctx, node_ctl(node)->cond))
                serialize_expr(f, vm, ctx, node_ctl(node)->cond, 0);
            fprintf(f, ");\n");
            serialize_break_label(f, ctx, node_ctl(node)->brk_label, indent);
            break;

        case ND_SWITCH:
            // previously reconstructed the switch from the case_next
            // chain instead of serializing node->then -- that walked only the
            // first statement following each `case`/`default` (everything after
            // it, including the case's own `break`, was silently dropped),
            // emitted cases in reverse source order (case_next is prepended at
            // parse time) with `default:` always forced last (destroying
            // fallthrough), and dropped GNU case ranges entirely. Serializing
            // the real body -- mirroring ND_IF/ND_FOR's shape -- fixes all four
            // at once; ND_CASE below now emits its own label in place and lets
            // the enclosing ND_BLOCK's ->next walk handle subsequent
            // statements.
            print_indent_level(f, indent);
            fprintf(f, "switch (");
            serialize_expr(f, vm, ctx, node_ctl(node)->cond, 0);
            fprintf(f, ")\n");
            {
                // A switch saves/restores only brk_label at parse time
                // (parse.c) -- cont_label is deliberately NULL here so a
                // `continue` inside this switch skips over this frame and
                // resolves to the nearest enclosing loop, not this switch.
                SerJumpFrame frame = {ctx->jumps, node_ctl(node)->brk_label,
                                      NULL};
                Node        *saved_switch = ctx->cur_switch;
                ctx->jumps                = &frame;
                ctx->cur_switch           = node;
                serialize_stmt(f, vm, ctx, node_ctl(node)->then, indent + 1);
                ctx->cur_switch = saved_switch;
                ctx->jumps      = frame.parent;
            }
            serialize_break_label(f, ctx, node_ctl(node)->brk_label, indent);
            break;

        case ND_GOTO:
            print_indent_level(f, indent);
            if (node_ctl(node)->label) {
                // A real source-level `goto label;` (parse.c sets ->label to
                // the source identifier; resolve_goto_labels also fills in
                // ->unique_label, but ->label is authoritative here).
                fprintf(f, "goto %s;\n", node_ctl(node)->label);
            } else {
                // break/continue lower to an ND_GOTO with only
                // ->unique_label set (parse.c) -- a ".L..N" string that is not
                // a valid C identifier and, unlike a source goto's target, has
                // no ND_LABEL anywhere to jump to. Resolve which construct it
                // targets by walking the jump-frame stack built above (pointer
                // identity, matching parse.c's own nn_find_target) and emit the
                // real C keyword instead of a (nonexistent) label reference.
                // The keyword binds to the innermost C loop or switch, so a
                // target further out is reached with a goto instead.
                if (is_outer_jump(ctx, node_ctl(node)->unique_label)) {
                    fprintf(f, "goto ");
                    print_jump_label(f, node_ctl(node)->unique_label);
                    fprintf(f, ";\n");
                    break;
                }
                const char *kw = NULL;
                for (SerJumpFrame *fr = ctx->jumps; fr && !kw;
                     fr               = fr->parent) {
                    if (fr->brk_label &&
                        fr->brk_label == node_ctl(node)->unique_label)
                        kw = "break";
                    else if (fr->cont_label &&
                             fr->cont_label == node_ctl(node)->unique_label)
                        kw = "continue";
                }
                if (!kw)
                    error_tok(vm, node->tok,
                              "internal error: break/continue target not found "
                              "while serializing");
                fprintf(f, "%s;\n", kw);
            }
            break;

        case ND_LABEL:
            fprintf(f, "%s:\n", node_ctl(node)->label);
            serialize_labelled(f, vm, ctx, node->lhs, indent);
            break;

        case ND_CASE:
            print_indent_level(f, indent);
            if (ctx->cur_switch &&
                node_ctl(ctx->cur_switch)->default_case == node) {
                fprintf(f, "default:\n");
            } else if (node_ctl(node)->begin == node_ctl(node)->end) {
                // re-materialize a host-owned sizeof/_Alignof label
                // the same way ND_NUM arm does -- a case label is
                // only ever compared against a runtime value, never fed
                // into a layout CCCC itself emits, so there's no
                // consistency hazard to guard here the way array
                // dimensions/initializers have. serialize_layout_const()
                // itself still declines (prints nothing, returns false)
                // when re-materializing isn't sound/possible, so the plain
                // folded value is the fallback exactly as before.
                fprintf(f, "case ");
                if (!serialize_layout_const(
                        f, ctx, node_ctl(node)->case_begin_layout_ty,
                        node_ctl(node)->case_begin_layout_is_align))
                    serialize_case_value(f, ctx, node_ctl(node)->begin);
                fprintf(f, ":\n");
            } else {
                // [GNU] Case ranges, e.g. "case 1 ... 5:"
                fprintf(f, "case ");
                if (!serialize_layout_const(
                        f, ctx, node_ctl(node)->case_begin_layout_ty,
                        node_ctl(node)->case_begin_layout_is_align))
                    serialize_case_value(f, ctx, node_ctl(node)->begin);
                fprintf(f, " ... ");
                if (!serialize_layout_const(
                        f, ctx, node_ctl(node)->case_end_layout_ty,
                        node_ctl(node)->case_end_layout_is_align))
                    serialize_case_value(f, ctx, node_ctl(node)->end);
                fprintf(f, ":\n");
            }
            serialize_labelled(f, vm, ctx, node->lhs, indent);
            break;

        case ND_GOTO_EXPR:
            // [GNU] `goto *ptr`. Parsed by stmt() and consuming its own `;`, so
            // it is a statement here even though the audit files it with the
            // expression kinds.
            print_indent_level(f, indent);
            fprintf(f, "goto *(");
            serialize_expr(f, vm, ctx, node->lhs, 0);
            fprintf(f, ");\n");
            break;

        case ND_ASTORE:
            // Statement position discards the result, so the plain
            // void-returning call is enough -- no statement expression needed.
            // See the ND_ASTORE case in serialize_expr for the value-producing
            // form.
            print_indent_level(f, indent);
            if (seq_pair_needs_order(ctx, node->rhs, node->lhs)) {
                // The value form reads the value before the address, as the
                // VM does.
                serialize_expr(f, vm, ctx, node, 0);
                fprintf(f, ";\n");
            } else if (atomic_serializable_pointee(node->lhs)) {
                fprintf(f, "__atomic_store_n(");
                // strip _Atomic from the operand's static type.
                serialize_atomic_addr(f, vm, ctx, node->lhs);
                fprintf(f, ", ");
                serialize_expr(f, vm, ctx, node->rhs, 2);
                fprintf(f, ", %s);\n", atomic_mo_name(node->atomic_mo, 1));
            } else {
                serialize_atomic_object_store(f, vm, ctx, node);
                fprintf(f, ";\n");
            }
            break;

        case ND_ASM:
            // asm is the one construct deliberately emitted verbatim even
            // though the VM does not execute it by default (-fasm-passthru opts
            // into VM execution): there is no way to evaluate host assembly in
            // the VM, so native output hands it to the host compiler. See
            // native.md.
            //
            // emit the __-wrapped __asm__ spelling, not bare asm
            // asm is a GNU alternate keyword that GCC disables under a
            // strict ISO -std=cNN, turning this into a syntax error on a
            // real host compiler. __asm__ is accepted in every dialect,
            // matching the __typeof__/__extension__ spellings used
            // elsewhere in this file.
            print_indent_level(f, indent);
            serialize_asm_stmt(f, vm, ctx, node, NULL, NULL);
            fprintf(f, ";\n");
            break;

        default:
            // Treat as expression statement.c deliberately leaves this
            // default: arm alone: it is the legitimate route for every
            // expression-kind NodeKind reaching statement position (there is no
            // per-kind list to maintain here), not a fallback for an unhandled
            // kind. It now inherits serialize_expr's own hard error for any
            // kind that function doesn't recognize, so an unhandled kind still
            // fails loudly here -- it just fails one call deeper than it used
            // to, instead of this arm silently emitting a "comment + ;" null
            // statement (original silent-miscompile symptom).
            print_indent_level(f, indent);
            serialize_expr(f, vm, ctx, node, 0);
            fprintf(f, ";\n");
            break;
    }
    Obj *opened = node_ctl(node)->cleanup_open;
    if (opened && opened->cleanup_guarded)
        serialize_cleanup_guard(f, vm, ctx, indent, opened);
}

// serialize one statement in a *list* context (a function body or an
// ND_BLOCK's own body) -- the one place a VLA-defining ND_BLOCK is safe to
// unbrace. declaration()'s ND_BLOCK wrapping (used to bundle a single `type
// v1, v2;` statement's per-declarator initializers) is not a real C block
// scope; the plain ND_BLOCK case in serialize_stmt() braces it like any
// other compound statement, which is harmless for an ordinary declaration
// (its variable is already hoisted, only initializer assignments remain
// inside) but would end a VLA's C-level scope right where it's declared.
// Only called from statement-list positions -- never the direct body of an
// if/else/loop/switch, where a declaration can't legally sit anyway (cccc
// itself already rejects e.g. `if (n) int v[n];`).
void serialize_stmt_list_item(FILE *f, VirtualMachine *vm,
                              SerializeContext *ctx, Node *node, int indent) {
    if (flattens_into_block(node)) {
        for (Node *s = node->body; s; s = s->next)
            serialize_stmt(f, vm, ctx, s, indent);
        return;
    }
    serialize_stmt(f, vm, ctx, node, indent);
}
