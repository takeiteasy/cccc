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
 * @file derive/dump.h
 * @brief Printing structs: `Item { id = 1, color = GREEN, name = "ann" }`.
 *
 * | Mark | Defines, for a struct `T` |
 * |---|---|
 * | `@dump` | `void T_dump(const T *a, FILE *out)`, `a.dump(out)` |
 * | `@dump_skip` | on a member: left out |
 */

#ifndef __CCCC_DERIVE_DUMP_H
#define __CCCC_DERIVE_DUMP_H

#include <cccc/derive/write.h>
#ifdef __CCCC__
#pragma cccc comptime
#endif

[[cccc::comptime]]
void __cccc_dump_open(struct __cccc_derive *g, const char *type_name) {
    if (type_name && *type_name)
        __cccc_write_text(g, __cccc_format("%s ", type_name));
    __cccc_write_text(g, type_name ? "{" : "{ ");
}

[[cccc::comptime]]
void __cccc_dump_item(struct __cccc_derive *g, Member *member, bool first) {
    if (member)
        __cccc_write_text(g, __cccc_format("%s %s = ", first ? "" : ",",
                                           MemberName(member)));
    else
        __cccc_write_text(g, ", ");
}

[[cccc::comptime]]
void __cccc_dump_close(struct __cccc_derive *g, bool list) {
    __cccc_write_text(g, " }");
}

[[cccc::comptime]]
void __cccc_dump_function(AttrTarget *target, bool to_file) {
    struct __cccc_derive g = {.mark  = to_file ? "dump" : "to_string",
                              .pair  = to_file ? "to_string" : "dump",
                              .skip  = "dump_skip",
                              .open  = __cccc_dump_open,
                              .item  = __cccc_dump_item,
                              .close = __cccc_dump_close};
    __cccc_write_function(&g, target, to_file);
}

[[cccc::comptime(attribute("dump"))]] void
__cccc_dump(AttrTarget *target) {
    __cccc_dump_function(target, true);
}

#endif // __CCCC_DERIVE_DUMP_H
