// CCCC_VM_SKIP: vector arithmetic runs only in a native build
// Vector operands that comptime code returns or builds.
#include <cccc/reflection.h>
typedef int i4 __attribute__((vector_size(16)));
[[cccc::comptime]] Node *id(Node *n) { return n; }
[[cccc::comptime]] Node *two(void) { return MakeIntLiteral(2); }
[[cccc::comptime]] Node *sum(Node *a, Node *b) { return MakeBinary(NK_ADD, a, b); }
[[cccc::comptime]] Node *q(Node *a, Node *b) { return MakeBinary(NK_SUB, MakeBinary(NK_MUL, a, b), MakeIntLiteral(1)); }
[[cccc::comptime]] Node *at(Node *a, Node *b) { return MakeSubscript(a, b); }
[[cccc::comptime]] Node *neg(Node *a) { return MakeUnary(NK_NEG, a); }

[[cccc::comptime]]
Node *op_of(Node *a) {
    return MakeIntLiteral(VectorOp(a) == NK_MUL && NodeKind(a) == NK_VECTOR_OP);
}

int main(void) {
    i4 a = {1, 2, 3, 4}, b = {10, 20, 30, 40};
    i4 c = a + id(b);            if (c[1] != 22) return 1;
    c = id(a) * two();           if (c[3] != 8) return 2;
    c = sum(a, b);               if (c[2] != 33) return 3;
    c = q(a, b);                 if (c[2] != 89) return 4;
    if (a[two()] != 3 || id(a)[1] != 2 || at(a, two()) != 3 || at(a + b, 1) != 22) return 5;
    c = neg(a);                  if (c[0] != -1) return 6;
    c = a; c += id(b);           if (c[0] != 11) return 7;
    c -= two();                  if (c[0] != 9) return 8;
    c = a < id(b);               if (c[0] != -1) return 9;
    c = id(a) << two();          if (c[1] != 8) return 10;
    c = -id(a);                  if (c[0] != -1) return 13;
    c = ~id(a);                  if (c[0] != -2) return 11;
    c = a > two();               if (c[0] != 0 || c[2] != -1) return 12;
    if (op_of(a * b) != 1 || op_of(a[0] * 2) != 0) return 14;
    return 42;
}
