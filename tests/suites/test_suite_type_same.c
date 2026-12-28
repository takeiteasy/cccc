#include <cccc/reflection.h>
#include <cccc/testing.h>

typedef struct {
    int a;
} One;
typedef struct {
    int a;
} Two;
typedef One          Alias;
typedef const One    Constant;
typedef One         *Pointer;
typedef unsigned int Unsigned;

// One bit for each pair that is the same type.
[[cccc::comptime]] Node *same_pairs(void) {
    Type *one = GetType("One");
    return MakeIntLiteral(TypeSame(one, GetType("Alias")) |
                          TypeSame(one, GetType("Constant")) << 1 |
                          TypeSame(one, GetType("Two")) << 2 |
                          TypeSame(one, GetType("Pointer")) << 3 |
                          TypeSame(GetType("Unsigned"), GetType("int")) << 4);
}

[[cccc::test(return = 3)]] int test_type_same(void) { return same_pairs(); }
