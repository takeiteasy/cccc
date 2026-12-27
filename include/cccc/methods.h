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

/*!
 * @file methods.h
 * @brief Methods on structs and unions: `v.len()`, `p->len()`.
 *
 * | Mark | Meaning |
 * |---|---|
 * | `@method` | the function is a method of its first parameter's type |
 * | `@method(name)` | the same, called `v.name()` |
 * | `@static_method(T)` | the function is a method of `T` without a receiver |
 * | `@static_method(T, name)` | the same, called `T.name()` |
 *
 * A function written in the body of a struct or union `T` is the method of that
 * name and becomes the function `T_name`; `static` there makes it a static
 * method.
 */

#ifndef __CCCC_METHODS_H
#define __CCCC_METHODS_H

#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <cccc/reflection.h>
#include <string.h>

// Reports `message` at the declaration `target` is.
[[cccc::comptime]] void __cccc_method_error(AttrTarget *target,
                                            const char *message) {
    TokError(TokOpen(AttrTargetToken(target)), message);
}

[[cccc::comptime(attribute("method"), tokens, before_body)]] void
__cccc_method(AttrTarget *target) {
    if (AttrTargetKind(target) != ATTR_TARGET_FUNCTION)
        __cccc_method_error(target, "@method needs a function");
    TokCursor  *args = TokOpen(AttrTargetTokens(target));
    const char *name = AttrTargetName(target);
    if (!TokAtEnd(args))
        name = TokText(TokExpectIdent(args));
    if (!TokAtEnd(args))
        TokError(args, "@method takes one name");

    Type *fn   = AttrTargetType(target);
    Type *type = TypeParamCount(fn) ? TypeParamAt(fn, 0) : 0;
    if (type && TypeKind(type) == TK_PTR)
        type = TypeBase(type);
    if (!type || (TypeKind(type) != TK_STRUCT && TypeKind(type) != TK_UNION))
        __cccc_method_error(target,
                            "a method needs a struct or union, or a pointer "
                            "to one, as its first parameter");
    RegisterMethod(AttrTargetObj(target), type, name);
}

[[cccc::comptime(attribute("static_method"), tokens, before_body)]] void
__cccc_static_method(AttrTarget *target) {
    if (AttrTargetKind(target) != ATTR_TARGET_FUNCTION)
        __cccc_method_error(target, "@static_method needs a function");
    TokCursor  *args = TokOpen(AttrTargetTokens(target));
    const char *name = AttrTargetName(target);
    if (TokAtEnd(args))
        __cccc_method_error(target, "@static_method needs a type");
    Type *type = TokExpectType(args);
    if (!TokAtEnd(args)) {
        TokExpectPunct(args, ",");
        name = TokText(TokExpectIdent(args));
    }
    if (!TokAtEnd(args))
        TokError(args, "@static_method takes a type and one name");
    if (TypeKind(type) != TK_STRUCT && TypeKind(type) != TK_UNION)
        __cccc_method_error(target,
                            "@static_method needs a struct or union type");
    RegisterStaticMethod(AttrTargetObj(target), type, name);
}

// The type and the name; RegisterMethod checks the first parameter.
[[cccc::comptime(attribute("__struct_method"), tokens, before_body)]] void
__cccc_struct_method(AttrTarget *target) {
    TokCursor *args = TokOpen(AttrTargetTokens(target));
    Type      *type = TokExpectType(args);
    TokExpectPunct(args, ",");
    RegisterMethod(AttrTargetObj(target), type, TokText(TokExpectIdent(args)));
}

// clang-format off
[[cccc::comptime(struct_functions)]] TokenSeq *
__cccc_struct_methods(Type *owner, Token *type, TokenSeq *functions) {
    const char *prefix = 0;
    Token      *decls = 0, *bodies = 0;
    TokCursor  *words = TokOpen(type);
    while (!TokAtEnd(words))
        prefix = TokText(TokNext(words));

    for (int i = 0; i < TokSeqLen(functions); i++) {
        TokenSeq *f    = TokSeqSeqAt(functions, i);
        Token    *name = TokSeqAt(f, 1), *params = TokSeqAt(f, 2);
        Token    *body = TokSeqAt(f, 3), *before = 0;
        bool      is_inline = false, is_static = false;
        for (TokCursor *c = TokOpen(TokSeqAt(f, 0)); !TokAtEnd(c);) {
            Token *word = TokNext(c);
            if (TokIs(word, "static")) {
                is_static = true;
                continue;
            }
            is_inline |= TokIs(word, "inline") || TokIs(word, "__inline") ||
                         TokIs(word, "__inline__");
            before = `${before} ${word}`;
        }
        // A header with the struct links from several files.
        Token *linkage = is_inline ? `[[maybe_unused]] static`
                         : body    ? `[[gnu::weak]]`
                                   : 0;
        Token *kind    = is_static ? `static_method` : `__struct_method`;
        Token *mark    = `[[cccc::${kind}(${type}, ${name})]]`;
        char      full[strlen(prefix) + strlen(TokText(name)) + 2];
        strcat(strcat(strcpy(full, prefix), "_"), TokText(name));
        name  = TokRename(name, full);
        Token *head = `${mark} ${linkage} ${before} ${name} ${params}`;
        decls = `${decls} ${head};`;
        if (body)
            bodies = `${bodies} ${head} ${body}`;
    }
    TokenSeq *out = TokSeqNew();
    TokSeqAdd(out, decls);
    TokSeqAdd(out, bodies);
    return out;
}
// clang-format on

#endif
