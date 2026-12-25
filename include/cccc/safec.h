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

/*!
 * @file safec.h
 * @brief The pointer marks of safe-c, checked by <cccc/checked.h> and
 * <cccc/borrow.h>.
 *
 * @code
 * #include <cccc/safec.h>
 *
 * int sum(const int *__counted_by(n) v, size_t n);
 * void item_free(struct item *_Owned item);
 * @endcode
 *
 * Marks that ask for a check cccc does not make are accepted with one warning
 * each; `--plugin-opt=safec=quiet` turns the warnings off.
 */

#ifndef __CCCC_SAFEC_H
#define __CCCC_SAFEC_H

#include <cccc/borrow.h>
#include <cccc/checked.h>
#include <stddef.h>

// A copy of safe-c's own header defines every mark as nothing. One included
// later is skipped by its guard, and what an earlier one defined is replaced.
#ifndef __SAFEC_H
#define __SAFEC_H
#endif

#pragma cccc comptime begin
#include <cccc/reflection.h>
#include <ctype.h>
#include <string.h>

[[cccc::comptime]] void __cccc_safec_unchecked(const char *mark) {
    static const char *told[32];
    static int         ntold;
    const char        *mode = PluginOption("safec");
    if (mode && strcmp(mode, "warn") && strcmp(mode, "quiet"))
        MacroErrorAt(0, "--plugin-opt=safec is warn or quiet, not '%s'", mode);
    if (mode && !strcmp(mode, "quiet"))
        return;
    for (int i = 0; i < ntold; i++)
        if (!strcmp(told[i], mark))
            return;
    if (ntold < 32)
        told[ntold++] = strdup(mark);
    MacroUserWarningAt(0, "%s'%s' is not checked",
                       strcmp(mark, "_Owned_by") ? "" : "the function in ",
                       mark);
}

// Whether evaluating `n` twice differs from evaluating it once.
[[cccc::comptime]] bool __cccc_safec_acts(Node *n) {
    if (!n)
        return false;
    int kind = NodeKind(n);
    if (kind == NK_FUNCALL || kind == NK_BLOCK_CALL || kind == NK_ASSIGN)
        return true;
    int   count = NodeChildren(n, 0, 0);
    Node *kid[count + 1];
    NodeChildren(n, kid, count);
    for (int i = 0; i < count; i++)
        if (__cccc_safec_acts(kid[i]))
            return true;
    return false;
}
#pragma cccc comptime end

[[cccc::comptime(syntax("__cccc_safec_mark ($mark:string)"))]]
Token *__cccc_safec_mark_case(Token *mark) {
    char name[64];
    snprintf(name, sizeof name, "%.*s", (int)strlen(TokText(mark)) - 2,
             TokText(mark) + 1);
    __cccc_safec_unchecked(name);
    return ``;
}

// The lower bound is the pointer's own name, which follows other marks. A name
// before `(` is a function's.
[[cccc::comptime(syntax("__cccc_safec_ended_by"))]]
Token *__cccc_safec_ended_by_case(TokCursor *c) {
    Token *end = TokExpectList(c), *marks = ``;
    while (!TokAtEnd(c)) {
        const char *text = TokText(TokPeek(c));
        bool reserved = text[0] == '_' && (text[1] == '_' || isupper(text[1]));
        if (text[0] == '[' || reserved || !strcmp(text, "const") ||
            !strcmp(text, "volatile") || !strcmp(text, "restrict")) {
            marks = `${marks} ${TokNext(c)}`;
            if (reserved && !TokAtEnd(c) && TokText(TokPeek(c))[0] == '(')
                marks = `${marks} ${TokNext(c)}`;
            continue;
        }
        if (!isalpha(text[0]) && text[0] != '_')
            break;
        Token *name = TokNext(c);
        if (TokAtEnd(c) || TokText(TokPeek(c))[0] != '(')
            marks = `[[cccc::array]] [[cccc::bounds(${name}, ${end})]] ${marks}`;
        else
            __cccc_safec_unchecked("__ended_by");
        return `${marks} ${name}`;
    }
    __cccc_safec_unchecked("__ended_by");
    return marks;
}

[[cccc::comptime(syntax("__cccc_safec_terminated_by ($value:const)"))]]
Token *__cccc_safec_terminated_case(Token *value) {
    if (TokIs(value, "0") || TokIs(value, "'\\0'"))
        return `[[cccc::ntarray]]`;
    __cccc_safec_unchecked("__terminated_by");
    return ``;
}
[[cccc::comptime(syntax("__cccc_safec_terminated_by $value:list"))]]
Token *__cccc_safec_terminated_other(Token *value) {
    __cccc_safec_unchecked("__terminated_by");
    return ``;
}

// Written out, not through the place's address, so that the borrow checker sees
// what moves.
[[cccc::comptime]] Node *__cccc_safec_take(Node *place) {
    if (__cccc_safec_acts(place))
        MacroErrorAt(place, "'_Take' reads its operand twice, so it may not "
                            "call, assign or step");
    return Quote("({ __typeof__($1) taken = $1; $1 = 0; taken; })", place);
}

// ---- Bounds ----------------------------------------------------------------

#undef __single
#define __single [[cccc::single]]
#undef __counted_by
#define __counted_by(n) [[cccc::array]] [[cccc::count(n)]]
#undef __counted_by_or_null
#define __counted_by_or_null(n) __counted_by(n)
#undef __sized_by
#define __sized_by(n) [[cccc::array]] [[cccc::byte_count(n)]]
#undef __sized_by_or_null
#define __sized_by_or_null(n) __sized_by(n)
#undef __ended_by
#define __ended_by(end) __cccc_safec_ended_by(end)
#undef __null_terminated
#define __null_terminated [[cccc::ntarray]]
#undef __terminated_by
#define __terminated_by(value) __cccc_safec_terminated_by (value)

// ---- Ownership -------------------------------------------------------------

#undef _Owned
#define _Owned [[cccc::owned]]
#undef _Owned_by
#define _Owned_by(function) [[cccc::owned]] __cccc_safec_mark("_Owned_by")
#undef _Nullable
#define _Nullable [[cccc::nullable]]
#undef _Noescape
#define _Noescape [[cccc::noescape]]
#undef __unsafe
#define __unsafe [[cccc::unsafe]]

// ---- Expressions -----------------------------------------------------------

/*! @brief The pointer in `place`, which is left null. */
#undef _Take
#define _Take(place) __cccc_safec_take(place)
/*! @brief Stores a pointer and its count together. */
#undef _Set
#define _Set(pointer, count, new_pointer, new_count)                           \
    ((void)((pointer) = (new_pointer), (count) = (new_count)))
/*! @brief Declares `name`, `n` elements of `base` from `start`, and `name_n`. */
#undef _Slice
#define _Slice(type, name, base, start, n)                                     \
    size_t name##_n               = (n);                                       \
    type *__counted_by(name##_n) name = (base) + (start)
#undef __unsafe_forge_single
#define __unsafe_forge_single(type, p) ((type)(p))
#undef __unsafe_forge_null_terminated
#define __unsafe_forge_null_terminated(type, p) ((type)(p))
/*! @brief `p` with a trusted range of `size` bytes. */
#undef __null_terminated_to_indexable
#define __null_terminated_to_indexable(p) (p)
#undef __unsafe_null_terminated_to_indexable
#define __unsafe_null_terminated_to_indexable(p) (p)
#undef __unsafe_null_terminated_from_indexable
#define __unsafe_null_terminated_from_indexable(p, ...) (p)
#undef __unsafe_forge_bidi_indexable
#define __unsafe_forge_bidi_indexable(type, p, size)                           \
    assume_byte_count((type)(p), size)

// ---- Not checked, with a warning --------------------------------------------

#undef _Guarded_by
#define _Guarded_by(...) __cccc_safec_mark("_Guarded_by")
#undef _Pt_guarded_by
#define _Pt_guarded_by(...) __cccc_safec_mark("_Pt_guarded_by")
#undef _Requires
#define _Requires(...) __cccc_safec_mark("_Requires")
#undef _Tagged_by
#define _Tagged_by(tag) __cccc_safec_mark("_Tagged_by")
#undef _In_pool
#define _In_pool __cccc_safec_mark("_In_pool")
#undef _In_pool_of
#define _In_pool_of(pool) __cccc_safec_mark("_In_pool_of")
#undef _Resets_pool
#define _Resets_pool __cccc_safec_mark("_Resets_pool")
#undef _View
#define _View __cccc_safec_mark("_View")
#undef _Private
#define _Private __cccc_safec_mark("_Private")
#undef _Static
#define _Static __cccc_safec_mark("_Static")
#undef _Empties
#define _Empties __cccc_safec_mark("_Empties")
#undef _Send
#define _Send __cccc_safec_mark("_Send")
#undef _Until_next_call
#define _Until_next_call __cccc_safec_mark("_Until_next_call")
#undef _Pre
#define _Pre(...) __cccc_safec_mark("_Pre")
#undef __bounds_proven
#define __bounds_proven __cccc_safec_mark("__bounds_proven")

// ---- Not needed ------------------------------------------------------------

#undef _Nonnull
#define _Nonnull
#undef _Null_unspecified
#define _Null_unspecified
#undef _Unchecked
#define _Unchecked
#undef _Zeroed
#define _Zeroed
#undef _When
#define _When(...)
#undef _Capability
#define _Capability(name)
#undef _Acquires
#define _Acquires(...)
#undef _Releases
#define _Releases(...)
#undef _No_bounds_checks
#define _No_bounds_checks
#undef __bounds_unproven
#define __bounds_unproven
#undef __indexable
#define __indexable
#undef __bidi_indexable
#define __bidi_indexable
#undef __unsafe_indexable
#define __unsafe_indexable

#endif // __CCCC_SAFEC_H
