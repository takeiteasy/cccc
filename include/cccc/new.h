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
 * @file new.h
 * @brief Construct a struct or union on the heap, and free it.
 *
 * | Form | Meaning |
 * |---|---|
 * | `new T(1, 2)` | a `T *` to a new `T(1, 2)`, or `NULL` when memory runs out |
 * | `new value` | the same with a copy of any struct or union value |
 * | `delete p;` | calls the type's `destroy` method if it has one, then `free` |
 *
 * Both are operators defined below. A name of yours hides them. Includes
 * `<cccc/constructors.h>` and `<cccc/methods.h>`.
 */

#ifndef __CCCC_NEW_H
#define __CCCC_NEW_H

#include <cccc/constructors.h>
#include <cccc/methods.h>
#include <cccc/operators.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <cccc/reflection.h>

[[cccc::comptime]]
static bool __cccc_is_struct_or_union(Type *type) {
    return TypeKind(type) == TK_STRUCT || TypeKind(type) == TK_UNION;
}

// The member of struct `type` that a plain free() would leak, or NULL.
[[cccc::comptime]]
static Member *__cccc_leaked(Type *type) {
    for (int i = 0; i < StructMemberCount(type); i++) {
        Member *m    = StructMemberAt(type, i);
        Type   *held = MemberType(m);
        while (TypeKind(held) == TK_ARRAY)
            held = TypeBase(held);
        if (MemberHasAttr(m, "owned") ||
            (__cccc_is_struct_or_union(held) &&
             (TypeMethod(held, "destroy") || __cccc_leaked(held))))
            return m;
    }
    return 0;
}

// The value is only computed once there is memory for it. memcpy, because a
// member may be const.
[[cccc::comptime(operator("new", prefix))]] Node *__cccc_new(Node *value) {
    value      = MacroExpand(value);
    Type *type = NodeType(value);
    if (!__cccc_is_struct_or_union(type))
        MacroErrorAt(value, "new needs a struct or union value, such as T(...)");
    Node *memory =
        TypeAlign(type) > (int)_Alignof(max_align_t)
            ? Quote("aligned_alloc(_Alignof(typeof($1)),"
                    "  (sizeof($1) + _Alignof(typeof($1)) - 1)"
                    "  / _Alignof(typeof($1)) * _Alignof(typeof($1)))",
                    value)
            : Quote("malloc(sizeof($1))", value);
    return Quote("({ typeof_unqual($1) *__new = $2;"
                 "   if (__new) {"
                 "       typeof($1) __value = $1;"
                 "       memcpy((void *)__new, &__value, sizeof __value);"
                 "   }"
                 "   __new; })",
                 value, memory);
}

[[cccc::comptime(operator("delete", prefix))]] Node *
__cccc_delete(Node *pointer) {
    pointer    = MacroExpand(pointer);
    Type *type = NodeType(pointer);
    if (TypeKind(type) != TK_PTR)
        MacroErrorAt(pointer, "delete needs a pointer to a struct or union");
    type = TypeBase(type);
    if (!__cccc_is_struct_or_union(type))
        MacroErrorAt(pointer, "delete needs a pointer to a struct or union; "
                              "use free() for other memory");
    if (TypeSize(type) < 0)
        MacroErrorAt(pointer, "delete needs the definition of '%s'",
                     TypeName(type) ? TypeName(type) : "the struct");
    if (TypeMethod(type, "destroy"))
        return Quote("({ typeof_unqual(*$1) *__old = (void *)$1;"
                     "   if (__old) {"
                     "       __old->destroy();"
                     "       free(__old);"
                     "   }"
                     "   (void)0; })",
                     pointer);
    Member *leaked = __cccc_leaked(type);
    if (leaked)
        MacroErrorAt(pointer,
                     "delete would leak '%s': give '%s' a 'destroy' method, for "
                     "example with @destroy from <cccc/derive.h>",
                     MemberName(leaked) ? MemberName(leaked) : "(unnamed)",
                     TypeName(type) ? TypeName(type) : "the struct");
    return Quote("free((void *)$1)", pointer);
}

#endif
