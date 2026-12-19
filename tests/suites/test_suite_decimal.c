// CCCC_FLAGS: --testing
// C23 _Decimal32/64/128 are parsed, type-checked and lowered, never run: a
// layout query needs no decimal value and runs. The VM's refusal and the
// lowered text are checked by the loose tests tests/test_decimal_*.c.

#include <cccc/testing.h>
#pragma cccc suite begin "decimal"

[[cccc::test(return = 42)]]
int test_decimal_sizes(void) {
    if (sizeof(_Decimal32) != 4)
        return 1;
    if (sizeof(_Decimal64) != 8)
        return 2;
    if (sizeof(_Decimal128) != 16)
        return 3;
    if (_Alignof(_Decimal32) != 4)
        return 4;
    if (_Alignof(_Decimal64) != 8)
        return 5;
    if (_Alignof(_Decimal128) != 16)
        return 6;

    struct S32 {
        char c;
        _Decimal32 d;
    };
    struct S64 {
        char c;
        _Decimal64 d;
    };
    struct S128 {
        char c;
        _Decimal128 d;
    };
    if (sizeof(struct S32) != 8)
        return 10;
    if (sizeof(struct S64) != 16)
        return 11;
    if (sizeof(struct S128) != 32)
        return 12;
    if (sizeof(_Decimal64[4]) != 32)
        return 13;

    return 42;
}

#pragma cccc suite end
