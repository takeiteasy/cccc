/*! @file
 * @brief Quoting, macro expansion, varargs, passes and comptime variables.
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

/*! @brief Generate a unique identifier string for macro-created symbols.
 * @param prefix Prefix for the generated name.
 * @return An arena-allocated string of the form "<prefix>__<n>".
 * @details Convenience wrapper: Gensym(prefix).
 */
const char *__builtin_gensym(const char *prefix);

/*! @brief The value of `--plugin-opt=key=value` (the last one given for
 *  @a key), or NULL.
 * @details Convenience wrapper: PluginOption(key). */
const char *__builtin_plugin_option(const char *key);

/*! @brief Lisp-style single-step macro expansion (macroexpand-1 semantics).
 * @details If @a node is an @c NK_MACRO_CALL node, execute the macro once
 *             and return the resulting node without splicing it into the AST
 *             or recursing into nested macro calls. If @a node is not a macro
 *             call, it is returned unchanged (identity).
 *             Convenience wrapper: MacroExpand1(node).
 * @param node The node to (possibly) expand.
 * @return The expanded node, or @a node itself if it is not a macro call.
 */
Node *__builtin_macroexpand_1(Node *node);

/*! @brief Lisp-style full macro expansion.
 * @details Repeatedly calls @c __builtin_macroexpand_1 on the top-level node
 *             until it is no longer an @c NK_MACRO_CALL (i.e. the form is
 *             stable). Does not recurse into child nodes. Respects the VM's
 *             @c macro_recursion_limit.  Convenience wrapper:
 * MacroExpand(node).
 * @param node The node to fully expand.
 * @return The fully expanded node, or @a node itself if it is not a macro call.
 */
Node *__builtin_macroexpand(Node *node);

/*! @brief Return the number of variadic arguments for the active macro call.
 * @return Number of arguments after the fixed parameters.
 */
int __builtin_ast_vararg_count(void);

/*! @brief Return an inline macro's variadic AST argument by zero-based index.
 * @param index Zero-based variadic argument index.
 * @return The argument node.
 * @details Emits a compile-time error if @a index is out of range or the
 *             active macro call is a global-generation string macro.
 */
Node *__builtin_ast_vararg_at(int index);

/*! @brief Return an inline macro's variadic AST arguments as an array.
 * @return Borrowed array of variadic argument nodes, or NULL when the active
 *         inline macro call has no variadic arguments.
 * @details The returned array is read-only and valid only for the current
 *             macro call's lifetime. It shares nodes with the original macro
 *             arguments and does not consume or clone them. Emits a
 *             compile-time error if the active macro call is a
 *             global-generation string macro.
 */
Node **__builtin_ast_varargs_as_array(void);

/*! @brief Return a global-generation macro's stringified variadic argument.
 * @param index Zero-based variadic argument index.
 * @return The stringified token argument.
 * @details Emits a compile-time error if @a index is out of range or the
 *             active macro call is an inline AST macro.
 */
const char *__builtin_ast_vararg_str_at(int index);

/*! @brief Parse a C code template string into an AST node, substituting
 *           splice points with the provided argument nodes.
 * @param tmpl A C expression or statement as a string literal.
 *
 *   **Scalar splices** — replace a single position with one node:
 *     - `$1`, `$2`, ... positional (1-indexed, reorderable, reusable).
 *     - `$$` sequential (left-to-right); cannot be mixed with `$N`.
 *
 *   **List splices** — expand a statement-position placeholder into a chain
 *   of N statements:
 *     - `$@1`, `$@2`, ... positional list splice.  The argument must be a
 *       `->next`-linked node chain (see `NodeList` / `__builtin_node_list`).
 *       Each `$@k;` in the template is replaced by the entire chain.
 *     - `$@` sequential list splice, parallel to `$$`.
 *     - List splice identifiers (`$@k`) may share their index with scalar
 *       splices (`$k`) in the same template, but positional and incremental
 *       styles cannot be mixed within one template.
 *
 *   List splices are valid in statement-list position (inside a `{ ... }`
 *   block), direct call-argument position, or compound-literal initializer
 *   lists. Using `$@k` as an expression operand is a compile-time error.
 *
 * @param ... Node* arguments corresponding to the splice points.
 * @return The parsed and substituted AST node, or NULL on error.
 * @details Template is parsed and substituted at macro-execution (compile)
 *             time; there is no runtime overhead.  Expressions and statements
 *             are auto-detected. The variadic form supports up to 64 splice
 *             nodes; use __builtin_quote_n for larger node arrays.
 *             Convenience wrapper: Quote(tmpl, ...).
 */
Node *__builtin_quote(const char *tmpl, ...);

/*! @brief Array-form quasi-quote that validates the caller-provided splice
 *           count and supports larger node arrays than the variadic form.
 * @param tmpl A C expression or statement as a string literal with `$N` / `$@N`
 *             splice points.
 * @param nodes Array of Node* splice arguments.
 * @param count Length of the nodes array.  If any $K in the template exceeds
 *              count, a compile-time error is emitted.
 * @return The parsed and substituted AST node, or NULL on error.
 * @details Convenience wrapper: QuoteN(tmpl, nodes, count).
 */
Node *__builtin_quote_n(const char *tmpl, Node **nodes, int count);

/*! @brief Build a `->next`-linked node chain from an array, returning the
 *           head.  Use the result as the argument to a `$@k` list splice.
 * @param nodes Array of Node* to link together.  Every one of the `count`
 *              elements must be non-NULL.
 * @param count Number of elements in the array.
 * @return Head of the chain, or NULL if count == 0 or nodes is NULL.
 * @details A single node is a valid chain of length 1.  An existing
 *             `->next` chain (e.g. `__builtin_ast_block(...)->body`) can also
 * be passed directly as the splice argument without going through this helper.
 * Convenience wrapper: NodeList(nodes, count).
 */
Node *__builtin_node_list(Node **nodes, int count);

/*! @brief Register a hook for member calls on a struct or union.
 * @details `v.member(args)` and `p->member(args)` on a type with no such member
 *          call `hook`, a `[[cccc::comptime]]` function `Node *hook(Node *recv,
 * ...)`. `recv` is the receiver as an lvalue; the call's arguments follow as
 *          variadic nodes. The result replaces the call and is typed in place.
 */
void __builtin_register_constructor(Obj *fn);
void __builtin_register_member_hook(Type *ty, const char *member, Obj *hook);

/*! @brief Make a function a method of a struct or union.
 * @details `v.name(args)` and `p->name(args)` call `fn` with the receiver
 *          first. With `is_static` the function has no receiver.
 */
void __builtin_register_method(Obj *fn, Type *ty, const char *name,
                               bool is_static);

/*! @brief The kinds of pass RegisterPass takes. */
typedef enum PassKind {
    PASS_FUNCTION,
    PASS_UNIT,
    PASS_VARIABLE,
    PASS_ANALYSIS
} PassKind;

/*! @brief Register a pass that runs after the unit is parsed and expanded.
 * @details `PASS_FUNCTION` takes a `[[cccc::comptime]]` function `Node
 *          *pass(Obj *fn)` that runs on every function with a body. It
 *          returns the new body, or NULL to keep the old one. `PASS_UNIT`
 *          takes `void pass(void)`, which runs once after the other passes
 *          and can walk `GlobalAt` or generate functions. `PASS_VARIABLE`
 *          takes `void pass(Obj *var)`, which runs on every variable of static
 *          storage that has an initializer. `PASS_ANALYSIS` takes `void
 *          pass(Obj *fn)`, which runs on every function with a body before
 *          any function pass and may not change it. Passes of one kind run in
 *          registration order.
 */
void __builtin_register_pass(int kind, Obj *pass);

/*! @brief Emit one raw preprocessor directive line into generated output.
 * @param line Complete directive text, for example "#ifdef _WIN32".
 * @details Convenience wrapper: EmitDirective(line).
 */
void __builtin_emit_directive(const char *line);

// Convenience Macros (automatically pass VM)
// Quasi-quoting helpers (ticket #1)
/*! @def Quote
 * @brief Parse a C code template string into an AST node, substituting `$N` /
 * `$@N` splice points with the given argument nodes.
 * @param tmpl A C expression or statement as a string literal with splice
 * points.
 * @param ... Node* arguments corresponding to the splice points (up to 64; use
 * QuoteN for more).
 * @note A template with more than one top-level statement does not need
 * explicit braces:
 *       @c Quote("a; b; return c;") and @c Quote("{ a; b; return c; }") parse
 * to the same block, and every statement is kept either way. A @c ';' inside a
 * nested
 *       @c (...)/[...]/{...} (e.g. a @c for(a;b;c) header) is not treated as a
 * top-level separator. Any tokens left unparsed once the template's
 * statement(s) or expression have been consumed are a compile error rather than
 * being silently discarded. */
#define Quote(tmpl, ...) __builtin_quote(tmpl, ##__VA_ARGS__)

/*! @def QuoteN
 * @brief Array-form quasi-quote that validates the splice count and supports
 * more nodes than Quote's variadic form.
 * @param tmpl Template string with `$N` / `$@N` splice points.
 * @param nodes Array of Node* splice arguments.
 * @param count Length of the nodes array.
 * @note See @ref Quote for the multi-statement and trailing-token parsing
 * rules. */
#define QuoteN(tmpl, nodes, count) __builtin_quote_n(tmpl, nodes, count)

// Build a ->next-linked chain from a compound-literal array for $@k splices:
//   NodeList((Node*[]){ a, b, c }, 3)
/*! @def NodeList
 * @brief Build a `->next`-linked node chain from an array, for use as a `$@k`
 * list-splice argument.
 * @param nodes Array of Node* to link together.
 * @param count Number of elements in the array. */
#define NodeList(nodes, count) __builtin_node_list(nodes, count)

/*! @def Gensym
 * @brief Generate a unique identifier string for macro-created symbols.
 * @param prefix Prefix for the generated name. */
#define Gensym(prefix) __builtin_gensym(prefix)

#define PluginOption(key) __builtin_plugin_option(key)

/*! @def MacroExpand1
 * @brief Lisp-style single-step macro expansion (@c macroexpand-1 semantics).
 * @param node The node to (possibly) expand. */
#define MacroExpand1(node) __builtin_macroexpand_1(node)

/*! @def MacroExpand
 * @brief Lisp-style full macro expansion; repeats MacroExpand1 until the form
 * is stable.
 * @param node The node to fully expand. */
#define MacroExpand(node) __builtin_macroexpand(node)

/*! @def VarargCount
 * @brief Return the number of variadic arguments for the active macro call. */
#define VarargCount() __builtin_ast_vararg_count()

/*! @def VarargAt
 * @brief Return an inline macro's variadic AST argument by zero-based index.
 * @param i Zero-based variadic argument index. */
#define VarargAt(i) __builtin_ast_vararg_at(i)

/*! @def VarargAsArray
 * @brief Return an inline macro's variadic AST arguments as a borrowed array.
 */
#define VarargAsArray() __builtin_ast_varargs_as_array()

/*! @def VarargStrAt
 * @brief Return a global-generation macro's stringified variadic argument by
 * index.
 * @param i Zero-based variadic argument index. */
#define VarargStrAt(i)                           __builtin_ast_vararg_str_at(i)

/*! @def RegisterPass
 * @brief Register a comptime function as a pass.
 * @param kind PASS_FUNCTION, PASS_UNIT, PASS_VARIABLE or PASS_ANALYSIS.
 * @param pass The comptime function, as `__cccc_reflect(fn)`. */
#define RegisterPass(kind, pass) __builtin_register_pass(kind, pass)

/*! @def RegisterMemberHook
 * @brief Register a comptime function for `v.member(...)` calls.
 * @param ty The struct or union type.
 * @param member The member name the call uses.
 * @param hook The comptime function, as `__cccc_reflect(fn)`. */
#define RegisterMemberHook(ty, member, hook)                                   \
    __builtin_register_member_hook(ty, member, hook)

/*! @def RegisterMethod
 * @brief Make `v.name(...)` call a function with `v` as its first argument.
 * @param fn The function. Its first parameter is `ty` or a pointer to it.
 * @param ty The struct or union type.
 * @param name The name the call uses. */
#define RegisterMethod(fn, ty, name)                                           \
    __builtin_register_method(fn, ty, name, 0)

/*! @def RegisterStaticMethod
 * @brief Make a function a method without a receiver.
 * @param fn The function.
 * @param ty The struct or union type.
 * @param name The name the call uses. */
#define RegisterStaticMethod(fn, ty, name)                                     \
    __builtin_register_method(fn, ty, name, 1)

/*! @def RegisterConstructor
 * @brief Make `T(...)` call a function that returns the struct or union `T`.
 * @param fn The function. */
#define RegisterConstructor(fn) __builtin_register_constructor(fn)

/*! @def EmitDirective
 * @brief Emit one raw preprocessor directive line into generated output.
 * @param line Complete directive text, for example "#ifdef _WIN32". */
#define EmitDirective(line) __builtin_emit_directive(line)

// Comptime variable access
/*! @brief Read an integer-typed @c \#pragma comptime variable's value at
 *           compile time.
 * @param name The comptime variable's name.
 * @return The 64-bit integer value. An unknown or struct variable is a
 *         compile error.
 * @details Convenience wrapper: GetComptimeInt(name).
 */
int64_t __builtin_get_comptime_int(const char *name);
/*! @brief Read a float/double-typed @c \#pragma comptime variable's value
 *           at compile time.
 * @param name The comptime variable's name.
 * @return The double value. An unknown or struct variable is a compile error.
 * @details Convenience wrapper: GetComptimeFloat(name).
 */
double __builtin_get_comptime_float(const char *name);
/*! @brief Read a comptime scalar variable as an AST literal node.
 * @param name The comptime variable's name.
 * @return A NK_NUM node representing the variable's value. An unknown or
 *         struct variable is a compile error.
 * @details Convenience wrapper: GetComptimeVar(name).
 */
Node *__builtin_get_comptime_var(const char *name);
/*! @brief Return the address of a comptime variable as a generated-code AST
 *           pointer node.
 * @param name The comptime variable's name.
 * @return An NK_ADDR node pointing at a static shadow copy of the evaluated
 *         comptime variable. An unknown variable is a compile error.
 * @details Convenience wrapper: GetComptimePtr(name).
 */
Node *__builtin_get_comptime_ptr(const char *name);
/*! @brief Read a named field from a comptime struct variable as an AST
 *           literal node.
 * @param var_name The comptime struct variable's name.
 * @param field The field name to look up.
 * @return A NK_NUM node for the field's value. An unknown variable or field is
 *         a compile error.
 * @details Convenience wrapper: GetComptimeMember(var_name, field).
 */
Node *__builtin_get_comptime_member(const char *var_name, const char *field);

/*! @def GetComptimeInt
 * @brief Read an integer-typed @c \#pragma comptime variable's value at compile
 * time.
 * @param name The comptime variable's name. */
#define GetComptimeInt(name) __builtin_get_comptime_int(name)

/*! @def GetComptimeFloat
 * @brief Read a float/double-typed @c \#pragma comptime variable's value at
 * compile time.
 * @param name The comptime variable's name. */
#define GetComptimeFloat(name) __builtin_get_comptime_float(name)

/*! @def GetComptimeVar
 * @brief Read a comptime scalar variable as an AST literal node.
 * @param name The comptime variable's name. */
#define GetComptimeVar(name) __builtin_get_comptime_var(name)

/*! @def GetComptimePtr
 * @brief Return the address of a comptime variable as a generated-code AST
 * pointer node.
 * @param name The comptime variable's name. */
#define GetComptimePtr(name) __builtin_get_comptime_ptr(name)

/*! @def GetComptimeMember
 * @brief Read a named field from a comptime struct variable as an AST literal
 * node.
 * @param var The comptime struct variable's name.
 * @param field The field name to look up. */
#define GetComptimeMember(var, field) __builtin_get_comptime_member(var, field)

// Constexpr variable access
/*! @brief Read the evaluated initializer of a global @c constexpr variable
 *           as an AST literal node.
 * @param name The constexpr variable's name.
 * @return A NK_NUM node (integer or float, depending on the variable's type),
 *         Never NULL.
 * @details Errors at compile time if @a name does not refer to a visible
 *             @c constexpr variable.  Convenience wrapper:
 *             ConstexprValue(name).
 */
Node *__builtin_get_constexpr_value(const char *name);

/*! @def ConstexprValue
 * @brief Read the evaluated initializer of a global constexpr variable as an
 * AST literal node.
 * @param name The constexpr variable's name.
 * @details Errors at compile time if name does not refer to a visible constexpr
 * variable. */
#define ConstexprValue(name) __builtin_get_constexpr_value(name)

#ifdef __cplusplus
}
#endif
