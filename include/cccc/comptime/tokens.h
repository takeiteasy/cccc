/*! @file
 * @brief Token lists and cursors.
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

// Token APIs
// A `Token *` is a token list; NULL is the empty list. A token tree is one
// token or a balanced (...), [...] or {...} group.
/*! @brief What the first token of a list is. */
typedef enum TokenClass {
    TOKEN_EOF,
    TOKEN_IDENT,
    TOKEN_KEYWORD,
    TOKEN_PUNCT,
    TOKEN_NUM,
    TOKEN_STR,
    TOKEN_CHAR,
    TOKEN_RAW,
} TokenClass;

/*! @brief Tokenize C source text. It is not preprocessed, and a directive is
 *           an error. Empty text gives NULL. */
Token *__builtin_tok_tokenize(const char *src);

/*! @brief What a token quote `...` compiles to: @p tmpl tokenized, with each
 *           of the @p count lists in @p splices inserted at its offset. */
Token *__builtin_tok_quote(const char *tmpl, const int *offsets,
                           Token **splices, int count);

/*! @brief What a token quote with `$( ... )*` groups compiles to. A splice may
 *           also be a @c TokenSeq; @p groups holds three numbers for each. */
Token *__builtin_tok_quote_groups(const char *tmpl, const int *offsets,
                                  void **splices, const char **names,
                                  int count, const int *groups,
                                  const char **seps, int num_groups);

/*! @brief Make a cursor at the start of a token list. */
TokCursor *__builtin_tok_open(Token *tokens);

/*! @brief Copy the next token tree without taking it; NULL at the end. */
Token *__builtin_tok_peek(TokCursor *c);

/*! @brief Take the next token tree; NULL at the end. */
Token *__builtin_tok_next(TokCursor *c);

/*! @brief Take an identifier that is not a keyword, or error. */
Token *__builtin_tok_expect_ident(TokCursor *c);

/*! @brief Take the punctuator @p punct, or error. A bracket is taken alone:
 *           an opening one moves the cursor into its group, which ends at the
 *           matching bracket, and a closing one moves it out. */
Token *__builtin_tok_expect_punct(TokCursor *c, const char *punct);

/*! @brief Take a whole group opened by @p open, or error. */
Token *__builtin_tok_expect_group(TokCursor *c, const char *open);

/*! @brief Take everything left in the current group; NULL if nothing is. */
Token *__builtin_tok_rest(TokCursor *c);
/*! @brief TokUntil(c, p): take the tokens before p at bracket depth 0, at
 * least one. */
Token *__builtin_tok_until(TokCursor *c, const char *stop);
/*! @brief TokExpectExpr(c, p): TokUntil for one expression; a ',' or ';'
 * before p fails, and a ':' closing a '?' does not end it. */
Token *__builtin_tok_expect_expr(TokCursor *c, const char *stop);

/*! @brief An identifier at the position of another token. */
Token *__builtin_tok_rename(Token *tokens, const char *name);

/*! @brief Take a type name (`Vec2`, `struct S *`) or error. */
Type *__builtin_tok_expect_type(TokCursor *c);

/*! @brief Whether the current group or list has no more tokens. */
bool __builtin_tok_at_end(TokCursor *c);
/*! @brief ReaderError(r, offset, message): fatal error at the byte of the
 * reader's text at offset. */
void __builtin_reader_error(Reader *r, int offset, const char *message);
/*! @brief TokToplevel(t): emit t at file scope, before the declaration that
 *  holds the syntax macro use. */
void __builtin_tok_toplevel(Token *tokens);

/*! @brief Make an empty list of token lists. */
TokenSeq *__builtin_tok_seq_new(void);
/*! @brief Append an entry; NULL is an empty one. */
void __builtin_tok_seq_add(TokenSeq *s, Token *tokens);
/*! @brief Append a list to a list of lists. */
void __builtin_tok_seq_add_seq(TokenSeq *s, TokenSeq *inner);
/*! @brief The number of entries. */
int __builtin_tok_seq_len(TokenSeq *s);
/*! @brief Entry @p index, or error when there is none. */
Token *__builtin_tok_seq_at(TokenSeq *s, int index);
/*! @brief Entry @p index of a list of lists. */
TokenSeq *__builtin_tok_seq_seq_at(TokenSeq *s, int index);

/*! @brief Report a fatal error at the cursor. */
void __builtin_tok_error(TokCursor *c, const char *message);

/*! @brief The spelling of a list's first token; NULL for the empty list. A
 *           backtick token keeps its reader name and delimiters. */
const char *__builtin_tok_text(Token *tokens);

/*! @brief The @c TokenClass of a list's first token. */
int __builtin_tok_kind(Token *tokens);

/*! @brief Whether a list's first token is spelled @p text. */
bool __builtin_tok_is(Token *tokens, const char *text);

/*! @def Tokenize
 * @brief Tokenize C source text into a token list.
 * @param src The source text. */
#define Tokenize(src) __builtin_tok_tokenize(src)

/*! @def TokOpen
 * @brief Make a cursor over a token list.
 * @param tokens The list. */
#define TokOpen(tokens) __builtin_tok_open(tokens)

/*! @def TokPeek
 * @brief Look at the next token tree.
 * @param c The cursor. */
#define TokPeek(c) __builtin_tok_peek(c)

/*! @def TokNext
 * @brief Take the next token tree.
 * @param c The cursor. */
#define TokNext(c) __builtin_tok_next(c)

/*! @def TokExpectIdent
 * @brief Take an identifier or error.
 * @param c The cursor. */
#define TokExpectIdent(c) __builtin_tok_expect_ident(c)

/*! @def TokExpectPunct
 * @brief Take one punctuator or error; a bracket steps into or out of a group.
 * @param c The cursor.
 * @param punct Its spelling. */
#define TokExpectPunct(c, punct) __builtin_tok_expect_punct(c, punct)

/*! @def TokExpectList
 * @brief Take a whole (...) group or error.
 * @param c The cursor. */
#define TokExpectList(c) __builtin_tok_expect_group(c, "(")

/*! @def TokExpectBlock
 * @brief Take a whole {...} group or error.
 * @param c The cursor. */
#define TokExpectBlock(c) __builtin_tok_expect_group(c, "{")

/*! @def TokExpectArray
 * @brief Take a whole [...] group or error.
 * @param c The cursor. */
#define TokExpectArray(c) __builtin_tok_expect_group(c, "[")

/*! @brief Return a copy of the tokens marked as inside or outside a region. */
Token *__builtin_tok_mark_region(Token *tokens, const char *region, int on);
/*! @brief Turn a region on or off for the rest of the pragma's file. */
void __builtin_region_set(const char *region, int on);
/*! @brief Save a region's value at the pragma. */
void __builtin_region_push(const char *region);
/*! @brief Restore the value last saved in the same file. */
void __builtin_region_pop(const char *region);

/*! @def TokMarkRegion
 * @brief Tokens marked as inside (on) or outside (off) a region. */
#define TokMarkRegion(tokens, region, on)                                     \
    __builtin_tok_mark_region(tokens, region, on)
/*! @def RegionSet
 * @brief From a line pragma: set a region for the rest of the file. */
#define RegionSet(region, on) __builtin_region_set(region, on)
/*! @def RegionPush
 * @brief From a line pragma: save a region's value until the file pops it. */
#define RegionPush(region) __builtin_region_push(region)
/*! @def RegionPop
 * @brief From a line pragma: restore the saved value. */
#define RegionPop(region) __builtin_region_pop(region)

/*! @def TokRest
 * @brief Take the rest of the current group.
 * @param c The cursor. */
#define TokRest(c) __builtin_tok_rest(c)

/*! @def TokUntil
 * Takes the tokens before @p stop, which is not consumed.
 */
#define TokUntil(c, stop) __builtin_tok_until(c, stop)

/*! @def TokExpectExpr
 * Takes the expression before @p stop, which is not consumed.
 */
#define TokExpectExpr(c, stop) __builtin_tok_expect_expr(c, stop)

/*! @def TokExpectType
 * @brief Take a type name and return its @c Type, or error.
 * @param c The cursor. */
#define TokExpectType(c) __builtin_tok_expect_type(c)

/*! @def TokAtEnd
 * @brief Whether the current group is used up.
 * @param c The cursor. */
#define TokAtEnd(c) __builtin_tok_at_end(c)

/*! @def ReaderError
 * Reports a fatal error at a byte offset into the text a reader was given.
 */
#define ReaderError(r, offset, message)                                       \
    __builtin_reader_error(r, offset, message)

/*! @def TokToplevel
 * @brief Emit tokens at file scope, before the declaration holding the use.
 * @param tokens The list, such as a helper function. */
#define TokToplevel(tokens) __builtin_tok_toplevel(tokens)

/*! @def TokError
 * @brief Report a fatal error at the cursor.
 * @param c The cursor.
 * @param message The message. */
#define TokError(c, message) __builtin_tok_error(c, message)

/*! @def TokSeqNew
 * @brief Make an empty @c TokenSeq. */
#define TokSeqNew() __builtin_tok_seq_new()

/*! @def TokSeqAdd
 * @brief Append an entry.
 * @param s The list.
 * @param tokens The entry; NULL is an empty one. */
#define TokSeqAdd(s, tokens) __builtin_tok_seq_add(s, tokens)

/*! @def TokSeqAddSeq
 * @brief Append a list to a list of lists.
 * @param s The list.
 * @param inner The entry. */
#define TokSeqAddSeq(s, inner) __builtin_tok_seq_add_seq(s, inner)

/*! @def TokSeqLen
 * @brief The number of entries.
 * @param s The list. */
#define TokSeqLen(s) __builtin_tok_seq_len(s)

/*! @def TokSeqAt
 * @brief One entry; an index outside the list is an error.
 * @param s The list.
 * @param index Its position, from 0. */
#define TokSeqAt(s, index) __builtin_tok_seq_at(s, index)

/*! @def TokSeqSeqAt
 * @brief One entry of a list of lists.
 * @param s The list.
 * @param index Its position, from 0. */
#define TokSeqSeqAt(s, index) __builtin_tok_seq_seq_at(s, index)

/*! @def TokText
 * @brief The first token's spelling.
 * @param tokens The list. */
#define TokText(tokens) __builtin_tok_text(tokens)

/*! @def TokRename
 * @brief A one-token list spelled @a name, at the position of the first token.
 * @param tokens The list whose position is kept.
 * @param name The new spelling, an identifier. */
#define TokRename(tokens, name) __builtin_tok_rename(tokens, name)

/*! @def TokKind
 * @brief The first token's TokenClass.
 * @param tokens The list. */
#define TokKind(tokens) ((TokenClass)__builtin_tok_kind(tokens))

/*! @def TokIs
 * @brief Whether the first token is spelled @a text.
 * @param tokens The list.
 * @param text The spelling. */
#define TokIs(tokens, text) __builtin_tok_is(tokens, text)

#ifdef __cplusplus
}
#endif
