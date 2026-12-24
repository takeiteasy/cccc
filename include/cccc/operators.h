/*!
 * @file operators.h
 * @brief The operators `<=>` and `^^`, for ordinary and comptime code.
 *
 * | Operator | Same as | Meaning |
 * |---|---|---|
 * | `a <=> b` | `__cccc_compare(a, b)` | -1, 0 or 1 as `a` is below, equal to or above `b` |
 * | `^^Name` | `__cccc_reflect(Name)` | the `Type *` or `Obj *` that `Name` stands for |
 *
 * The two builtins work without this header. An operator attribute on the
 * builtin's name alone gives it another spelling.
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
