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

// Apple Blocks (^{ ... }) literal support: capture collection and the
// block-literal parser/lowering entry point.

#include "./parse_internal.h"

// ========== Block Literal Support (Apple Blocks Extension) ==========

// forward declaration -- collect_captures_in_node's own
// ND_BLOCK_LITERAL arm (below) and collect_captures_for_fn_body (below that)
// are mutually recursive: a nested block's own nested_children need walking
// too, the same way a nested function's own further-nested children do.
static void collect_captures_for_fn_body(VirtualMachine *vm, Obj *fn,
                                         Obj *outer_locals, Obj ***captures,
                                         int *num_captures, int *cap_capacity);

// Recursively collect variables from outer scopes that are referenced in an
// expression
static void collect_captures_in_node(VirtualMachine *vm, Node *node,
                                     Obj *outer_locals, Obj ***captures,
                                     int *num_captures, int *cap_capacity) {
    if (!node)
        return;

    if (node->kind == ND_VAR && node->var && node->var->is_local) {
        // Check if this variable belongs to an outer function (in outer_locals
        // list)
        bool is_outer = false;
        for (Obj *local = outer_locals; local; local = local->next) {
            if (local == node->var) {
                is_outer = true;
                break;
            }
        }

        if (is_outer) {
            // Check if already captured
            for (int i = 0; i < *num_captures; i++) {
                if ((*captures)[i] == node->var)
                    return; // Already captured
            }

            // Add to captures list
            if (*num_captures >= *cap_capacity) {
                *cap_capacity  = (*cap_capacity == 0) ? 8 : *cap_capacity * 2;
                Obj **new_caps = arena_alloc(&vm->compiler.parser_arena,
                                             sizeof(Obj *) * (*cap_capacity));
                for (int i = 0; i < *num_captures; i++)
                    new_caps[i] = (*captures)[i];
                *captures = new_caps;
            }
            (*captures)[(*num_captures)++] = node->var;
            node->var->is_captured         = true;
        }
    }

    // Recursively check all children
    collect_captures_in_node(vm, node->lhs, outer_locals, captures,
                             num_captures, cap_capacity);
    collect_captures_in_node(vm, node->rhs, outer_locals, captures,
                             num_captures, cap_capacity);
    collect_captures_in_node(vm, node_ctl(node)->cond, outer_locals, captures,
                             num_captures, cap_capacity);
    collect_captures_in_node(vm, node_ctl(node)->then, outer_locals, captures,
                             num_captures, cap_capacity);
    collect_captures_in_node(vm, node_ctl(node)->els, outer_locals, captures,
                             num_captures, cap_capacity);
    collect_captures_in_node(vm, node_atom(node)->cas_addr, outer_locals, captures,
                             num_captures, cap_capacity);
    collect_captures_in_node(vm, node_atom(node)->cas_old, outer_locals, captures,
                             num_captures, cap_capacity);
    collect_captures_in_node(vm, node_atom(node)->cas_new, outer_locals, captures,
                             num_captures, cap_capacity);
    collect_captures_in_node(vm, node_ctl(node)->init, outer_locals, captures,
                             num_captures, cap_capacity);
    collect_captures_in_node(vm, node_ctl(node)->inc, outer_locals, captures,
                             num_captures, cap_capacity);

    for (Node *n = node->body; n; n = n->next)
        collect_captures_in_node(vm, n, outer_locals, captures, num_captures,
                                 cap_capacity);
    for (Node *n = node->args; n; n = n->next)
        collect_captures_in_node(vm, n, outer_locals, captures, num_captures,
                                 cap_capacity);

    // Recurse into nested block literals so intermediate blocks pick up
    // transitive captures (e.g. outer block sees x used inside inner block).
    // also walk the inner block's own nested_children (a nested
    // function defined inside it) the same way -- see
    // collect_captures_for_fn_body.
    if (node->kind == ND_BLOCK_LITERAL && node_misc(node)->block_fn)
        collect_captures_for_fn_body(vm, node_misc(node)->block_fn,
                                     outer_locals, captures, num_captures,
                                     cap_capacity);
}

// like collect_captures_in_node(fn->body,...), but also walks every
// nested function defined directly inside `fn`'s own body (fn->
// nested_children, recursively -- a nested-in-nested chain inside a block
// needs every level). compound_stmt() (parse_stmt.c) never appends an AST
// node for a nested function definition, so a plain node walk from `fn->body`
// alone can never reach such a child's own body -- this is the only way a
// variable referenced ONLY inside it (never directly inside `fn`'s own body)
// still gets registered as one of `fn`'s (a block, in every caller of this
// function today) own captures.
static void collect_captures_for_fn_body(VirtualMachine *vm, Obj *fn,
                                         Obj *outer_locals, Obj ***captures,
                                         int *num_captures, int *cap_capacity) {
    collect_captures_in_node(vm, obj_fn(fn)->body, outer_locals, captures,
                             num_captures, cap_capacity);
    for (Obj *child = obj_fn(fn)->nested_children; child;
         child      = obj_fn(child)->next_nested_sibling)
        collect_captures_for_fn_body(vm, child, outer_locals, captures,
                                     num_captures, cap_capacity);
}

// collect every `return` statement in a block literal's own body, used
// to infer its return type when none was written explicitly (see
// Obj.block_return_ty_pending). Deliberately does NOT descend into a nested
// block literal's body -- that lives on a separate Obj (node->block_fn->body),
// never reached through any of the generic child fields walked here, so a
// `return` inside a nested block is naturally excluded without special-casing
// ND_BLOCK_LITERAL. Mirrors collect_captures_in_node's traversal shape.
static void collect_block_returns(VirtualMachine *vm, Node *node, Node ***out,
                                  int *count, int *cap) {
    if (!node)
        return;

    if (node->kind == ND_RETURN) {
        if (*count >= *cap) {
            *cap           = (*cap == 0) ? 8 : *cap * 2;
            Node **new_arr = arena_alloc(&vm->compiler.parser_arena,
                                         sizeof(Node *) * (*cap));
            for (int i = 0; i < *count; i++)
                new_arr[i] = (*out)[i];
            *out = new_arr;
        }
        (*out)[(*count)++] = node;
    }

    collect_block_returns(vm, node->lhs, out, count, cap);
    collect_block_returns(vm, node->rhs, out, count, cap);
    collect_block_returns(vm, node_ctl(node)->cond, out, count, cap);
    collect_block_returns(vm, node_ctl(node)->then, out, count, cap);
    collect_block_returns(vm, node_ctl(node)->els, out, count, cap);
    collect_block_returns(vm, node_atom(node)->cas_addr, out, count, cap);
    collect_block_returns(vm, node_atom(node)->cas_old, out, count, cap);
    collect_block_returns(vm, node_atom(node)->cas_new, out, count, cap);
    collect_block_returns(vm, node_ctl(node)->init, out, count, cap);
    collect_block_returns(vm, node_ctl(node)->inc, out, count, cap);

    for (Node *n = node->body; n; n = n->next)
        collect_block_returns(vm, n, out, count, cap);
    for (Node *n = node->args; n; n = n->next)
        collect_block_returns(vm, n, out, count, cap);
}

// byte offset of block_fn->captures[idx]'s descriptor slot, measured
// from the descriptor's own base (0 = invoke ptr, 8 = byte-size field, so
// the first capture slot never starts before 16). A __block local's slot
// holds its heap-box pointer (8 bytes, matching codegen's is_block_var
// copy) and a TY_VLA capture keeps its placeholder-sized 8-byte pointer
// slot (its ->size is a compile-time constant, not the real row-major
// byte count -- see compute_vla_size()'s comment in parse_init.c); every
// other by-value capture gets align_to(cap->ty->size, 8) bytes so a
// struct/union/array/wide-_BitInt/_Decimal larger than one word is no
// longer truncated. Each slot starts aligned to MAX(8, cap->ty->align).
// codegen.c calls this instead of re-deriving the layout so the two
// files can't drift apart; the descriptor local's own size is always
// cc_block_desc_size(block_fn), read back by codegen for Block_copy's
// byte count.
long cc_block_capture_offset(Obj *block_fn, int idx) {
    long off = 16;
    for (int i = 0; i < obj_blk(block_fn)->num_captures; i++) {
        Obj *cap     = obj_blk(block_fn)->captures[i];
        bool pointer = cap->is_block_var || cap->ty->kind == TY_VLA;
        off = align_to((int)off, pointer ? 8 : MAX(8, cap->ty->align));
        if (i == idx)
            break;
        off += pointer ? 8 : align_to((int)cap->ty->size, 8);
    }
    return off;
}

// total descriptor byte size (invoke + size fields + every capture
// slot per cc_block_capture_offset's layout, including trailing padding
// so the last capture's slot ends on an 8-byte boundary).
long cc_block_desc_size(Obj *block_fn) {
    long off =
        cc_block_capture_offset(block_fn, obj_blk(block_fn)->num_captures);
    return align_to((int)off, 8);
}

// The slots are aligned from the descriptor's start, so that has to be aligned
// as the strictest capture. Block_copy's malloc gives 16 bytes at most.
static void align_descriptor(Obj *desc, Obj *block_fn) {
    desc->align = 8;
    for (int i = 0; i < obj_blk(block_fn)->num_captures; i++) {
        Obj *cap = obj_blk(block_fn)->captures[i];
        if (!cap->is_block_var && cap->ty->kind != TY_VLA)
            desc->align = MAX(desc->align, cap->ty->align);
    }
}

// Adds `var` to a finished block literal's captures and grows its descriptor
// slot to fit. For callers that rewrite a block's body after parsing.
void cc_block_add_capture(VirtualMachine *vm, Node *lit, Obj *var) {
    Obj *fn = node_misc(lit)->block_fn;
    for (int i = 0; i < obj_blk(fn)->num_captures; i++)
        if (obj_blk(fn)->captures[i] == var)
            return;

    int   n = obj_blk(fn)->num_captures;
    Obj **caps =
        arena_alloc(&vm->compiler.parser_arena, sizeof(Obj *) * (n + 1));
    for (int i = 0; i < n; i++)
        caps[i] = obj_blk(fn)->captures[i];
    caps[n]                       = var;
    var->is_captured              = true;

    obj_blk_mut(vm, fn)->captures = node_misc_mut(vm, lit)->block_captures =
        caps;
    obj_blk_mut(vm, fn)->num_captures =
        node_misc_mut(vm, lit)->num_block_captures = n + 1;
    node_misc(lit)->block_desc_var->ty =
        array_of(vm, ty_long, (int)(cc_block_desc_size(fn) / 8));
    align_descriptor(node_misc(lit)->block_desc_var, fn);
}

// Captures what a finished block literal names of `locals`.
void cc_block_capture_locals(VirtualMachine *vm, Node *lit, Obj *locals) {
    Obj **found = NULL;
    int   n = 0, cap = 0;
    collect_captures_for_fn_body(vm, node_misc(lit)->block_fn, locals, &found,
                                 &n, &cap);
    for (int i = 0; i < n; i++)
        cc_block_add_capture(vm, lit, found[i]);
}

// Parse a block literal: ^{ ... } or ^(params){ ... } or ^returntype(params){
// ... }
Node *block_literal(VirtualMachine *vm, Token **rest, Token *tok) {
    Token *start = tok;
    tok          = tok->next; // Skip ^

    Type *return_ty          = ty_void;
    bool  return_ty_explicit = false;

    // Check for explicit return type (anything before '(' that's a type)
    if (!equal(tok, "{") && !equal(tok, "(") && is_typename(vm, tok)) {
        return_ty          = return_typename(vm, &tok, tok);
        return_ty_explicit = true;
    }

    Type *block_func_ty = equal(tok, "(")
                              ? func_params(vm, &tok, tok->next, return_ty)
                              : func_type(vm, return_ty);
    if (block_func_ty->has_ident_list)
        error_tok(vm, start, "a block's parameters need types");
    // `^() {}` takes no arguments under any standard.
    if (block_func_ty->is_unprototyped)
        block_func_ty->is_unprototyped = block_func_ty->is_variadic = false;
    if (block_func_ty->is_variadic && !block_func_ty->params)
        error_tok(vm, start, "a named parameter is required before '...'");
    Type *params = block_func_ty->params;
    for (Type *p = params; p; p = p->next)
        if (type_is_incomplete(p))
            error_tok(vm, p->param_name ? p->param_name : start,
                      "parameter has incomplete type");

    // Now we must have a compound statement
    if (!equal(tok, "{"))
        error_tok(vm, tok, "expected '{' in block literal");

    // Save current function context
    Obj *outer_fn     = vm->compiler.current_fn;
    Obj *saved_locals = vm->compiler.locals;
    Obj *initialized  = vm->compiler.initializing_var;

    // Create a synthetic function for this block
    char *block_name = new_unique_name(vm);

    Obj *block_fn = new_gvar(vm, block_name, strlen(block_name), block_func_ty);
    block_fn->is_function               = true;
    block_fn->is_definition             = true;
    block_fn->is_static                 = true;
    block_fn->is_block                  = true;
    obj_fn_mut(vm, block_fn)->parent_fn = outer_fn;
    block_fn->is_nested =
        true; // Treat blocks like nested functions for codegen
    obj_fn_mut(vm, block_fn)->nesting_depth =
        outer_fn ? obj_fn(outer_fn)->nesting_depth + 1 : 1;
    // Store parent's locals snapshot before entering our own scope so nested
    // blocks can walk the ancestry chain during transitive capture collection.
    obj_blk_mut(vm, block_fn)->block_outer_locals = saved_locals;
    // return type inferred from the body below when not written
    // explicitly, matching clang's block-literal inference.
    block_fn->block_return_ty_pending = !return_ty_explicit;

    // Set up block function context
    vm->compiler.current_fn = block_fn;
    vm->compiler.locals     = NULL;
    claim_param_attrs(vm, block_fn, block_func_ty);
    run_param_custom_attrs(vm, block_fn, block_func_ty);
    region_function(vm, block_fn, block_func_ty, start);
    // blocks get their own pending __builtin_object_size query list,
    // resolved against block_fn->body below — otherwise a query on a
    // block-local malloc-tracked pointer would be poison-scanned against the
    // *enclosing* function's body, which never mentions the block-local var,
    // and could wrongly resolve to the allocation size.
    struct ObjSizeQuery *saved_objsize_queries = vm->compiler.objsize_queries;
    vm->compiler.objsize_queries               = NULL;

    enter_scope(vm);
    vm->compiler.scope->holds_params = true;

    // new_lvar prepends, so the last parameter is added first.
    create_param_lvars(vm, params, true);

    // Add __static_link LAST so it ends up FIRST in the list (receives A0)
    new_lvar(vm, "__static_link", 13, pointer_to(vm, ty_void));

    obj_fn_mut(vm, block_fn)->params = vm->compiler.locals;
    obj_fn_mut(vm, block_fn)->alloca_bottom =
        new_lvar(vm, "__alloca_size__", 15, pointer_to(vm, ty_char));
    Node *vla_inits = param_vla_init_stmts(vm, obj_fn(block_fn)->params);

    // Now parse the block body - params are visible in scope
    tok                              = skip(vm, tok, "{");
    obj_fn_mut(vm, block_fn)->body   = compound_stmt(vm, &tok, tok, NULL);
    prepend_stmts(obj_fn(block_fn)->body, vla_inits);
    obj_fn_mut(vm, block_fn)->locals = vm->compiler.locals;

    leave_scope(vm);
    resolve_objsize_queries(vm, obj_fn(block_fn)->body);
    mark_addr_escapes(obj_fn(block_fn)->body, block_fn);

    // infer the block's return type from its own `return` statements
    // when it wasn't written explicitly. The VM never needed this -- a
    // block's result always comes back through REG_A0/FREG_A0 regardless of
    // the declared type -- but the native serializer needs a real,
    // non-placeholder return type to spell out the lifted function's
    // signature. stmt()'s "return" handling (see block_infer_pending there)
    // deliberately skipped the mismatch warning and the implicit-cast
    // insertion while this was still pending; both are done here instead,
    // now that the real type is known.
    if (block_fn->block_return_ty_pending) {
        Node **rets     = NULL;
        int    num_rets = 0, rets_cap = 0;
        collect_block_returns(vm, obj_fn(block_fn)->body, &rets, &num_rets,
                              &rets_cap);

        Type *inferred = ty_void;
        for (int i = 0; i < num_rets; i++) {
            if (rets[i]->lhs) {
                cc_reject_dependent(vm, rets[i]->lhs);
                inferred = rets[i]->lhs->ty;
                if ((inferred->kind == TY_ARRAY && !inferred->is_vector) ||
                    inferred->kind == TY_VLA)
                    inferred = pointer_to(vm, rets[i]->lhs->kind == ND_VAR &&
                                                  rets[i]->lhs->var->is_string_literal
                                                  ? unqualified(vm, inferred->base)
                                                  : inferred->base);
                else
                    inferred = atomic_value_type(vm, inferred);
                // The bounds of what is returned may name the block's locals.
                if (type_attrs(inferred)->custom_attrs) {
                    inferred = copy_type(vm, inferred);
                    type_attrs_mut(vm, inferred)->custom_attrs = NULL;
                }
                break;
            }
        }

        return_ty                = inferred;
        block_func_ty->return_ty = inferred;

        if (inferred->kind != TY_STRUCT && inferred->kind != TY_UNION &&
            !inferred->is_vector) {
            for (int i = 0; i < num_rets; i++)
                if (rets[i]->lhs)
                    rets[i]->lhs = new_cast(vm, rets[i]->lhs, inferred);
        }
        block_fn->block_return_ty_pending = false;
    }

    // Collect captured variables from the parsed body.
    // Walk all ancestor scopes so that variables from grandparent+ scopes are
    // captured transitively (inner block gets x from outer block's descriptor).
    Obj **captures     = NULL;
    int   num_captures = 0, cap_capacity = 0;

    // Level 0: immediate parent's locals.: uses
    // collect_captures_for_fn_body rather than a bare collect_captures_in_node
    // so a variable referenced only inside a nested function defined directly
    // in this block's own body (compound_stmt() never appends an AST node for
    // one, so a plain node walk from block_fn->body alone could never reach
    // it) is still registered as one of this block's own captures.
    if (saved_locals)
        collect_captures_for_fn_body(vm, block_fn, saved_locals, &captures,
                                     &num_captures, &cap_capacity);
    // Levels 1+: walk the ancestor chain via block_outer_locals snapshots.
    // keyed off is_nested rather than is_block deliberately -- a
    // block literal defined inside a *genuine* nested function must still
    // climb past it to reach a variable owned by that function's own
    // ancestor (parse_decl.c now records block_outer_locals for nested
    // functions too, mirroring what block_literal() already does for
    // blocks). This is the one ancestor-walk in the compiler where
    // is_block/is_nested should NOT be narrowed to is_block alone -- unlike
    // fix, which deliberately excluded is_block from every "is this
    // genuinely nested" check it added.
    for (Obj *anc = outer_fn;
         anc && anc->is_nested && obj_blk(anc)->block_outer_locals;
         anc = obj_fn(anc)->parent_fn)
        collect_captures_for_fn_body(vm, block_fn,
                                     obj_blk(anc)->block_outer_locals,
                                     &captures, &num_captures, &cap_capacity);

    obj_blk_mut(vm, block_fn)->captures     = captures;
    obj_blk_mut(vm, block_fn)->num_captures = num_captures;
    // Descriptor offsets are computed per-block at codegen time via
    // find_capture_index so no per-Obj offset field is needed.

    // Restore outer function context
    vm->compiler.current_fn      = outer_fn;
    vm->compiler.locals          = saved_locals;
    vm->compiler.initializing_var = initialized;
    vm->compiler.objsize_queries = saved_objsize_queries;

    // Allocate descriptor storage on the enclosing function's stack frame.
    // Layout: [invoke_ptr(0) | desc_size(8) | cap0(16) |
    // cap1(cc_block_capture_offset(block_fn,1)) | ...]
    // -- capture slots are no longer a flat one-word-each array; a
    // by-value aggregate capture wider than 8 bytes gets a wider slot
    // (see cc_block_capture_offset above). Per-frame stack
    // allocation ensures each invocation gets its own descriptor, so
    // multiple calls to a function returning the same block literal are
    // independent.
    long  desc_bytes  = cc_block_desc_size(block_fn);
    Type *desc_arr_ty = array_of(vm, ty_long, (int)(desc_bytes / 8));
    Obj  *desc_var    = new_lvar(vm, "", 0, desc_arr_ty);
    align_descriptor(desc_var, block_fn);
    // pure serializer bookkeeping -- see Obj.block_desc_of.
    obj_blk_mut(vm, desc_var)->block_desc_of = block_fn;

    // Create the block literal node
    Node *node                        = new_node(vm, ND_BLOCK_LITERAL, start);
    node_misc_mut(vm, node)->block_fn = block_fn;
    node_misc_mut(vm, node)->block_captures     = captures;
    node_misc_mut(vm, node)->num_block_captures = num_captures;
    node_misc_mut(vm, node)->block_desc_var     = desc_var;

    // Block type: pointer to function type (blocks are first-class callable
    // values)
    node->ty              = block_type(vm, return_ty, params);
    node->ty->is_variadic = block_func_ty->is_variadic;

    *rest                 = tok;
    return node;
}
