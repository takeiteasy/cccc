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
 * @file derive/compare.h
 * @brief Ordering structs by their members, for sorting and searching.
 *
 * | Mark | Defines, for a struct `T` |
 * |---|---|
 * | `@compare` | `int T_compare(const T *a, const T *b)`, `a <=> b`, `a < b`, `a.compare(&b)` |
 * | `@ordered` | `@equals` and `@compare` |
 * | `@compare_order(n)` | on a member: compared before those without, lowest `n` first |
 * | `@compare_desc` | on a member: largest first |
 */

#ifndef __CCCC_DERIVE_COMPARE_H
#define __CCCC_DERIVE_COMPARE_H

#include <cccc/derive/equality.h>
#ifdef __CCCC__
#pragma cccc comptime
#endif

#pragma cccc emit begin
// As __cccc_text_equals, by unsigned bytes.
[[gnu::weak]]
int __cccc_text_compare(const char *a, const char *b, long long count,
                        int all) {
    for (long long i = 0; count < 0 || i < count; i++) {
        unsigned char x = (unsigned char)a[i], y = (unsigned char)b[i];
        if (x != y)
            return x < y ? -1 : 1;
        if (!x && !all)
            break;
    }
    return 0;
}
#pragma cccc emit end

[[cccc::comptime]]
void __cccc_compare_scalar(struct __cccc_derive *g, Type *type, const char *a,
                           const char *b, const char *name) {
    int kind = TypeKind(type);
    if (kind == TK_PTR)
        MacroErrorAt(g->site,
                     "@compare: '%s' is a pointer, and addresses have no useful "
                     "order; mark it @content or @owned to compare what it "
                     "points to, or @equals_skip",
                     name);
    if (kind == TK_BLOCK)
        __cccc_unsupported(g, name, "is a block, which has no order");
    if (kind == TK_COMPLEX)
        __cccc_unsupported(g, name, "is _Complex, which has no order");
    __CCCC_PUT(g, "if (%s < %s) return -1; if (%s < %s) return 1;", a, b, b, a);
    // Neither: equal, or at least one NaN, which goes last.
    if (__cccc_is_real(type))
        __CCCC_PUT(g, "if (!__builtin_isnan(%s) != !__builtin_isnan(%s))"
                      "  return __builtin_isnan(%s) ? 1 : -1;",
                   a, b, a);
}

[[cccc::comptime]]
void __cccc_compare_string(struct __cccc_derive *g, const char *a,
                           const char *b, const char *count, bool all) {
    __CCCC_PUT(g, "{ int c = __cccc_text_compare(%s, %s, %s, %d);"
                  "  if (c) return c; }",
               a, b, count ? count : "-1", all);
}

[[cccc::comptime]]
bool __cccc_compare_own(struct __cccc_derive *g, Type *type, const char *a,
                        const char *b, const char *name) {
    if (TypeSize(type) < 0) {
        __CCCC_PUT(g, "{ int c = %s(%s, %s); if (c) return c; }", name, a, b);
        return true;
    }
    if (TypeOperator(type, "<=>")) {
        __CCCC_PUT(g, "{ int c = %s <=> %s; if (c) return c; }", a, b);
        return true;
    }
    Obj *equals = TypeOperator(type, "==");
    if (equals)
        MacroErrorAt(g->site,
                     "@compare: '%s' is a '%s', which has its own '==' (%s) but "
                     "no '<=>' to match it",
                     name, TypeName(type), ObjName(equals));
    return false;
}

[[cccc::comptime]]
void __cccc_compare_enter(struct __cccc_derive *g, const char *a, const char *b,
                          const char *na, const char *nb) {
    __CCCC_PUT(g, "if (%s != %s) { if (!%s) return -1; if (!%s) return 1;", a,
               b, a, b);
}

[[cccc::comptime]]
void __cccc_compare_leave(struct __cccc_derive *g, const char *na,
                          const char *nb) {
    __cccc_put(g, "}");
    if (na)
        __CCCC_PUT(g, "if (%s < %s) return -1; if (%s < %s) return 1;", na, nb,
                   nb, na);
}

[[cccc::comptime]]
bool __cccc_compare_goes_before(Member *a, Member *b) {
    int64_t at_a = 0, at_b = 0;
    if (!MemberHasAttr(a, "compare_order"))
        return false;
    if (!MemberHasAttr(b, "compare_order"))
        return true;
    ConstIntValue(MemberAttrArg(a, "compare_order", 0), &at_a);
    ConstIntValue(MemberAttrArg(b, "compare_order", 0), &at_b);
    return at_a < at_b;
}

[[cccc::comptime]]
void __cccc_compare_sort(Member **members, int count) {
    for (int i = 1; i < count; i++) {
        Member *m  = members[i];
        int     at = i;
        for (; at && __cccc_compare_goes_before(m, members[at - 1]); at--)
            members[at] = members[at - 1];
        members[at] = m;
    }
}

[[cccc::comptime]]
bool __cccc_compare_reversed(Member *member) {
    return MemberHasAttr(member, "compare_desc");
}

[[cccc::comptime(attribute("compare"))]] void
__cccc_compare(AttrTarget *target) {
    struct __cccc_derive g = {.mark     = "compare",
                              .skip     = "equals_skip",
                              .scalar   = __cccc_compare_scalar,
                              .string   = __cccc_compare_string,
                              .own      = __cccc_compare_own,
                              .enter    = __cccc_compare_enter,
                              .leave    = __cccc_compare_leave,
                              .sort     = __cccc_compare_sort,
                              .reversed = __cccc_compare_reversed};
    __cccc_derive_begin(&g, target, GetType("int"), 0, false, "<=>");
    __cccc_derive_end(&g, target, "", "return 0;");
}

[[cccc::comptime(attribute("ordered"))]] void
__cccc_ordered(AttrTarget *target) {
    __cccc_equals(target);
    __cccc_compare(target);
}

[[cccc::comptime]]
void __cccc_compare_mark(AttrTarget *target, const char *mark) {
    __cccc_skip_mark(target, mark);
    if (MemberHasAttr(AttrTargetMember(target), "equals_skip"))
        MacroErrorAt(0, "'%s' is @equals_skip, so @compare leaves it out and "
                        "@%s has no effect",
                     AttrTargetName(target), mark);
}

[[cccc::comptime(attribute("compare_order"))]] void
__cccc_compare_order(AttrTarget *target, Node *position) {
    int64_t value;
    __cccc_compare_mark(target, "compare_order");
    if (!ConstIntValue(position, &value))
        MacroErrorAt(position, "@compare_order needs an integer constant");
}

[[cccc::comptime(attribute("compare_desc"))]] void
__cccc_compare_desc(AttrTarget *target) {
    __cccc_compare_mark(target, "compare_desc");
}

#endif // __CCCC_DERIVE_COMPARE_H
