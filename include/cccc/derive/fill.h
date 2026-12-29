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
 * @file derive/fill.h
 * @brief What the generators that fill in a struct share: defaults, the members
 * that are lengths, and undoing a read that fails.
 */

#ifndef __CCCC_DERIVE_FILL_H
#define __CCCC_DERIVE_FILL_H

#include <cccc/derive/lifecycle.h>
#ifdef __CCCC__
#pragma cccc comptime
#endif

// A cast to the type of `to`, for a value whose range is checked after it.
[[cccc::comptime]]
char *__cccc_cast_like(const char *to, bool bits) {
    return __cccc_format("(__typeof__(%s%s))", to, bits ? " + 0" : "");
}

// The default of member `m` as a splice of the body, or NULL.
[[cccc::comptime]]
char *__cccc_default_of(struct __cccc_derive *g, Member *m, const char *name) {
    if (!MemberHasAttr(m, "default"))
        return 0;
    Node *value;
    WithFn(g->fn) { value = MemberDefault(m); }
    if (MemberHasAttr(m, "owned")) {
        // `(t = value, t)`
        Node   *given = NodeRhs(NodeLhs(value));
        int64_t address;
        while (given && NodeKind(given) == NK_CAST)
            given = NodeLhs(given);
        if (!given || !ConstIntValue(given, &address) || address)
            __CCCC_ERROR(g, "'%s' is @owned, so its default can only be NULL: "
                            "'destroy' would free any other",
                         g->mark, name);
    } else if (__cccc_owns(g, MemberType(m))) {
        __CCCC_ERROR(g, "'%s' owns something, so its default cannot be used",
                     g->mark, name);
    }
    g->extra = realloc(g->extra, (g->extras + 1) * sizeof *g->extra);
    g->extra[g->extras++] = value;
    return __cccc_format("$%d", g->extras + 3);
}

[[cccc::comptime]]
void __cccc_store_default(struct __cccc_derive *g, Member *m, const char *to,
                          const char *value) {
    if (MemberIsBitfield(m))
        __CCCC_PUT(g, "%s = %s;", to, value);
    else
        __CCCC_PUT(g, "__builtin_memcpy((void *)&%s, &%s, sizeof(%s));", to,
                   value, to);
}

// Gives the members that are left out their defaults.
[[cccc::comptime]]
void __cccc_read_skipped(struct __cccc_derive *g, Type *type, const char *in,
                         const char *name) {
    for (int i = 0; i < StructMemberCount(type); i++) {
        Member *m = StructMemberAt(type, i);
        if (!MemberName(m)) {
            if (__cccc_is_record(MemberType(m)))
                __cccc_read_skipped(g, MemberType(m), in, name);
            continue;
        }
        if (!__cccc_skips(m, g->skip))
            continue;
        char *value =
            __cccc_default_of(g, m, __cccc_format("%s%s", name, MemberName(m)));
        if (value)
            __cccc_store_default(g, m, __cccc_format("%s%s", in, MemberName(m)),
                                 value);
    }
}

// Member `m`, a length, at `to` as something to assign to.
[[cccc::comptime]]
const char *__cccc_length_target(struct __cccc_derive *g, Member *m,
                                 const char *to) {
    if (!TypeIsConst(MemberType(m)))
        return to;
    if (MemberIsBitfield(m))
        __cccc_unsupported(g, MemberName(m), "is a const bit-field");
    return __cccc_plain(to);
}

// Member `name` of `type`, or of an anonymous struct in it.
[[cccc::comptime]]
Member *__cccc_find(Type *type, const char *name) {
    for (int i = 0; i < StructMemberCount(type); i++) {
        Member *m = StructMemberAt(type, i);
        if (!MemberName(m) && __cccc_is_record(MemberType(m)))
            m = __cccc_find(MemberType(m), name);
        if (m && MemberName(m) && !strcmp(MemberName(m), name))
            return m;
    }
    return 0;
}

// For each length i in `members`, array_of[i] is the array it belongs to, or -1.
// Array j has unlisted[j] when its length is left out.
[[cccc::comptime]]
void __cccc_pair_lengths(struct __cccc_derive *g, Member **members, int count,
                         const char *name, int *array_of, bool *unlisted) {
    for (int i = 0; i < count; i++)
        array_of[i] = -1;
    for (int j = 0; j < count; j++) {
        unlisted[j] = false;
        if (!MemberHasAttr(members[j], "owned"))
            continue;
        const char *length = __cccc_length_name(
            g, members[j], __cccc_format("%s%s", name, MemberName(members[j])));
        if (!length)
            continue;
        unlisted[j] = true;
        for (int k = 0; k < j; k++) {
            const char *other = MemberHasAttr(members[k], "owned")
                                    ? __cccc_length_name(g, members[k], name)
                                    : 0;
            if (other && !strcmp(other, length))
                __CCCC_ERROR(g, "'%s' is the length of both '%s' and '%s'; mark "
                                "one of them @skip(\"%s\")",
                             g->mark, length, MemberName(members[k]),
                             MemberName(members[j]), g->skip);
        }
        for (int i = 0; i < count; i++)
            if (!strcmp(MemberName(members[i]), length)) {
                array_of[i] = j;
                unlisted[j] = false;
            }
    }
}

// A statement that frees what `t`, a `type`, owns. A mark below may define its
// destroy.
[[cccc::comptime]]
const char *__cccc_release_call(struct __cccc_derive *g, Type *type) {
    if (!__cccc_owns(g, type))
        return "";
    if (__cccc_method_of(g, type, "destroy"))
        return "t.destroy();";
    __cccc_publish_destroy(g, type);
    return __cccc_format("%s_destroy(&t);", g->type_name);
}

#endif // __CCCC_DERIVE_FILL_H
