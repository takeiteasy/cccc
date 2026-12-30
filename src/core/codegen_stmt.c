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

#include "./codegen_internal.h"
#include "ast_walk.h"
#include "frontend.h"
#include "host.h"
#include <limits.h>

// ========== Statement Generation ==========

void emit_source_location(VirtualMachine *vm, Node *node) {
    bool debugger = vm->flags & CCCC_ENABLE_DEBUGGER;
    if (!(debugger || vm->compiler.comptime.in_macro_mode ||
          vm->flags & CCCC_THREAD_SAFETY) ||
        !node || !node->tok)
        return;
    // Comptime code is mapped to where a diagnostic points, so a call through
    // a macro such as RegisterMemberHook maps to the user's line.
    Token *tok = debugger ? node->tok : cc_diag_site_tok(node->tok);
    if (tok->file == vm->dbg.last_debug_file &&
        tok->line_no == vm->dbg.last_debug_line &&
        tok->col_no == vm->dbg.last_debug_col)
        return;

    if (vm->dbg.source_map_count >= vm->dbg.source_map_capacity) {
        vm->dbg.source_map_capacity = vm->dbg.source_map_capacity
                                          ? vm->dbg.source_map_capacity * 2
                                          : 1024;
        vm->dbg.source_map =
            realloc(vm->dbg.source_map,
                    vm->dbg.source_map_capacity * sizeof(SourceMap));
    }

    SourceMap *entry        = &vm->dbg.source_map[vm->dbg.source_map_count++];
    entry->pc_offset        = vm->text_ptr + 1;
    entry->file             = tok->file;
    entry->line_no          = tok->line_no;
    entry->col_no           = tok->col_no;
    entry->end_col_no       = tok->col_no + tok->len;

    vm->dbg.last_debug_file = tok->file;
    vm->dbg.last_debug_line = tok->line_no;
    vm->dbg.last_debug_col  = tok->col_no;
}

// A loop condition small and simple enough to generate twice: its code is
// emitted once as the entry guard and once as the bottom test. Only scalar
// arithmetic, comparisons, variable and memory access, simple assignment and
// calls qualify; anything that defines a label or storage when generated (a
// statement expression, a block literal, a compound literal) or is not worth
// copying (a large expression) keeps the test at the top.
#define ROTATE_COND_MAX_NODES 32

static bool scalar_value_type(Type *ty) {
    return ty && ((is_integer(ty) && ty->size <= 8) ||
                  (is_flonum(ty) && !is_complex(ty)) || ty->kind == TY_PTR);
}

static bool rotatable_cond(Node *node, int *budget) {
    if (!node)
        return true;
    if (--*budget < 0)
        return false;
    switch (node->kind) {
        case ND_NUM:
            return scalar_value_type(node->ty);
        case ND_VAR:
            return !node->var || !node->var->ty ||
                   node->var->ty->kind != TY_VLA;
        case ND_MEMBER:
        case ND_ADDR:
        case ND_DEREF:
            return rotatable_cond(node->lhs, budget);
        case ND_FUNCALL:
            if (!scalar_value_type(node->ty) || node->func_ty == NULL ||
                !rotatable_cond(node->lhs, budget))
                return false;
            for (Node *a = node->args; a; a = a->next)
                if (!scalar_value_type(a->ty) || !rotatable_cond(a, budget))
                    return false;
            return true;
        case ND_CAST:
        case ND_NEG:
        case ND_NOT:
        case ND_BITNOT:
            return scalar_value_type(node->ty) &&
                   rotatable_cond(node->lhs, budget);
        case ND_ADD:
        case ND_SUB:
        case ND_MUL:
        case ND_DIV:
        case ND_MOD:
        case ND_BITAND:
        case ND_BITOR:
        case ND_BITXOR:
        case ND_SHL:
        case ND_SHR:
        case ND_EQ:
        case ND_NE:
        case ND_LT:
        case ND_LE:
        case ND_ASSIGN:
        case ND_LOGAND:
        case ND_LOGOR:
        case ND_COMMA:
            return scalar_value_type(node->ty) &&
                   rotatable_cond(node->lhs, budget) &&
                   rotatable_cond(node->rhs, budget);
        default:
            return false;
    }
}

// A local whose address escapes and whose lifetime is its block's.
static bool owns_block_epoch(const Obj *v) {
    return v && v->is_local && !v->is_param && !v->is_static &&
           !v->is_captured && !v->is_block_var && v->addr_escapes && v->ty &&
           v->ty->kind != TY_VLA;
}

// Apply `fn` to each local the block declares directly.
static void block_decl_vars(VirtualMachine *vm, Node *block,
                            void (*fn)(VirtualMachine *, Obj *, int *),
                            int *arg) {
    for (Node *c = block->body; c; c = c->next) {
        if (c->kind != ND_BLOCK || !c->is_decl_group)
            continue;
        for (int i = 0; i < node_ctl(c)->decl_var_count; i++)
            fn(vm, node_ctl(c)->decl_vars[i], arg);
    }
}

static void count_epoch_var(VirtualMachine *vm, Obj *v, int *count) {
    (void)vm;
    *count += owns_block_epoch(v);
}

static void set_epoch_var_depth(VirtualMachine *vm, Obj *v, int *depth) {
    if (owns_block_epoch(v))
        obj_attr_mut(vm, v)->scope_depth = *depth;
}

// A block that declares an escaping local has an epoch of its own; `depth` is
// the number of such blocks open around it.
static bool block_owns_epoch(VirtualMachine *vm, Node *block, int depth) {
    if (depth >= MAX_BLOCK_EPOCH_DEPTH || block->is_decl_group ||
        !vm->compiler.current_fn ||
        block == obj_fn(vm->compiler.current_fn)->body)
        return false;
    int owned = 0;
    block_decl_vars(vm, block, count_epoch_var, &owned);
    return owned > 0;
}

// The epoch blocks around a point of the function being generated, innermost
// first; `depth` is the block's own depth.
typedef struct EpochScope EpochScope;
struct EpochScope {
    EpochScope *parent;
    int         depth;
};

typedef struct {
    const char *name; // unique_label
    EpochScope *scope;
} EpochLabel;

// A function's epoch blocks and, for each label, the ones around it, so a goto
// retires the epochs of the blocks it leaves.
typedef struct EpochScan {
    struct EpochScan *prev;
    EpochScope        root; // outside every epoch block
    EpochScope      **scopes;
    int               count, cap;
    HashMap           blocks; // Node * -> EpochScope *
    HashMap           labels; // unique_label -> EpochScope *
    EpochLabel       *label_list; // the same, in order, for a computed goto
    int               nlabels, label_cap;
    EpochScope       *open;   // innermost scope being generated
    bool              mismatch;
} EpochScan;

static EpochScan *g_epoch;

static EpochScope *epoch_scope_new(EpochScan *s, EpochScope *parent) {
    if (s->count == s->cap) {
        s->cap    = s->cap ? s->cap * 2 : 8;
        s->scopes = realloc(s->scopes, (size_t)s->cap * sizeof *s->scopes);
        if (!s->scopes)
            error("out of memory");
    }
    EpochScope *sc = calloc(1, sizeof *sc);
    if (!sc)
        error("out of memory");
    sc->parent = parent;
    sc->depth  = parent->depth + 1;
    return s->scopes[s->count++] = sc;
}

// Walks every node under `node`; the `next` chain is iterated, not recursed on.
static void epoch_scan_walk(VirtualMachine *vm, EpochScan *s, Node *node,
                            EpochScope *cur) {
    for (; node; node = node->next) {
        EpochScope *inner = cur;
        if (node->kind == ND_BLOCK && block_owns_epoch(vm, node, cur->depth)) {
            inner = epoch_scope_new(s, cur);
            hashmap_put_int(&s->blocks, (long long)(intptr_t)node, inner);
        } else if (node->kind == ND_LABEL && node_ctl(node)->unique_label) {
            hashmap_put_borrowed(&s->labels, node_ctl(node)->unique_label, cur);
            if (s->nlabels == s->label_cap) {
                s->label_cap  = s->label_cap ? s->label_cap * 2 : 8;
                s->label_list = realloc(s->label_list,
                                        (size_t)s->label_cap *
                                            sizeof *s->label_list);
                if (!s->label_list)
                    error("out of memory");
            }
            s->label_list[s->nlabels++] =
                (EpochLabel){node_ctl(node)->unique_label, cur};
        }
        epoch_scan_walk(vm, s, node->lhs, inner);
        epoch_scan_walk(vm, s, node->rhs, inner);
        epoch_scan_walk(vm, s, node_ctl(node)->cond, inner);
        epoch_scan_walk(vm, s, node_ctl(node)->then, inner);
        epoch_scan_walk(vm, s, node_ctl(node)->els, inner);
        epoch_scan_walk(vm, s, node_ctl(node)->init, inner);
        epoch_scan_walk(vm, s, node_ctl(node)->inc, inner);
        epoch_scan_walk(vm, s, node->body, inner);
        epoch_scan_walk(vm, s, node_atom(node)->cas_addr, inner);
        epoch_scan_walk(vm, s, node_atom(node)->cas_old, inner);
        epoch_scan_walk(vm, s, node_atom(node)->cas_new, inner);
        epoch_scan_walk(vm, s, node_atom(node)->atomic_expr, inner);
        epoch_scan_walk(vm, s, node_misc(node)->va_ap, inner);
        epoch_scan_walk(vm, s, node_misc(node)->va_src, inner);
        for (Node *a = node->args; a; a = a->next)
            epoch_scan_walk(vm, s, a, inner);
    }
}

// Call before generating a function's body, and epoch_scan_end after it.
void epoch_scan_begin(VirtualMachine *vm, Node *body) {
    if (!(vm->flags & CCCC_DANGLING_DETECT))
        return;
    EpochScan *s = calloc(1, sizeof *s);
    if (!s)
        error("out of memory");
    s->prev = g_epoch;
    s->open = &s->root;
    epoch_scan_walk(vm, s, body, &s->root);
    g_epoch = s;
}

void epoch_scan_end(VirtualMachine *vm) {
    if (!(vm->flags & CCCC_DANGLING_DETECT) || !g_epoch)
        return;
    EpochScan *s = g_epoch;
    g_epoch      = s->prev;
    for (int i = 0; i < s->count; i++)
        free(s->scopes[i]);
    free(s->scopes);
    free(s->label_list);
    hashmap_deinit(&s->blocks);
    hashmap_deinit_borrowed(&s->labels);
    free(s);
}

// The depth from which a jump out of the open block to a label in `to` retires
// epochs, or 0 when it leaves none: the blocks around the open point that do
// not also surround the label.
static int goto_retire_from(EpochScope *open, EpochScope *to) {
    EpochScope *a = open, *b = to;
    while (a->depth > b->depth)
        a = a->parent;
    while (b->depth > a->depth)
        b = b->parent;
    while (a != b) {
        a = a->parent;
        b = b->parent;
    }
    return open->depth > a->depth ? a->depth + 1 : 0;
}

static void retire_epochs_for_goto(VirtualMachine *vm, Node *go) {
    EpochScan *s = g_epoch;
    if (!s || s->mismatch)
        return;
    EpochScope *to = hashmap_get(&s->labels, node_ctl(go)->unique_label);
    int         from = to ? goto_retire_from(s->open, to) : 0;
    if (from)
        emit_scopeout(vm, from);
}

// `goto *p` may reach any label of the function: retire what every target
// leaves, then compare `p` with each label that leaves more.
static void retire_epochs_for_computed_goto(VirtualMachine *vm, int r_target) {
    EpochScan *s = g_epoch;
    if (!s || s->mismatch || !s->nlabels)
        return;
    int common = 0; // 0 once any label leaves nothing
    for (int i = 0; i < s->nlabels; i++) {
        int from = goto_retire_from(s->open, s->label_list[i].scope);
        if (!from) {
            common = 0;
            break;
        }
        if (from > common)
            common = from;
    }
    if (common)
        emit_scopeout(vm, common);
    int r_label = alloc_temp_reg();
    for (int i = 0; i < s->nlabels; i++) {
        int from = goto_retire_from(s->open, s->label_list[i].scope);
        if (!from || from >= (common ? common : INT_MAX))
            continue;
        Pc loc = emit_lta3(vm, r_label, 0);
        add_label_patch((char *)s->label_list[i].name, loc, true);
        emit_rrr(vm, SNE3, r_label, r_target, r_label);
        Pc skip = emit_jnz3(vm, r_label);
        emit_scopeout(vm, from);
        vm->text_seg[skip] = vm->text_ptr + 1;
    }
    free_temp_reg(r_label);
}

// --safety=dangling: a block that declares a local whose address escapes gets
// an epoch of its own, so a pointer to the local is dangling once the block
// ends. Returns the block's depth, or 0 when it has no epoch.
static int enter_block_epoch(VirtualMachine *vm, Node *block) {
    if (!(vm->flags & CCCC_DANGLING_DETECT) ||
        !block_owns_epoch(vm, block, vm->compiler.block_depth))
        return 0;
    int depth = ++vm->compiler.block_depth;
    vm->compiler.epoch_blocks++;
    if (g_epoch) {
        EpochScope *sc = hashmap_get_int(&g_epoch->blocks,
                                         (long long)(intptr_t)block);
        if (sc && sc->parent == g_epoch->open && sc->depth == depth)
            g_epoch->open = sc;
        else
            g_epoch->mismatch = true;
    }
    block_decl_vars(vm, block, set_epoch_var_depth, &depth);
    emit_scopein(vm, depth);
    return depth;
}

static void leave_block_epoch(VirtualMachine *vm, Node *block, int depth) {
    int none = 0;
    emit_scopeout(vm, depth);
    block_decl_vars(vm, block, set_epoch_var_depth, &none);
    vm->compiler.block_depth--;
    if (g_epoch && g_epoch->open->parent)
        g_epoch->open = g_epoch->open->parent;
}

static void gen_stmt_inner(VirtualMachine *vm, Node *node);

// A loop or switch can be left by break or continue past the SCOPEOUT of a
// block inside it, so its exit retires them.
void gen_stmt(VirtualMachine *vm, Node *node) {
    int depth  = vm->compiler.block_depth;
    int opened = vm->compiler.epoch_blocks;
    gen_stmt_inner(vm, node);
    if (node && vm->compiler.epoch_blocks != opened &&
        (node->kind == ND_FOR || node->kind == ND_DO ||
         node->kind == ND_SWITCH))
        emit_scopeout(vm, depth + 1);
}

static void gen_stmt_inner(VirtualMachine *vm, Node *node) {
    if (!node)
        return;

    emit_source_location(vm, node);

    switch (node->kind) {
        case ND_BLOCK: {
            int vla_depth = vm->vla_depth;
            int epoch_depth = enter_block_epoch(vm, node);

            // Push a cleanup scope entry if this block declared cleanup vars.
            CleanupScopeEntry  cleanup_entry = {};
            CleanupScopeEntry *saved_cleanup = g_cleanup_scope;
            if (node_ctl(node)->cleanup_vars) {
                cleanup_entry.vars  = node_ctl(node)->cleanup_vars;
                cleanup_entry.outer = g_cleanup_scope;
                g_cleanup_scope     = &cleanup_entry;
            }

            for (Node *n = node->body; n; n = n->next) {
                gen_stmt(vm, n);
            }

            // Emit cleanups at natural block exit (LIFO order).
            if (node_ctl(node)->cleanup_vars)
                emit_scope_cleanups(vm, g_cleanup_scope);

            g_cleanup_scope = saved_cleanup;

            // Free this scope's VLAs. A jump out skips this, and the next
            // declaration or the function return frees them instead. A decl
            // group is not a scope.
            if (!node->is_decl_group && vm->vla_depth > vla_depth) {
                emit_hrel(vm, vla_depth);
                vm->vla_depth = vla_depth;
            }

            if (epoch_depth)
                leave_block_epoch(vm, node, epoch_depth);
            return;
        }

        case ND_EXPR_STMT:
            reset_temp_regs();
            gen_expr(vm, node->lhs, REG_ZERO);
            if (node_ctl(node)->cleanup_open)
                cleanup_range_open(vm, node_ctl(node)->cleanup_open);
            return;

        case ND_RETURN:
            reset_temp_regs();
            // A return built outside the parser (reflection, templates) has no
            // cast to the return type; callers rely on the value being
            // normalised to it.
            if (node->lhs && node->lhs->ty && vm->compiler.current_fn &&
                vm->compiler.current_fn->ty) {
                Type *rt = vm->compiler.current_fn->ty->return_ty;
                if (rt && is_integer(rt) && is_integer(node->lhs->ty) &&
                    !is_wide_bitint(rt) && !is_wide_bitint(node->lhs->ty) &&
                    !cast_is_repr_noop(rt, node->lhs->ty))
                    node->lhs = new_cast(vm, node->lhs, rt);
            }
            // Tail-call optimisation: return f(args) → CALLT instead of
            // CALL+LEV3. Guards: vm->compiler.tail_calls,
            // predicate checks FFI/variadic/nested/etc. After gen_expr,
            // pending_tail_callee is set only if CALL was reached;
            // builtins leave it NULL and we fall through to the
            // LEV3 path. expr_already_eval prevents re-evaluating node->lhs
            // in the LEV3 path below.
            //
            // The parser always wraps the return expression in ND_CAST, even
            // for identity conversions (e.g. int→int).  Strip through those
            // cast wrappers to expose the underlying ND_FUNCALL for
            // can_emit_tail_call, but only while each cast is a representation
            // no-op (return_repr_key/ cast_is_repr_noop, ~line 1350): the
            // callee's own ND_RETURN cast has already normalised its result to
            // the callee's return type, so a no-op cast on top of that is
            // redundant and safe to skip. A cast that genuinely changes
            // representation (e.g. `return (unsigned char) g(...);`
            // truncating a wider result) must NOT be stripped -- CALLT hands
            // the callee's raw value straight to the *original* caller with no
            // opportunity to apply it, so stopping the strip there leaves
            // tco_expr as an ND_CAST, which can_emit_tail_call rejects outright
            // (only ND_FUNCALL is eligible), correctly falling back to the
            // ordinary CALL+LEV3 path below.
            bool  expr_already_eval = false;
            Node *tco_expr          = node->lhs;
            while (tco_expr && tco_expr->kind == ND_CAST && tco_expr->lhs &&
                   cast_is_repr_noop(tco_expr->ty, tco_expr->lhs->ty))
                tco_expr = tco_expr->lhs;
            if (tco_expr && vm->compiler.tail_calls &&
                can_emit_tail_call(vm, tco_expr)) {
                int tco_dest = is_flonum(tco_expr->ty) ? FREG_A0 : REG_A0;
                vm->compiler.emitting_tail_call  = true;
                vm->compiler.pending_tail_callee = NULL;
                gen_expr(vm, tco_expr, tco_dest);
                vm->compiler.emitting_tail_call =
                    false; // belt-and-suspenders; cleared in ND_FUNCALL
                if (vm->compiler.pending_tail_callee) {
                    Obj *tco_fn = vm->compiler.pending_tail_callee;
                    vm->compiler.pending_tail_callee = NULL;
                    emit_frame_exit(vm);
                    emit_restore_promoted_registers(vm);
                    emit(vm, CALLT);
                    Pc tco_patch            = emit_word_ptr(vm);
                    vm->text_seg[tco_patch] = 0;
                    PATCH_GROW(vm, call_patches, num_call_patches,
                               call_patches_cap);
                    vm->compiler.call_patches[vm->compiler.num_call_patches]
                        .location = tco_patch;
                    vm->compiler.call_patches[vm->compiler.num_call_patches]
                        .function = tco_fn;
                    // The return can be synthesized, as in a REPL expression.
                    vm->compiler.call_patches[vm->compiler.num_call_patches]
                        .tok = node->lhs->tok;
                    vm->compiler.num_call_patches++;
                    return;
                }
                // A builtin handled the call; result already in
                // tco_dest. Fall through to flush/restore/LEV3, but skip
                // re-evaluating node->lhs.
                expr_already_eval = true;
            }

            if (node->lhs && !expr_already_eval) {
                // If returning struct/union/wide-_BitInt, copy to return buffer
                // at runtime. Wide _BitInt values are address-based (like
                // structs), so returning the raw address would leave a dangling
                // pointer into the callee's torn-down frame once LEV3 runs.
                if (node->lhs->ty && (node->lhs->ty->kind == TY_STRUCT ||
                                      node->lhs->ty->kind == TY_UNION ||
                                      is_wide_bitint(node->lhs->ty))) {
                    // Evaluate source (struct address) into a temp register
                    // first
                    int r_src = alloc_temp_reg();
                    gen_expr(vm, node->lhs, r_src);
                    // node->lhs may be a wide-_BitInt expression whose codegen
                    // emits a helper CALLF, which resets the temp allocator's
                    // free list. Re-mark r_src as in-use so the next
                    // alloc_temp_reg() below can't hand out the same register.
                    mark_temp_reg_used(r_src);

                    // Get next buffer from rotating pool at runtime
                    // RETBUF puts the buffer address in REG_A0
                    emit(vm, RETBUF);
                    int r_dest = alloc_temp_reg();
                    emit_mov3(vm, r_dest, REG_A0); // Save buffer address

                    // MCPY uses registers: dest in REG_A0, src in REG_A1, count
                    // in REG_A2 REG_A0 already has dest from RETBUF, but we
                    // saved it to r_dest
                    emit_mov3(vm, REG_A1, r_src); // src = struct address
                    emit_li3(vm, REG_A2, atomic_value(node->lhs->ty)->size); // count
                    emit_mov3(vm, REG_A0, r_dest); // dest = buffer address
                    emit(vm, MCPY);
                    emit_mem_shadow(vm, CHKT3_MODE_MCPY);

                    // Return buffer address in REG_A0 (already there from
                    // r_dest)
                    emit_mov3(vm, REG_A0, r_dest);

                    free_temp_reg(r_src);
                    free_temp_reg(r_dest);
                } else if (is_complex(node->lhs->ty)) {
                    // A complex value lives in two float registers; store
                    // both halves into a fresh RETBUF buffer and return its
                    // address.
                    int br = alloc_temp_reg();
                    int bi = alloc_temp_reg();
                    gen_complex_expr(vm, node->lhs, br, bi);
                    mark_temp_reg_used(br);
                    mark_temp_reg_used(bi);

                    emit(vm, RETBUF);
                    int r_dest = alloc_temp_reg();
                    emit_mov3(vm, r_dest, REG_A0);
                    if (vm->flags & CCCC_POINTER_CHECKS)
                        emit_rr(vm, CHKP3, r_dest, 0);
                    emit_complex_store(vm, node->lhs->ty, br, bi, r_dest);
                    emit_mov3(vm, REG_A0, r_dest);

                    free_temp_reg(bi);
                    free_temp_reg(br);
                    free_temp_reg(r_dest);
                } else if (is_flonum(node->lhs->ty)) {
                    gen_expr(vm, node->lhs, FREG_A0);
                } else {
                    gen_expr(vm, node->lhs, REG_A0);
                }
            }
            // Emit cleanup calls for all active scopes before returning (LIFO,
            // innermost first). If non-void, preserve the return value across
            // cleanup calls (they clobber REG_A0).
            if (g_cleanup_scope) {
                bool is_void_ret =
                    !node->lhs ||
                    (node->lhs->ty && node->lhs->ty->kind == TY_VOID);
                bool is_float_ret =
                    !is_void_ret && node->lhs && is_flonum(node->lhs->ty);
                Obj *cur_fn = vm->compiler.current_fn;
                if (!is_void_ret) {
                    if (!is_float_ret) {
                        // Integer/pointer/struct-addr return: save via stack
                        // push
                        emit_psh3(vm, REG_A0);
                    } else {
                        // Float/double return: save to synthetic stack slot
                        emit_ri(vm, FSTR_LOCAL, FREG_A0,
                                obj_attr(cur_fn)->cleanup_fp_retval_offset);
                    }
                }
                emit_open_cleanups(vm, 0);
                if (!is_void_ret) {
                    if (!is_float_ret) {
                        emit_pop3(vm, REG_A0);
                    } else {
                        emit_ri(vm, FLDR_LOCAL, FREG_A0,
                                obj_attr(cur_fn)->cleanup_fp_retval_offset);
                    }
                }
            }

            emit_frame_exit(vm);
            emit_restore_promoted_registers(vm);
            emit(vm, LEV3);
            cleanup_ranges_reopen(vm);
            return;

        case ND_IF: {
            reset_temp_regs();
            int r_cond = alloc_temp_reg();
            PatchList to_else = {0};
            gen_branch(vm, node_ctl(node)->cond, false, r_cond, &to_else);
            free_temp_reg(r_cond);

            gen_stmt(vm, node_ctl(node)->then);

            if (node_ctl(node)->els) {
                emit(vm, JMP);
                Pc jmp_end = emit_word_ptr(vm);
                patch_list_resolve(vm, &to_else, vm->text_ptr + 1);
                gen_stmt(vm, node_ctl(node)->els);
                vm->text_seg[jmp_end] = vm->text_ptr + 1;
            } else {
                patch_list_resolve(vm, &to_else, vm->text_ptr + 1);
            }
            return;
        }

        case ND_FOR: {
            // Init
            if (node_ctl(node)->init) {
                gen_stmt(vm, node_ctl(node)->init);
            }

            Pc   loop_start = vm->text_ptr + 1;
            int  budget     = ROTATE_COND_MAX_NODES;
            bool rotate     = node_ctl(node)->cond && cg_opt_enabled(vm) &&
                              rotatable_cond(node_ctl(node)->cond, &budget);

            // Condition
            PatchList to_end = {0};
            if (node_ctl(node)->cond) {
                reset_temp_regs();
                int r_cond = alloc_temp_reg();
                emit_source_location(vm, node_ctl(node)->cond);
                gen_branch(vm, node_ctl(node)->cond, false, r_cond, &to_end);
                free_temp_reg(r_cond);
            }

            // Body
            Pc body_start = vm->text_ptr + 1;
            gen_stmt(vm, node_ctl(node)->then);

            // Define continue label (jumps to increment)
            if (node_ctl(node)->cont_label) {
                define_label(vm, node_ctl(node)->cont_label);
            }

            // Increment
            if (node_ctl(node)->inc) {
                reset_temp_regs();
                emit_source_location(vm, node_ctl(node)->inc);
                gen_expr(vm, node_ctl(node)->inc, REG_ZERO);
            }

            if (rotate) {
                // Test again at the bottom and branch back into the body, so an
                // iteration runs one branch instead of a test and a JMP.
                reset_temp_regs();
                int r_cond = alloc_temp_reg();
                emit_source_location(vm, node_ctl(node)->cond);
                PatchList to_body = {0};
                gen_branch(vm, node_ctl(node)->cond, true, r_cond, &to_body);
                patch_list_resolve(vm, &to_body, body_start);
                free_temp_reg(r_cond);
            } else {
                emit(vm, JMP);
                emit_word(vm, loop_start);
            }

            // Define break label (jumps past loop)
            if (node_ctl(node)->brk_label) {
                define_label(vm, node_ctl(node)->brk_label);
            }

            // Patch exit
            patch_list_resolve(vm, &to_end, vm->text_ptr + 1);
            return;
        }

        case ND_DO: {
            Pc loop_start = vm->text_ptr + 1;

            gen_stmt(vm, node_ctl(node)->then);

            // Define continue label (jumps to condition)
            if (node_ctl(node)->cont_label) {
                define_label(vm, node_ctl(node)->cont_label);
            }

            reset_temp_regs();
            int r_cond = alloc_temp_reg();
            PatchList to_start = {0};
            emit_source_location(vm, node_ctl(node)->cond);
            gen_branch(vm, node_ctl(node)->cond, true, r_cond, &to_start);
            patch_list_resolve(vm, &to_start, loop_start);
            free_temp_reg(r_cond);

            // Define break label (jumps past loop)
            if (node_ctl(node)->brk_label) {
                define_label(vm, node_ctl(node)->brk_label);
            }
            return;
        }

        case ND_SWITCH: {
            reset_temp_regs();
            int r_val = alloc_temp_reg();
            gen_expr(vm, node_ctl(node)->cond, r_val);
            // Case values are zero-extended for an unsigned 32-bit condition.
            if (node_ctl(node)->cond->ty &&
                node_ctl(node)->cond->ty->size == 4 &&
                node_ctl(node)->cond->ty->is_unsigned &&
                is_integer(node_ctl(node)->cond->ty))
                emit_rr(vm, ZX4, r_val, r_val);
            // A call in the controlling expression resets the temp registers.
            mark_temp_reg_used(r_val);

            int              num_cases      = 0;
            long             min_case       = 0;
            long             max_case       = 0;
            long             covered_values = 0;
            SwitchCasePatch *cases          = collect_switch_cases(
                node, &num_cases, &min_case, &max_case, &covered_values);
            bool          uns   = case_unsigned(node_ctl(node)->cond->ty);
            unsigned long span  = num_cases ? (unsigned long)max_case -
                                                  (unsigned long)min_case + 1
                                            : 0;
            bool use_jump_table = num_cases > 0 && covered_values >= 4 &&
                                  span != 0 && span <= SWITCH_TABLE_MAX_SPAN &&
                                  span <= (unsigned long)covered_values * 2;

            Pc        default_patch  = CCCC_INVALID_PC;
            Pc        end_patch      = CCCC_INVALID_PC;
            Pc        table_start    = CCCC_INVALID_PC;
            PatchList fail_patches   = {};

            if (num_cases == 0) {
                emit(vm, JMP);
                if (node_ctl(node)->default_case)
                    default_patch = emit_word_ptr(vm);
                else
                    end_patch = emit_word_ptr(vm);
            } else if (use_jump_table) {
                emit_addi3(vm, REG_A0, r_val,
                           (long long)(0ULL - (unsigned long long)min_case));
                emit(vm, JMPT);
                Pc table_operand = emit_word_ptr(vm);
                emit_word(vm, (InstrWord)span);
                default_patch               = emit_word_ptr(vm);
                table_start                 = vm->text_ptr + 1;
                vm->text_seg[table_operand] = table_start;
                for (unsigned long i = 0; i < span; i++)
                    emit_word(vm, 0);

                for (int i = 0; i < num_cases; i++) {
                    unsigned long width = (unsigned long)cases[i].end -
                                          (unsigned long)cases[i].begin;
                    for (unsigned long off = 0; off <= width; off++) {
                        Pc entry =
                            table_start + (Pc)((unsigned long)cases[i].begin -
                                               (unsigned long)min_case + off);
                        vm->text_seg[entry]  = CCCC_INVALID_PC;
                        cases[i].table_entry = entry;
                    }
                }
            } else {
                int r_cmp = alloc_temp_reg();
                emit_sparse_switch_tree(vm, cases, 0, num_cases - 1, r_val,
                                        r_cmp, uns, &fail_patches);
                free_temp_reg(r_cmp);
                if (node_ctl(node)->default_case) {
                    emit(vm, JMP);
                    default_patch = emit_word_ptr(vm);
                }
            }

            void *saved_cases         = vm->compiler.current_switch_cases;
            int   saved_num_cases     = vm->compiler.current_switch_num;
            Pc    saved_table_start   = vm->compiler.current_switch_table_start;
            long  saved_switch_min    = vm->compiler.current_switch_min;
            long  saved_switch_size   = vm->compiler.current_switch_size;
            Node *saved_default       = vm->compiler.current_switch_default;
            Pc    saved_default_patch = vm->compiler.current_default_patch;

            vm->compiler.current_switch_cases       = cases;
            vm->compiler.current_switch_num         = num_cases;
            vm->compiler.current_switch_table_start = table_start;
            vm->compiler.current_switch_min         = min_case;
            vm->compiler.current_switch_size        = (long)span;
            vm->compiler.current_switch_default = node_ctl(node)->default_case;
            vm->compiler.current_default_patch      = default_patch;

            gen_stmt(vm, node_ctl(node)->then);

            vm->compiler.current_switch_cases       = saved_cases;
            vm->compiler.current_switch_num         = saved_num_cases;
            vm->compiler.current_switch_table_start = saved_table_start;
            vm->compiler.current_switch_min         = saved_switch_min;
            vm->compiler.current_switch_size        = saved_switch_size;
            vm->compiler.current_switch_default     = saved_default;
            vm->compiler.current_default_patch      = saved_default_patch;

            if (node_ctl(node)->brk_label) {
                define_label(vm, node_ctl(node)->brk_label);
            }
            Pc end_target = vm->text_ptr + 1;
            if (end_patch != CCCC_INVALID_PC) {
                vm->text_seg[end_patch] = end_target;
            }
            if (!node_ctl(node)->default_case &&
                default_patch != CCCC_INVALID_PC) {
                vm->text_seg[default_patch] = end_target;
            }
            for (int i = 0; i < fail_patches.len; i++) {
                vm->text_seg[fail_patches.items[i]] =
                    node_ctl(node)->default_case ? vm->text_seg[default_patch]
                                                 : end_target;
            }
            if (use_jump_table) {
                Pc default_target = node_ctl(node)->default_case
                                        ? vm->text_seg[default_patch]
                                        : end_target;
                for (unsigned long i = 0; i < span; i++) {
                    Pc entry = table_start + (Pc)i;
                    if (vm->text_seg[entry] == 0)
                        vm->text_seg[entry] = default_target;
                }
            }

            free(fail_patches.items);
            free_switch_cases(cases, num_cases);
            free_temp_reg(r_val);
            return;
        }

        case ND_CASE: {
            // Case within switch - patch jump address and generate body
            Pc target = vm->text_ptr + 1;

            // Check if this is the default case
            if (node == vm->compiler.current_switch_default) {
                if (vm->compiler.current_default_patch != CCCC_INVALID_PC) {
                    vm->text_seg[vm->compiler.current_default_patch] = target;
                }
            } else {
                SwitchCasePatch *cases =
                    (SwitchCasePatch *)vm->compiler.current_switch_cases;
                SwitchCasePatch *entry = find_switch_case(
                    cases, vm->compiler.current_switch_num, node);
                if (entry) {
                    if (vm->compiler.current_switch_table_start !=
                        CCCC_INVALID_PC) {
                        unsigned long width = (unsigned long)entry->end -
                                              (unsigned long)entry->begin;
                        for (unsigned long off = 0; off <= width; off++) {
                            Pc table_entry =
                                vm->compiler.current_switch_table_start +
                                (Pc)((unsigned long)entry->begin -
                                     (unsigned long)
                                         vm->compiler.current_switch_min +
                                     off);
                            vm->text_seg[table_entry] = target;
                        }
                    }
                    for (int i = 0; i < entry->num_patches; i++) {
                        vm->text_seg[entry->patches[i]] = target;
                    }
                }
            }

            // Generate the body of this case
            gen_stmt(vm, node->lhs);
            return;
        }

        case ND_GOTO: {
            // Emit cleanup calls for any variables left behind, then jump.
            // By the time codegen runs, resolve_goto_labels (or, for a label
            // reference produced inside a Quote() template,
            // quote_core's hygienic pass / cc_resolve_body_label_refs) has set
            // unique_label on every goto (named, break, continue). A NULL here is a compiler bug, not a
            // fall-through.
            if (!node_ctl(node)->unique_label)
                error_tok(vm, node->tok,
                          "internal error: unresolved goto to label '%s'",
                          node_ctl(node)->label ? node_ctl(node)->label : "?");
            if (g_cleanup_scope)
                emit_open_cleanups(vm, node_ctl(node)->cleanups_kept);
            retire_epochs_for_goto(vm, node);
            emit(vm, JMP);
            Pc patch            = emit_word_ptr(vm);
            vm->text_seg[patch] = 0;
            add_label_patch(node_ctl(node)->unique_label, patch, false);
            cleanup_ranges_reopen(vm);
            return;
        }

        case ND_LABEL:
            // Named label statement - define the label and generate the body.
            // unique_label is always set post-resolution; the raw-name branch
            // would silently mismatch a patch keyed on a `.L..N` and is a bug.
            if (!node_ctl(node)->unique_label)
                error_tok(vm, node->tok,
                          "internal error: label '%s' was never resolved",
                          node_ctl(node)->label ? node_ctl(node)->label : "?");
            define_label(vm, node_ctl(node)->unique_label);
            gen_stmt(vm, node->lhs);
            return;

        case ND_ASM: {
            // The callback sees only the template, never the operands.
            if (vm->compiler.asm_callback) {
                vm->compiler.asm_callback(vm, node_asm(node)->asm_str,
                                          vm->compiler.asm_user_data);
            } else if (vm->compiler.asm_passthru) {
                cccc_default_asm_passthru(vm, node);
            }
            // else: no-op (default behavior)
            return;
        }

        case ND_GOTO_EXPR: {
            // Computed goto: goto *expr
            // Evaluate expression to get target address into a register
            reset_temp_regs();
            int r_target = alloc_temp_reg();
            gen_expr(vm, node->lhs, r_target);
            retire_epochs_for_computed_goto(vm, r_target);
            // Emit JMPI - jump indirect to address in register
            emit(vm, JMPI);
            emit_word(vm, ENCODE_R(r_target));
            free_temp_reg(r_target);
            return;
        }

        default:
            error_tok(vm, node->tok,
                      "codegen: unsupported statement node kind %d",
                      node->kind);
    }
}

static bool fn_has_any_cleanup_vars(Obj *fn) {
    for (Obj *v = obj_fn(fn)->locals; v; v = v->next)
        if (obj_attr(v)->cleanup_fn)
            return true;
    return false;
}

typedef struct {
    Node             *node;
    CleanupChainNode *open;
} OpenAtJump;

typedef struct {
    VirtualMachine    *vm;
    NodeSet            seen;
    CleanupScopeEntry *scope;  // blocks around the node, innermost first
    CleanupChainNode  *open;   // variables initialized here, latest first
    HashMap            labels; // unique label -> `open` there
    OpenAtJump        *jumps;
    int                len, cap;
} JumpWalk;

static void walk_jumps(JumpWalk *w, Node *node);

static void walk_jumps_list(JumpWalk *w, Node *node) {
    for (; node; node = node->next)
        walk_jumps(w, node);
}

static void note_jump_label(JumpWalk *w, const char *label) {
    if (label && w->open)
        hashmap_put(&w->labels, label, w->open);
}

static void walk_jumps(JumpWalk *w, Node *node) {
    if (!node || !node_set_add(&w->seen, node))
        return;
    cc_stack_check(w->vm, node->tok);
    const NodeCtl    *ctl   = node_ctl(node);
    CleanupChainNode *open  = w->open;
    CleanupScopeEntry entry = {.vars = ctl->cleanup_vars, .outer = w->scope};
    bool owns = node->kind == ND_BLOCK && ctl->cleanup_vars;
    if (owns)
        w->scope = &entry;
    if (node->kind == ND_LABEL)
        note_jump_label(w, ctl->unique_label);
    if (node->kind == ND_GOTO) {
        if (w->len == w->cap) {
            w->cap   = w->cap ? w->cap * 2 : 16;
            w->jumps = realloc(w->jumps, (size_t)w->cap * sizeof(*w->jumps));
        }
        w->jumps[w->len++] = (OpenAtJump){node, w->open};
    }
    // A variable declared by the init clause lives until the loop ends.
    walk_jumps(w, ctl->init);
    note_jump_label(w, ctl->brk_label);
    note_jump_label(w, ctl->cont_label);
    Node *children[] = {node->lhs,
                        node->rhs,
                        ctl->cond,
                        ctl->then,
                        ctl->els,
                        ctl->inc,
                        node_atom(node)->cas_addr,
                        node_atom(node)->cas_old,
                        node_atom(node)->cas_new,
                        node_atom(node)->atomic_expr,
                        node_misc(node)->va_ap,
                        node_misc(node)->va_last,
                        node_misc(node)->va_src};
    for (size_t i = 0; i < sizeof children / sizeof *children; i++)
        walk_jumps(w, children[i]);
    walk_jumps_list(w, node->body);
    walk_jumps_list(w, node->args);
    if (ctl->cleanup_open && cleanup_var_in_scope(w->scope, ctl->cleanup_open)) {
        CleanupChainNode *var =
            arena_alloc(&w->vm->compiler.parser_arena, sizeof(*var));
        var->parent = w->open;
        var->depth  = w->open ? w->open->depth + 1 : 1;
        w->open     = var;
    }
    if (owns) {
        w->scope = entry.outer;
        w->open  = open;
    }
}

// Finds how many cleanup variables stay alive across each jump. Macros move
// code after it was parsed, so only the finished body tells.
void resolve_cleanup_jumps(VirtualMachine *vm, Obj *fn) {
    if (!fn_has_any_cleanup_vars(fn))
        return;
    JumpWalk w = {.vm = vm};
    walk_jumps_list(&w, obj_fn(fn)->body);
    for (int i = 0; i < w.len; i++) {
        Node       *jump  = w.jumps[i].node;
        const char *label = node_ctl(jump)->unique_label;
        node_ctl_mut(vm, jump)->cleanups_kept =
            label ? cleanup_lca_depth(w.jumps[i].open,
                                      hashmap_get(&w.labels, label))
                  : 0;
    }
    free(w.jumps);
    free(w.seen.slots);
    hashmap_deinit(&w.labels);
}

// Assign stack offsets for parameters and locals
// Returns the total stack size (aligned to 16 bytes)
int assign_stack_offsets(VirtualMachine *vm, Obj *fn) {
    if (!fn->is_function)
        return 0;

    int param_count = 0;
    for (Obj *param = obj_fn(fn)->params; param; param = param->next) {
        param_count++;
    }

    // For variadic functions, copy all 8 potential arg registers so va_arg can
    // consume any register-passed variadic tail. Fixed params beyond 8 need
    // their own local slots too.
    bool is_variadic       = fn->ty && fn->ty->is_variadic;
    int  spill_param_count = is_variadic && param_count < 8 ? 8 : param_count;

    // With stack canaries FRMENT reserves bp[-1] for the canary and spills
    // parameters and locals one slot lower, so offsets are shifted here.
    int canary_bias = frame_canary_bias(vm);

    // Stack size starts with space for parameters (at negative offsets), plus
    // the canary slot.
    int stack_size = spill_param_count + canary_bias;

    // Assign parameter offsets (negative): bp[-1-bias], bp[-2-bias], ...
    int param_offset = -1 - canary_bias;
    for (Obj *param = obj_fn(fn)->params; param; param = param->next) {
        param->offset   = param_offset;
        param->is_local = true;
        param->is_param = true;
        param_offset--;
    }

    // Assign local variable offsets (negative, after params)
    for (Obj *var = obj_fn(fn)->locals; var; var = var->next) {
        // Check if this is a parameter (params are also in locals list)
        bool is_param = false;
        for (Obj *p = obj_fn(fn)->params; p; p = p->next) {
            if (p == var) {
                is_param = true;
                break;
            }
        }

        // Skip builtin variables (va_area and alloca_bottom) and params.
        bool is_builtin = (var == obj_fn(fn)->va_area) || (var == obj_fn(fn)->alloca_bottom);

        // an over-aligned slot-resident scalar param keeps its
        // positional ENT3 spill slot; the prologue copies it into a padded,
        // alignable slot allocated here.
        if (is_param && local_align_log(var)) {
            int slots    = (var->ty->size + 7) / 8;
            slots       += ((8 << local_align_log(var)) - 8) / 8;
            stack_size  += slots;
            var->offset  = -stack_size;
        }
        if (!is_param && !is_builtin) {
            // Calculate how many slots this variable needs
            int var_size = 1;
            if (var->ty->kind == TY_ARRAY) {
                var_size = (var->ty->size + 7) / 8;
            } else if (var->ty->kind == TY_VLA) {
                var_size = 1;
            } else if (var->ty->kind == TY_STRUCT ||
                       var->ty->kind == TY_UNION ||
                       var->ty->kind == TY_COMPLEX ||
                       (var->ty->kind == TY_BITINT && var->ty->size > 8)) {
                var_size = (var->ty->size + 7) / 8;
            }
            // over-aligned locals carry up to A-8 bytes of slack so
            // the address rounded up from bp+offset stays inside the slot.
            int align_log = local_align_log(var);
            if (align_log)
                var_size += ((8 << align_log) - 8) / 8;
            stack_size  += var_size;
            var->offset  = -stack_size;
        }
    }

    // Allocate a float retval save slot if this function has cleanup vars and
    // a floating-point return type. Used to preserve FREG_A0 across cleanup
    // calls.
    if (fn_has_any_cleanup_vars(fn) && fn->ty && fn->ty->return_ty &&
        is_flonum(fn->ty->return_ty)) {
        stack_size++;
        obj_attr_mut(vm, fn)->cleanup_fp_retval_offset = -stack_size;
    }

    // Ensure 16-byte stack alignment
    if (stack_size % 2 != 0) {
        stack_size++;
    }
    return stack_size;
}
