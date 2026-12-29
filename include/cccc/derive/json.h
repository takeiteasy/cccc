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
 * @file derive/json.h
 * @brief A struct as JSON, and back.
 *
 * | Mark | Defines, for a struct `T` |
 * |---|---|
 * | `@to_json` | `size_t T_to_json(const T *a, char *b, size_t c)`, `a.to_json(b, c)`: the length all of it needs, as `snprintf` |
 * | `@from_json` | `long T_from_json(const char *a, T *b)`, `T.from_json(a, &b)`: 0, the position of a mistake counted from 1, or -1 without memory |
 * | `@json` | both |
 * | `@json_name("key")` | on a member: its key |
 * | `@json_skip` | on a member: left out |
 */

#ifndef __CCCC_DERIVE_JSON_H
#define __CCCC_DERIVE_JSON_H

#include <cccc/derive/read.h>
#include <cccc/derive/write.h>
#ifdef __CCCC__
#pragma cccc comptime
#endif

[[cccc::comptime]]
void __cccc_json_check(struct __cccc_derive *g, Member **members, int count) {
    for (int i = 0; i < count; i++)
        for (int j = 0; j < i; j++)
            if (!strcmp(__cccc_key_of(g, members[i]), __cccc_key_of(g, members[j])))
                MacroErrorAt(g->site, "@%s: '%s' and '%s' have the same key, \"%s\"",
                             g->mark, MemberName(members[j]),
                             MemberName(members[i]), __cccc_key_of(g, members[i]));
}

[[cccc::comptime]]
void __cccc_json_open(struct __cccc_derive *g, const char *type_name) {
    __cccc_write_text(g, type_name ? "{" : "[");
}

[[cccc::comptime]]
void __cccc_json_item(struct __cccc_derive *g, Member *member, bool first) {
    if (!member) {
        __cccc_write_text(g, ",");
        return;
    }
    const char *key = __cccc_key_of(g, member);
    char       *text = malloc(strlen(key) * 6 + 5), *to = text;
    if (!first)
        *to++ = ',';
    *to++ = '"';
    for (; *key; key++)
        if ((unsigned char)*key < 32) {
            to += snprintf(to, 7, "\\u%04x", (unsigned char)*key);
        } else {
            if (*key == '"' || *key == '\\')
                *to++ = '\\';
            *to++ = *key;
        }
    strcpy(to, "\":");
    __cccc_write_text(g, text);
}

[[cccc::comptime]]
void __cccc_json_close(struct __cccc_derive *g, bool list) {
    __cccc_write_text(g, list ? "]" : "}");
}

[[cccc::comptime(attribute("to_json"))]] void
__cccc_to_json(AttrTarget *target) {
    struct __cccc_derive g = {.mark  = "to_json",
                              .pair  = "from_json",
                              .skip  = "json_skip",
                              .json  = true,
                              .check = __cccc_json_check,
                              .open  = __cccc_json_open,
                              .item  = __cccc_json_item,
                              .close = __cccc_json_close};
    __cccc_write_function(&g, target, false);
}

[[cccc::comptime(attribute("from_json"))]] void
__cccc_from_json(AttrTarget *target) {
    struct __cccc_derive g = {.mark  = "from_json",
                              .pair  = "to_json",
                              .skip  = "json_skip",
                              .json  = true,
                              .check = __cccc_json_check};
    __cccc_read_function(&g, target);
}

[[cccc::comptime(attribute("json"))]] void
__cccc_json(AttrTarget *target) {
    __cccc_to_json(target);
    __cccc_from_json(target);
}

[[cccc::comptime(attribute("json_skip"))]] void
__cccc_json_skip(AttrTarget *target) {
    __cccc_skip_mark(target, "json_skip");
}

[[cccc::comptime(attribute("json_name"))]] void
__cccc_json_name(AttrTarget *target, Node *key) {
    __cccc_skip_mark(target, "json_name");
    const char *text = StringLiteralValue(key);
    if (!text || !*text)
        MacroErrorAt(key, "@json_name needs a string that is not empty");
    if (MemberHasAttr(AttrTargetMember(target), "json_skip"))
        MacroErrorAt(key, "'%s' is @json_skip, so @json_name has no effect",
                     AttrTargetName(target));
}

#endif // __CCCC_DERIVE_JSON_H
