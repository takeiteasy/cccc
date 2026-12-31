/*! @file
 * @brief AST construction, walking, dumping and initializers.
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

/*! @brief Deep-copy an expression or statement tree.
 * @param n Node to copy.
 * @return A new node that shares no list or child with @a n, or NULL.
 * @details Nodes are linked into a list by the first builtin that takes them;
 * CopyNode builds the separate node a second list needs. The copy has its own
 * loop, switch and user labels, its own cases, and its own locals: declared
 * variables and the temporaries of compound assignments and struct-returning
 * calls (so it needs a function context). A goto to a label outside the copy
 * is bound again by name where the copy lands. Cleanup variables and VLAs get
 * their own handler and size. Static locals are rejected.
 */
Node *__builtin_ast_copy_node(Node *n);

/*! @brief Return the kind of a node.
 * @param node The node to inspect.
 * @return The NodeKind, or NK_NULL_EXPR for NULL.
 * @details Convenience wrapper: NodeKind(node).
 */
NodeKind __builtin_ast_node_kind(Node *node);

/*! @brief Return the resolved type of an expression node.
 * @param node The node to inspect.
 * @return The Type*, or NULL for statements and untyped nodes.
 * @details Convenience wrapper: NodeType(node).
 */
Type *__builtin_ast_node_type(Node *node);

/*! @brief Return the next node in a statement or argument list.
 * @param node The node to inspect.
 * @return The next sibling, or NULL at the end.
 * @details Convenience wrapper: NodeNext(node).
 */
Node *__builtin_ast_node_next(Node *node);

/*! @brief Return the left operand (or sole operand) of a node.
 * @param node The node to inspect.
 * @return The operand, or NULL when the kind has none.
 * @details Convenience wrapper: NodeLhs(node).
 */
Node *__builtin_ast_node_lhs(Node *node);

/*! @brief Return the right operand of a node.
 * @param node The node to inspect.
 * @return The operand, or NULL when the kind has none.
 * @details Convenience wrapper: NodeRhs(node).
 */
Node *__builtin_ast_node_rhs(Node *node);

/*! @brief Return the statement list of an NK_BLOCK or NK_STMT_EXPR.
 * @param node The node to inspect.
 * @return The first statement, or NULL. For for/while/do the body is NodeThen.
 * @details Convenience wrapper: NodeBody(node).
 */
Node *__builtin_ast_node_body(Node *node);

/*! @brief Return the condition of an if, loop, switch or ?: node.
 * @param node The node to inspect.
 * @return The condition, or NULL.
 * @details Convenience wrapper: NodeCond(node).
 */
Node *__builtin_ast_node_cond(Node *node);

/*! @brief Return the then-branch of an if or ?: node, or the body of a loop or
 * switch.
 * @param node The node to inspect.
 * @return The branch, or NULL.
 * @details Convenience wrapper: NodeThen(node).
 */
Node *__builtin_ast_node_then(Node *node);

/*! @brief Return the else-branch of an if or ?: node.
 * @param node The node to inspect.
 * @return The branch, or NULL.
 * @details Convenience wrapper: NodeElse(node).
 */
Node *__builtin_ast_node_else(Node *node);

/*! @brief Return the initialiser of a for node.
 * @param node The node to inspect.
 * @return The initialiser, or NULL.
 * @details Convenience wrapper: NodeInit(node).
 */
Node *__builtin_ast_node_init(Node *node);

/*! @brief Return the increment of a for node.
 * @param node The node to inspect.
 * @return The increment, or NULL.
 * @details Convenience wrapper: NodeInc(node).
 */
Node *__builtin_ast_node_inc(Node *node);

/*! @brief Replace the left operand of a node.
 * @param node The node to change.
 * @param lhs The new operand; it must not contain `node`.
 * @details Convenience wrapper: NodeSetLhs(node, lhs). The setters
 *          (NodeSetLhs/Rhs/Body/Next/Cond/Then/Else/Init/Inc, CallSetArg and
 *          ReplaceNode) edit a tree in place. A pass that edits a function
 *          body this way gets it retyped and its labels and address-taken
 *          locals refreshed, as for a returned body. Types above a changed node
 *          are not recomputed: replace a node with one of the same type.
 */
void __builtin_ast_node_set_lhs(Node *node, Node *lhs);
/*! @brief Replace the right operand of a node. See NodeSetLhs. */
void __builtin_ast_node_set_rhs(Node *node, Node *rhs);
/*! @brief Replace the statement list of an NK_BLOCK or NK_STMT_EXPR. */
void __builtin_ast_node_set_body(Node *node, Node *body);
/*! @brief Replace the node that follows `node` in its list. */
void __builtin_ast_node_set_next(Node *node, Node *next);
/*! @brief Replace the condition of an if, loop or switch node. */
void __builtin_ast_node_set_cond(Node *node, Node *cond);
/*! @brief Replace the then branch of an if node (or the body of a loop). */
void __builtin_ast_node_set_then(Node *node, Node *then);
/*! @brief Replace the else branch of an if node; NULL removes it. */
void __builtin_ast_node_set_else(Node *node, Node *els);
/*! @brief Replace the initialiser of a for node; NULL removes it. */
void __builtin_ast_node_set_init(Node *node, Node *init);
/*! @brief Replace the increment of a for node; NULL removes it. */
void __builtin_ast_node_set_inc(Node *node, Node *inc);
/*! @brief Overwrite `old` with a copy of `new_node`, keeping its place in its
 *         list.
 * @details `new_node` must not contain `old`; embed a CopyNode(old) instead.
 */
void __builtin_ast_replace_node(Node *old, Node *new_node);
/*! @brief Replace argument `index` of a call.
 * @details The argument is checked and converted against the parameter as for
 *          a written call.
 */
void __builtin_ast_call_set_arg(Node *call, int index, Node *arg);

/*! @brief Return the number of statements in an NK_BLOCK or NK_STMT_EXPR.
 * @param block The block node.
 * @return The statement count, 0 for other kinds.
 * @details Convenience wrapper: BlockCount(block).
 */
int __builtin_ast_block_count(Node *block);

/*! @brief Return a statement of an NK_BLOCK or NK_STMT_EXPR.
 * @param block The block node.
 * @param index Zero-based statement index.
 * @return The statement, or NULL when out of range.
 * @details Convenience wrapper: BlockAt(block, i).
 */
Node *__builtin_ast_block_at(Node *block, int index);

/*! @brief Return the callee expression of a call.
 * @param call An NK_FUNCALL or NK_BLOCK_CALL node.
 * @return The callee, or NULL for other kinds.
 * @details Convenience wrapper: CallCallee(call).
 */
Node *__builtin_ast_call_callee(Node *call);

/*! @brief Return the number of arguments of a call.
 * @param call An NK_FUNCALL or NK_BLOCK_CALL node.
 * @return The argument count, 0 for other kinds.
 * @details Convenience wrapper: CallArgCount(call).
 */
int __builtin_ast_call_arg_count(Node *call);

/*! @brief Return an argument of a call.
 * @param call An NK_FUNCALL or NK_BLOCK_CALL node.
 * @param index Zero-based argument index.
 * @return The argument, or NULL when out of range.
 * @details Convenience wrapper: CallArgAt(call, i).
 */
Node *__builtin_ast_call_arg_at(Node *call, int index);

/*! @brief Return the value of an integer NK_NUM literal.
 * @param node The node to inspect.
 * @return The value, 0 for other kinds.
 * @details Convenience wrapper: NodeIntValue(node).
 */
long long __builtin_ast_node_int_value(Node *node);

/*! @brief Return the value of a floating NK_NUM literal.
 * @param node The node to inspect.
 * @return The value, 0 for other kinds.
 * @details Convenience wrapper: NodeFloatValue(node).
 */
double __builtin_ast_node_float_value(Node *node);

/*! @brief Return the variable an NK_VAR (or NK_MEMZERO) node refers to.
 * @param node The node to inspect.
 * @return The Obj, or NULL.
 * @details Convenience wrapper: NodeVarObj(node).
 */
Obj *__builtin_ast_node_var_obj(Node *node);

/*! @brief Return the member an NK_MEMBER node selects.
 * @param node The node to inspect.
 * @return The Member, or NULL.
 * @details Convenience wrapper: NodeMember(node).
 */
Member *__builtin_ast_node_member(Node *node);

/*! @brief Return the number of direct child nodes, list elements included.
 * @param node The node to inspect.
 * @return The count.
 * @details Convenience wrapper: NodeChildCount(node).
 */
int __builtin_ast_node_child_count(Node *node);

/*! @brief Return a direct child of a node, whatever its kind.
 * @param node The node to inspect.
 * @param index 0 to NodeChildCount(node) - 1.
 * @return The child, or NULL.
 * @details Convenience wrapper: NodeChildAt(node, index).
 */
Node *__builtin_ast_node_child_at(Node *node, int index);

/*! @brief Write a node's direct children into an array.
 * @param node The node to inspect.
 * @param out An array of `capacity` `Node *`, filled in NodeChildAt order.
 * @param capacity The most children to write; 0 writes none.
 * @return How many children the node has, which may exceed `capacity`.
 * @details Convenience wrapper: NodeChildren(node, out, capacity).
 */
int __builtin_ast_node_children(Node *node, void *out, int capacity);

/*! @brief Return the parameter an attribute argument names.
 * @param node A node from an attribute argument.
 * @return The parameter's position, or -1 when the node names no parameter.
 * @details Convenience wrapper: NodeParamIndex(node).
 */
int __builtin_ast_node_param_index(Node *node);

/*! @brief Return the member an attribute argument names, on a member.
 * @param node A node from a member's attribute argument.
 * @return The member's name, or NULL when the node names no member.
 * @details Convenience wrapper: NodeSiblingName(node).
 */
const char *__builtin_ast_node_sibling_name(Node *node);

/*! @brief Test for the hidden address taken by `a op= b`, `++` and `--`.
 * @param node The node to inspect.
 * @return 1 when the compiler added this NK_ADDR to evaluate `a` once.
 * @details Convenience wrapper: NodeIsRmwAddress(node).
 */
int __builtin_ast_node_is_rmw_address(Node *node);

/*! @brief Whether an NK_BLOCK holds one declaration rather than a `{ }`.
 * @param node The node to inspect.
 * @details Its variables belong to the scope around it. Convenience wrapper:
 *             NodeIsDeclGroup(node).
 */
bool __builtin_ast_node_is_decl_group(Node *node);

/*! @brief Return how many objects a declaration declares.
 * @param node The node to inspect.
 * @return The count, 0 when NodeIsDeclGroup is false.
 * @details Convenience wrapper: NodeDeclCount(node).
 */
int __builtin_ast_node_decl_count(Node *node);

/*! @brief Return an object a declaration declares, `static` ones included.
 * @param node The node to inspect.
 * @param index Zero-based index.
 * @return The object, or NULL when out of range.
 * @details Convenience wrapper: NodeDeclAt(node, index).
 */
Obj *__builtin_ast_node_decl_at(Node *node, int index);

/*! @brief Whether a call is to a noreturn function.
 * @param call An NK_FUNCALL or NK_BLOCK_CALL node.
 * @details Convenience wrapper: CallIsNoreturn(call).
 */
bool __builtin_ast_call_is_noreturn(Node *call);

/*! @brief Return the number of case labels of a switch (excluding default).
 * @param sw An NK_SWITCH node.
 * @return The case count, 0 for other kinds.
 * @details Convenience wrapper: SwitchCaseCount(sw).
 */
int __builtin_ast_switch_case_count(Node *sw);

/*! @brief Return a case label of a switch, in source order.
 * @param sw An NK_SWITCH node.
 * @param index Zero-based case index.
 * @return An NK_CASE node, or NULL when out of range.
 * @details Convenience wrapper: SwitchCaseAt(sw, i).
 */
Node *__builtin_ast_switch_case_at(Node *sw, int index);

/*! @brief Return the default label of a switch.
 * @param sw An NK_SWITCH node.
 * @return The default NK_CASE node, or NULL.
 * @details Convenience wrapper: SwitchDefault(sw).
 */
Node *__builtin_ast_switch_default(Node *sw);

/*! @brief Return the first value of an NK_CASE label.
 * @param node An NK_CASE node.
 * @return The value, 0 for other kinds.
 * @details Convenience wrapper: CaseBegin(node).
 */
long long __builtin_ast_case_begin(Node *node);

/*! @brief Return the last value of an NK_CASE label (equal to CaseBegin unless
 * a GNU range).
 * @param node An NK_CASE node.
 * @return The value, 0 for other kinds.
 * @details Convenience wrapper: CaseEnd(node).
 */
long long __builtin_ast_case_end(Node *node);

/*! @brief Return the statement that follows an NK_CASE label.
 * @param node An NK_CASE node.
 * @return The statement, or NULL.
 * @details Convenience wrapper: CaseBody(node).
 */
Node *__builtin_ast_case_body(Node *node);

/*! @brief Return the macro name of a not-yet-expanded NK_MACRO_CALL.
 * @param node The node to inspect.
 * @return The name, or NULL for other kinds.
 * @details Convenience wrapper: MacroCallName(node).
 */
const char *__builtin_ast_macro_call_name(Node *node);

/*! @brief Return the argument count of an NK_MACRO_CALL.
 * @param node The node to inspect.
 * @return The count, 0 for other kinds.
 * @details Convenience wrapper: MacroCallArgCount(node).
 */
int __builtin_ast_macro_call_arg_count(Node *node);

/*! @brief Return an argument of an NK_MACRO_CALL.
 * @param node The node to inspect.
 * @param index Zero-based argument index.
 * @return The argument, or NULL when out of range.
 * @details Convenience wrapper: MacroCallArgAt(node, i).
 */
Node *__builtin_ast_macro_call_arg_at(Node *node, int index);

/*! @brief Peel compiler-inserted casts and call wrappers off a node.
 * @param node The node to inspect.
 * @return The first node that is not an implicit cast or call wrapper. Explicit
 * `(T)x` casts stay.
 * @details Convenience wrapper: StripImplicit(node).
 */
Node *__builtin_ast_node_strip_implicit(Node *node);

/*! @brief Return the name of an NK_GOTO, NK_LABEL or NK_LABEL_VAL.
 * @param node The node to inspect.
 * @return The label name, or NULL for other kinds and for break and continue.
 * @details Convenience wrapper: LabelName(node).
 */
const char *__builtin_ast_label_name(Node *node);

/*! @brief Return which statement an NK_GOTO came from.
 * @param node The node to inspect.
 * @return AST_JUMP_GOTO, AST_JUMP_BREAK or AST_JUMP_CONTINUE; 0 for other
 * kinds.
 * @details Convenience wrapper: GotoJumpKind(node).
 */
int __builtin_ast_goto_jump_kind(Node *node);

/*! @brief Return the memory order of an NK_CAS, NK_EXCH, NK_ALOAD or NK_ASTORE.
 * @param node The node to inspect.
 * @return The `__ATOMIC_*` value (0 relaxed to 5 seq_cst); seq_cst when the
 * order is not a constant. -1 for other kinds, since 0 is a valid order.
 * @details Convenience wrapper: AtomicOrder(node).
 */
int __builtin_ast_atomic_order(Node *node);

/*! @brief Return the failure memory order of an NK_CAS.
 * @param node An NK_CAS node.
 * @return The `__ATOMIC_*` value, as AtomicOrder; -1 for other kinds.
 * @details Convenience wrapper: AtomicFailOrder(node).
 */
int __builtin_ast_atomic_fail_order(Node *node);

/*! @brief Return whether an NK_CAS was written as a weak compare-exchange.
 * @param node An NK_CAS node.
 * @return True for weak, false otherwise.
 * @details Convenience wrapper: AtomicIsWeak(node).
 */
bool __builtin_ast_atomic_is_weak(Node *node);

/*! @brief Return the address operand of an NK_CAS.
 * @param node An NK_CAS node.
 * @return The address expression, or NULL for other kinds.
 * @details Convenience wrapper: CasAddr(node).
 */
Node *__builtin_ast_cas_addr(Node *node);

/*! @brief Return the expected-value operand of an NK_CAS.
 * @param node An NK_CAS node.
 * @return The expression (the pointer to the expected value), or NULL for
 * other kinds.
 * @details Convenience wrapper: CasExpected(node).
 */
Node *__builtin_ast_cas_expected(Node *node);

/*! @brief Return the desired-value operand of an NK_CAS.
 * @param node An NK_CAS node.
 * @return The desired-value expression, or NULL for other kinds.
 * @details Convenience wrapper: CasDesired(node).
 */
Node *__builtin_ast_cas_desired(Node *node);

/*! @brief Return the operation of an NK_VECTOR_OP.
 * @param node An NK_VECTOR_OP node.
 * @return The scalar operation's kind (NK_ADD, NK_LT, ...), NK_CAST for a cast,
 *         NK_NULL_EXPR for a vector builtin and for other kinds.
 * @details Convenience wrapper: VectorOp(node).
 */
NodeKind __builtin_ast_vector_op(Node *node);

/*! @brief Return whether an NK_FENCE is a signal fence.
 * @param node An NK_FENCE node.
 * @return True for a signal fence, false for a thread fence or other kinds.
 * @details Convenience wrapper: FenceIsSignal(node).
 */
bool __builtin_ast_fence_is_signal(Node *node);

/*! @brief Return the operation of an NK_BITOP.
 * @param node An NK_BITOP node.
 * @return An AST_BITOP_* value, 0 for other kinds.
 * @details Convenience wrapper: BitopOp(node).
 */
int __builtin_ast_bitop_op(Node *node);

/*! @brief Return the bit width of an NK_BITOP's builtin.
 * @param node An NK_BITOP node.
 * @return 32 or 64 for clz, ctz and ffs; the swapped width in bits for bswap;
 * 0 for popcount, parity and other kinds.
 * @details Convenience wrapper: BitopWidth(node).
 */
int __builtin_ast_bitop_width(Node *node);

/*! @brief Return the operation of an NK_OVERFLOW_ARITH.
 * @param node An NK_OVERFLOW_ARITH node.
 * @return An AST_OVERFLOW_* value, 0 for other kinds.
 * @details Convenience wrapper: OverflowOp(node).
 */
int __builtin_ast_overflow_op(Node *node);

/*! @brief Return the result pointer of an NK_OVERFLOW_ARITH.
 * @param node An NK_OVERFLOW_ARITH node.
 * @return The expression the result is stored through, or NULL for other
 * kinds. The operands are NodeLhs and NodeRhs.
 * @details Convenience wrapper: OverflowResultPtr(node).
 */
Node *__builtin_ast_overflow_result_ptr(Node *node);

// AST Node Construction - Literals
/*! @brief Build an integer literal AST node.
 * @param value The integer value.
 * @return An NK_NUM node for value.
 * @details Convenience wrapper: MakeIntLiteral(value).
 */
Node *__builtin_ast_int_literal(int64_t value);

/*! @brief Build a floating-point literal AST node.
 * @param value The floating-point value.
 * @return An NK_NUM node for value.
 * @details Convenience wrapper: MakeFloatLiteral(value).
 */
Node *__builtin_ast_float_literal(double value);

/*! @brief Build a string literal AST node.
 * @param str A NUL-terminated string.
 * @return An NK_NUM string-literal node.
 * @details Convenience wrapper: MakeStringLiteral(str).
 */
Node *__builtin_ast_string_literal(const char *str);

/*! @brief Return the text of a string literal node.
 * @param node A node, typically a macro or attribute argument.
 * @return The NUL-terminated string, or NULL if @a node is not a string
 *         literal.
 * @details Convenience wrapper: StringLiteralValue(node).
 */
const char *__builtin_ast_string_literal_value(Node *node);

/*! @brief Evaluate an integer constant expression node.
 * @param node A node, typically a macro or attribute argument.
 * @param out Receives the value when the result is true.
 * @return true if @a node is an integer constant expression (`3`, `-1`,
 *         `2 * N`, an enum constant), false otherwise.
 * @details Convenience wrapper: ConstIntValue(node, &out).
 */
bool __builtin_ast_const_int_value(Node *node, int64_t *out);

/*! @brief Evaluate an unsigned integer constant expression node.
 * @param node A node, typically a macro or attribute argument.
 * @param out Receives the value when the result is true.
 * @return true if @a node is an integer constant expression that is
 *         non-negative or of an unsigned type, so a value above `INT64_MAX`
 *         such as `18446744073709551615ULL` is accepted.
 * @details Convenience wrapper: ConstUIntValue(node, &out).
 */
bool __builtin_ast_const_uint_value(Node *node, uint64_t *out);

/*! @brief Build a variable reference AST node.
 * @param name The variable name.
 * @return An NK_VAR node referencing name.
 * @details An unknown name is a hard comptime error; FindGlobal(name)
 *          probes for an optional global. Convenience wrapper: MakeVarRef(name).
 */
Node *__builtin_ast_var_ref(const char *name);

/*! @brief Build a reference to a function parameter by name.
 * @param fn The function object whose parameter is being referenced.
 * @param name The parameter name.
 * @return An NK_VAR node for the named parameter.
 * @details Use this when building function bodies to reference parameters
 *             by name.  Convenience wrapper: MakeParamRef(fn, name).
 */
Node *__builtin_ast_param_ref(Obj *fn, const char *name);

// AST Node Construction - Expressions
/*! @brief Build a binary operation AST node.
 * @param op The operator kind (NK_ADD, NK_SUB, ...).
 * @param left The left-hand operand.
 * @param right The right-hand operand.
 * @return The binary expression node.
 * @details Convenience wrapper: MakeBinary(op, left, right).
 */
Node *__builtin_ast_binary(NodeKind op, Node *left, Node *right);

/*! @brief Build a unary operation AST node.
 * @param op The operator kind (NK_NEG, NK_DEREF, ...).
 * @param operand The operand expression.
 * @return The unary expression node.
 * @details NK_ADDR takes what `&` takes: the address of a call's result or of a
 *          bit-field is an error. Convenience wrapper: MakeUnary(op, operand).
 */
Node *__builtin_ast_unary(NodeKind op, Node *operand);

/*! @brief Build a type cast AST node.
 * @param expr The expression to cast.
 * @param target_type The type to cast to.
 * @return An NK_CAST node.
 * @details Convenience wrapper: MakeCast(expr, target_type).
 */
Node *__builtin_ast_cast(Node *expr, Type *target_type);

// new expression builders
/*! @brief Build a ternary conditional expression node (cond ? then : else).
 * @param cond The condition expression.
 * @param then_expr The expression evaluated when cond is non-zero.
 * @param else_expr The expression evaluated when cond is zero.
 * @return An NK_COND node.
 * @details Convenience wrapper: MakeCond(cond, then_expr, else_expr).
 */
Node *__builtin_ast_cond(Node *cond, Node *then_expr, Node *else_expr);

/*! @brief Build a typed null pointer node: (void *)0.
 * @return An NK_NUM node representing a typed NULL.
 * @details Convenience wrapper: MakeNull().
 */
Node *__builtin_ast_null(void);

/*! @brief Emit sizeof(ty) as a compile-time integer literal.
 * @param ty The type to measure.
 * @return An NK_NUM node holding sizeof(ty).
 * @details Convenience wrapper: MakeSizeofType(ty).
 */
Node *__builtin_ast_sizeof_type(Type *ty);

/*! @brief Emit _Alignof(ty) as a compile-time integer literal.
 * @param ty The type to measure.
 * @return An NK_NUM node holding _Alignof(ty).
 * @details Convenience wrapper: MakeAlignofType(ty).
 */
Node *__builtin_ast_alignof_type(Type *ty);

/*! @brief Emit sizeof(expr): resolve the expression's type then its size.
 * @param expr The expression whose type to measure.
 * @return An NK_NUM node holding sizeof(expr).
 * @details Convenience wrapper: MakeSizeofExpr(expr).
 */
Node *__builtin_ast_sizeof_expr(Node *expr);

/*! @brief Build an array subscript node: arr[idx], desugared as *(arr+idx).
 * @param arr The array (or pointer) expression.
 * @param idx The index expression.
 * @return An NK_ADD / NK_DEREF node pair representing the subscript.
 * @details Convenience wrapper: MakeSubscript(arr, idx).
 */
Node *__builtin_ast_subscript(Node *arr, Node *idx);

/*! @brief Build a comma expression: evaluate lhs, yield rhs.
 * @param lhs The expression evaluated for side effects.
 * @param rhs The expression whose value is the result.
 * @return An NK_COMMA node.
 * @details Convenience wrapper: MakeComma(lhs, rhs).
 */
Node *__builtin_ast_comma(Node *lhs, Node *rhs);

// AST Node Construction - Statements
/*! @brief Build a return statement node.
 * @param expr The value to return (may be NULL for `return;` in void
 * functions).
 * @return An NK_RETURN node.
 * @details Convenience wrapper: MakeReturn(expr).
 */
Node *__builtin_ast_return(Node *expr);

/*! @brief Build a block (compound statement) node.
 * @param stmts Array of statement nodes, or NULL if count is 0.  Every one of
 *              the `count` elements must be non-NULL.
 * @param count Number of statements in the array.
 * @return An NK_BLOCK node.
 * @details Convenience wrapper: MakeBlock(stmts, count).
 */
Node *__builtin_ast_block(Node **stmts, int count);

/*! @brief Append a statement to a block node.
 * @param block The NK_BLOCK node to modify.
 * @param stmt The statement to append.
 * @return The block on success, or NULL on invalid arguments.
 * @details Convenience wrapper: BlockAddStmt(block, stmt).
 */
Node *__builtin_ast_block_add_stmt(Node *block, Node *stmt);

/*! @brief Build an if statement node.
 * @param cond The condition expression.
 * @param then_body The body executed when cond is non-zero.
 * @param else_body The body executed when cond is zero, or NULL.
 * @return An NK_IF node.
 * @details Convenience wrapper: MakeIf(cond, then_body, else_body).
 */
Node *__builtin_ast_if(Node *cond, Node *then_body, Node *else_body);

/*! @brief Build a switch statement node.
 * @param cond The expression to switch on.
 * @return An NK_SWITCH node.  Use __builtin_ast_switch_add_case and
 *         __builtin_ast_switch_set_default to populate it.
 * @details Convenience wrapper: MakeSwitch(cond).
 */
Node *__builtin_ast_switch(Node *cond);

/*! @brief Append a case to a switch statement.
 * @param switch_node The switch node returned by __builtin_ast_switch.
 * @param value The case value expression.
 * @param body The body statement for this case.
 * @details Convenience wrapper: SwitchAddCase(sw, value, body).
 */
void __builtin_ast_switch_add_case(Node *switch_node, Node *value, Node *body);

/*! @brief Set the default case for a switch statement.
 * @param switch_node The switch node returned by __builtin_ast_switch.
 * @param body The default-case body statement.
 * @details Convenience wrapper: SwitchSetDefault(sw, body).
 */
void __builtin_ast_switch_set_default(Node *switch_node, Node *body);

/*! @brief Build an expression statement node.
 * @param expr The expression to evaluate for side effects.
 * @return An NK_EXPR_STMT node.
 * @details Convenience wrapper: MakeExprStmt(expr).
 */
Node *__builtin_ast_expr_stmt(Node *expr);

// AST Node Construction - Local Variable Injection
/*! @brief Declare a named local variable in the current function scope
 *           and return a variable-reference node for it.
 * @param name The variable name (user-visible).
 * @param ty The variable type.
 * @return A NK_VAR node referencing the new local, or NULL if called
 *         outside a function body or on invalid arguments.
 * @note  The variable is injected into the current function's locals list
 *        and will receive a stack offset when the function is compiled.
 *        For temporaries that must not capture user names, prefer
 *        __builtin_ast_local_var_unique().
 * @details Convenience wrapper: MakeLocalVar(name, ty).
 */
Node *__builtin_ast_local_var(const char *name, Type *ty);

/*! @brief Declare a hygienic (gensym'd) local variable in the current
 *           function scope and return a variable-reference node for it.
 * @param ty The variable type.
 * @return A NK_VAR node referencing the new local, or NULL on error.
 * @note  The generated name begins with ".L.." and is therefore not
 *        expressible as a user identifier — guaranteed no name capture.
 *        This is the safe default for macro temporaries.
 * @details Convenience wrapper: MakeLocalVarUnique(ty).
 */
Node *__builtin_ast_local_var_unique(Type *ty);

/*! @brief Build an assignment node (target = value).
 * @param target The lvalue expression being assigned to.
 * @param value The rvalue expression to assign.
 * @return An NK_ASSIGN node, or NULL on error.
 * @details Convenience wrapper: MakeAssign(target, value).
 */
Node *__builtin_ast_assign(Node *target, Node *value);

/*! @brief Create a struct/union member access node (obj.name).
 * @param obj An expression node whose type must be a struct or union.
 * @param name The member name as a NUL-terminated string.
 * @return A NK_MEMBER node, or NULL if the member is not found or
 *         obj is not a struct/union type.
 * @note The callee is responsible for dereferencing pointers first;
 *       pass the struct value directly (use __builtin_ast_unary(NK_DEREF,…)
 *       for pointer-to-struct access).
 * @details Convenience wrapper: MakeMember(obj, name).
 */
Node *__builtin_ast_member(Node *obj, const char *name);

/*! @brief Create a function call node.
 * @param callee An expression node that evaluates to a function (or function
 *               pointer). The callee's lhs field holds this expression.
 * @param args Array of argument nodes (may be NULL if n == 0).  Every one of
 *             the `n` elements must be non-NULL.
 * @param n Number of arguments.
 * @return A NK_FUNCALL node.
 * @details Convenience wrapper: MakeFuncCall(callee, args, n).
 */
Node *__builtin_ast_funcall(Node *callee, Node **args, int n);

// AST Dump Functions — Nim-style dumpTree / dumpAstGen
/*! @brief Print a human-readable tree representation of a node to stdout.
 * @param node The root node to print.
 * @details Reuses the compiler's internal cc_dump_ast text renderer.
 *             Convenience wrapper: DumpTree(node).
 */
void __builtin_dump_tree(Node *node);

/*! @brief Render the tree representation to a heap-allocated string.
 * @param node The root node.
 * @return An arena-allocated NUL-terminated string, or NULL on error.
 * @details Convenience wrapper: DumpTreeToString(node).
 */
const char *__builtin_dump_tree_to_string(Node *node);

/*! @brief Print __builtin_ast_*() builder calls that would reconstruct the
 * node.
 * @param node The root node to emit builder calls for.
 * @details Covers all node kinds for which relfection.c has a builder.
 *             Unsupported kinds are emitted as C comments.
 *             Convenience wrapper: DumpAstGen(node).
 */
void __builtin_dump_ast_gen(Node *node);

/*! @brief Render the __builtin_ast_*() builder call sequence to a string.
 * @param node The root node.
 * @return An arena-allocated NUL-terminated string, or NULL on error.
 * @details Convenience wrapper: DumpAstGenToString(node).
 */
const char *__builtin_dump_ast_gen_to_string(Node *node);

// AST dump helpers
/*! @def DumpTree
 * @brief Print a human-readable tree representation of @a node to stdout.
 * @param node The root node to print. */
#define DumpTree(node) __builtin_dump_tree(node)

/*! @def DumpTreeToString
 * @brief Render the tree representation of @a node to a heap-allocated string.
 * @param node The root node. */
#define DumpTreeToString(node) __builtin_dump_tree_to_string(node)

/*! @def DumpAstGen
 * @brief Print @c __builtin_ast_*() builder calls that would reconstruct @a
 * node.
 * @param node The root node to emit builder calls for. */
#define DumpAstGen(node) __builtin_dump_ast_gen(node)

/*! @def DumpAstGenToString
 * @brief Render the @c __builtin_ast_*() builder call sequence for @a node to a
 * string.
 * @param node The root node. */
#define DumpAstGenToString(node) __builtin_dump_ast_gen_to_string(node)

/*! @def CopyNode
 * @brief Deep-copy an expression or simple statement so it can be linked into
 * a second list.
 * @param n Node to copy. */
#define CopyNode(n) __builtin_ast_copy_node(n)

/*! @def MakeIntLiteral
 * @brief Build an integer literal AST node.
 * @param val The integer value. */
#define MakeIntLiteral(val) __builtin_ast_int_literal(val)

/*! @def MakeFloatLiteral
 * @brief Build a floating-point literal AST node.
 * @param val The floating-point value. */
#define MakeFloatLiteral(val) __builtin_ast_float_literal(val)

/*! @def MakeStringLiteral
 * @brief Build a string literal AST node.
 * @param str A NUL-terminated string. */
#define MakeStringLiteral(str) __builtin_ast_string_literal(str)

/*! @def StringLiteralValue
 * @brief Return the text of a string literal node, or NULL.
 * @param node A node, typically a macro or attribute argument. */
#define StringLiteralValue(node) __builtin_ast_string_literal_value(node)

/*! @def ConstIntValue
 * @brief Evaluate an integer constant expression node; false if it is not one.
 * @param node A node, typically a macro or attribute argument.
 * @param out An `int64_t *` that receives the value. */
#define ConstIntValue(node, out) __builtin_ast_const_int_value(node, out)

/*! @def ConstUIntValue
 * @brief Like ConstIntValue, for a non-negative or unsigned value up to
 *        `UINT64_MAX`; false for a negative signed value.
 * @param node A node, typically a macro or attribute argument.
 * @param out A `uint64_t *` that receives the value. */
#define ConstUIntValue(node, out) __builtin_ast_const_uint_value(node, out)

/*! @def MakeVarRef
 * @brief Build a variable reference AST node; an unknown name is a hard
 * comptime error.
 * @param name The variable name. */
#define MakeVarRef(name) __builtin_ast_var_ref(name)

/*! @def MakeParamRef
 * @brief Build a reference to a function parameter by name.
 * @param fn The function object whose parameter is being referenced.
 * @param name The parameter name. */
#define MakeParamRef(fn, name) __builtin_ast_param_ref(fn, name)

/*! @def MakeBinary
 * @brief Build a binary operation AST node.
 * @param op The operator kind (NK_ADD, NK_SUB, ...).
 * @param l The left-hand operand.
 * @param r The right-hand operand. */
#define MakeBinary(op, l, r) __builtin_ast_binary(op, l, r)

/*! @def MakeUnary
 * @brief Build a unary operation AST node.
 * @param op The operator kind (NK_NEG, NK_DEREF, ...).
 * @param operand The operand expression. */
#define MakeUnary(op, operand) __builtin_ast_unary(op, operand)

/*! @def MakeCast
 * @brief Build a type cast AST node.
 * @param expr The expression to cast.
 * @param ty The type to cast to. */
#define MakeCast(expr, ty) __builtin_ast_cast(expr, ty)

// new expression builders
// Ternary conditional: cond ? then_expr : else_expr
/*! @def MakeCond
 * @brief Build a ternary conditional expression node (@c c @c ? @c t @c : @c
 * e).
 * @param c The condition expression.
 * @param t The expression evaluated when c is non-zero.
 * @param e The expression evaluated when c is zero. */
#define MakeCond(c, t, e) __builtin_ast_cond(c, t, e)

// Typed null pointer: (void *)0
/*! @def MakeNull
 * @brief Build a typed null pointer node: @c (void @c *)0. */
#define MakeNull() __builtin_ast_null()

// sizeof(type) / _Alignof(type) as a compile-time integer literal
/*! @def MakeSizeofType
 * @brief Emit @c sizeof(ty) as a compile-time integer literal.
 * @param ty The type to measure. */
#define MakeSizeofType(ty) __builtin_ast_sizeof_type(ty)

/*! @def MakeAlignofType
 * @brief Emit @c _Alignof(ty) as a compile-time integer literal.
 * @param ty The type to measure. */
#define MakeAlignofType(ty) __builtin_ast_alignof_type(ty)

// sizeof(expr): resolves expr's type then returns its size as an integer
// literal
/*! @def MakeSizeofExpr
 * @brief Emit @c sizeof(expr): resolves the expression's type then its size.
 * @param expr The expression whose type to measure. */
#define MakeSizeofExpr(expr) __builtin_ast_sizeof_expr(expr)

// Array subscript: arr[idx] (desugared as *(arr+idx))
/*! @def MakeSubscript
 * @brief Build an array subscript node: @c arr[idx], desugared as @c
 * *(arr+idx).
 * @param arr The array (or pointer) expression.
 * @param idx The index expression. */
#define MakeSubscript(arr, idx) __builtin_ast_subscript(arr, idx)

// Comma expression: evaluate lhs (for side effects), yield rhs
/*! @def MakeComma
 * @brief Build a comma expression: evaluate @a lhs, yield @a rhs.
 * @param lhs The expression evaluated for side effects.
 * @param rhs The expression whose value is the result. */
#define MakeComma(lhs, rhs) __builtin_ast_comma(lhs, rhs)

/*! @def MakeReturn
 * @brief Build a return statement node.
 * @param expr The value to return (may be NULL for a void return). */
#define MakeReturn(expr) __builtin_ast_return(expr)

/*! @def MakeBlock
 * @brief Build a block (compound statement) node.
 * @param stmts Array of statement nodes, or NULL if count is 0.  Every one of
 * the `count` elements must be non-NULL.
 * @param count Number of statements in the array. */
#define MakeBlock(stmts, count) __builtin_ast_block(stmts, count)

/*! @def BlockAddStmt
 * @brief Append a statement to a block.
 * @param block The NK_BLOCK node.
 * @param stmt The statement to append. */
#define BlockAddStmt(block, stmt) __builtin_ast_block_add_stmt(block, stmt)

/*! @def MakeIf
 * @brief Build an if statement node.
 * @param c The condition expression.
 * @param t The body executed when c is non-zero.
 * @param e The body executed when c is zero, or NULL. */
#define MakeIf(c, t, e) __builtin_ast_if(c, t, e)

/*! @def MakeSwitch
 * @brief Build a switch statement node.
 * @param cond The expression to switch on.
 * @details Use SwitchAddCase / SwitchSetDefault to populate it.
 */
#define MakeSwitch(cond) __builtin_ast_switch(cond)

/*! @def SwitchAddCase
 * @brief Append a case to a switch statement.
 * @param sw The switch node.
 * @param value The case value.
 * @param body The case body. */
#define SwitchAddCase(sw, value, body)                                         \
    __builtin_ast_switch_add_case(sw, value, body)

/*! @def SwitchSetDefault
 * @brief Set the default case for a switch statement.
 * @param sw The switch node.
 * @param body The default body. */
#define SwitchSetDefault(sw, body) __builtin_ast_switch_set_default(sw, body)

/*! @def MakeExprStmt
 * @brief Build an expression statement node.
 * @param expr The expression to evaluate for side effects. */
#define MakeExprStmt(expr) __builtin_ast_expr_stmt(expr)

/*! @def MakeLocalVar
 * @brief Declare a named local variable in the current function scope.
 * @param name The variable name (user-visible).
 * @param ty The variable type.
 * @details For temporaries that must not capture user names, prefer
 * MakeLocalVarUnique. */
#define MakeLocalVar(name, ty) __builtin_ast_local_var(name, ty)

/*! @def MakeLocalVarUnique
 * @brief Declare a hygienic (gensym'd) local variable in the current function
 * scope.
 * @param ty The variable type.
 * @details The safe default for macro temporaries; the generated name cannot
 * collide with a user identifier. */
#define MakeLocalVarUnique(ty) __builtin_ast_local_var_unique(ty)

/*! @def MakeAssign
 * @brief Build an assignment node (@c target @c = @c value).
 * @param target The lvalue expression being assigned to.
 * @param value The rvalue expression to assign. */
#define MakeAssign(target, value) __builtin_ast_assign(target, value)

/*! @def MakeMember
 * @brief Create a struct/union member access node (@c obj.name).
 * @param obj An expression node whose type must be a struct or union.
 * @param name The member name as a NUL-terminated string.
 * @details Dereference pointers first (e.g. via @c MakeUnary(NK_DEREF, ...));
 * this does not do it for you. */
#define MakeMember(obj, name) __builtin_ast_member(obj, name)

/*! @def MakeFuncCall
 * @brief Create a function call node.
 * @param callee An expression node that evaluates to a function (or function
 * pointer).
 * @param args Array of argument nodes (may be NULL if n == 0).  Every one of
 * the `n` elements must be non-NULL.
 * @param n Number of arguments. */
#define MakeFuncCall(callee, args, n) __builtin_ast_funcall(callee, args, n)

// Thin AST wrappers over <string.h> functions, available via the implicit
// #include <string.h> at the top of this header.
/*! @def Memcpy
 * @brief Build a call node to @c memcpy(dst, src, n).
 * @param dst Destination expression.
 * @param src Source expression.
 * @param n Byte count expression. */
#define Memcpy(dst, src, n)                                                    \
    __builtin_ast_funcall(__builtin_ast_var_ref("memcpy"),                     \
                          (Node *[]){(dst), (src), (n)}, 3)

/*! @def Strlen
 * @brief Build a call node to @c strlen(s).
 * @param s String expression. */
#define Strlen(s)                                                              \
    __builtin_ast_funcall(__builtin_ast_var_ref("strlen"), (Node *[]){(s)}, 1)

/*! @def Strcmp
 * @brief Build a call node to @c strcmp(a, b).
 * @param a First string expression.
 * @param b Second string expression. */
#define Strcmp(a, b)                                                           \
    __builtin_ast_funcall(__builtin_ast_var_ref("strcmp"),                     \
                          (Node *[]){(a), (b)}, 2)

/*! @def NodeKind
 * @brief Return the kind of a node.
 * @param node The node to inspect. */
#define NodeKind(node) __builtin_ast_node_kind(node)

/*! @def NodeType
 * @brief Return the resolved type of an expression node.
 * @param node The node to inspect. */
#define NodeType(node) __builtin_ast_node_type(node)

/*! @def NodeNext
 * @brief Return the next node in a statement or argument list.
 * @param node The node to inspect. */
#define NodeNext(node) __builtin_ast_node_next(node)

/*! @def NodeLhs
 * @brief Return the left operand (or sole operand) of a node.
 * @param node The node to inspect. */
#define NodeLhs(node) __builtin_ast_node_lhs(node)

/*! @def NodeRhs
 * @brief Return the right operand of a node.
 * @param node The node to inspect. */
#define NodeRhs(node) __builtin_ast_node_rhs(node)

/*! @def NodeBody
 * @brief Return the statement list of an NK_BLOCK or NK_STMT_EXPR.
 * @param node The node to inspect. */
#define NodeBody(node) __builtin_ast_node_body(node)

/*! @def NodeCond
 * @brief Return the condition of an if, loop, switch or ?: node.
 * @param node The node to inspect. */
#define NodeCond(node) __builtin_ast_node_cond(node)

/*! @def NodeThen
 * @brief Return the then-branch of an if or ?: node, or the body of a loop or
 * switch.
 * @param node The node to inspect. */
#define NodeThen(node) __builtin_ast_node_then(node)

/*! @def NodeElse
 * @brief Return the else-branch of an if or ?: node.
 * @param node The node to inspect. */
#define NodeElse(node) __builtin_ast_node_else(node)

/*! @def NodeInit
 * @brief Return the initialiser of a for node.
 * @param node The node to inspect. */
#define NodeInit(node) __builtin_ast_node_init(node)

/*! @def NodeInc
 * @brief Return the increment of a for node.
 * @param node The node to inspect. */
#define NodeInc(node) __builtin_ast_node_inc(node)

/*! @def NodeSetLhs
 * @brief Replace the left operand of a node.
 * @param node The node to change.
 * @param child The new operand. */
#define NodeSetLhs(node, child) __builtin_ast_node_set_lhs(node, child)

/*! @def NodeSetRhs
 * @brief Replace the right operand of a node. */
#define NodeSetRhs(node, child) __builtin_ast_node_set_rhs(node, child)

/*! @def NodeSetBody
 * @brief Replace the statement list of an NK_BLOCK or NK_STMT_EXPR. */
#define NodeSetBody(node, child) __builtin_ast_node_set_body(node, child)

/*! @def NodeSetNext
 * @brief Replace the node that follows `node` in its list. */
#define NodeSetNext(node, child) __builtin_ast_node_set_next(node, child)

/*! @def NodeSetCond
 * @brief Replace the condition of an if, loop or switch node. */
#define NodeSetCond(node, child) __builtin_ast_node_set_cond(node, child)

/*! @def NodeSetThen
 * @brief Replace the then branch of an if node (or the body of a loop). */
#define NodeSetThen(node, child) __builtin_ast_node_set_then(node, child)

/*! @def NodeSetElse
 * @brief Replace the else branch of an if node; NULL removes it. */
#define NodeSetElse(node, child) __builtin_ast_node_set_else(node, child)

/*! @def NodeSetInit
 * @brief Replace the initialiser of a for node; NULL removes it. */
#define NodeSetInit(node, child) __builtin_ast_node_set_init(node, child)

/*! @def NodeSetInc
 * @brief Replace the increment of a for node; NULL removes it. */
#define NodeSetInc(node, child) __builtin_ast_node_set_inc(node, child)

/*! @def ReplaceNode
 * @brief Overwrite a node with a copy of another, keeping its place in its
 * list.
 * @param old The node to overwrite.
 * @param new_node The replacement; it must not contain `old`. */
#define ReplaceNode(old, new_node) __builtin_ast_replace_node(old, new_node)

/*! @def CallSetArg
 * @brief Replace argument `i` of a call, checked and converted as in a written
 * call.
 * @param call An NK_FUNCALL or NK_BLOCK_CALL node.
 * @param i Zero-based argument index.
 * @param arg The new argument. */
#define CallSetArg(call, i, arg) __builtin_ast_call_set_arg(call, i, arg)

/*! @def BlockCount
 * @brief Return the number of statements in an NK_BLOCK or NK_STMT_EXPR.
 * @param block The block node. */
#define BlockCount(block) __builtin_ast_block_count(block)

/*! @def BlockAt
 * @brief Return a statement of an NK_BLOCK or NK_STMT_EXPR.
 * @param block The block node.
 * @param i Zero-based statement index. */
#define BlockAt(block, i) __builtin_ast_block_at(block, i)

/*! @def CallCallee
 * @brief Return the callee expression of a call.
 * @param call An NK_FUNCALL or NK_BLOCK_CALL node. */
#define CallCallee(call) __builtin_ast_call_callee(call)

/*! @def CallArgCount
 * @brief Return the number of arguments of a call.
 * @param call An NK_FUNCALL or NK_BLOCK_CALL node. */
#define CallArgCount(call) __builtin_ast_call_arg_count(call)

/*! @def CallArgAt
 * @brief Return an argument of a call.
 * @param call An NK_FUNCALL or NK_BLOCK_CALL node.
 * @param i Zero-based argument index. */
#define CallArgAt(call, i) __builtin_ast_call_arg_at(call, i)

/*! @def NodeIntValue
 * @brief Return the value of an integer NK_NUM literal.
 * @param node The node to inspect. */
#define NodeIntValue(node) __builtin_ast_node_int_value(node)

/*! @def NodeFloatValue
 * @brief Return the value of a floating NK_NUM literal.
 * @param node The node to inspect. */
#define NodeFloatValue(node) __builtin_ast_node_float_value(node)

/*! @def NodeVarObj
 * @brief Return the variable an NK_VAR (or NK_MEMZERO) node refers to.
 * @param node The node to inspect. */
#define NodeVarObj(node) __builtin_ast_node_var_obj(node)

/*! @def NodeMember
 * @brief Return the member an NK_MEMBER node selects.
 * @param node The node to inspect. */
#define NodeMember(node) __builtin_ast_node_member(node)

/*! @def NodeChildCount
 * @brief Return the number of direct child nodes. */
#define NodeChildCount(node) __builtin_ast_node_child_count(node)

/*! @def NodeChildAt
 * @brief Return a direct child of a node. */
#define NodeChildAt(node, i) __builtin_ast_node_child_at(node, i)

/*! @def NodeChildren
 * @brief Write a node's direct children into an array and return their number.
 */
#define NodeChildren(node, out, capacity)                                      \
    __builtin_ast_node_children(node, out, capacity)

/*! @def NodeParamIndex
 * @brief Return the parameter position an attribute argument names. */
#define NodeParamIndex(node) __builtin_ast_node_param_index(node)

/*! @def NodeSiblingName
 * @brief Return the member name an attribute argument names. */
#define NodeSiblingName(node) __builtin_ast_node_sibling_name(node)

/*! @brief Whether a node is written inside a region that is on. */
int __builtin_ast_node_region(Node *node, const char *region);
/*! @brief Whether an object is declared inside a region that is on. */
int __builtin_ast_obj_region(Obj *obj, const char *region);

/*! @def NodeRegion
 * @brief 1 when the node is written inside the region, else 0. */
#define NodeRegion(node, region) __builtin_ast_node_region(node, region)
/*! @def ObjRegion
 * @brief 1 when the object is declared inside the region, else 0. */
#define ObjRegion(obj, region) __builtin_ast_obj_region(obj, region)

/*! @brief Whether a node is a constant expression, of any type. */
int __builtin_ast_node_is_constant(Node *node);
/*! @def NodeIsConstant
 * @brief 1 for a constant expression such as `2.5 * N`, which has no side
 * effects. */
#define NodeIsConstant(node) __builtin_ast_node_is_constant(node)

/*! @brief Whether a node is a cast written as `(T)expr`. */
int __builtin_ast_node_is_explicit_cast(Node *node);
/*! @def NodeIsExplicitCast
 * @brief 1 for a cast the source writes, 0 for an implicit conversion. */
#define NodeIsExplicitCast(node) __builtin_ast_node_is_explicit_cast(node)

/*! @brief Whether a macro of a `<...>` header wrote a token into another
 * file. */
int __builtin_ast_token_from_system_macro(Token *tok);
/*! @def TokFromSystemMacro
 * @brief 1 for what a system header's macro expands to where it is used. */
#define TokFromSystemMacro(tok) __builtin_ast_token_from_system_macro(tok)

/*! @brief Whether a type is named by a `<...>` header's typedef. */
int __builtin_ast_type_in_system_header(Type *ty);
/*! @def TypeInSystemHeader
 * @brief 1 for a type such as `jmp_buf`, not for arrays or pointers of it. */
#define TypeInSystemHeader(ty) __builtin_ast_type_in_system_header(ty)

/*! @brief Whether a function or variable is declared in a `<...>` header, or a
 * function is declared nowhere in the source. */
int __builtin_ast_obj_in_system_header(Obj *obj);
/*! @def ObjInSystemHeader
 * @brief 1 for what a system header declares, such as `puts`. */
#define ObjInSystemHeader(obj) __builtin_ast_obj_in_system_header(obj)

/*! @brief Whether an object is the storage of a compound literal. */
int __builtin_ast_obj_is_compound_literal(Obj *obj);
/*! @def ObjIsCompoundLiteral
 * @brief 1 for the unnamed object a `(T){...}` creates. */
#define ObjIsCompoundLiteral(obj)                                              \
    __builtin_ast_obj_is_compound_literal(obj)

/*! @def NodeIsRmwAddress
 * @brief Test for the hidden address of a compound assignment. */
#define NodeIsRmwAddress(node) __builtin_ast_node_is_rmw_address(node)

/*! @def NodeIsDeclGroup
 * @brief Whether an NK_BLOCK holds one declaration rather than a `{ }`. */
#define NodeIsDeclGroup(node) __builtin_ast_node_is_decl_group(node)

/*! @def NodeDeclCount
 * @brief Return how many objects a declaration declares. */
#define NodeDeclCount(node) __builtin_ast_node_decl_count(node)

/*! @def NodeDeclAt
 * @brief Return an object a declaration declares. */
#define NodeDeclAt(node, index) __builtin_ast_node_decl_at(node, index)

/*! @def CallIsNoreturn
 * @brief Whether a call is to a noreturn function. */
#define CallIsNoreturn(call) __builtin_ast_call_is_noreturn(call)

/*! @def SwitchCaseCount
 * @brief Return the number of case labels of a switch (excluding default).
 * @param sw An NK_SWITCH node. */
#define SwitchCaseCount(sw) __builtin_ast_switch_case_count(sw)

/*! @def SwitchCaseAt
 * @brief Return a case label of a switch, in source order.
 * @param sw An NK_SWITCH node.
 * @param i Zero-based case index. */
#define SwitchCaseAt(sw, i) __builtin_ast_switch_case_at(sw, i)

/*! @def SwitchDefault
 * @brief Return the default label of a switch.
 * @param sw An NK_SWITCH node. */
#define SwitchDefault(sw) __builtin_ast_switch_default(sw)

/*! @def CaseBegin
 * @brief Return the first value of an NK_CASE label.
 * @param node An NK_CASE node. */
#define CaseBegin(node) __builtin_ast_case_begin(node)

/*! @def CaseEnd
 * @brief Return the last value of an NK_CASE label (equal to CaseBegin unless a
 * GNU range).
 * @param node An NK_CASE node. */
#define CaseEnd(node) __builtin_ast_case_end(node)

/*! @def CaseBody
 * @brief Return the statement that follows an NK_CASE label.
 * @param node An NK_CASE node. */
#define CaseBody(node) __builtin_ast_case_body(node)

/*! @def MacroCallName
 * @brief Return the macro name of a not-yet-expanded NK_MACRO_CALL.
 * @param node The node to inspect. */
#define MacroCallName(node) __builtin_ast_macro_call_name(node)

/*! @def MacroCallArgCount
 * @brief Return the argument count of an NK_MACRO_CALL.
 * @param node The node to inspect. */
#define MacroCallArgCount(node) __builtin_ast_macro_call_arg_count(node)

/*! @def MacroCallArgAt
 * @brief Return an argument of an NK_MACRO_CALL.
 * @param node The node to inspect.
 * @param i Zero-based argument index. */
#define MacroCallArgAt(node, i) __builtin_ast_macro_call_arg_at(node, i)

/*! @def StripImplicit
 * @brief Peel compiler-inserted casts and call wrappers off a node.
 * @param node The node to inspect. */
#define StripImplicit(node) __builtin_ast_node_strip_implicit(node)

/*! @def LabelName
 * @brief Return the name of an NK_GOTO, NK_LABEL or NK_LABEL_VAL.
 * @param node The node to inspect. */
#define LabelName(node) __builtin_ast_label_name(node)

/*! @def GotoJumpKind
 * @brief Return which statement an NK_GOTO came from (AST_JUMP_*).
 * @param node The node to inspect. */
#define GotoJumpKind(node) __builtin_ast_goto_jump_kind(node)

/*! @def AtomicOrder
 * @brief Return the `__ATOMIC_*` memory order of an atomic node, -1 for other
 * kinds.
 * @param node An NK_CAS, NK_EXCH, NK_ALOAD or NK_ASTORE node. */
#define AtomicOrder(node) __builtin_ast_atomic_order(node)

/*! @def AtomicFailOrder
 * @brief Return the failure memory order of an NK_CAS, -1 for other kinds.
 * @param node An NK_CAS node. */
#define AtomicFailOrder(node) __builtin_ast_atomic_fail_order(node)

/*! @def AtomicIsWeak
 * @brief Return whether an NK_CAS was written as a weak compare-exchange.
 * @param node An NK_CAS node. */
#define AtomicIsWeak(node) __builtin_ast_atomic_is_weak(node)

/*! @def CasAddr
 * @brief Return the address operand of an NK_CAS.
 * @param node An NK_CAS node. */
#define CasAddr(node) __builtin_ast_cas_addr(node)

/*! @def CasExpected
 * @brief Return the expected-value operand of an NK_CAS.
 * @param node An NK_CAS node. */
#define CasExpected(node) __builtin_ast_cas_expected(node)

/*! @def CasDesired
 * @brief Return the desired-value operand of an NK_CAS.
 * @param node An NK_CAS node. */
#define CasDesired(node) __builtin_ast_cas_desired(node)

/*! @def VectorOp
 * @brief Return the operation of an NK_VECTOR_OP, such as NK_ADD.
 * @param node An NK_VECTOR_OP node. */
#define VectorOp(node) __builtin_ast_vector_op(node)

/*! @def FenceIsSignal
 * @brief Return whether an NK_FENCE is a signal fence.
 * @param node An NK_FENCE node. */
#define FenceIsSignal(node) __builtin_ast_fence_is_signal(node)

/*! @def BitopOp
 * @brief Return the operation (AST_BITOP_*) of an NK_BITOP.
 * @param node An NK_BITOP node. */
#define BitopOp(node) __builtin_ast_bitop_op(node)

/*! @def BitopWidth
 * @brief Return the bit width of an NK_BITOP's builtin.
 * @param node An NK_BITOP node. */
#define BitopWidth(node) __builtin_ast_bitop_width(node)

/*! @def OverflowOp
 * @brief Return the operation (AST_OVERFLOW_*) of an NK_OVERFLOW_ARITH.
 * @param node An NK_OVERFLOW_ARITH node. */
#define OverflowOp(node) __builtin_ast_overflow_op(node)

/*! @def OverflowResultPtr
 * @brief Return the result pointer of an NK_OVERFLOW_ARITH.
 * @param node An NK_OVERFLOW_ARITH node. */
#define OverflowResultPtr(node) __builtin_ast_overflow_result_ptr(node)

// Initializer Builders
/**
 * @brief Build a positional compound literal: zero-initialise an anonymous
 *           local var then positionally assign @a inits via
 * node_expand_init_splice.
 * @note Requires function scope (file-scope not supported in V1).
 */
Node *__builtin_ast_compound_literal(Type *ty, Node **inits, int n);

/**
 * @brief Build an array compound literal.  Element type is explicit to avoid
 *           long-inference surprises with MakeIntLiteral.
 */
Node *__builtin_ast_init_array(Type *elem_ty, Node **elems, int n);

/**
 * @brief Build a designated struct/union initializer.  Unmentioned fields
 *           are zero-initialised.  Partial init (n < member count) is allowed.
 */
Node *__builtin_ast_init_struct(Type *ty, const char **fields, Node **values,
                                int n);

/** Positional compound literal — element count inferred from __VA_ARGS__. */
/*! @def CompoundLiteral
 * @brief Build a positional compound literal; element count is inferred from
 * the argument list.
 * @param ty The compound literal's type.
 * @param ... Node* initializer values, assigned positionally; none may be NULL.
 * @details Requires function scope (file-scope is not supported). */
#define CompoundLiteral(ty, ...)                                               \
    __builtin_ast_compound_literal(                                            \
        ty, (Node *[]){__VA_ARGS__},                                           \
        (int)(sizeof((Node *[]){__VA_ARGS__}) / sizeof(Node *)))

/** Array compound literal with explicit element type. */
/*! @def InitArray
 * @brief Build an array compound literal with an explicit element type.
 * @param elem_ty The array element type.
 * @param ... Node* element values, none NULL; count is inferred from the
 * argument list. */
#define InitArray(elem_ty, ...)                                                \
    __builtin_ast_init_array(                                                  \
        elem_ty, (Node *[]){__VA_ARGS__},                                      \
        (int)(sizeof((Node *[]){__VA_ARGS__}) / sizeof(Node *)))

/** Designated struct/union init — fields and values are separate arrays. */
/*! @def InitStruct
 * @brief Build a designated struct/union initializer; unmentioned fields are
 * zero-initialised.
 * @param ty The struct/union type.
 * @param fields Array of field-name strings.
 * @param values Array of Node* values, parallel to fields.
 * @param n Number of (field, value) pairs.
 * @details Partial init (n less than the member count) is allowed. */
#define InitStruct(ty, fields, values, n)                                      \
    __builtin_ast_init_struct(ty, fields, values, n)

#ifdef __cplusplus
}
#endif
