/*! @file
 * @brief Function, global, loop, type and attribute generation.
 *
 * Part of cccc/reflection.h, which includes every part.
 */

#pragma once

#ifdef __CCCC__
#pragma cccc comptime
#endif

#include "handles.h"

#ifdef __cplusplus
extern "C" {
#endif

/*! @brief Return the kind of declaration decorated by a custom attribute.
 */
int __builtin_attr_target_kind(AttrTarget *target);

/*! @brief Return the decorated declaration's source name, when available.
 */
const char *__builtin_attr_target_name(AttrTarget *target);

/*! @brief Return the namespace of the attribute that reached the handler.
 */
const char *__builtin_attr_target_namespace(AttrTarget *target);

/*! @brief Return the spelled name of the attribute that reached the handler,
 * without its namespace.
 */
const char *__builtin_attr_target_spelling(AttrTarget *target);

/*! @brief Return the decorated declaration's type.
 */
Type *__builtin_attr_target_type(AttrTarget *target);

/*! @brief Return the decorated function or global object, or NULL for type
 * targets.
 */
Obj *__builtin_attr_target_obj(AttrTarget *target);

/*! @brief Return a source token for the decorated declaration.
 */
Token *__builtin_attr_target_token(AttrTarget *target);

/*! @brief Return the attribute's arguments as written, or NULL when there are
 * none. For a handler declared with the `tokens` option.
 */
Token *__builtin_attr_target_tokens(AttrTarget *target);

/*! @brief Return the attributed member of an ATTR_TARGET_MEMBER target, else
 * NULL.
 */
Member *__builtin_attr_target_member(AttrTarget *target);

/*! @brief Return the struct or union declaring an ATTR_TARGET_MEMBER target's
 * member, or the function type of an ATTR_TARGET_PARAM target, else NULL.
 */
Type *__builtin_attr_target_owner(AttrTarget *target);

/*! @brief Return the attributed parameter's type of an ATTR_TARGET_PARAM
 * target, else NULL.
 */
Type *__builtin_attr_target_param(AttrTarget *target);

/*! @brief Return the position of an ATTR_TARGET_PARAM target in its parameter
 * list, else -1.
 */
int __builtin_attr_target_param_index(AttrTarget *target);

/*! @brief Return 1 if the member carries the custom attribute `name`.
 */
int __builtin_ast_member_has_attr(Member *m, const char *name);

/*! @brief Return the argument count of the member's first use of `name`, or -1
 * when absent.
 */
int __builtin_ast_member_attr_arg_count(Member *m, const char *name);

/*! @brief Return argument `index` of the member's first use of `name`, or NULL.
 */
Node *__builtin_ast_member_attr_arg(Member *m, const char *name, int index);
/*! @brief The default of a member, `int n = 3;` or `@default(3)`, as an object
 * of the member's type in the function being built, or NULL without one.
 * @details Convenience wrapper: MemberDefault(m). */
Node *__builtin_ast_member_default(Member *m);

/*! @brief Return the number of custom attribute uses on the member.
 */
int __builtin_ast_member_attr_count(Member *m);

/*! @brief Return the name of the member's attribute use `index`, or NULL.
 */
const char *__builtin_ast_member_attr_name_at(Member *m, int index);

/*! @brief Return the argument count of the member's attribute use `index`, or
 * -1.
 */
int __builtin_ast_member_attr_arg_count_at(Member *m, int index);

/*! @brief Return argument `arg` of the member's attribute use `index`, or NULL.
 */
Node *__builtin_ast_member_attr_arg_at(Member *m, int index, int arg);

/*! @brief Return 1 if the parameter type `p` carries the custom attribute
 * `name`. `p` comes from TypeParamAt() on the function type.
 */
int __builtin_ast_param_has_attr(Type *p, const char *name);

/*! @brief Return the argument count of the parameter's first use of `name`, or
 * -1 when absent.
 */
int __builtin_ast_param_attr_arg_count(Type *p, const char *name);

/*! @brief Return the length the parameter's `[]` gave, or NULL.
 */
Node *__builtin_ast_param_array_bound(Type *p);

/*! @brief Return argument `index` of the parameter's first use of `name`, or
 * NULL.
 */
Node *__builtin_ast_param_attr_arg(Type *p, const char *name, int index);

/*! @brief Return 1 if a declaration of the function carries the custom
 * attribute `name`.
 */
int __builtin_ast_function_has_attr(Obj *fn, const char *name);

/*! @brief Return the argument count of the function's first use of `name`, or
 * -1 when absent.
 */
int __builtin_ast_function_attr_arg_count(Obj *fn, const char *name);

/*! @brief Return argument `index` of the function's first use of `name`, or
 * NULL.
 */
Node *__builtin_ast_function_attr_arg(Obj *fn, const char *name, int index);

/*! @brief Return the number of custom attribute uses on the parameter.
 */
int __builtin_ast_param_attr_count(Type *p);

/*! @brief Return the name of the parameter's attribute use `index`, or NULL.
 */
const char *__builtin_ast_param_attr_name_at(Type *p, int index);

/*! @brief Return the argument count of the parameter's attribute use `index`,
 * or -1.
 */
int __builtin_ast_param_attr_arg_count_at(Type *p, int index);

/*! @brief Return argument `arg` of the parameter's attribute use `index`, or
 * NULL.
 */
Node *__builtin_ast_param_attr_arg_at(Type *p, int index, int arg);

/*! @brief Create a while loop node.
 * @param cond The loop condition expression.
 * @param body The loop body statement, or NULL to attach one later with
 *             LoopSetBody (typically inside a WithLoop(loop) block).
 * @return A NK_FOR node (CCCC represents while as for with no init/inc),
 *         or NULL on error.
 * @details Convenience wrapper: MakeWhile(cond, body). Assigns the loop's
 *             own break/continue targets, so a body statement built with
 *             `break`/`continue` resolves against this loop -- see
 *             WithLoop/LoopSetBody (a Quote() body needs the loop pushed
 *             first, since a body argument is evaluated before this call
 *             runs).
 */
Node *__builtin_ast_while(Node *cond, Node *body);

/*! @brief Create a for loop node.
 * @param init Initialiser expression/statement (may be NULL).
 * @param cond Loop condition (may be NULL for infinite loop).
 * @param inc Increment expression (may be NULL).
 * @param body Loop body, or NULL to attach one later with LoopSetBody.
 * @return A NK_FOR node, or NULL on error.
 * @details Convenience wrapper: MakeFor(init, cond, inc, body). See
 *             MakeWhile for break/continue target details -- note only
 *             `body` gets loop-context treatment, not init/cond/inc.
 */
Node *__builtin_ast_for(Node *init, Node *cond, Node *inc, Node *body);

/*! @brief Create a do-while loop node.
 * @param body The loop body, or NULL to attach one later with LoopSetBody.
 * @param cond The loop condition (tested after each iteration).
 * @return A NK_DO node, or NULL on error.
 * @details Convenience wrapper: MakeDoWhile(body, cond). See MakeWhile for
 *             break/continue target details.
 */
Node *__builtin_ast_do_while(Node *body, Node *cond);

// Loop-building context
/*! @brief Establish loop as the current loop context, so an eagerly-parsed
 *           Quote("break;")/Quote("continue;") call made while it is
 *           active resolves against loop's own break/continue targets.
 * @param loop A loop node returned by MakeWhile/MakeFor/MakeDoWhile.
 * @details Call __builtin_ast_pop_loop (or use the WithLoop macro) to
 *             restore the previous loop context. Needed for a Quote() body
 *             passed to LoopSetBody.
 */
void __builtin_ast_push_loop(Node *loop);

/*! @brief Restore the loop context saved by the most recent push.
 * @details Inverse of __builtin_ast_push_loop; typically used through the
 *             @c WithLoop(loop) { ... } block helper, which performs the
 *             matching pop even on early exit.
 */
void __builtin_ast_pop_loop(void);

/*! @brief Attach body to loop (a node from MakeWhile/MakeFor/MakeDoWhile).
 * @param loop The loop node to attach the body to.
 * @param body The loop body statement.
 * @return loop, for chaining.
 * @details Convenience wrapper: LoopSetBody(loop, body). Typically called
 *             inside a @c WithLoop(loop) { ... } block so a
 *             Quote("break;")/Quote("continue;") call building body
 *             resolves against loop.
 */
Node *__builtin_ast_loop_set_body(Node *loop, Node *body);

// Function Generation
/*! @brief Create a new function object.
 * @param name The function name.
 * @param return_type The return type.
 * @return The newly created function object, or NULL on error.
 * @details The function is automatically added to the globals list
 *             and will be compiled when the main program is compiled.
 *             Convenience wrapper: MakeFunction(name, return_type).
 */
Obj *__builtin_ast_function(const char *name, Type *return_type);

/*! @brief Make a generated object visible at the current source position.
 * @param obj A function or global variable object created by the AST builders.
 * @param tok Optional representative token for diagnostics, or NULL.
 * @return A no-op Node on success, or NULL on invalid arguments.
 * @details Top-level explicit macro calls run at their source position.
 *             Call this after creating a function or global variable when
 *             later macro-generated code at the same parse point should be
 *             able to reference it without a handwritten declaration.
 *             Convenience wrapper: PublishNode(obj) / PublishNodeAt(obj, tok).
 */
Node *__builtin_ast_publish(Obj *obj, Token *tok);

/*! @brief Accept a generated type declaration as already published.
 * @param ty A type created by MakeStruct, MakeUnion,
 *           MakeEnum, or MakeTypedef.
 * @param tok Optional representative token for diagnostics, or NULL.
 * @return A no-op Node on success, or NULL on invalid arguments.
 * @details Generated type builders self-register in tag or typedef scope.
 *             This function lets PublishNode(type) be used uniformly; there
 *             is no separate convenience macro for this entry point.
 */
Node *__builtin_ast_publish_type(Type *ty, Token *tok);

/*! @brief Add a parameter to a function.
 * @param fn The function object.
 * @param name The parameter name.
 * @param type The parameter type.
 * @details Parameters are added in order. Call this multiple times
 *             for multiple parameters.  Convenience wrapper:
 *             FnAddParam(fn, name, type).
 */
void __builtin_ast_function_add_param(Obj *fn, const char *name, Type *type);

/*! @brief Set the body of a function.
 * @param fn The function object.
 * @param body The function body (a statement or block node).
 * @details If body is not already a NK_BLOCK, it will be wrapped in one.
 *             Convenience wrapper: FnSetBody(fn, body).
 */
void __builtin_ast_function_set_body(Obj *fn, Node *body);

/*! @brief Set whether a function has static linkage.
 * @param fn The function object.
 * @param is_static True for static linkage, false for external.
 * @details Convenience wrapper: FnSetStatic(fn, is_static).
 */
void __builtin_ast_function_set_static(Obj *fn, bool is_static);

/*! @brief Set whether a function is inline.
 * @param fn The function object.
 * @param is_inline True for inline, false otherwise.
 * @details Convenience wrapper: FnSetInline(fn, is_inline).
 */
void __builtin_ast_function_set_inline(Obj *fn, bool is_inline);

/*! @brief Set whether a function is variadic.
 * @param fn The function object.
 * @param is_variadic True for variadic, false otherwise.
 * @details Convenience wrapper: FnSetVariadic(fn, is_variadic).
 */
void __builtin_ast_function_set_variadic(Obj *fn, bool is_variadic);

// function prototype (forward declaration only, no body)
/*! @brief Create a function forward declaration (prototype) without a body.
 * @param name The function name.
 * @param return_type The return type.
 * @return The declaration Obj*, or NULL on error.
 * @details Use FnAddParam to add parameters and
 *             PublishNode to expose it in scope. A subsequent
 *             MakeFunction call with the same name will reuse this Obj and
 *             fill in the body.  Convenience wrapper: FnPrototype(name,
 * return_type).
 */
Obj *__builtin_ast_function_prototype(const char *name, Type *return_type);

// Programmatic Attribute Application
/*! @brief Apply an attribute string to a programmatically created function.
 * @param fn The function object to attribute (created by MakeFunction).
 * @param attr_text Attribute text as it would appear between [[ and ]] in
 * source, e.g. "cccc::test", "cccc::test(suite=\"gen\", timeout=5000)",
 *                  "nodiscard", "nodiscard(\"always check\")", or "@myattr".
 *                  GNU form __attribute__((…)) is also accepted as the full
 * string.
 * @details Parses attr_text through the existing attribute pipeline and applies
 *             the result to fn.  Supports mode attrs (test/build/
 *             test_setup/test_teardown), standard C23/GNU attrs (nodiscard,
 * noreturn, pure, aligned, …), and custom attribute handlers. cccc::comptime
 * cannot be applied this way and will error. Convenience wrapper:
 * AddAttribute(fn, text).
 */
void __builtin_ast_add_attribute(Obj *fn, const char *attr_text);

// struct/union/enum/typedef type builders
/*! @brief Create and expose a new named struct type.
 * @param name The struct tag name.
 * @return The new Type*, or NULL on error.
 * @details Use StructAddField to add fields after creation.
 *             The type is immediately visible via FindType(name).
 *             Convenience wrapper: MakeStruct(name).
 */
Type *__builtin_ast_make_struct(const char *name);

/*! @brief Create and expose a new named union type.
 * @param name The union tag name.
 * @return The new union Type*, or NULL on error.
 * @details Convenience wrapper: MakeUnion(name).
 */
Type *__builtin_ast_make_union(const char *name);

/*! @brief Append a field to a struct or union and recompute its layout.
 * @param ty The struct or union type to modify.
 * @param name The field name.
 * @param field_type The field's type.
 * @return ty on success, or NULL on error.
 * @details For struct types, offsets are recalculated from scratch after
 *             each field addition. For union types, all fields stay at offset 0
 *             and the union size is updated to the maximum field size.
 *             Convenience wrapper: StructAddField(ty, name, field_type).
 */
Type *__builtin_ast_struct_add_field(Type *ty, const char *name,
                                     Type *field_type);

/*! @brief Create and expose a new named enum type.
 * @param name The enum tag name.
 * @return The new enum Type*, or NULL on error.
 * @details Use EnumAddConstant to add constants after creation.
 *             Convenience wrapper: MakeEnum(name).
 */
Type *__builtin_ast_make_enum(const char *name);

/*! @brief Add a named constant to an enum type and expose it in scope.
 * @param ty The enum type.
 * @param name The constant name.
 * @param value The constant integer value.
 * @details The constant is appended to ty->enum_constants and also pushed
 *             into the current scope so it is usable as an integer constant in
 *             subsequently compiled code.  Convenience wrapper:
 *             EnumAddConstant(ty, name, value).
 */
void __builtin_ast_enum_add_constant(Type *ty, const char *name, int64_t value);

/*! @brief Register a typedef alias for a type and expose it in scope.
 * @param name The typedef name.
 * @param underlying The aliased type.
 * @return The aliased type after registration, or NULL on invalid arguments.
 * @details After this call, FindType(name) resolves to underlying and
 *             subsequently compiled code can use name as a type name.
 *             Convenience wrapper: MakeTypedef(name, underlying).
 */
Type *__builtin_ast_make_typedef(const char *name, Type *underlying);

// Global Variable Generation
/*! @brief Create a new named global variable definition.
 * @param name The variable name (must be unique among globals).
 * @param ty   The variable type.  Use MakeArray(char_ty, len) for byte
 *             arrays so that the size matches the init_data length.
 * @return The new Obj*, or NULL on error.
 * @details The variable is registered in vm->compiler.globals.  For inline
 *             macros the capture loop will stash it in macro_globals and emit
 *             an extern declaration into every input file's token stream so
 *             the parser can resolve references.
 *             Convenience wrapper: GlobalVar(name, ty).
 */
Obj *__builtin_ast_global_var(const char *name, Type *ty);

/*! @brief Set the initial data for a generated global variable.
 * @param var  The global variable object.
 * @param data Pointer to the raw byte data.
 * @param len  Number of bytes to copy.  Must equal var->ty->size.
 * @details Convenience wrapper: GlobalVarSetInitData(var, data, len).
 */
void __builtin_ast_global_var_set_init_data(Obj *var, const char *data,
                                            int len);

/*! @brief Set the static (internal linkage) flag on a generated global.
 * @param var       The global variable object.
 * @param is_static True for internal linkage (file-scope static).
 * @details Convenience wrapper: GlobalVarSetStatic(var, is_static).
 */
void __builtin_ast_global_var_set_static(Obj *var, bool is_static);

// Function-building context
/*! @brief Establish fn as the "function currently being built" so that
 *           Quote("return x;") applies the correct implicit return-type cast.
 * @param fn The generated function whose return type should be used.
 * @details Call __builtin_ast_pop_fn (or use the WithFn macro) to
 *             restore the previous context.  execute_pragma_macro always
 *             restores current_fn after the macro returns, so unmatched pushes
 *             cannot leak into the main parse/codegen pass.  There is no
 *             1:1 convenience macro; use the @c WithFn(fn) { ... } block
 *             helper to bracket push/pop pairs in a macro body.
 */
void __builtin_ast_push_fn(Obj *fn);

/*! @brief Restore the function context saved by the most recent push.
 * @details Inverse of __builtin_ast_push_fn; typically used through the
 *             @c WithFn(fn) { ... } block helper, which performs the
 *             matching pop even on early exit.
 */
void __builtin_ast_pop_fn(void);

/*! @def MakeWhile
 * @brief Create a while loop node.
 * @param cond The loop condition expression.
 * @param body The loop body statement. */
#define MakeWhile(cond, body) __builtin_ast_while(cond, body)

/*! @def MakeFor
 * @brief Create a for loop node.
 * @param init Initialiser expression/statement (may be NULL).
 * @param cond Loop condition (may be NULL for infinite loop).
 * @param inc Increment expression (may be NULL).
 * @param body Loop body. */
#define MakeFor(init, cond, inc, body) __builtin_ast_for(init, cond, inc, body)

/*! @def MakeDoWhile
 * @brief Create a do-while loop node.
 * @param body The loop body.
 * @param cond The loop condition (tested after each iteration). */
#define MakeDoWhile(body, cond) __builtin_ast_do_while(body, cond)

/*! @def LoopSetBody
 * @brief Attach body to loop (from MakeWhile/MakeFor/MakeDoWhile).
 * @param loop The loop node to attach the body to.
 * @param body The loop body statement. */
#define LoopSetBody(loop, body) __builtin_ast_loop_set_body(loop, body)

/*! @def WithLoop
 * @brief Scoped block establishing loop as the current loop context, so an
 *          eager Quote("break;")/Quote("continue;") call inside the block
 *          resolves against loop's own break/continue targets.
 * @param loop A loop node returned by MakeWhile/MakeFor/MakeDoWhile. */
#define WithLoop(loop)                                                         \
    for (int _cccc_loop_ctx_ = (__builtin_ast_push_loop((loop)), 1);           \
         _cccc_loop_ctx_; _cccc_loop_ctx_ = (__builtin_ast_pop_loop(), 0))

/*! @def AttrTargetKind
 * @brief Return the kind of declaration decorated by a custom attribute.
 * @param target The attribute target to inspect. */
#define AttrTargetKind(target) __builtin_attr_target_kind(target)

/*! @def AttrTargetName
 * @brief Return the decorated declaration's source name, when available.
 * @param target The attribute target to inspect. */
#define AttrTargetName(target) __builtin_attr_target_name(target)

/*! @def AttrTargetNamespace
 * @brief Return the namespace of the attribute that reached the handler,
 * `"cccc"` for `@name`.
 * @param target The attribute target to inspect. */
#define AttrTargetNamespace(target) __builtin_attr_target_namespace(target)

/*! @def AttrTargetSpelling
 * @brief Return the spelled name of the attribute that reached the handler,
 * without its namespace.
 * @param target The attribute target to inspect. */
#define AttrTargetSpelling(target) __builtin_attr_target_spelling(target)

/*! @def AttrTargetType
 * @brief Return the decorated declaration's type.
 * @param target The attribute target to inspect. */
#define AttrTargetType(target) __builtin_attr_target_type(target)

/*! @def AttrTargetObj
 * @brief Return the decorated function or global object, or NULL for type
 * targets.
 * @param target The attribute target to inspect. */
#define AttrTargetObj(target) __builtin_attr_target_obj(target)

/*! @def AttrTargetToken
 * @brief Return a source token for the decorated declaration.
 * @param target The attribute target to inspect. */
#define AttrTargetToken(target) __builtin_attr_target_token(target)

/*! @def AttrTargetTokens
 * @brief Return the attribute's arguments as written, or NULL when there are
 * none. For a handler declared with the `tokens` option.
 * @param target The attribute target to inspect. */
#define AttrTargetTokens(target) __builtin_attr_target_tokens(target)

/*! @def AttrTargetMember
 * @brief Return the attributed member of an ATTR_TARGET_MEMBER target.
 * @param target The attribute target to inspect. */
#define AttrTargetMember(target) __builtin_attr_target_member(target)

/*! @def AttrTargetOwner
 * @brief Return the struct or union declaring an ATTR_TARGET_MEMBER target's
 * member, or the function type of an ATTR_TARGET_PARAM target.
 * @param target The attribute target to inspect. */
#define AttrTargetOwner(target) __builtin_attr_target_owner(target)

/*! @def AttrTargetParam
 * @brief Return the attributed parameter's type of an ATTR_TARGET_PARAM target.
 * @param target The attribute target to inspect. */
#define AttrTargetParam(target) __builtin_attr_target_param(target)

/*! @def AttrTargetParamIndex
 * @brief Return the position of an ATTR_TARGET_PARAM target in its parameter
 * list, or -1.
 * @param target The attribute target to inspect. */
#define AttrTargetParamIndex(target) __builtin_attr_target_param_index(target)

/*! @def MemberHasAttr
 * @brief Return 1 if the member carries the custom attribute `name`.
 * @param m The member. @param name `"name"` for a `cccc` attribute, else
 * `"ns::name"`. */
#define MemberHasAttr(m, name) __builtin_ast_member_has_attr(m, name)

/*! @def MemberAttrArgCount
 * @brief Return the argument count of the first use of `name`, or -1 if absent.
 * @param m The member. @param name Attribute name. */
#define MemberAttrArgCount(m, name) __builtin_ast_member_attr_arg_count(m, name)

/*! @def MemberAttrArg
 * @brief Return argument `i` of the first use of `name` as an expression node.
 * @param m The member. @param name Attribute name. @param i Argument index. */
#define MemberAttrArg(m, name, i) __builtin_ast_member_attr_arg(m, name, i)

/*! @def MemberDefault
 * @brief The default value of a member, or NULL. Use it inside WithFn.
 * @param m The member. */
#define MemberDefault(m) __builtin_ast_member_default(m)

/*! @def MemberAttrCount
 * @brief Return the number of custom attribute uses on the member.
 * @param m The member. */
#define MemberAttrCount(m) __builtin_ast_member_attr_count(m)

/*! @def MemberAttrNameAt
 * @brief Return the name of attribute use `i`.
 * @param m The member. @param i Use index. */
#define MemberAttrNameAt(m, i) __builtin_ast_member_attr_name_at(m, i)

/*! @def MemberAttrArgCountAt
 * @brief Return the argument count of attribute use `i`.
 * @param m The member. @param i Use index. */
#define MemberAttrArgCountAt(m, i) __builtin_ast_member_attr_arg_count_at(m, i)

/*! @def MemberAttrArgAt
 * @brief Return argument `j` of attribute use `i` as an expression node.
 * @param m The member. @param i Use index. @param j Argument index. */
#define MemberAttrArgAt(m, i, j) __builtin_ast_member_attr_arg_at(m, i, j)

/*! @def ParamHasAttr
 * @brief Return 1 if the parameter carries the custom attribute `name`.
 * @param p The parameter type (from TypeParamAt). @param name `"name"` for a
 * `cccc` attribute, else `"ns::name"`. */
#define ParamHasAttr(p, name) __builtin_ast_param_has_attr(p, name)

/*! @def ParamAttrArgCount
 * @brief Return the argument count of the first use of `name`, or -1 if absent.
 * @param p The parameter type. @param name Attribute name. */
#define ParamAttrArgCount(p, name) __builtin_ast_param_attr_arg_count(p, name)

/*! @def ParamArrayBound
 *  @brief The length a parameter's `[]` gave, or NULL. It names parameters as
 *         an attribute argument does.
 */
#define ParamArrayBound(p) __builtin_ast_param_array_bound(p)

/*! @def ParamAttrArg
 * @brief Return argument `i` of the first use of `name` as an expression node.
 * @param p The parameter type. @param name Attribute name. @param i Argument
 * index. */
#define ParamAttrArg(p, name, i) __builtin_ast_param_attr_arg(p, name, i)

/*! @def FnHasAttr
 * @brief Return 1 if a declaration of the function carries the custom attribute
 * `name`. One after the `*` of a pointer result is on the result instead: use
 * ParamHasAttr(TypeReturnType(...), name).
 * @param fn The function object. @param name `"name"` for a `cccc` attribute,
 * else `"ns::name"`. */
#define FnHasAttr(fn, name) __builtin_ast_function_has_attr(fn, name)

/*! @def FnAttrArgCount
 * @brief Return the argument count of the first use of `name`, or -1 if absent.
 * @param fn The function object. @param name Attribute name. */
#define FnAttrArgCount(fn, name) __builtin_ast_function_attr_arg_count(fn, name)

/*! @def FnAttrArg
 * @brief Return argument `i` of the first use of `name` as an expression node.
 * It can name the function's parameters: see NodeParamIndex.
 * @param fn The function object. @param name Attribute name. @param i Argument
 * index. */
#define FnAttrArg(fn, name, i) __builtin_ast_function_attr_arg(fn, name, i)

/*! @def ParamAttrCount
 * @brief Return the number of custom attribute uses on the parameter.
 * @param p The parameter type. */
#define ParamAttrCount(p) __builtin_ast_param_attr_count(p)

/*! @def ParamAttrNameAt
 * @brief Return the name of attribute use `i`.
 * @param p The parameter type. @param i Use index. */
#define ParamAttrNameAt(p, i) __builtin_ast_param_attr_name_at(p, i)

/*! @def ParamAttrArgCountAt
 * @brief Return the argument count of attribute use `i`.
 * @param p The parameter type. @param i Use index. */
#define ParamAttrArgCountAt(p, i) __builtin_ast_param_attr_arg_count_at(p, i)

/*! @def ParamAttrArgAt
 * @brief Return argument `j` of attribute use `i` as an expression node.
 * @param p The parameter type. @param i Use index. @param j Argument index. */
#define ParamAttrArgAt(p, i, j) __builtin_ast_param_attr_arg_at(p, i, j)

/*! @def MakeFunction
 * @brief Create a new function object, automatically added to the globals list.
 * @param name The function name.
 * @param ret_type The return type. */
#define MakeFunction(name, ret_type) __builtin_ast_function(name, ret_type)

/*! @def PublishNode
 * @brief Make a generated declaration visible at the current source position.
 * @param decl An Obj* (function/global) or Type* created by the AST builders.
 * @details Dispatches on the argument's type via _Generic: Obj* goes to
 * __builtin_ast_publish, Type* to __builtin_ast_publish_type. */
#define PublishNode(decl)                                                      \
    _Generic((decl),                                                           \
        Obj *: __builtin_ast_publish,                                          \
        Type *: __builtin_ast_publish_type)((decl), 0)

/*! @def PublishNodeAt
 * @brief Like PublishNode, but attaches an explicit diagnostic token.
 * @param decl An Obj* (function/global) or Type* created by the AST builders.
 * @param tok Representative token for diagnostics, or NULL. */
#define PublishNodeAt(decl, tok)                                               \
    _Generic((decl),                                                           \
        Obj *: __builtin_ast_publish,                                          \
        Type *: __builtin_ast_publish_type)((decl), (tok))

/*! @def FnAddParam
 * @brief Add a parameter to a function.
 * @param fn The function object.
 * @param name The parameter name.
 * @param type The parameter type.
 * @details Call once per parameter, in order. */
#define FnAddParam(fn, name, type)                                             \
    __builtin_ast_function_add_param(fn, name, type)

/*! @def FnSetBody
 * @brief Set the body of a function.
 * @param fn The function object.
 * @param body The function body (a statement or block node).
 * @details Any local declared while building @c body — e.g. `int x = 1;`
 *          inside a @c Quote() template, or a var created by
 *          @c MakeLocalVar / @c MakeCompoundLiteral — is attached to @c fn,
 *          whether or not this call happens inside a @c WithFn(fn) block.
 *          @c WithFn is still required to give @c Quote("return x;") the
 *          function's return type for its implicit cast, and to target
 *          @c MakeLocalVar at @c fn from outside a template. */
#define FnSetBody(fn, body) __builtin_ast_function_set_body(fn, body)

/*! @def FnSetStatic
 * @brief Set whether a function has static linkage.
 * @param fn The function object.
 * @param is_static True for static linkage, false for external. */
#define FnSetStatic(fn, is_static)                                             \
    __builtin_ast_function_set_static(fn, is_static)

/*! @def FnSetInline
 * @brief Set whether a function is inline.
 * @param fn The function object.
 * @param is_inline True for inline, false otherwise. */
#define FnSetInline(fn, is_inline)                                             \
    __builtin_ast_function_set_inline(fn, is_inline)

/*! @def FnSetVariadic
 * @brief Set whether a function is variadic.
 * @param fn The function object.
 * @param is_variadic True for variadic, false otherwise. */
#define FnSetVariadic(fn, is_variadic)                                         \
    __builtin_ast_function_set_variadic(fn, is_variadic)

// function forward declaration / prototype builder
// Creates a declaration-only Obj (no body); use FnAddParam for
// parameters and PublishNode to make it visible in scope.
/*! @def FnPrototype
 * @brief Create a function forward declaration (prototype) without a body.
 * @param name The function name.
 * @param ret The return type.
 * @details Use FnAddParam for parameters and PublishNode to expose it in
 * scope. A published prototype that never receives a body via FnSetBody
 * still appears in `--lowered`/`-m` output as a bare declaration. */
#define FnPrototype(name, ret) __builtin_ast_function_prototype(name, ret)

// Mode attribute registration for AST-generated functions.
// generic attribute application and convenience shorthands.
// Use AddAttribute(fn, "cccc::test(suite=\"s\", timeout=5000)") for
// fine-grained control.
/*! @def AddAttribute
 * @brief Apply an attribute string to a programmatically created function.
 * @param fn The function object to attribute (created by MakeFunction).
 * @param text Attribute text as it would appear between [[ and ]], e.g.
 * "cccc::test", "nodiscard", or "@myattr". */
#define AddAttribute(fn, text) __builtin_ast_add_attribute(fn, text)

/*! @def MarkAsTest
 * @brief Shorthand for @c AddAttribute(fn, "cccc::test").
 * @param fn The function object. */
#define MarkAsTest(fn) AddAttribute(fn, "cccc::test")

/*! @def MarkAsBuild
 * @brief Shorthand for @c AddAttribute(fn, "cccc::build").
 * @param fn The function object. */
#define MarkAsBuild(fn) AddAttribute(fn, "cccc::build")

// struct/union/enum/typedef type builders
// Build a new named aggregate and expose it so GetType(name) resolves it.
//
//   Type *s = MakeStruct("Point");
//   StructAddField(s, "x", GetType("int"));
//   StructAddField(s, "y", GetType("int"));
//
// StructAddField works for both struct and union types.
// MakeTypedef registers name as an alias for underlying and returns the aliased
// type (a scalar gets its own copy; an aggregate keeps its identity).
// EnumAddConstant adds a constant to the enum AND to scope (usable as int).
/*! @def MakeStruct
 * @brief Create and expose a new named struct type.
 * @param name The struct tag name.
 * @details Use StructAddField to add fields after creation. */
#define MakeStruct(name) __builtin_ast_make_struct(name)

/*! @def MakeUnion
 * @brief Create and expose a new named union type.
 * @param name The union tag name. */
#define MakeUnion(name) __builtin_ast_make_union(name)

/*! @def StructAddField
 * @brief Append a field to a struct or union and recompute its layout.
 * @param ty The aggregate type.
 * @param name The field name.
 * @param field_type The field's type. */
#define StructAddField(ty, name, field_type)                                   \
    __builtin_ast_struct_add_field(ty, name, field_type)

/*! @def MakeEnum
 * @brief Create and expose a new named enum type.
 * @param name The enum tag name.
 * @details Use EnumAddConstant to add constants after creation. */
#define MakeEnum(name) __builtin_ast_make_enum(name)

/*! @def EnumAddConstant
 * @brief Add a named constant to an enum type and expose it in scope.
 * @param ty The enum type.
 * @param name The constant name.
 * @param value The constant's value. */
#define EnumAddConstant(ty, name, value)                                       \
    __builtin_ast_enum_add_constant(ty, name, value)

/*! @def MakeTypedef
 * @brief Register a typedef alias for a type and expose it in scope.
 * @param name The typedef name.
 * @param underlying The aliased type. */
#define MakeTypedef(name, underlying)                                          \
    __builtin_ast_make_typedef(name, underlying)

// Global variable generation
/*! @def GlobalVar
 * @brief Create a new named global variable definition.
 * @param name The variable name (must be unique among globals).
 * @param ty The variable type. */
#define GlobalVar(name, ty) __builtin_ast_global_var(name, ty)

/*! @def GlobalVarSetInitData
 * @brief Set the initial data for a generated global variable.
 * @param var The global variable object.
 * @param data Pointer to the raw byte data.
 * @param len Number of bytes to copy (must equal var's type size). */
#define GlobalVarSetInitData(var, data, len)                                   \
    __builtin_ast_global_var_set_init_data(var, data, len)

/*! @def GlobalVarSetStatic
 * @brief Set the static (internal linkage) flag on a generated global.
 * @param var The global variable object.
 * @param is_static True for internal (file-scope static) linkage. */
#define GlobalVarSetStatic(var, is_static)                                     \
    __builtin_ast_global_var_set_static(var, is_static)

// Function-building context
// Usage:
//   WithFn(fn) {
//       FnSetBody(fn, Quote("return 42;"));
//   }
// Inside the block, current_fn is set to fn so Quote("return x;") casts
// to the correct return type.  The pop always runs even on early exit.
/*! @def WithFn
 * @brief Block helper: establishes @a fn as the current function-building
 * context so @c Quote("return x;") applies the correct return-type cast.
 * @param fn The generated function whose return type should be used.
 * @details Implemented as a single-iteration for loop; the pop runs in the loop
 * increment. Exit the block with `continue`, not `break` — `break` skips the
 * increment and leaves the context unrestored. */
#define WithFn(fn)                                                             \
    for (int _cccc_fn_ctx_ = (__builtin_ast_push_fn((fn)), 1); _cccc_fn_ctx_;  \
         _cccc_fn_ctx_     = (__builtin_ast_pop_fn(), 0))

// GenerateSum/GenerateMap/GenerateReduce/GenerateFilter
// -- FP-style array generators. Each publishes a single function named after
// elem_ty's spelling (via TypeCName, since builtin scalar types have no
// TypeName): sum_<T>, map_<T>, reduce_<T>, filter_<T>. Implemented as plain
// C functions in reflection.c (registered via cc_register_cfunc) rather than
// comptime functions, so they're callable from any [[cccc::comptime]] context,
// not just from within reflection.h's own macro program.
/*! @brief Publish `T sum_T(T *arr, size_t n)` summing all elements.
 * @details Convenience wrapper: GenerateSum(elem_type).
 */
void __builtin_generate_sum(Type *elem_ty);

/*! @brief Publish `void map_T(T *arr, size_t n, T *out, T (*f)(T))`,
 *   writing `f(arr[i])` into `out[i]` for each element.
 * @details Convenience wrapper: GenerateMap(elem_type).
 */
void __builtin_generate_map(Type *elem_ty);

/*! @brief Publish `T reduce_T(T *arr, size_t n, T init, T (*f)(T, T))`,
 *   folding `f` over the array starting from `init`.
 * @details Convenience wrapper: GenerateReduce(elem_type).
 */
void __builtin_generate_reduce(Type *elem_ty);

/*! @brief Publish `void filter_T(T *arr, size_t n, T *out, size_t *out_n,
 *   bool (*pred)(T))`, writing elements matching `pred` into `out` and
 *   setting `*out_n` to the match count.
 * @details Convenience wrapper: GenerateFilter(elem_type).
 */
void __builtin_generate_filter(Type *elem_ty);

/*! @def GenerateSum
 * @brief Publish @c T @c sum_T(T @c *arr, size_t @c n) summing all elements.
 * @param elem_type The element type T. */
#define GenerateSum(elem_type) __builtin_generate_sum(elem_type)

/*! @def GenerateMap
 * @brief Publish @c void @c map_T(T @c *arr, size_t @c n, T @c *out, T @c
 * (*f)(T)).
 * @param elem_type The element type T. */
#define GenerateMap(elem_type) __builtin_generate_map(elem_type)

/*! @def GenerateReduce
 * @brief Publish @c T @c reduce_T(T @c *arr, size_t @c n, T @c init, T @c
 * (*f)(T, T)).
 * @param elem_type The element type T. */
#define GenerateReduce(elem_type) __builtin_generate_reduce(elem_type)

/*! @def GenerateFilter
 * @brief Publish @c void @c filter_T(T @c *arr, size_t @c n, T @c *out, size_t
 * @c *out_n, bool @c (*pred)(T)).
 * @param elem_type The element type T. */
#define GenerateFilter(elem_type) __builtin_generate_filter(elem_type)

#ifdef __cplusplus
}
#endif
