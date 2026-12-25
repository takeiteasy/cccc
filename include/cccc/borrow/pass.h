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

// The pass. Part of <cccc/borrow.h>.

#ifndef __CCCC_BORROW_PASS_H
#define __CCCC_BORROW_PASS_H

#ifdef __CCCC__
#pragma cccc comptime
#endif
#include <cccc/reflection.h>

[[cccc::comptime(region("borrowed", "borrowed"))]] void
__cccc_borrowed(AttrTarget *target) {
}

[[cccc::comptime(pragma("cccc", "borrowed"))]]
Token *__cccc_pragma_borrowed(TokCursor *args, Token *body) {
    return TokMarkRegion(body, "borrowed", 1);
}

[[cccc::comptime]] void __cccc_borrow_pass(Obj *fn) {
    if (ObjInSystemHeader(fn) || ObjRegion(fn, "unsafe"))
        return;
    struct CbFn f = {0};
    f.strict      = ObjRegion(fn, "borrowed");
    cb_types_begin();
    cb_build(&f, fn);
    if (!f.opaque)
        cb_solve(&f);
    else if (NodeRegion(f.opaque, "borrowed") &&
             !NodeRegion(f.opaque, "unsafe"))
        cb_report(f.opaque, "%s cannot be checked because of this",
                  ObjName(fn));
    cb_free(&f);
}

[[cccc::comptime]] void __cccc_borrow_install(void) {
    static bool installed;
    if (installed)
        return;
    installed = true;
    const char *mode = PluginOption("borrow");
    if (mode && strcmp(mode, "warn") && strcmp(mode, "error"))
        MacroErrorAt(0, "--plugin-opt=borrow is warn or error, not '%s'", mode);
    RegisterPass(PASS_ANALYSIS, __cccc_reflect(__cccc_borrow_pass));
}

__cccc_borrow_install();

#endif // __CCCC_BORROW_PASS_H
