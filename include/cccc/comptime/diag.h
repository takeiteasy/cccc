/*! @file
 * @brief Source locations and macro diagnostics.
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

// Generated Node Source Locations
/*! @brief Return the token for the macro invocation currently being executed.
 * @return Opaque token for the active macro call site, or NULL outside macro
 *         execution.
 * @details Convenience wrapper: CurrentToken().
 */
Token *__builtin_ast_current_token(void);

/*! @brief Create an opaque synthetic source token for generated AST nodes.
 * @param label Short diagnostic label for the synthetic location.
 * @return Arena-allocated synthetic token, or NULL on error.
 * @details Use this when a generated node should diagnose against a stable
 *             generated location instead of the macro call or an input node.
 *             Convenience wrapper: SyntheticToken(label).
 */
Token *__builtin_ast_synthetic_token(const char *label);

/*! @brief Return the opaque source token attached to a node.
 * @param node Node to inspect.
 * @return The node token, or NULL.
 * @details Convenience wrapper: TokenFromNode(node).
 */
Token *__builtin_ast_token_from_node(Node *node);

/*! @brief Attach an opaque source token to a node.
 * @param node Node to update.
 * @param tok Token from __builtin_ast_current_token(),
 *            __builtin_ast_synthetic_token(), or
 * __builtin_ast_token_from_node().
 * @return node, for chaining.
 * @details Convenience wrapper: SetToken(node, tok).
 */
Node *__builtin_ast_set_token(Node *node, Token *tok);

/*! @brief Copy the source token from one node to another.
 * @param dst Generated node to update.
 * @param src Source node whose location should be reused.
 * @return dst, for chaining.
 * @details Convenience wrapper: CopyLocation(dst, src).
 */
Node *__builtin_ast_copy_location(Node *dst, Node *src);

// Macro Diagnostics
/*! @brief Emit a compiler error pointing at the source location of a node.
 * @param node A node whose tok field provides file/line/col. May be NULL
 *             (falls back to a location-less error).
 * @param fmt printf-style format string, followed by format arguments.
 * @details Behaves like the compiler's error_tok(): in normal mode it
 *             prints the error with file/line/col and source snippet then
 *             aborts via longjmp or exit.  When vm->collect_errors is set
 *             it records the error and compilation may continue.
 *             Convenience wrapper: MacroErrorAt(node, ...).
 */
void __builtin_macro_error_at(Node *node, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));

/*! @brief Emit a compiler warning pointing at the source location of a node.
 * @param node A node whose tok field provides file/line/col. May be NULL.
 * @param fmt printf-style format string, followed by format arguments.
 * @details Emitted only when -Wcccc-macro is enabled. Non-fatal unless
 *             promoted with -Werror or -Werror=cccc-macro.
 *             Convenience wrapper: MacroWarningAt(node, ...).
 */
void __builtin_macro_warning_at(Node *node, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));

/*! @brief Emit a warning on by default, as a `[[gnu::warning]]` message is.
 * @param node A node whose tok field provides file/line/col. May be NULL.
 * @param fmt printf-style format string, followed by format arguments.
 * @details Silenced by -Wno-user-defined-warnings and an error under -Werror.
 *             Convenience wrapper: MacroUserWarningAt(node, ...).
 */
void __builtin_macro_user_warning_at(Node *node, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));

/*! @def MacroUserWarningAt
 * @brief Emit a warning that is on by default.
 * @param node A node whose tok field provides file/line/col, or NULL.
 * @param ... printf-style format string, followed by format arguments. */
#define MacroUserWarningAt(node, ...)                                         \
    __builtin_macro_user_warning_at(node, __VA_ARGS__)

/*! @brief Emit a compiler error and go on.
 * @param node A node whose tok field provides file/line/col. May be NULL.
 * @param fmt printf-style format string, followed by format arguments.
 * @details For a pass that reports several problems. The compile still fails.
 *             Convenience wrapper: MacroReportAt(node, ...).
 */
void __builtin_macro_report_at(Node *node, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));

/*! @brief Add a note to the next error or warning.
 * @param node A node whose tok field provides file/line/col.
 * @param fmt printf-style format string, followed by format arguments.
 * @details Prints as "note: <text> at <file>:<line>:<col>" below the report.
 *             Convenience wrapper: MacroNoteAt(node, ...).
 */
void __builtin_macro_note_at(Node *node, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));

/*! @def MacroReportAt
 * @brief Emit a compiler error without ending the comptime function.
 * @param node A node whose tok field provides file/line/col, or NULL.
 * @param ... printf-style format string, followed by format arguments. */
#define MacroReportAt(node, ...) __builtin_macro_report_at(node, __VA_ARGS__)

/*! @def MacroNoteAt
 * @brief Add a note to the next MacroErrorAt, MacroReportAt or warning.
 * @param node A node whose tok field provides file/line/col.
 * @param ... printf-style format string, followed by format arguments. */
#define MacroNoteAt(node, ...) __builtin_macro_note_at(node, __VA_ARGS__)

// Diagnostic helpers — note: variadic macros require C99+
/*! @def MacroErrorAt
 * @brief Emit a compiler error pointing at @a node's source location.
 * @param node A node whose tok field provides file/line/col, or NULL.
 * @param ... printf-style format string, followed by format arguments. */
#define MacroErrorAt(node, ...) __builtin_macro_error_at(node, __VA_ARGS__)

/*! @def MacroWarningAt
 * @brief Emit a compiler warning pointing at @a node's source location (only
 * under @c -Wcccc-macro).
 * @param node A node whose tok field provides file/line/col, or NULL.
 * @param ... printf-style format string, followed by format arguments. */
#define MacroWarningAt(node, ...) __builtin_macro_warning_at(node, __VA_ARGS__)

/*! @def CurrentToken
 * @brief Return the token for the macro invocation currently being executed. */
#define CurrentToken() __builtin_ast_current_token()

/*! @def SyntheticToken
 * @brief Create an opaque synthetic source token for generated AST nodes.
 * @param label Short diagnostic label for the synthetic location. */
#define SyntheticToken(label) __builtin_ast_synthetic_token(label)

/*! @def TokenFromNode
 * @brief Return the opaque source token attached to @a node.
 * @param node Node to inspect. */
#define TokenFromNode(node) __builtin_ast_token_from_node(node)

/*! @def SetToken
 * @brief Attach an opaque source token to @a node.
 * @param node Node to update.
 * @param tok Token from CurrentToken(), SyntheticToken(), or TokenFromNode().
 */
#define SetToken(node, tok) __builtin_ast_set_token(node, tok)

/*! @def CopyLocation
 * @brief Copy the source token from @a src to @a dst.
 * @param dst Generated node to update.
 * @param src Source node whose location should be reused. */
#define CopyLocation(dst, src) __builtin_ast_copy_location(dst, src)

#ifdef __cplusplus
}
#endif
