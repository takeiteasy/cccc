// CCCC_NATIVE_SKIP: negative tests
// What the overflow builtins refuse.
#include <cccc/testing.h>

enum Big : unsigned long long { BIG = 1 };

@test(error = "the result cannot be a bool; use an integer variable")
void bool_result(void) {
    bool b;
    __builtin_add_overflow(1, 1, &b);
}

@test(error = "the result cannot be an enum; use an integer variable")
void enum_result(void) {
    enum Big b;
    __builtin_add_overflow(1, 1, &b);
}

@test(error = "'__builtin_mul_overflow': the operands must be integers")
void float_operand(void) {
    int r;
    __builtin_mul_overflow(1, 1.0f, &r);
}

@test(error = "'__builtin_sub_overflow': the operands must be integers")
void pointer_operand(void) {
    int r;
    __builtin_sub_overflow(&r, 1, &r);
}

@test(error = "third argument must be")
void atomic_result(void) {
    _Atomic int r;
    __builtin_add_overflow(1, 1, &r);
}
