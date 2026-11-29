/*
 CCCC: Comprehensiev C Compensation Compiler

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

// A function template named without a call: the target function pointer type
// deduces its instance.

#include "parse_internal.h"

static void bare_template_error(VirtualMachine *vm, Token *tok) {
    error_tok(vm, tok,
              "'%.*s' is a template; instantiate it as '%.*s<args>' or "
              "'@inst(args) %.*s'",
              tok->len, tok->loc, tok->len, tok->loc, tok->len, tok->loc);
}

Node *cc_overload_take_address(VirtualMachine *vm, Node *ph, Type *target) {
    Template *t =
        vm->compiler.saw_templates ? cc_find_template(vm, ph->tok) : NULL;
    if (!t || t->kind != TMPL_FUNC || target->kind != TY_PTR ||
        target->base->kind != TY_FUNC)
        bare_template_error(vm, ph->tok);
    TemplateCall *tc =
        cc_template_target_candidate(vm, t, target->base, ph->tok);
    if (!tc)
        error_tok(vm, ph->tok,
                  "no instance of function template '%s' matches the target "
                  "type",
                  get_ident(vm, ph->tok));
    Obj *fn = cc_template_call_instantiate(vm, tc, ph->tok)->fn;
    if (!is_compatible(fn->ty, target->base))
        error_tok(vm, ph->tok,
                  "no instance of function template '%s' matches the target "
                  "type",
                  get_ident(vm, ph->tok));
    mark_function_referenced(vm, fn);
    fn->is_used = true;
    if (type_attrs(fn->ty)->attr_error_msg && vm->compiler.dead_code_depth == 0)
        error_tok(vm, ph->tok, "%s", type_attrs(fn->ty)->attr_error_msg);
    if (fn->is_deprecated)
        warn_deprecated_use(vm, ph->tok, obj_display_name(fn),
                            obj_attr(fn)->deprecated_msg);
    return new_var_node(vm, fn, ph->tok);
}

// `expr` converted to `target`: a bare template name becomes the instance
// `target` selects, anything else is returned as it is.
Node *cc_overload_convert(VirtualMachine *vm, Node *expr, Type *target) {
    if (expr && expr->kind == ND_OVERLOAD)
        return cc_overload_take_address(vm, expr, target);
    return expr;
}

// A bare template name used where no target type selects an instance.
void cc_overload_reject(VirtualMachine *vm, Node *expr) {
    if (expr && expr->kind == ND_OVERLOAD && !vm->compiler.in_type_lookahead)
        bare_template_error(vm, expr->tok);
}
