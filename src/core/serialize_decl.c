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

// Serialization: declarations -- va_list shim detection, function
// signatures and bodies, global variables and their initializer
// bytes/relocations, alignas.
#include "./serialize_internal.h"
#include "serialize_internal.h"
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

// does `ty` name CCCC's own struct va_list (include/stdarg.h
// reg_ptr/stack_ptr/reg_count/__reserved)? Matched structurally (member
// names/kinds), not by typedef spelling -- a user's own `typedef va_list
// mylist;` still forwards through this the same way a bare `va_list`
// parameter does, where a name-based match would silently miss it.
static bool member_named(Member *m, const char *name) {
    if (!m || !m->name)
        return false;
    size_t len = strlen(name);
    return m->name->len == (int)len && strncmp(m->name->loc, name, len) == 0;
}

bool type_is_cccc_va_list(Type *ty) {
    if (!ty || ty->kind != TY_STRUCT || !type_agg(ty)->members)
        return false;
    Member *m = type_agg(ty)->members;
    if (!member_named(m, "reg_ptr") || !m->ty || m->ty->kind != TY_PTR)
        return false;
    m = m->next;
    if (!m || !member_named(m, "stack_ptr") || !m->ty || m->ty->kind != TY_PTR)
        return false;
    m = m->next;
    if (!m || !member_named(m, "reg_count") || !m->ty || m->ty->kind != TY_INT)
        return false;
    m = m->next;
    if (!m || !member_named(m, "__reserved") || !m->ty ||
        m->ty->kind != TY_ARRAY)
        return false;
    return m->next == NULL;
}

// CCCC's own va_list (a plain struct, always genuinely by-value
// since) is forwarded verbatim as a function parameter's *type* under
// a native build -- the type name resolves correctly (the user's own `#include
// <stdarg.h>` is replayed and picks up the real host header), but the real
// host's own va_list has different by-value semantics depending on host:
// macOS's is a bare `char *` (an ordinary scalar, genuinely by-value,
// matching the VM), while glibc's is `typedef struct __va_list_tag
// va_list[1]` -- an array type, which decays to a pointer in parameter
// position (C17 6.7.6.3p7), aliasing the caller's own va_list. A callee
// that does `va_arg(ap, T)` on such a parameter silently advances the
// *caller's* va_list on glibc, never on macOS or on the VM -- the same
// program gives two different answers depending on backend, no build
// failure, no diagnostic.
//
// Fixed with a callee-side va_copy shim rather than either alternative
// considered: (a) making CCCC's own va_list an array-of-one-struct on
// Linux specifically, to alias like glibc's -- a real, platform-divergent
// change to the VM's own variadic ABI for no benefit, since the VM's
// current by-value semantics are the parity target (this batch's own
// scope: native must match the VM, not match a native gcc build of the
// same source); or (b) diagnosing/rejecting a va_list parameter under
// a native build on Linux -- the batch's own policy reserves rejection for "no
// cheap translation available", which isn't true here.
//
// The shim changes only the emitted parameter's *name*, never the
// function's type, so address-taken calls and calls through function
// pointers are unaffected (a pointer-parameter rewrite would need
// call-site changes and would break those). It's applied uniformly on
// every host (no #ifdef __linux__): `va_copy` of a scalar `char *` on
// Darwin is a trivial, harmless copy.
//
// Deliberately does NOT touch the parameter's own Obj (no rename, no new
// state) -- only the *printed* name in the signature differs from what the
// body's own ND_VAR references print (both read the same Obj->name). Only
// applied when fn->body is set: a bodiless prototype has no body to inject
// the shim into, and C doesn't require declaration/definition parameter
// names to match anyway, so a plain `va_list ap` prototype (unmodified) and
// a shimmed `va_list __cccc_va_param_ap` definition for the same function
// are both legal, compatible declarations of the same function type.
//
// Residual this shim alone doesn't close, fixed separately by: host
// libc `v*`-family consumers (vprintf/vsnprintf/vfprintf/vsscanf/vsyslog/
// ...) are the *host's own* functions, with no callee prologue of ours to
// inject this shim into. See the ND_FUNCALL case above (the
// has_va_list_arg / va_fwd_names block) for the call-site fix: any call
// passing a va_list-typed argument gets its own va_copy'd statement
// expression there instead, which covers this case too (and, since it's
// not narrowed to bodiless callees, indirect calls through a function
// pointer as well). See docs/stdlib.md's <stdarg.h> row for the full
// writeup.
static const char *va_list_shim_param_name(char *buf, size_t bufsz,
                                           const char *orig) {
    snprintf(buf, bufsz, "__cccc_va_param_%s", orig ? orig : "ap");
    return buf;
}

static const char *knr_param_shim_name(char *buf, size_t bufsz,
                                       const char *orig) {
    snprintf(buf, bufsz, "__cccc_knr_param_%s", orig);
    return buf;
}

// gcc's copy of an over-aligned by-value argument is only 16-aligned, so the
// definition takes it under a shim name and copies it to an aligned local.
static const char *aligned_param_shim_name(char *buf, size_t bufsz,
                                           const char *orig) {
    snprintf(buf, bufsz, "__cccc_aligned_param_%s", orig);
    return buf;
}

// An aligned(N) parameter next to one whose type names a parameter, as in
// `int (*a)[n]`, keeps its name, and so the attribute. gcc refuses that.
static bool param_keeps_aligned(const Obj *fn, const Obj *param) {
    if (!obj_fn(fn)->body || !param->align_set || !fn->ty)
        return false;
    for (Type *p = fn->ty->params; p; p = p->next)
        if (type_has_proto_vla(p))
            return true;
    return false;
}

static bool param_needs_aligned_copy(const Obj *fn, const Obj *param) {
    return obj_fn(fn)->body && param->name &&
           (param->ty->align > 16 || param->align_set) &&
           !param_keeps_aligned(fn, param) &&
           !param->vla_extent_impure && !type_is_cccc_va_list(param->ty);
}

// __CCCC_ASM_PREFIX__ supplies the platform's symbol prefix (see
// serialize_asm_prefix_preamble). `__asm__`, which strict -std= modes keep.
void serialize_asm_label(FILE *f, Obj *obj) {
    if (obj_attr(obj)->asm_label)
        fprintf(f, " __asm__(__CCCC_ASM_PREFIX__ \"%s\")",
                obj_attr(obj)->asm_label);
}

// The visibility of the region (`#pragma GCC visibility push`) the object was
// first declared in, unless it names its own.
static void serialize_pragma_visibility(FILE *f, Obj *obj) {
    int kind = obj_attr(obj)->pragma_visibility;
    if (!kind || obj->is_static || obj->is_local)
        return;
    for (const OpaqueAttr *o = obj_attr(obj)->opaque; o; o = o->next)
        if (strstr(o->text, "visibility"))
            return;
    fprintf(f, "__attribute__((visibility(\"%s\"))) ",
            cccc_visibility_name(kind));
}

void serialize_opaque_attrs(FILE *f, Obj *obj) {
    for (const OpaqueAttr *o = obj_attr(obj)->opaque; o; o = o->next)
        fprintf(f, "%s ", o->text);
    serialize_pragma_visibility(f, obj);
}

// __attribute__((constructor[(N)])) / destructor, or the __CCCC_CTOR[_P(N)] /
// __CCCC_DTOR macro standing in for it when the program is dispatched.
static void serialize_init_attr(FILE *f, SerializeContext *ctx,
                                const char *attr, const char *macro, int prio) {
    if (ctx->init_dispatch && prio == CCCC_NO_INIT_PRIORITY)
        fprintf(f, "%s ", macro);
    else if (ctx->init_dispatch)
        fprintf(f, "%s_P(%d) ", macro, prio);
    else if (prio == CCCC_NO_INIT_PRIORITY)
        fprintf(f, "__attribute__((%s)) ", attr);
    else
        fprintf(f, "__attribute__((%s(%d))) ", attr, prio);
}

// (RESOLVED): a struct/union-by-value parameter's type used to be
// mis-serialized here as "struct <param-name>" instead of its real tag --
// e.g. `int helper(struct Point q)` emitted "struct q" in the generated
// native C, which clang then rejected as an incomplete/undeclared type. The
// serializer was innocent: the real bug was in struct_union_decl/
// struct_decl/union_decl (src/parse.c) re-running install_tag_definition()
// on a bare *reference* to an already-defined tag; a reference now installs
// nothing and a definition installs via ty->struct_tag.
void serialize_function_signature(FILE *f, SerializeContext *ctx, Obj *fn,
                                  bool with_asm_label) {
    // an asm("symbol")-labeled block-scope declaration (`Put
    // local_puts asm("puts");`) aliases an *external* symbol -- internal
    // linkage on the declaration is meaningless for it and, since the
    // symbol is never defined under the local name, actively wrong (the
    // native compiler emits an internal-linkage reference nothing ever
    // defines, and the link fails). Originally worked around here by
    // suppressing `static` whenever an asm label was present despite
    // fn->is_static being forced true regardless; parse_decl.c now
    // only forces is_static on a nested/block-scope function when no asm
    // label is present, so fn->is_static alone is accurate here.


    // __attribute__((constructor[(priority)]))/((destructor[(priority)])) was
    // never lowered here at all -- under a native build the function was emitted as
    // an ordinary function nothing calls, so it simply never ran. Emitted as a
    // *prefix* attribute (not appended after the declarator the way asm_label
    // is below): GCC rejects a trailing attribute on a function *definition*
    // while clang accepts it, so a suffix form would pass on macOS and fail to
    // compile on Linux.
    if (fn->is_constructor)
        serialize_init_attr(f, ctx, "constructor", "__CCCC_CTOR",
                            obj_attr(fn)->init_priority);
    if (fn->is_destructor)
        serialize_init_attr(f, ctx, "destructor", "__CCCC_DTOR",
                            obj_attr(fn)->init_priority);

    // A nested function reads its parent's locals through the chain pointer it
    // is lifted with, which the host's `const` and `pure` do not allow for.
    if (!obj_fn(fn)->parent_fn) {
        if (fn->is_func_const)
            fprintf(f, "__attribute__((__const__)) ");
        else if (fn->is_pure)
            fprintf(f, "__attribute__((__pure__)) ");
    }
    if (fn->ty->is_malloc)
        fprintf(f, "__attribute__((__malloc__)) ");
    if (fn->align > 1)
        fprintf(f, "__attribute__((__aligned__(%d))) ", fn->align);
    serialize_opaque_attrs(f, fn);

    if (fn->is_static)
        fprintf(f, "static ");
    else if (fn->is_gnu_inline && !gnu_inline_needs_body(fn))
        fprintf(f, "extern __inline __attribute__((__gnu_inline__)) ");

    // a function returning a function pointer (`int (*f(void))(int,
    // int)`) can't be spelled as "<return-type> <name>(<params>)" -- the
    // return type's own declarator has to wrap around the whole
    // "name(params)" unit, the same way TY_ARRAY/TY_PTR recurse in
    // serialize_type_decl. Render "name(params)[ asm("label")]" into a
    // buffer first, then hand it to serialize_type_decl as the declarator
    // name so a pointer/function return type nests correctly.
    char  *decl   = NULL;
    size_t declsz = 0;
    FILE  *df     = open_memstream(&decl, &declsz);
    // a bodiless declaration whose own token traces back to real
    // source text (not comptime-synthesized -- see the is_macro_generated
    // exclusion just below) is the ONLY emission site for its own
    // signature, unlike a defined function's matching prototype+definition
    // pair, which both print from fn->params and so can never disagree
    // with each other. That makes it safe to parenthesize just this
    // declarator: `(name)(params)` defeats a host function-like macro of
    // the same name (macOS's own getc_unlocked/putchar_unlocked family,
    // and the _FORTIFY_SOURCE snprintf/sprintf/vsnprintf ->
    // __builtin___*_chk rewrite) without giving up the prototype -- see
    // docs/headers.md's auto-captured-includes section. A definition's own
    // declarator is never parenthesized: GCC/clang both reject `(name)
    // (params) { ... }` as a function *definition* the same way they
    // reject a trailing asm-label on one (see with_asm_label's own comment
    // just below). is_macro_generated is excluded: a comptime-synthesized
    // declaration (MakeFunction()/PublishNode(), reflection.c) has no
    // corresponding real host declaration to ever collide with -- there is
    // nothing for the parens to defend against -- and own template
    // label plumbing plus this file's macro-generated-function test
    // coverage both assert an exact, unparenthesized spelling.
    if (!obj_fn(fn)->body && !fn->is_macro_generated)
        fprintf(df, "(%s)(", fn->name);
    else
        fprintf(df, "%s(", fn->name);

    bool first = true;
    ctx->proto_depth++;
    if (obj_fn(fn)->params) {
        Type *def_ty      = obj_attr(fn)->def_ty ? obj_attr(fn)->def_ty : fn->ty;
        Type *proto_param = def_ty ? def_ty->params : NULL;
        Type *call_param  = fn->ty ? fn->ty->params : NULL;
        for (Obj *param = obj_fn(fn)->params; param; param = param->next,
                 proto_param = proto_param ? proto_param->next : NULL,
                 call_param  = call_param ? call_param->next : NULL) {
            if (!first)
                fprintf(df, ", ");
            first = false;
            Type *knr_passed =
                knr_param_passed_type(fn, def_ty, param, call_param);
            if (knr_passed) {
                char shimbuf[64];
                serialize_type_decl(
                    df, ctx, knr_passed,
                    obj_fn(fn)->body ? knr_param_shim_name(
                                           shimbuf, sizeof shimbuf, param->name)
                                     : param->name);
                continue;
            }
            // An extent with side effects is evaluated once, in the body
            // (serialize_stmt declares the real parameter there), so the
            // host does not run it again for the declarator.
            if (param->vla_extent_impure) {
                fprintf(df, "void *__cccc_p_%s", param->name);
                continue;
            }
            // A length naming an earlier parameter is spelled from the
            // prototype's own type: by name in a definition, `*` elsewhere.
            if (proto_param && type_has_proto_vla(proto_param) &&
                proto_param->param_name && param->name &&
                proto_param->param_name->len == (int)strlen(param->name) &&
                !strncmp(proto_param->param_name->loc, param->name,
                         proto_param->param_name->len)) {
                ctx->name_proto_params = obj_fn(fn)->body && !with_asm_label;
                serialize_type_decl(df, ctx, proto_param, param->name);
                ctx->name_proto_params = false;
                if (param_keeps_aligned(fn, param))
                    fprintf(df, " __attribute__((aligned(%d)))", param->align);
                continue;
            }
            // only when this signature is for a body-having
            // definition (see va_list_shim_param_name's own comment) --
            // fn->body's own local-decl emission (serialize_function)
            // injects the matching `va_list <param->name>; va_copy(...)`
            // shim right after this signature is printed.
            if (obj_fn(fn)->body && type_is_cccc_va_list(param->ty)) {
                char shimbuf[64];
                serialize_type_decl(df, ctx, param->ty,
                                    va_list_shim_param_name(
                                        shimbuf, sizeof shimbuf, param->name));
            } else if (param_needs_aligned_copy(fn, param)) {
                char shimbuf[64];
                serialize_type_decl(df, ctx, param->ty,
                                    aligned_param_shim_name(
                                        shimbuf, sizeof shimbuf, param->name));
            } else {
                serialize_type_decl(df, ctx, param->ty, param->name);
                if (param_keeps_aligned(fn, param))
                    fprintf(df, " __attribute__((aligned(%d)))", param->align);
            }
        }
    } else if (fn->ty) {
        // a bodiless declaration (e.g. `int abs(int x);`) never runs
        // the body-parsing path that populates fn->params (the Obj-based
        // parameter list created for stack-slot allocation) -- only
        // fn->ty->params (the Type-based prototype list) exists. Fall back
        // to it so such a declaration serializes its real parameter types
        // instead of degrading to "()"/"(void)".
        int anon = 0;
        for (Type *param = fn->ty->params; param; param = param->next) {
            if (!first)
                fprintf(df, ", ");
            first = false;
            char buf[64];
            if (param->param_name) {
                int len = param->param_name->len;
                if (len > (int)sizeof(buf) - 1)
                    len = (int)sizeof(buf) - 1;
                memcpy(buf, param->param_name->loc, len);
                buf[len] = '\0';
            } else {
                snprintf(buf, sizeof buf, "__a%d", anon++);
            }
            // a from_include pointer typedef (e.g. nl_types.h's
            // real `nl_catd`) must be spelled by its alias here too, not
            // decomposed to its underlying pointer type -- see
            // serialize_aliased_ptr_type_decl's own comment.
            if (!serialize_aliased_ptr_type_decl(df, ctx, param, buf))
                serialize_type_decl(df, ctx, param, buf);
        }
    }

    ctx->proto_depth--;

    if (fn->ty && fn->ty->is_unprototyped) {
        // `()` stays empty: `(void)` rejects arguments, `(...)` is not ISO C.
    } else if (fn->ty && fn->ty->is_variadic && !first) {
        fprintf(df, ", ...");
    } else if (first && fn->ty && fn->ty->is_variadic) {
        fprintf(df, "..."); // C23 `f(...)`
    } else if (first) {
        fprintf(df, "void");
    }
    fprintf(df, ")");

    // Only a declaration takes a label: gcc and clang reject one on a
    // definition, whose prototype is always printed first.
    if (with_asm_label)
        serialize_asm_label(df, fn);

    fclose(df);
    Type *ret_ty = (fn->ty && fn->ty->return_ty) ? fn->ty->return_ty : ty_int;
    // same alias-preservation rule as the parameter loop above,
    // applied to the return type -- only reachable for a bodiless
    // declaration (same reasoning as the parenthesized declarator above:
    // a defined function's return type is never a decomposition risk,
    // since both its emission sites print the identical fn->ty).
    if (obj_fn(fn)->body ||
        !serialize_aliased_ptr_type_decl(f, ctx, ret_ty, decl ? decl : ""))
        serialize_type_decl(f, ctx, ret_ty, decl ? decl : "");
    free(decl);
}

// forward declaration -- serialize_function (immediately below)
// needs to print a deferred static's own initializer inside the owning
// function's body, but serialize_init_bytes() isn't defined until further
// down this file (it recurses through serialize_reloc_init(), which itself
// needs find_label_owner() just below). Mirrors the existing forward
// declaration ahead of serialize_reloc_init()'s own definition.
static void serialize_init_bytes(FILE *f, VirtualMachine *vm,
                                 SerializeContext *ctx, Obj *var, Type *ty,
                                 int offset);

// look up a label by the same pointer-identity key a Relocation's
// own label field uses (a per-VM char** identity, see own comment
// on serialize_reloc_init() below) -- kept here since the forward
// declaration above is otherwise unused code motion; unrelated to it.
// `*rel->label` carries (see LabelOwner's own comment). NULL if `name`
// doesn't match any label collect_deferred_static_labels() found -- the
// ordinary case for every relocation target that resolves to a real Obj.
const LabelOwner *find_label_owner(SerializeContext *ctx, const char *name) {
    for (int i = 0; i < ctx->label_owners_len; i++)
        if (ctx->label_owners[i].unique_label == name)
            return &ctx->label_owners[i];
    return NULL;
}

// true iff `var` was deferred into its owning function's own body by
// collect_deferred_static_labels -- serialize_global_var and
// forward-declaration passes (both above and below this point in the file)
// must all skip it, since it has no file-scope declaration to forward-
// declare or definition to emit at all.
bool var_is_deferred_label_static(SerializeContext *ctx, Obj *var) {
    for (int i = 0; i < ctx->deferred_label_statics_len; i++)
        if (ctx->deferred_label_statics[i].var == var)
            return true;
    return false;
}

// does this type, or anything reachable down its aggregate spine
// (array -> array -> ... -> element), carry a qualifier? A multi-dimensional
// `const int a[2][3]` spells const on the innermost element, arbitrarily
// far down.
static bool aggregate_spine_is_qualified(Type *ty) {
    while (ty) {
        if (ty->is_const)
            return true;
        if (ty->kind != TY_ARRAY && ty->kind != TY_VLA)
            return false;
        ty = ty->base;
    }
    return false;
}

// a hoisted local's declarator must not carry any qualifier the
// split declaration/assignment scheme can't honour. already strips a
// scalar's top-level `const` (the declaration is hoisted, the initializer
// became an assignment in the body below). Aggregate locals need one more
// step: for `const int arr[3]` (or a const-element VLA) C spells the
// qualifier on the *element* type, so is_const lives on ty->base -- one
// level further down than arm looked -- and the per-element
// initializer assignments (`*(const int *)((char *)arr + i) = v`) would
// still store into a genuinely-qualified object, which every host compiler
// rejects ("read-only variable is not assignable"). Copy the type chain,
// clearing is_const on the aggregate itself and recursively down its array
// bases only; a pointer local's pointee qualifier (`const char *p`)
// is deliberately left alone, same as. Returns ty untouched when
// there is nothing to strip.
Type *hoist_mutable_type(VirtualMachine *vm, Type *ty) {
    if (!ty)
        return ty;
    bool agg = ty->kind == TY_ARRAY || ty->kind == TY_VLA;
    if (!aggregate_spine_is_qualified(ty))
        return ty;
    Type *cpy     = copy_type(vm, ty);
    cpy->is_const = false;
    cpy->origin   = NULL;
    // Found by its shape alone, a struct could get another typedef's name.
    if (ty->kind == TY_STRUCT || ty->kind == TY_UNION || ty->kind == TY_ENUM) {
        Type *plain = ty->origin;
        while (plain && plain->is_const)
            plain = plain->origin;
        cpy->origin = plain;
    }
    if (agg)
        cpy->base = hoist_mutable_type(vm, cpy->base);
    return cpy;
}

// A local's declarator with no initializer, as serialize_function's hoist
// prints it (also used for a cleanup var declared in place).
void serialize_hoisted_local_decl(FILE *f, VirtualMachine *vm,
                                  SerializeContext *ctx, Obj *var) {
    // serialize_function hoists every local to a flat
    // declaration here, with any initializer lowered to a separate
    // assignment statement in the body below (const-qualified or
    // not -- the split itself is unconditional). A `const`-typed
    // local (`const long long max_spins = 2000000;`) would
    // therefore emit as `const long long max_spins;` here and
    // `max_spins = 2000000;` in the body -- an assignment to a
    // const object, which real C rejects outright even though the
    // VM (which never actually re-derives or enforces this split)
    // has no problem with the original, un-hoisted source. Strip
    // only the *top-level* const on the hoisted declarator; a
    // pointer-level const on the pointee (`const char *p`) lives on
    // the base type, one step down `var->ty->base`, and is
    // untouched by this.
    // a hoisted local has no byte-image initializer here
    // any initializer was already split into a separate assignment
    // statement in the body (see own comment just above)
    // -- so re-materializing a host-owned sizeof/_Alignof array
    // dimension can't disagree with anything else emitted for this
    // object. See SerializeContext.allow_layout_dims's own comment.
    ctx->allow_layout_dims = true;
    // see serialize_alignas_if_needed's own comment.
    serialize_alignas_if_needed(f, var);
    // strip the top-level const on the hoisted declarator;
    // and any qualifier spelled on an aggregate's *element*
    // type (`const int a[3]`, arbitrarily deep for multi-dimensional
    // arrays) -- see hoist_mutable_type(), which returns the type
    // untouched when there is nothing to strip. A pointer-level
    // const on a pointee (`const char *p`) is untouched by both.
    // serialize_local_var_type_decl, not the plain
    // serialize_type_decl every other declarator site in this file
    // uses -- see its own comment for why the alias-preserving
    // check it adds is confined to exactly this one call site.
    serialize_local_var_type_decl(f, ctx, hoist_mutable_type(vm, var->ty),
                                  var->name);
    ctx->allow_layout_dims = false;
}

// lazily populate ctx->global_names (name -> Obj*) from
// vm->compiler.globals. A plain serialize_find_global() linear scan here
// would be O(locals x globals x functions) across a whole program -- the
// perf wall work made a point of keeping whole-program-scale work off
// this path, hence the one-time HashMap build instead.
void ensure_global_name_index(VirtualMachine *vm, SerializeContext *ctx) {
    if (ctx->built_global_names)
        return;
    ctx->built_global_names = true;
    for (Obj *g = vm->compiler.globals; g; g = g->next)
        hashmap_put(&ctx->global_names, g->name, g);
}

// lazily populate ctx->file_typedef_names (name -> 1) from every
// file-scope (owner_fn == NULL) entry of ctx->typedefs. A function-local
// typedef (owner_fn == fn) is a short per-function scan instead -- it is
// already re-emitted per owning function by serialize_type_defs_for_owner()
// and there are normally few of them, so a whole-program index buys nothing
// there.
// How many locals and parameters of a function have each name.
static int count_local_name(HashMap *names, const char *name, int change) {
    intptr_t n = (intptr_t)hashmap_get(names, name) + change;
    if (change)
        hashmap_put(names, name, (void *)n);
    return (int)n;
}

static void ensure_file_typedef_name_index(SerializeContext *ctx) {
    if (ctx->built_file_typedef_names)
        return;
    ctx->built_file_typedef_names = true;
    for (int i = 0; i < ctx->typedefs_len; i++)
        if (!ctx->typedefs[i].owner_fn)
            hashmap_put(&ctx->file_typedef_names, ctx->typedefs[i].name,
                        (void *)1);
}

// visitor for serialize_ast_walk collecting every non-local Obj
// (global, or FFI/libc-declared function/variable -- ND_FUNCALL's callee is
// an ordinary ND_VAR, serialize_expr.c's ND_FUNCALL case reads it the same
// way) an ND_VAR node in this function's body actually names -- used to
// gate the hoisted-local rename below on the global actually being
// referenced, so a program with no collision emits byte-identical output.
// serialize_ast_walk() already dedups by Node* identity; a duplicate Obj*
// from two distinct ND_VAR nodes naming the same global is harmless here
// (the caller only does a linear name-match scan), so this deliberately
// doesn't also dedup by Obj*.
typedef struct {
    Obj **refs;
    int   len;
    int   cap;
} ReferencedGlobals;

static void collect_referenced_globals(Node *n, void *vctx) {
    if (n->kind != ND_VAR || !n->var || n->var->is_local)
        return;
    ReferencedGlobals *rg = vctx;
    if (rg->len == rg->cap) {
        rg->cap  = rg->cap ? rg->cap * 2 : 8;
        rg->refs = realloc(rg->refs, rg->cap * sizeof(*rg->refs));
    }
    rg->refs[rg->len++] = n->var;
}

static bool hides_typedef(SerializeContext *ctx, Obj *fn, const char *name) {
    ensure_file_typedef_name_index(ctx);
    if (hashmap_get(&ctx->file_typedef_names, name))
        return true;
    for (int i = 0; i < ctx->typedefs_len; i++)
        if (ctx->typedefs[i].owner_fn == fn &&
            strcmp(ctx->typedefs[i].name, name) == 0)
            return true;
    return false;
}

static void rename_param(VirtualMachine *vm, SerializeContext *ctx,
                         Obj *param) {
    param->name = arena_format(vm, "%s__cccc_%d", param->name,
                               ctx->anon_local_counter++);
}

// `int f(int z) { { extern int z; return z; } }`: a parameter that hides a
// global the body uses, or a typedef the printed casts may name, gets another
// name before the signature is printed.
static void rename_hiding_params(VirtualMachine *vm, SerializeContext *ctx,
                                 Obj *fn) {
    ReferencedGlobals used       = {0};
    bool              used_built = false;
    ensure_global_name_index(vm, ctx);
    for (Obj *param = obj_fn(fn)->params; param; param = param->next) {
        if (!param->name || !param->name[0])
            continue;
        if (hides_typedef(ctx, fn, param->name)) {
            rename_param(vm, ctx, param);
            continue;
        }
        if (!hashmap_get(&ctx->global_names, param->name))
            continue;
        if (!used_built)
            serialize_ast_walk(obj_fn(fn)->body, collect_referenced_globals,
                               &used);
        used_built = true;
        for (int i = 0; i < used.len; i++)
            if (!strcmp(used.refs[i]->name, param->name)) {
                rename_param(vm, ctx, param);
                break;
            }
    }
    free(used.refs);
}

// Serialize a function
static void serialize_var_definition(FILE *f, VirtualMachine *vm,
                                     SerializeContext *ctx, Obj *var,
                                     bool force_static);

void serialize_function(FILE *f, VirtualMachine *vm, SerializeContext *ctx,
                        Obj *fn) {
    if (!fn->is_function)
        return;

    // Skip pragma macro functions (they were consumed)
    // Skip non-definitions
    if (!fn->is_definition && !obj_fn(fn)->body)
        return;

    if (obj_fn(fn)->body)
        rename_hiding_params(vm, ctx, fn);
    serialize_misaligned_atomics(f, vm, ctx, fn);
    serialize_cleanup_guards(f, vm, ctx, fn);

    // suppress the asm-label on a body-having signature -- see
    // serialize_function_signature's own comment. The "prototypes before
    // bodies" pass (serialize_program.c) already emitted a labeled,
    // bodyless declaration for this function ahead of here.
    // `#pragma STDC` in force where it was defined: set around the body, and
    // put back after it, since the functions are not printed in source order.
    unsigned char stdc = obj_fn(fn)->body ? obj_attr(fn)->stdc : 0;
    for (int k = 0; k < CCCC_STDC_COUNT; k++)
        if (cccc_stdc_get(stdc, k))
            fprintf(f, "_Pragma(\"STDC %s %s\")\n", cccc_stdc_name(k),
                    cccc_stdc_get(stdc, k) == CCCC_STDC_ON ? "ON" : "OFF");

    serialize_line_marker(f, vm, fn->tok);
    serialize_function_signature(f, ctx, fn, /*with_asm_label=*/!obj_fn(fn)->body);

    if (obj_fn(fn)->body) {
        // rename duplicate labels a hygienic Quote template left in
        // this body so the emitted C has no repeated label in one function.
        serialize_dedupe_function_labels(vm, obj_fn(fn)->body);
        serialize_collect_outer_jumps(ctx, obj_fn(fn)->body);

        fprintf(f, " {\n");
        Obj *saved_fn   = ctx->current_fn;
        ctx->current_fn = fn;

        // Function-local typedefs/tags are emitted at the top of the function,
        // matching the serializer's existing local declaration hoisting.
        serialize_type_defs_for_owner(f, ctx, fn);

        // for each va_list parameter, pair the shim-named parameter
        // serialize_function_signature() just printed (see its own comment
        // and va_list_shim_param_name()) with a genuinely independent local
        // under the *original* parameter name, initialized via va_copy.
        // Every ND_VAR reference inside the body still reads Obj->name
        // (unchanged, still the original name) and now resolves to this
        // local instead of the parameter -- restoring the VM's own
        // by-value va_list semantics under a native build on every host,
        // including glibc (whose real va_list is an array type that would
        // otherwise decay to a pointer in parameter position and alias the
        // caller's va_list, C17 6.7.6.3p7). va_end is deliberately not
        // called on the shim copy: verified directly (both the macOS SDK
        // and, via the cccc-linux-amd64/cccc-linux-arm64 containers, real
        // glibc) that va_end expands to nothing observable for either
        // va_list representation (a no-op on Darwin's, a no-op on glibc's
        // struct-tag array), so skipping it costs nothing and avoids
        // needing to track an extra cleanup point for a function that may
        // return from multiple places.
        for (Obj *param = obj_fn(fn)->params; param; param = param->next) {
            if (!type_is_cccc_va_list(param->ty))
                continue;
            char shimbuf[64];
            va_list_shim_param_name(shimbuf, sizeof shimbuf, param->name);
            fprintf(f, "    va_list %s; va_copy(%s, %s);\n", param->name,
                    param->name, shimbuf);
        }

        // A K&R parameter taken at its promoted type (see
        // knr_param_passed_type) is narrowed back to its declared type in a
        // local of the original name.
        Type *def_ty     = obj_attr(fn)->def_ty ? obj_attr(fn)->def_ty : fn->ty;
        Type *call_param = fn->ty ? fn->ty->params : NULL;
        for (Obj *param = obj_fn(fn)->params; param; param = param->next,
                 call_param = call_param ? call_param->next : NULL) {
            if (!knr_param_passed_type(fn, def_ty, param, call_param))
                continue;
            char shimbuf[64];
            fprintf(f, "    ");
            serialize_alignas_if_needed(f, param);
            serialize_type_decl(f, ctx, param->ty, param->name);
            fprintf(f, " = %s;\n",
                    knr_param_shim_name(shimbuf, sizeof shimbuf, param->name));
        }

        call_param = fn->ty ? fn->ty->params : NULL;
        for (Obj *param = obj_fn(fn)->params; param; param = param->next,
                 call_param = call_param ? call_param->next : NULL) {
            if (!param_needs_aligned_copy(fn, param) ||
                knr_param_passed_type(fn, def_ty, param, call_param))
                continue;
            char shimbuf[64];
            fprintf(f, "    ");
            serialize_alignas_if_needed(f, param);
            serialize_type_decl(f, ctx, param->ty, param->name);
            fprintf(f, " = %s;\n",
                    aligned_param_shim_name(shimbuf, sizeof shimbuf,
                                            param->name));
        }

        // Local variable declarations
        //
        // Hoisting every local to one flat top-of-function list assumes C
        // block scoping never needs to distinguish two locals with the same
        // name -- false when a name is reused in sibling (or nested) blocks,
        // e.g. two `for (int i = ...)` loops in the same function each
        // declaring their own `int i`. Renaming on collision below
        // avoids two declarations of the same identifier in the same
        // (flattened) scope; params occupy an identifier too (they are on
        // fn->locals with is_param set, just not declared here) so they
        // seed the collision check.
        // lazily built (only if some local's name actually turns out
        // to collide with a referenced global -- the common case builds
        // nothing) list of every non-local Obj this function's body
        // references. See collect_referenced_globals()'s own comment for
        // why a duplicate entry here is harmless.
        ReferencedGlobals referenced_globals       = {0};
        bool              referenced_globals_built = false;

        HashMap local_names = {0};
        for (Obj *var = obj_fn(fn)->locals; var; var = var->next)
            if (var->name)
                count_local_name(&local_names, var->name, 1);
        for (Obj *var = obj_fn(fn)->locals; var; var = var->next) {
            // Params are never renamed here -- serialize_function_signature
            // already printed the function's signature (with each param's
            // current name) before this loop runs, so renaming a param's
            // Obj this late would desync the signature from the body. C's
            // own rules already guarantee distinct params never collide
            // with each other; only a non-param can be renamed to resolve
            // a collision against a param or another non-param.
            if (var->is_param)
                continue;

            // __static_link (block_literal, parse.c) is spliced
            // into fn->params but never marked is_param -- that flag is
            // only ever set by assign_lvar_offsets (codegen.c), which
            // -m/a native build never run. Match by list membership instead of
            // trusting the flag, so it isn't re-declared here as an
            // ordinary local (it's already a parameter, printed by
            // serialize_function_signature). codegen.c's own
            // assign_lvar_offsets (:8622-8633) does this exact membership
            // scan for the same reason.
            bool is_actual_param = false;
            for (Obj *p = obj_fn(fn)->params; p; p = p->next)
                if (p == var) {
                    is_actual_param = true;
                    break;
                }
            if (is_actual_param)
                continue;

            // buffalo: a caller-side struct-return slot (funcall,
            // parse_postfix.c) is a VM-codegen-only concept -- RETBUF
            // read it purely as a frame offset, and no ND_VAR node in the
            // serialized body ever names it (see serialize_expr.c's
            // ND_FUNCALL case, which lowers the call to plain C and never
            // mentions ret_buffer). Declaring it here just to leave it
            // unused triggers -Wunused-variable in every generated wrapper
            // around a struct-returning call. Skip before the __cccc_tmp%d
            // naming below so the counter -- and every other temp's name --
            // is unaffected by whether a given call happens to return a
            // struct.
            if (var->is_ret_buffer)
                continue;

            const char *original = var->name;
            if (var->name[0] == '\0')
                // Compiler-synthesized temporaries (e.g. from ++/--/op=
                // desugaring) have an empty name; give them one so they can
                // be declared and referenced as valid C identifiers.
                var->name =
                    arena_format(vm, "__cccc_tmp%d", ctx->anon_local_counter++);
            else if (var->name[0] == '.')
                // a local named via new_unique_name (parse_core.c)
                // -- a macro/comptime-generated compound literal or block
                // temp given the same ".L..N" dotted scheme as an anonymous
                // *global* (rename_anon_globals(), further down this file)
                // -- is not a legal C identifier either, and unlike the
                // empty-name case above was never renamed here. Deliberately
                // a distinct "__cccc_local_" prefix, not
                // rename_anon_globals()'s own "__cccc_%s_%d" scheme (which
                // draws from a *different* counter, anon_global_counter) --
                // reusing that scheme here would let a renamed global and a
                // renamed local collide on the identical spelling (e.g. both
                // landing on
                // "__cccc_anon_0", one per counter) and silently shadow each
                // other in this function's scope. Same display_name-or-
                // "anon" tag rule rename_anon_globals() uses, but sharing
                // anon_local_counter with the __cccc_tmp%d case above (whose
                // own prefix keeps it out of this collision class too).
                var->name = arena_format(
                    vm, "__cccc_local_%s_%d",
                    (var->display_name && var->display_name[0] != '.')
                        ? var->display_name
                        : "anon",
                    ctx->anon_local_counter++);

            // rename on collision against every *other* local/param
            // in the function -- not just those before it in the raw list,
            // since fn->locals is in reverse declaration order and a param
            // can sit after the body local shadowing it. Comparing against
            // the whole list (not only already-finalized entries) is still
            // sound: a later non-param entry that shares var's pre-rename
            // name simply detects the collision itself, against var's new
            // name, when its own turn comes.
            // the hoist above widens var's scope from its original
            // (possibly block-scoped) declaration to the whole function --
            // if var's name collides with a global or file-scope typedef
            // name that the *rest* of this function still legitimately
            // refers to, that reference now silently resolves to the
            // hoisted local instead. Fold both checks into the same
            // do-while as local-vs-local check above: mutating
            // var->name here is exactly as sound as it is there (every
            // reference resolves through this Obj* -- serialize_expr.c's
            // ND_VAR case prints node->var->name -- so a rename here can
            // never affect an unrelated Obj's own references), and
            // re-running the whole do-while after any rename validates the
            // new name against all three collision sources for free.
            //
            // Global collision is reference-gated (only checked once
            // ctx->global_names says the name is even in use anywhere in
            // the program, and only actually renamed if this function's
            // body still names that specific Obj outside of the local's own
            // assignment) so a program with no collision emits
            // byte-identical output. Typedef collision has no equivalently
            // cheap "is this typedef spelled again later" test, so it is
            // unconditional: a local literally named after an in-scope
            // typedef always gets the suffix, whether or not the typedef
            // name reappears.
            count_local_name(&local_names, original, -1);
            bool renamed_again;
            do {
                renamed_again = false;
                if (count_local_name(&local_names, var->name, 0) > 0) {
                    var->name     = arena_format(vm, "%s__cccc_%d", var->name,
                                                 ctx->anon_local_counter++);
                    renamed_again = true;
                    continue;
                }

                ensure_global_name_index(vm, ctx);
                if (hashmap_get(&ctx->global_names, var->name)) {
                    if (!referenced_globals_built) {
                        serialize_ast_walk(obj_fn(fn)->body, collect_referenced_globals,
                                           &referenced_globals);
                        referenced_globals_built = true;
                    }
                    for (int i = 0; i < referenced_globals.len; i++) {
                        Obj *g = referenced_globals.refs[i];
                        if (g == var || strcmp(g->name, var->name) != 0)
                            continue;
                        var->name = arena_format(vm, "%s__cccc_%d", var->name,
                                                 ctx->anon_local_counter++);
                        renamed_again = true;
                        break;
                    }
                }
                if (renamed_again)
                    continue;

                if (hides_typedef(ctx, fn, var->name)) {
                    var->name     = arena_format(vm, "%s__cccc_%d", var->name,
                                                 ctx->anon_local_counter++);
                    renamed_again = true;
                }
            } while (renamed_again);
            count_local_name(&local_names, var->name, 1);

            // a VLA's declaration can't be hoisted here -- its length
            // expression reads a variable (`int n=4; int v[n];`) that must
            // already be in scope at the point of the flattened declaration,
            // and the hoist loop runs before any of the function body has
            // been emitted. It keeps its slot in the collision-renaming
            // above (so a same-named non-VLA local elsewhere still detects
            // the collision), but the declaration itself is emitted in
            // place by the ND_EXPR_STMT case in serialize_stmt() that
            // recognizes its `ND_VLA_PTR = alloca(...)` initializer.
            if (var->ty->kind == TY_VLA)
                continue;

            // same reasoning, extended to a pointer-to-VLA
            // local (`int (*p)[n] = &v;`) -- its declarator also reads a
            // runtime variable. Only skip when we know there's an
            // initializer to anchor the in-place declaration to (see the
            // ND_EXPR_STMT case below, and Obj.deferred_vla_ptr_init in
            // ast.h); a pointer-to-VLA local declared with no initializer
            // falls through to the normal hoist below, without its sizes
            // (unnamed_extent()).
            if (obj_size(var)->deferred_vla_ptr_init)
                continue;

            // Declared in place instead (serialize_cleanup_decl), so the
            // host's cleanup runs at the end of the variable's own scope.
            if (obj_attr(var)->cleanup_fn) {
                if (var->is_block_var)
                    error_tok(vm, var->tok,
                              "a __block variable with a cleanup attribute "
                              "is not supported under a native build");
                continue;
            }

            // a block literal's descriptor local (Node.block_desc_var)
            // is typed `long[N]` at parse time only so it gets frame space --
            // its real C type is the paired block function's env struct
            // (serialize_block_preamble), which doesn't exist as a Type* and
            // so can't go through serialize_type_decl. Emit its declaration
            // directly instead.
            if (obj_blk(var)->block_desc_of) {
                const char *env =
                    find_block_env(ctx, obj_blk(var)->block_desc_of);
                print_indent_level(f, 1);
                fprintf(f, "%s %s;\n", env ? env : "struct __cccc_block_env_?",
                        var->name);
                continue;
            }

            // a __block local's stack slot holds a heap box pointer at
            // runtime (codegen.c's ALCB prologue) -- declare it as a pointer
            // and malloc it here, matching that prologue's per-function
            // allocation. Every ordinary read/write of it is rewritten to
            // `(*name)` by serialize_expr's ND_VAR case (and ND_MEMZERO's own
            // is_block_var arm). Never freed, matching the VM's own
            // never-reclaimed ALLOC_KIND_BLOCK_BOX.
            if (var->is_block_var) {
                print_indent_level(f, 1);
                serialize_type_decl(
                    f, ctx, pointer_to(vm, hoist_mutable_type(vm, var->ty)),
                    var->name);
                fprintf(f, ";\n");
                print_indent_level(f, 1);
                fprintf(f, "%s = __builtin_malloc(sizeof(*%s));\n", var->name,
                        var->name);
                continue;
            }

            print_indent_level(f, 1);
            serialize_hoisted_local_decl(f, vm, ctx, var);
            fprintf(f, ";\n");
        }
        free(referenced_globals.refs); // no-op if never built
        hashmap_deinit(&local_names);

        // a static (or compound-literal) global deferred here by
        // collect_deferred_static_labels() because its initializer takes
        // the address of one of `fn`'s own labels -- print its real
        // definition now, inside the one function whose labels it's legal
        // to reference. Ordinary anonymous-global naming already gave it a
        // legal C identifier (rename_anon_globals()); every reference to it
        // elsewhere in this function's body already reads that name via its
        // Obj pointer (ND_VAR), unaffected by where the declaration itself
        // ends up.
        for (int __dl_i = 0; __dl_i < ctx->deferred_label_statics_len;
             __dl_i++) {
            DeferredStaticLabel *__dl = &ctx->deferred_label_statics[__dl_i];
            if (__dl->owner_fn != fn)
                continue;
            print_indent_level(f, 1);
            serialize_var_definition(f, vm, ctx, __dl->var, true);
        }

        // if `fn` directly parents at least one nested function,
        // declare and initialize its env struct instance here -- after
        // every ordinary local above so `&x` for an upvar field is always
        // already-declared storage, and before the body so a call to a
        // direct nested child (which reads `&__cccc_nenv`, see ND_FUNCALL's
        // own comment) always finds it initialized first. `__up`
        // carries `fn`'s own static link along for a deeper nest level to
        // chase; a non-nested `fn` (there's nothing to chase further) still
        // needs the field to exist so `struct __cccc_nenv_X`'s layout is
        // fixed regardless of which level owns it, but its value there is
        // never read.
        for (int __ne_i = 0; __ne_i < ctx->nested_envs_len; __ne_i++) {
            NestedEnvEntry *__ne = &ctx->nested_envs[__ne_i];
            if (__ne->owner_fn != fn)
                continue;
            fprintf(f, "    %s __cccc_nenv;\n", __ne->env_struct_name);
            fprintf(f, "    __cccc_nenv.__up = %s;\n",
                    fn->is_nested ? "__static_link" : "(void *)0");
            for (int __uv_i = 0; __uv_i < __ne->upvars_len; __uv_i++) {
                // a VLA (or pointer-to-VLA) upvar has no valid
                // address yet at this point -- its own declaration hasn't
                // run -- so its field is left uninitialized here and
                // assigned instead at its in-place declaration site
                // (serialize_stmt.c), once `&var` is finally valid. See
                // nested_upvar_is_deferred()'s own comment.
                if (nested_upvar_is_deferred(__ne->upvars[__uv_i]))
                    continue;
                fprintf(f, "    __cccc_nenv.__uv%d = &%s;\n", __uv_i,
                        __ne->upvars[__uv_i]->name);
            }
            break;
        }

        // Function body — unpack a single ND_BLOCK to avoid double-brace
        // wrapping. Both the parser and FnSetBody store the body as an
        // ND_BLOCK node.
        Node *body_stmts;
        if (obj_fn(fn)->body && obj_fn(fn)->body->kind == ND_BLOCK && !obj_fn(fn)->body->next)
            body_stmts = obj_fn(fn)->body->body;
        else
            body_stmts = obj_fn(fn)->body;
        for (Node *s = body_stmts; s; s = s->next) {
            serialize_stmt_list_item(f, vm, ctx, s, 1);
        }

        fprintf(f, "}\n");
        for (int k = 0; k < CCCC_STDC_COUNT; k++)
            if (cccc_stdc_get(stdc, k))
                fprintf(f, "_Pragma(\"STDC %s DEFAULT\")\n",
                        cccc_stdc_name(k));
        fprintf(f, "\n");
        ctx->current_fn = saved_fn;
    } else {
        fprintf(f, ";\n\n");
    }
}

// resolve a Relocation's target symbol name to its Obj. Mirrors
// codegen.c's find_global_obj (static there, not visible from this file) --
// vm->compiler.globals is the full accumulated global+function list
// (bytecode.c sets it once parsing completes), and rel->label points at the
// target Obj's ->name field directly (see eval2()/eval_rval() in parse.c),
// so a plain name match is exact. &&label targets (a computed-goto label
// address stored in a static/global initializer) live in codegen.c's
// text-segment label map instead of as an Obj and are not resolved here --
// vanishingly rare in an initializer and not worth threading codegen state
// into the serializer for; falls through to the "unresolved relocation"
// hard error below.
static void index_globals(HashMap *index, VirtualMachine *vm) {
    hashmap_deinit_borrowed(index);
    for (Obj *g = vm->compiler.globals; g; g = g->next)
        if (!hashmap_get(index, g->name))
            hashmap_put_borrowed(index, g->name, g);
}

static HashMap         global_index;
static VirtualMachine *global_index_vm;
static Obj            *global_index_head;
static bool            global_index_dirty;

// Every in-place rename of an Obj in vm->compiler.globals goes through here
// so the next serialize_find_global() rebuilds the index.
void serialize_rename_global(Obj *obj, char *new_name) {
    obj->name          = new_name;
    global_index_dirty = true;
    serialize_shim_fns_invalidate();
}

// For a caller that appends globals, which leaves the list's head as it was.
void serialize_forget_globals(void) {
    global_index_dirty = true;
}

// A name no global has (a `&&label` target) misses without a scan.
Obj *serialize_find_global(VirtualMachine *vm, const char *name) {
    if (global_index_vm != vm || global_index_head != vm->compiler.globals ||
        global_index_dirty) {
        index_globals(&global_index, vm);
        global_index_vm    = vm;
        global_index_head  = vm->compiler.globals;
        global_index_dirty = false;
    }
    return hashmap_get(&global_index, name);
}

// Find the Relocation (if any) covering byte `offset` within `var`'s
// init_data -- a pointer-sized initializer slot that names a symbol (`&x`,
// a string literal, a function pointer, ...) has its raw bytes zeroed by
// write_gvar_data() (parse.c) and the real target recorded here instead.
// TODO(#663): a linear search per pointer, use an array sorted by offset
// if large tables show it.
static Relocation *serialize_find_reloc(Obj *var, int offset) {
    for (Relocation *r = obj_init(var)->rel; r; r = r->next)
        if (r->offset == offset)
            return r;
    return NULL;
}

static void serialize_init_bytes(FILE *f, VirtualMachine *vm,
                                 SerializeContext *ctx, Obj *var, Type *ty,
                                 int offset);
// emits the comma-separated ".name = value" entries of a struct or
// union initializer with NO enclosing braces -- the caller (serialize_init_
// bytes' TY_STRUCT/TY_UNION cases) prints those. Factored out so an
// anonymous struct/union member (C11 6.7.2.1p13: its own fields are
// directly designatable in the enclosing initializer) can be flattened
// into the SAME brace level as its parent, instead of nested braces --
// which is also what makes a union whose printed member is itself
// anonymous serializable at all (see the TY_UNION arm below). `*first`
// tracks whether a leading ", " is needed, shared across a whole flattened
// chain so commas land correctly regardless of nesting depth.
static void serialize_agg_member_list(FILE *f, VirtualMachine *vm,
                                      SerializeContext *ctx, Obj *var, Type *ty,
                                      int offset, bool *first);

// The designators that reach byte `off` of an object of type `ty`, or false
// when none do. A host-owned type's size can differ from cccc's, so the host
// recomputes the offset from the path.
static bool reloc_designator_path(Type *ty, long off, char *out, size_t cap) {
    size_t used = strlen(out);
    if (off == 0)
        return true;
    if (ty->kind == TY_ARRAY && ty->base && ty->base->size > 0) {
        long idx = off / ty->base->size;
        long rem = off % ty->base->size;
        int  n   = snprintf(out + used, cap - used, "[%ld]", idx);
        if (n < 0 || (size_t)n >= cap - used)
            return false;
        return reloc_designator_path(ty->base, rem, out, cap);
    }
    if (ty->kind == TY_STRUCT || ty->kind == TY_UNION) {
        for (Member *m = type_agg(ty)->members; m; m = m->next) {
            if (m->is_bitfield || off < m->offset ||
                off >= m->offset + m->ty->size)
                continue;
            if (m->name) {
                int n = snprintf(out + used, cap - used, ".%.*s", m->name->len,
                                 m->name->loc);
                if (n < 0 || (size_t)n >= cap - used)
                    return false;
            }
            return reloc_designator_path(m->ty, off - m->offset, out, cap);
        }
    }
    return false;
}

// A pointer-typed initializer slot backed by a Relocation (defect C):
// previously the zeroed init_data bytes were printed verbatim as a null
// pointer -- silent miscompilation, valid C that runs wrong. `rel->label`
// names the target Obj by its ->name field.
static void serialize_reloc_init(FILE *f, VirtualMachine *vm,
                                 SerializeContext *ctx, Obj *var, Type *ty,
                                 Relocation *rel) {
    if (!rel->label || !*rel->label)
        serialize_fail(vm, var->tok, "invalid relocation in initializer for "
                       "global '%s'", var->name);

    const char *target_name = *rel->label;
    Obj        *target      = serialize_find_global(vm, target_name);
    if (target)
        cc_reject_nested_value(vm, target, var->tok);
    if (!target) {
        // no Obj was ever created for a label -- codegen.c's own
        // text-segment label map is the only thing that ordinarily
        // resolves a `&&label` relocation, and that state never reaches
        // this file (see this function's own comment, further up, on why).
        // find_label_owner() rebuilds just enough of that mapping (built by
        // collect_deferred_static_labels()) to spell the label's address
        // back out as real C: `var` must already be one of ctx->deferred_
        // label_statics (only those globals' relocations are checked
        // against the label table, and only when serialize_function() is
        // about to print `var`'s own definition inside its owning
        // function's body, where the label is legal to name).
        const LabelOwner *label = find_label_owner(ctx, target_name);
        // Only spell `&&label` when `var` itself is one of ctx->deferred_
        // label_statics -- i.e. this call is reached from serialize_
        // function(), printing `var`'s definition inside its owning
        // function's body, where the address is legal. `var` can still
        // reach this arm un-deferred (collect_deferred_static_labels()
        // declines a candidate another global's own relocation points at,
        // e.g. `static void **p = tab;` sitting next to `static void
        // *tab[] = {&&L};`) -- falling through to the diagnostic below
        // for that case is correct: emitting `&&L` at file scope here
        // would be invalid C the host compiler would (and, earlier,
        // did) reject anyway, so failing loudly here keeps the fail-
        // loudly policy intact rather than deferring to the host's own,
        // less specific error.
        if (!label || !var_is_deferred_label_static(ctx, var))
            serialize_fail(vm, var->tok, "cannot serialize initializer for "
                           "global '%s' in native mode: unresolved relocation "
                           "target '%s'", var->name, target_name);
        fprintf(f, "(");
        serialize_type(f, ctx, ty);
        fprintf(f, ")((char *)&&%s + %lld)", label->label,
                (long long)rel->addend);
        return;
    }

    // Anonymous string-literal global -- serialize_global_var() never
    // emits these on their own (see is_string_literal skip below), so
    // inline the literal here instead of naming a symbol that doesn't
    // exist in the output.
    if (target->is_string_literal && target->init_data) {
        int  len            = (target->ty && target->ty->kind == TY_ARRAY)
                                  ? target->ty->array_len
                                  : (int)strlen(target->init_data);
        bool plain_char_ptr = ty->kind == TY_PTR && ty->base &&
                              ty->base->kind == TY_CHAR && rel->addend == 0;
        if (!plain_char_ptr) {
            fprintf(f, "(");
            serialize_type(f, ctx, ty);
            fprintf(f, ")((char *)");
        }
        serialize_string_n(f, target->init_data, len);
        if (!plain_char_ptr)
            fprintf(f, " + %lld)", (long long)rel->addend);
        return;
    }

    // any other anonymous (`.L..N`) global -- a compound literal or
    // static local -- is renamed to a valid identifier and given a real
    // definition by rename_anon_globals() before serialization proceeds.
    // If one still has a dotted name here, it was reachable through this
    // Relocation but never renamed (not on the `prog` list the pre-pass
    // walks) -- fail loudly rather than emit a reference to a symbol that
    // was never defined (fail-loudly policy).
    if (target->name[0] == '.')
        serialize_fail(vm, var->tok, "cannot serialize initializer for global "
                       "'%s' in native mode: relocation target '%s' was never "
                       "assigned a valid name", var->name, target_name);

    if (rel->addend != 0 && target->ty &&
        type_layout_is_host_owned(ctx, target->ty, 0)) {
        char path[256] = "";
        if (!reloc_designator_path(target->ty, (long)rel->addend, path,
                                   sizeof path))
            serialize_fail(vm, var->tok, "cannot serialize initializer for "
                           "global '%s' in native mode: offset %lld into '%s' "
                           "has no host-layout spelling",
                           var->name, (long long)rel->addend, target->name);
        fprintf(f, "(");
        serialize_type(f, ctx, ty);
        fprintf(f, ")&%s%s", target->name, path);
        return;
    }

    fprintf(f, "(");
    serialize_type(f, ctx, ty);
    bool is_longjmp =
        !target->is_definition && !target->is_local &&
        (!strcmp(target->name, "longjmp") || !strcmp(target->name, "_longjmp"));
    fprintf(f, ")((char *)&%s + %lld)", is_longjmp ? "_longjmp" : target->name,
            (long long)rel->addend);
}

// The integer in the `width` bits from bit `start` of var's image.
static void serialize_bits_init(FILE *f, const Obj *var, int start, int width,
                                bool is_signed) {
    unsigned __int128 bits = 0;
    for (int i = 0; i < width; i++) {
        int b = start + i;
        if ((var->init_data[b / 8] >> (b % 8)) & 1)
            bits |= (unsigned __int128)1 << i;
    }
    if (is_signed && width < 128 && bits >> (width - 1))
        bits |= ~(unsigned __int128)0 << width;
    if (width < 64) {
        if (is_signed)
            fprintf(f, "%lld", (long long)bits);
        else
            fprintf(f, "%lluu", (unsigned long long)bits);
    } else {
        // The most negative long long and a wider value have no C constant.
        fprintf(f,
                "((%s__int128)(((unsigned __int128)0x%llxULL "
                "<< 64) | 0x%llxULL))",
                is_signed ? "" : "unsigned ",
                (unsigned long long)(uint64_t)(bits >> 64),
                (unsigned long long)(uint64_t)bits);
    }
}

// The value of bit-field `m` in the aggregate at `offset` of var's image.
static void serialize_bitfield_init(FILE *f, VirtualMachine *vm, Obj *var,
                                    const Member *m, int offset) {
    if (m->bit_width > 128)
        serialize_fail(vm, var->tok, "cannot serialize initializer for "
                       "global '%s' in native mode: bitfield wider than "
                       "128 bits", var->name);
    serialize_bits_init(f, var, (offset + m->offset) * 8 + m->bit_offset,
                        m->bit_width,
                        !m->ty->is_unsigned && m->ty->kind != TY_BOOL);
}

// The bits of `m` that an initializer for it can set.
static int member_value_bits(const Member *m) {
    return m->is_bitfield             ? m->bit_width
           : m->ty->kind == TY_BOOL   ? 1
           : m->ty->kind == TY_BITINT ? m->ty->bit_width
                                      : m->ty->size * 8;
}

// ---- The member a union's initializer is printed through ----

// What printing an object keeps of its stored bits, over the bytes of the
// outermost union being looked at.
typedef struct {
    SerializeContext *ctx;
    Obj              *var;
    int               base;
    unsigned char    *bits; // one bit per stored bit
    bool              names;   // instead mark what any member can name
    bool              any_nan; // count a NaN that loses its sign as kept
} KeptBits;

static void mark_kept(KeptBits *k, int start, int width) {
    start -= k->base * 8;
    for (int b = start; b < start + width; b++)
        k->bits[b / 8] |= 1 << b % 8;
}

// A NaN prints without its sign.
static bool nan_prints_exactly(const char *p, int size) {
    uint64_t bits = 0;
    memcpy(&bits, p, size);
    return size > 2 ? !(bits >> (size * 8 - 1)) : false;
}

static bool is_nan_image(const char *p, int size) {
    if (size == 2) {
        uint16_t half;
        memcpy(&half, p, sizeof half);
        return isnan(cccc_f16_to_double(half));
    }
    float  single;
    double dbl;
    if (size == 4) {
        memcpy(&single, p, sizeof single);
        return isnan(single);
    }
    memcpy(&dbl, p, sizeof dbl);
    return isnan(dbl);
}

// The bits above a _BitInt's width all repeat its sign or are all 0.
static bool bitint_is_extended(const char *p, const Type *ty) {
    int  width = ty->bit_width;
    bool sign  = !ty->is_unsigned && p[(width - 1) / 8] >> (width - 1) % 8 & 1;
    bool ones = true, zeros = true;
    for (int b = width; b < ty->size * 8; b++)
        *(p[b / 8] >> b % 8 & 1 ? &zeros : &ones) = false;
    return zeros || (sign && ones);
}

static Member *union_init_member(SerializeContext *ctx, Obj *var, Type *ty,
                                 int offset, bool *exact);

static void mark_member(KeptBits *k, const Member *m, int offset);

static void mark_type(KeptBits *k, Type *ty, int offset) {
    const char *p = k->var->init_data + offset;
    if (is_struct_or_union(ty) && type_needs_opaque_storage(ty)) {
        mark_kept(k, offset * 8, ty->size * 8); // printed byte by byte
        return;
    }
    switch (ty->kind) {
        case TY_ARRAY:
            for (int i = 0; i < ty->array_len; i++)
                mark_type(k, ty->base, offset + i * ty->base->size);
            return;
        case TY_STRUCT:
            for (Member *m = type_agg(ty)->members; m; m = m->next)
                mark_member(k, m, offset);
            return;
        case TY_UNION:
            if (k->names) {
                for (Member *m = type_agg(ty)->members; m; m = m->next)
                    mark_member(k, m, offset);
            } else {
                bool    exact;
                Member *m = union_init_member(k->ctx, k->var, ty, offset,
                                              &exact);
                if (m)
                    mark_member(k, m, offset);
            }
            return;
        case TY_COMPLEX:
            mark_type(k, ty->base, offset);
            mark_type(k, ty->base, offset + ty->base->size);
            return;
        case TY_FLOAT16:
        case TY_FLOAT:
        case TY_DOUBLE:
        case TY_LDOUBLE: {
            // A long double is stored as a double.
            int size = ty->size < 8 ? ty->size : 8;
            if (k->names || k->any_nan || !is_nan_image(p, size) ||
                nan_prints_exactly(p, size))
                mark_kept(k, offset * 8, size * 8);
            return;
        }
        case TY_BOOL:
            mark_kept(k, offset * 8, k->names ? 8 : 1);
            return;
        case TY_BITINT:
            mark_kept(k, offset * 8,
                      bitint_is_extended(p, ty) ? ty->size * 8 : ty->bit_width);
            return;
        default:
            mark_kept(k, offset * 8, ty->size * 8);
    }
}

static void mark_member(KeptBits *k, const Member *m, int offset) {
    if (m->is_bitfield && m->name)
        mark_kept(k, (offset + m->offset) * 8 + m->bit_offset, m->bit_width);
    else if (!m->is_bitfield)
        mark_type(k, m->ty, offset + m->offset);
}

// Whether `ty` at `offset` prints the address stored at `at`.
static bool keeps_reloc(SerializeContext *ctx, Obj *var, Type *ty, int offset,
                        int at) {
    if (at < offset || at >= offset + ty->size)
        return false;
    if (is_struct_or_union(ty) && type_needs_opaque_storage(ty))
        return true;
    if (ty->kind == TY_ARRAY) {
        int i = (at - offset) / ty->base->size;
        return i < ty->array_len &&
               keeps_reloc(ctx, var, ty->base, offset + i * ty->base->size, at);
    }
    if (ty->kind == TY_STRUCT) {
        for (Member *m = type_agg(ty)->members; m; m = m->next)
            if (!m->is_bitfield &&
                keeps_reloc(ctx, var, m->ty, offset + m->offset, at))
                return true;
        return false;
    }
    if (ty->kind == TY_UNION) {
        bool    exact;
        Member *m = union_init_member(ctx, var, ty, offset, &exact);
        return m && !m->is_bitfield && keeps_reloc(ctx, var, m->ty, offset, at);
    }
    return at == offset && ty->size == sizeof(void *) &&
           (ty->base || is_integer(ty) || ty->kind == TY_NULLPTR_T);
}

// Whether printing the union `ty` at `offset` through `m` reproduces it.
// TODO(#663): searches all of var's relocations.
static bool member_keeps_union(SerializeContext *ctx, Obj *var, Type *ty,
                               int offset, const Member *m, bool any_nan) {
    for (Relocation *r = obj_init(var)->rel; r; r = r->next)
        if (r->offset >= offset && r->offset < offset + ty->size &&
            (m->is_bitfield || !keeps_reloc(ctx, var, m->ty, offset, r->offset)))
            return false;
    unsigned char *kept = calloc(2, ty->size);
    if (!kept)
        error("out of memory");
    unsigned char *named = kept + ty->size;
    mark_member(&(KeptBits){ctx, var, offset, kept, .any_nan = any_nan}, m,
                offset);
    mark_type(&(KeptBits){ctx, var, offset, named, .names = true}, ty, offset);
    bool all = true;
    for (int i = 0; all && i < ty->size; i++)
        all = !(var->init_data[offset + i] & named[i] & ~kept[i]);
    free(kept);
    return all;
}

// The member noted by the parser for the union at `offset`. A global is printed
// in the order its notes are in, so the search goes on where the last ended.
static Member *noted_union_member(SerializeContext *ctx, Obj *var, Type *ty,
                                  int offset) {
    const UnionInit *first = obj_init(var)->unions;
    if (ctx->union_var != var || !ctx->union_at) {
        ctx->union_var = var;
        ctx->union_at  = first;
    }
    const UnionInit *u = ctx->union_at;
    if (!u)
        return NULL;
    do {
        if (u->offset == offset)
            for (Member *m = type_agg(ty)->members; m; m = m->next)
                if (m == u->mem) {
                    ctx->union_at = u;
                    return m;
                }
        u = u->next ? u->next : first;
    } while (u != ctx->union_at);
    return NULL;
}

static bool union_is_zero(Obj *var, Type *ty, int offset) {
    for (int i = offset; i < offset + ty->size; i++)
        if (var->init_data[i])
            return false;
    for (Relocation *r = obj_init(var)->rel; r; r = r->next)
        if (r->offset >= offset && r->offset < offset + ty->size)
            return false;
    return true;
}

// Whether the host stores the values of `ty` as cccc does. It extends the sign
// of a wide _BitInt, and its long double may be wider than a double.
static bool stored_as_host(Type *ty) {
    if (ty->kind == TY_ARRAY || ty->kind == TY_COMPLEX)
        return stored_as_host(ty->base);
    if (is_struct_or_union(ty)) {
        for (Member *m = type_agg(ty)->members; m; m = m->next)
            if (!m->is_bitfield && !stored_as_host(m->ty))
                return false;
        return true;
    }
    return !(ty->kind == TY_LDOUBLE && ty->size > 8) &&
           !(ty->kind == TY_BITINT && !ty->is_unsigned && ty->size == 16 &&
             ty->bit_width < 128);
}

// The member to print the union `ty` at `offset` of var's image through: the
// largest that reproduces it, so that no byte is left to the host. Where cccc's
// bytes are not the host's, only the member that initialized it will do. NULL
// if it only has unnamed bit-fields. Clears *exact if none reproduces it.
static Member *union_init_member(SerializeContext *ctx, Obj *var, Type *ty,
                                 int offset, bool *exact) {
    Member *members = type_agg(ty)->members, *largest = NULL;
    *exact          = true;
    // The first of the members with the most value bits.
    for (Member *m = members; m; m = m->next)
        if ((m->name || !m->is_bitfield) &&
            (!largest || member_value_bits(m) > member_value_bits(largest)))
            largest = m;
    if (!largest || union_is_zero(var, ty, offset))
        return largest;
    Member *noted = noted_union_member(ctx, var, ty, offset);
    if (noted && (!stored_as_host(noted->ty) || !stored_as_host(largest->ty)))
        largest = noted;
    for (int any_nan = 0; any_nan < 2; any_nan++) {
        if (member_keeps_union(ctx, var, ty, offset, largest, any_nan))
            return largest;
        if (noted && member_keeps_union(ctx, var, ty, offset, noted, any_nan))
            return noted;
        for (Member *m = members; m; m = m->next)
            if ((m->name || !m->is_bitfield) &&
                member_keeps_union(ctx, var, ty, offset, m, any_nan))
                return m;
    }
    *exact = false;
    return largest;
}

// TY_STRUCT's member walk, factored out of serialize_init_bytes
// so a TY_UNION's reconstruction (below) can share it -- a
// union whose printed member is itself a struct/union recurses back into
// this same function rather than serialize_init_bytes()'s own bracing.
static void serialize_agg_member_list(FILE *f, VirtualMachine *vm,
                                      SerializeContext *ctx, Obj *var, Type *ty,
                                      int offset, bool *first) {
    if (ty->kind == TY_UNION) {
        // an empty (0-byte) union has no members to designate
        // at all -- nothing to flatten, nothing to recurse into. The
        // caller's own enclosing braces (already printed) are enough;
        // matches serialize_init_bytes()'s own TY_UNION short-circuit for
        // an empty union reached directly (as an object, not as an
        // anonymous member).
        if (ty->size == 0)
            return;
        bool    exact;
        Member *m = union_init_member(ctx, var, ty, offset, &exact);
        if (!m)
            return; // only unnamed bit-fields: nothing to initialize
        if (!exact)
            serialize_fail(vm, var->tok, "cannot serialize initializer for "
                           "global '%s' in native mode: no single member of a "
                           "union in it holds all of its bytes", var->name);
        if (m->name) {
            if (!*first)
                fprintf(f, ", ");
            *first = false;
            fprintf(f, ".%.*s = ", m->name->len, m->name->loc);
            if (m->is_bitfield)
                serialize_bitfield_init(f, vm, var, m, offset);
            else
                serialize_init_bytes(f, vm, ctx, var, m->ty, offset);
        } else {
            // the member is itself anonymous -- flatten
            // through its own fields (or, if it's a union too, its own
            // member) as transparent designators in THIS same
            // brace level (C11 6.7.2.1p13), rather than a nested union
            // dispatch this function's caller never sees.
            serialize_agg_member_list(f, vm, ctx, var, m->ty, offset,
                                      first);
        }
        return;
    }

    // TY_STRUCT: every member is designated (unless anonymous, or an
    // unnamed bitfield -- pure padding, nothing to designate).
    for (Member *m = type_agg(ty)->members; m; m = m->next) {
        if (m->is_bitfield && !m->name)
            continue;
        if (!m->name && !m->is_bitfield) {
            // an anonymous struct/union member -- flatten its own
            // fields into this same brace level (C11 6.7.2.1p13) instead
            // of a nested `{ ... }`.
            serialize_agg_member_list(f, vm, ctx, var, m->ty,
                                      offset + m->offset, first);
            continue;
        }
        if (!*first)
            fprintf(f, ", ");
        *first = false;
        if (m->name)
            fprintf(f, ".%.*s = ", m->name->len, m->name->loc);
        if (m->is_bitfield) {
            serialize_bitfield_init(f, vm, var, m, offset);
        } else {
            serialize_init_bytes(f, vm, ctx, var, m->ty, offset + m->offset);
        }
    }
}

// print one real-floating part of a _Complex initializer image.
// Byte-identical to what serialize_init_bytes's TY_COMPLEX arm used to emit
// for the (real-only) case -- float via format_float_literal + "f", double/
// long double via "%.17g" with no suffix (long double is stored as a plain
// 8-byte double everywhere in this compiler, see the TY_LDOUBLE arm).
static void serialize_complex_part(FILE *f, SerializeContext *ctx, Type *base,
                                   const char *p) {
    if (base && base->kind == TY_FLOAT) {
        float fv;
        memcpy(&fv, p, 4);
        if (!serialize_flonum_special(f, (long double)fv, "f",
                                      fp_bits_signaling(&fv, 4))) {
            char buf[64];
            format_float_literal(buf, sizeof buf, (double)fv);
            fprintf(f, "%sf", buf);
        }
    } else {
        double dv;
        memcpy(&dv, p, 8);
        if (!serialize_flonum_special(f, (long double)dv, "",
                                      fp_bits_signaling(&dv, 8))) {
            char buf[64];
            format_double_literal(buf, sizeof buf, dv);
            fprintf(f, "%s", buf);
        }
    }
}

// An opaque-storage aggregate (type_needs_opaque_storage) is a byte image,
// split around its pointer slots (opaque_pointer_slots) so a pointer can carry
// its relocation. A relocation anywhere else (a union, a packed offset) is left
// as zero bytes and queued on ctx->patches for a startup constructor.
static void serialize_opaque_init(FILE *f, VirtualMachine *vm,
                                  SerializeContext *ctx, Obj *var, Type *ty,
                                  int offset) {
    OpaqueSlots slots = opaque_pointer_slots(ty);
    for (Relocation *r = obj_init(var)->rel; r; r = r->next) {
        if (r->offset < offset || r->offset >= offset + ty->size)
            continue;
        bool at_slot = false;
        for (int i = 0; i < slots.n; i++)
            at_slot |= r->offset == offset + slots.off[i];
        if (at_slot)
            continue;
        if (ctx->patches_len == ctx->patches_cap) {
            ctx->patches_cap = ctx->patches_cap ? ctx->patches_cap * 2 : 4;
            ctx->patches =
                realloc(ctx->patches, ctx->patches_cap * sizeof *ctx->patches);
        }
        ctx->patches[ctx->patches_len++] = (RelocPatch){r->offset, r};
    }
    Type *void_ptr = pointer_to(vm, ty_void);
    fprintf(f, "{ ");
    int cur = 0;
    for (int i = 0; i <= slots.n; i++) {
        int end = i < slots.n ? slots.off[i] : ty->size;
        if (end > cur) {
            fprintf(f, "{ ");
            for (int b = cur; b < end; b++)
                fprintf(f, "%s0x%02x", b > cur ? ", " : "",
                        (unsigned char)var->init_data[offset + b]);
            fprintf(f, " }%s", i < slots.n ? ", " : "");
        }
        if (i < slots.n) {
            Relocation *rel = serialize_find_reloc(var, offset + end);
            if (rel)
                serialize_reloc_init(f, vm, ctx, var, void_ptr, rel);
            else {
                unsigned long long bits;
                memcpy(&bits, var->init_data + offset + end, sizeof bits);
                fprintf(f, "(void *)0x%llxULL", bits);
            }
            fprintf(f, "%s", end + 8 < ty->size ? ", " : "");
        }
        cur = end + 8;
    }
    fprintf(f, " }");
    free(slots.off);
}

// Reconstruct a global variable's initializer from its raw `init_data`
// bytes (plus any Relocations) as C source text, recursing through
// arrays/structs/unions. Replaces the old scalar-only dispatch that
// fell back to the placeholder comment `/* init data */` for every
// aggregate shape -- text a host compiler rejects outright (defect B).
static void serialize_init_bytes(FILE *f, VirtualMachine *vm,
                                 SerializeContext *ctx, Obj *var, Type *ty,
                                 int offset) {
    if (!ty)
        serialize_fail(vm, var->tok, "cannot serialize initializer for global "
                       "'%s' in native mode: unknown type", var->name);

    // A decimal is not folded; its initializer is printed as written.
    if (offset == 0 && ty == var->ty && obj_init(var)->init_expr &&
        is_decimal(ty)) {
        serialize_expr(f, vm, ctx, obj_init(var)->init_expr, 2);
        return;
    }

    // A pointer-sized integer can hold an address too.
    if (ty->kind == TY_PTR || ty->kind == TY_NULLPTR_T ||
        (is_integer(ty) && ty->size == sizeof(void *) &&
         serialize_find_reloc(var, offset))) {
        Relocation *rel = serialize_find_reloc(var, offset);
        if (rel) {
            serialize_reloc_init(f, vm, ctx, var, ty, rel);
            return;
        }
        // A constant address keeps its conversion.
        uint64_t address = 0;
        memcpy(&address, var->init_data + offset, (size_t)ty->size);
        if (address && ty->kind == TY_PTR) {
            fprintf(f, "(void *)0x%llx", (unsigned long long)address);
            return;
        }
    }

    if (type_needs_opaque_storage(ty)) {
        serialize_opaque_init(f, vm, ctx, var, ty, offset);
        return;
    }

    // The host owns the layout, so its members cannot be named; zero needs none.
    if (type_layout_is_host_owned(ctx, ty, 0)) {
        bool zero = true;
        for (int i = offset; zero && i < offset + ty->size; i++)
            zero = var->init_data[i] == 0 && !serialize_find_reloc(var, i);
        if (zero) {
            fprintf(f, "{ 0 }");
            return;
        }
    }

    // clang takes no brace initializer for an _Atomic struct or union.
    if (ty->is_atomic && is_struct_or_union(ty)) {
        fprintf(f, "(");
        serialize_type(f, ctx, unqualified(vm, ty));
        fprintf(f, ")");
    }

    switch (ty->kind) {
        case TY_ARRAY:
            if (ty->base->kind == TY_CHAR &&
                !serialize_find_reloc(var, offset)) {
                serialize_string_n(f, var->init_data + offset, ty->array_len);
                return;
            }
            fprintf(f, "{ ");
            for (int i = 0; i < ty->array_len; i++) {
                if (i > 0)
                    fprintf(f, ", ");
                serialize_init_bytes(f, vm, ctx, var, ty->base,
                                     offset + i * ty->base->size);
            }
            fprintf(f, " }");
            return;

        case TY_STRUCT: {
            fprintf(f, "{ ");
            bool first = true;
            serialize_agg_member_list(f, vm, ctx, var, ty, offset, &first);
            fprintf(f, " }");
            return;
        }

        case TY_UNION: {
            // an empty (0-byte) union has no members at all -- an
            // empty brace initializer is accepted by every host for a
            // zero-sized object and matches the VM's own semantics exactly
            // (no bytes to represent).
            if (ty->size == 0) {
                fprintf(f, "{ }");
                return;
            }
            fprintf(f, "{ ");
            bool first = true;
            serialize_agg_member_list(f, vm, ctx, var, ty, offset, &first);
            fprintf(f, " }");
            return;
        }

        case TY_FLOAT: {
            float fv;
            memcpy(&fv, var->init_data + offset, 4);
            if (!serialize_flonum_special(f, (long double)fv, "f",
                                          fp_bits_signaling(&fv, 4))) {
                char buf[64];
                format_float_literal(buf, sizeof buf, (double)fv);
                fprintf(f, "%sf", buf);
            }
            return;
        }

        case TY_DOUBLE:
        case TY_LDOUBLE: {
            // TY_LDOUBLE shares TY_DOUBLE's 8-byte read and unsuffixed literal.
            double dv;
            memcpy(&dv, var->init_data + offset, 8);
            if (!serialize_flonum_special(f, (long double)dv, "",
                                          fp_bits_signaling(&dv, 8))) {
                char buf[64];
                format_double_literal(buf, sizeof buf, dv);
                fprintf(f, "%s", buf);
            }
            return;
        }

        case TY_COMPLEX: {
            // real-then-imag contiguous parts, each at stride
            // ty->base->size (matching complex_part_offset() in codegen).
            // A zero imaginary half -- the common case, a real constant
            // converted to complex -- still prints as a bare real literal:
            // byte-identical to earlier output, so the native corpus diff
            // stays minimal. A non-zero imaginary half (now reachable via
            // eval_complex folding `I`/`CMPLX()`/complex arithmetic) emits
            // `__builtin_complex((elem)re, (elem)im)` -- the same shape
            // serialize_expr's ND_COMPLEX construction arm uses, and which
            // clang and gcc both accept in a static initializer. "Zero
            // imaginary" is tested on the raw bytes so -0.0 counts as
            // non-zero and keeps its sign.
            int         part = ty->base ? ty->base->size : 8;
            int         psz  = (ty->base && ty->base->kind == TY_FLOAT) ? 4 : 8;
            const char *ip   = var->init_data + offset + part;
            bool        imag_zero = true;
            for (int i = 0; i < psz; i++)
                if ((unsigned char)ip[i] != 0) {
                    imag_zero = false;
                    break;
                }
            if (imag_zero) {
                serialize_complex_part(f, ctx, ty->base,
                                       var->init_data + offset);
                return;
            }
            fprintf(f, "__builtin_complex((");
            serialize_type(f, ctx, ty->base);
            fprintf(f, ")");
            serialize_complex_part(f, ctx, ty->base, var->init_data + offset);
            fprintf(f, ", (");
            serialize_type(f, ctx, ty->base);
            fprintf(f, ")");
            serialize_complex_part(f, ctx, ty->base, ip);
            fprintf(f, ")");
            return;
        }

        default:
            break;
    }

    if (is_decimal(ty)) {
        // Only an unset member reaches here: a decimal initializer is
        // printed as written above.
        int w = dec_width_code(ty);
        fprintf(f, "0%s", w == 0 ? "df" : w == 1 ? "dd" : "dl");
        return;
    }

    if (ty->kind == TY_BOOL || ty->kind == TY_CHAR || ty->kind == TY_SHORT ||
        ty->kind == TY_INT || ty->kind == TY_LONG || ty->kind == TY_ENUM ||
        ty->kind == TY_PTR || ty->kind == TY_NULLPTR_T ||
        ty->kind == TY_BLOCK) {
        // TY_BLOCK is 8 bytes, pointer-shaped (see block_type,
        // type.c) -- a block value can only be a compile-time-constant
        // global initializer as a null pointer anyway (the VM's own
        // is_const_expr rejects a real block literal there before this is
        // ever reached), so it reads exactly like TY_PTR.
        int64_t iv = 0;
        int     sz = ty->size < 8 ? ty->size : 8;
        memcpy(&iv, var->init_data + offset, sz);
        if (sz < 8 && ty->kind != TY_PTR && ty->kind != TY_NULLPTR_T &&
            (iv >> (sz * 8 - 1)) & 1)
            iv |= (int64_t)(~0ULL << (sz * 8));
        fprintf(f, "%lld", (long long)iv);
        return;
    }

    if (ty->kind == TY_BITINT) {
        if (ty->size <= 16) {
            serialize_bits_init(f, var, offset * 8, ty->bit_width,
                                !ty->is_unsigned);
            return;
        }
        // size > 16 (bit_width > 128) -- the __cccc_biK container
        // (serialize_type()'s TY_BITINT case, serialize_wide_bitint_preamble
        // in serialize_shims.c) is a brace-initialized array of K
        // little-endian 64-bit words, read straight off the same byte image
        // every other arm here reads from. No sign handling needed: the
        // stored bytes are already the two's-complement representation
        // regardless of signedness.
        int words = ty->size / 8;
        fprintf(f, "((__cccc_bi%d){{", words);
        for (int i = 0; i < words; i++) {
            uint64_t w;
            memcpy(&w, var->init_data + offset + i * 8, 8);
            fprintf(f, "%s0x%llxULL", i ? ", " : "", (unsigned long long)w);
        }
        fprintf(f, "}})");
        return;
    }

    if (ty->kind == TY_FLOAT16) {
        uint16_t bits;
        memcpy(&bits, var->init_data + offset, sizeof bits);
        serialize_float16_literal(f, cccc_f16_to_double(bits));
        return;
    }

    // Any kind with no verified byte layout here (TY_COMPLEX has had its own
    // case since -- this comment used to name it, stale since then):
    // fail loudly rather than guess (whole point -- emitting a
    // plausible-but-wrong initializer is the bug class being fixed, not a
    // shape to reproduce for cases this function doesn't yet handle).
    serialize_fail(vm, var->tok, "cannot serialize initializer for global '%s' "
                   "in native mode: unsupported initializer type (kind %d)",
                   var->name, ty->kind);
}

// Serialize global variable
// an explicit _Alignas(N) (Obj.align) requesting more than the
// type's own natural alignment is otherwise dropped by a native build -- neither
// _Alignas nor __attribute__((aligned)) was emitted anywhere in this file,
// so `_Alignas(32) int g;` compiled fine but round-tripped through native
// output as a plain `int g;`, silently losing the requested alignment (the
// same "stated vs actual" bug class as the VM-side data-segment allocator
// this ticket also fixes). Natural (<=type-align) cases need nothing here:
// the host compiler derives those from the emitted type on its own.
// Called at every declaration site for one Obj (definition and forward
// declarations alike) -- C11 6.7.5p7 requires every declaration of an
// object to carry equivalent alignment, so they must all agree, not just
// the definition.
void serialize_alignas_if_needed(FILE *f, Obj *var) {
    if (var->align_set && var->align < var->ty->align)
        fprintf(f, "__attribute__((__aligned__(%d))) ", var->align);
    else if (var->align > var->ty->align)
        fprintf(f, "_Alignas(%d) ", var->align);
    else if (atomic_array_align(var->ty))
        fprintf(f, "_Alignas(%d) ", atomic_array_align(var->ty));
}

// Stores the relocations serialize_opaque_init left as zero bytes. Priority 101
// is the first open to user code: a constructor of priority 101 or lower that
// runs before this one sees null. Mach-O gcc has no constructor priorities, so
// there the globals' definition order (before every function) orders them.
static void serialize_reloc_patches(FILE *f, VirtualMachine *vm,
                                    SerializeContext *ctx, Obj *var,
                                    bool force_static) {
    if (var->is_tls || force_static)
        serialize_fail(vm, var->tok, "cannot serialize initializer for global "
                       "'%s' in native mode: a pointer in a union or at a "
                       "misaligned offset inside a struct/union with a "
                       "_BitInt(N>128) bit-field needs a file-scope, "
                       "non-thread-local global", var->name);
    Type *void_ptr = pointer_to(vm, ty_void);
    if (!ctx->patch_seq)
        fprintf(f,
                "#if defined(__APPLE__) && !defined(__clang__)\n"
                "#define __CCCC_RELOC_CTOR __attribute__((constructor))\n"
                "#else\n"
                "#define __CCCC_RELOC_CTOR __attribute__((constructor(101)))\n"
                "#endif\n");
    fprintf(f, "__CCCC_RELOC_CTOR static void __cccc_reloc_%d(void) {\n",
            ctx->patch_seq++);
    for (int i = 0; i < ctx->patches_len; i++) {
        fprintf(f, "    { void *p = ");
        serialize_reloc_init(f, vm, ctx, var, void_ptr, ctx->patches[i].rel);
        fprintf(f,
                "; __builtin_memcpy((unsigned char *)&%s + %d, &p, sizeof p); "
                "}\n",
                var->name, ctx->patches[i].offset);
    }
    fprintf(f, "}\n");
}

// A global whose pointers a constructor stores is written after start-up, so
// it cannot keep a top-level `const` (read-only data).
Type *serialize_global_decl_type(VirtualMachine *vm, Obj *var) {
    Type *ty = var->ty;
    if (!var->init_data || !obj_init(var)->rel || !type_needs_reloc_patch(ty))
        return ty;
    if (ty->kind != TY_ARRAY) {
        if (!ty->is_const)
            return ty;
        ty           = copy_type(vm, ty);
        ty->is_const = false;
        return ty;
    }
    Type *base = ty->base;
    while (base->kind == TY_ARRAY)
        base = base->base;
    if (!base->is_const && !ty->is_const)
        return ty;
    Type *copy     = copy_type(vm, ty);
    copy->is_const = false;
    Type **slot    = &copy->base;
    for (Type *t = ty->base; t; t = t->base) {
        *slot             = copy_type(vm, t);
        (*slot)->is_const = false;
        if (t->kind != TY_ARRAY)
            break;
        slot = &(*slot)->base;
    }
    return copy;
}

// Prints `var`'s definition: storage class, type, name and initializer.
// `force_static` is for a definition emitted inside a function body, where a
// bare declaration would be an automatic variable.
static void serialize_var_definition(FILE *f, VirtualMachine *vm,
                                     SerializeContext *ctx, Obj *var,
                                     bool force_static) {
    serialize_opaque_attrs(f, var);
    if (var->is_static || force_static)
        fprintf(f, "static ");
    else if (!var->is_definition)
        // a global written `extern int g;` (no initializer, no
        // tentative-definition fallback -- parse.c sets is_definition =
        // !attr->is_extern) is a declaration, not a definition. Emitting
        // it as a bare `int g;` produces a tentative definition that
        // collides with the real symbol at link time.
        fprintf(f, "extern ");

    // Obj.is_tls (_Thread_local/__thread storage class) was parsed
    // and tracked but never re-emitted here -- a `_Thread_local` global
    // silently serialized as an ordinary global, so every thread shared one
    // instance instead of getting its own copy (confirmed:
    // test_thread_local_isolation.c's cross-thread-visibility check would
    // pass, i.e. the isolation it exists to test would be gone, under
    // a native build). Emitted right after static/extern per C11 6.7.1's
    // storage-class-specifier ordering.
    if (var->is_tls)
        fprintf(f, "_Thread_local ");

    // see serialize_alignas_if_needed's own comment.
    serialize_alignas_if_needed(f, var);

    // only when no byte-image initializer follows -- an initialized
    // global's array dimension must stay folded so it can't disagree with
    // serialize_init_bytes' own byte image below, sized off the same
    // folded value. See SerializeContext.allow_layout_dims's own comment.
    ctx->allow_layout_dims = !var->init_data;
    serialize_type_decl(f, ctx, serialize_global_decl_type(vm, var), var->name);
    ctx->allow_layout_dims = false;
    serialize_asm_label(f, var);

    ctx->patches_len       = 0;
    if (var->init_data) {
        fprintf(f, " = ");
        serialize_init_bytes(f, vm, ctx, var, var->ty, 0);
    }

    fprintf(f, ";\n");
    if (ctx->patches_len)
        serialize_reloc_patches(f, vm, ctx, var, force_static);
}

void serialize_global_var(FILE *f, VirtualMachine *vm, SerializeContext *ctx,
                          Obj *var) {
    if (var->is_function)
        return;

    // String literals are inlined at their point of use (ND_VAR /
    // serialize_reloc_init) instead of getting their own definition. Every
    // other `.L..N`-named global (compound literal, static local) is
    // renamed to a valid identifier by rename_anon_globals() before this
    // runs, so it falls through and is serialized like any other global
    //.
    if (var->is_string_literal)
        return;

    // deferred into its owning function's own body instead
    // serialize_function() emits its real definition; see
    // collect_deferred_static_labels()'s own comment.
    if (var_is_deferred_label_static(ctx, var))
        return;

    // a global whose declaration lives entirely in a replayed
    // header is already supplied by that header's own #include text --
    // see global_is_header_supplied()'s comment.
    if (global_is_header_supplied(vm, ctx, var))
        return;

    // forward-declaration pass (cc_serialize_program,
    // further down this file) already emitted a line for this global ahead
    // of every definition -- `static T name;` for a static with no
    // initializer, or `extern T name;` for a declaration with no
    // definition (is_definition false). When this global also has no
    // init_data, what follows below would print the exact same text a
    // second time, back to back (e.g. a function-local `static struct Foo
    // a;` hoisted to file scope by rename_anon_globals() as `__cccc_a_0`).
    // A global that *does* have an initializer still needs both lines (the
    // forward declaration, then the real `T name = ...;` definition), so
    // this only skips the no-initializer case.
    // The forward-declaration pass skips a global whose type has no name to
    // spell (type_needs_anon_aggregate), so there is nothing to duplicate.
    if (!var->init_data && !global_is_static_tls(var) &&
        (var->is_static || !var->is_definition) &&
        !type_needs_anon_aggregate(ctx, var->ty))
        return;

    serialize_var_definition(f, vm, ctx, var, false);
}
