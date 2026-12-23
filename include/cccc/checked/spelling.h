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

// The Checked C spellings, rewritten into attributes. All the cases of a syntax
// name come from one file. Part of <cccc/checked.h>.

#ifndef __CCCC_CHECKED_SPELLING_H
#define __CCCC_CHECKED_SPELLING_H

#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <cccc/reflection.h>

// `a _Checked[2][3] [[x]]` is `a[2][3] [[cccc::array]] [[x]]`: the attribute
// goes after all the brackets, where it describes the whole array.
[[cccc::comptime]] Token *cc_checked_suffix(TokCursor *c, Token *attribute) {
    Token *brackets = TokExpectArray(c);
    while (TokIs(TokPeek(c), "[")) {
        Token *next = TokExpectArray(c);
        if (!strncmp(TokText(next), "[[", 2))
            return `${brackets} ${attribute} ${next}`;
        brackets = `${brackets} ${next}`;
    }
    return `${brackets} ${attribute}`;
}

// Before `[` it declares a checked array; anywhere else it opens a region.
[[cccc::comptime(syntax("_Checked"))]]
Token *__cccc_spell_checked(TokCursor *c) {
    if (!TokIs(TokPeek(c), "["))
        return `[[cccc::checked]]`;
    return cc_checked_suffix(c, `[[cccc::array]]`);
}

[[cccc::comptime(syntax("_Unchecked"))]]
Token *__cccc_spell_unchecked(TokCursor *c) {
    return `[[cccc::unchecked]]`;
}

[[cccc::comptime(syntax("_Nt_checked"))]]
Token *__cccc_spell_nt_checked(TokCursor *c) {
    return cc_checked_suffix(c, `[[cccc::ntarray]]`);
}

#endif // __CCCC_CHECKED_SPELLING_H
