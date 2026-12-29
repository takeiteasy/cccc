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
 * @file derive.h
 * @brief Functions generated from the members of a struct, or the constants of an
 * enum.
 *
 * | Mark | Header |
 * |---|---|
 * | `@equals`, `@hash`, `@hashable`, `@skip("equals")` | <cccc/derive/equality.h> |
 * | `@compare`, `@ordered`, `@compare_order(n)`, `@compare_desc` | <cccc/derive/compare.h> |
 * | `@dump`, `@skip("dump")` | <cccc/derive/dump.h> |
 * | `@clone`, `@destroy`, `@lifecycle`, `@skip("clone")`, `@free_with(f)` | <cccc/derive/lifecycle.h> |
 * | `@to_json`, `@from_json`, `@json`, `@skip("json")`, `@json_name("key")` | <cccc/derive/json.h> |
 * | `@serialize`, `@deserialize`, `@binary`, `@skip("serialize")` | <cccc/derive/binary.h> |
 * | `@getters`, `@setters`, `@accessors`, `@skip("accessors")` | <cccc/derive/accessors.h> |
 * | `@bitflags`, on an enum | <cccc/derive/flags.h> |
 * | `@validate`, `@clamp`, `@range(min, max)`, `@skip("validate")` | <cccc/derive/validate.h> |
 * | `@to_string`, `@from_string`, `@text`, on a struct or an enum | <cccc/derive/text.h> |
 *
 * `@owned(n)` and `@content(n)`, from <cccc/ownership.h>, follow a pointer.
 */

#ifndef __CCCC_DERIVE_H
#define __CCCC_DERIVE_H

#include <cccc/derive/accessors.h>
#include <cccc/derive/compare.h>
#include <cccc/derive/dump.h>
#include <cccc/derive/enum.h>
#include <cccc/derive/equality.h>
#include <cccc/derive/binary.h>
#include <cccc/derive/flags.h>
#include <cccc/derive/json.h>
#include <cccc/derive/lifecycle.h>
#include <cccc/derive/text.h>
#include <cccc/derive/validate.h>

#endif // __CCCC_DERIVE_H
