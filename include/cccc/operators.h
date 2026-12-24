/*
 The operators `<=>` and `^^`, for ordinary and comptime code:

   a <=> b    -1, 0 or 1 as `a` is below, equal to or above `b`
   ^^Name     the Type * or Obj * that `Name` stands for

 __cccc_compare(a, b) and __cccc_reflect(Name) are the same without this
 header, and `[[cccc::operator(...)]] __cccc_compare;` gives either a spelling
 of your own.
*/

#ifndef __CCCC_OPERATORS_H
#define __CCCC_OPERATORS_H

#ifdef __CCCC__

[[cccc::operator("<=>", infix, 100, none)]] __cccc_compare;
[[cccc::operator("^^", prefix)]] __cccc_reflect;

// Comptime code sees only the operators defined in comptime code.
#pragma cccc comptime begin
[[cccc::operator("<=>", infix, 100, none)]] __cccc_compare;
[[cccc::operator("^^", prefix)]] __cccc_reflect;
#pragma cccc comptime end

#endif

#endif
