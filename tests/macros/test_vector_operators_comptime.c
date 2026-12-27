// CCCC_VM_SKIP: vector arithmetic runs only in a native build
// Vector operands that comptime code returns or builds.
#include <cccc/reflection.h>
#include <stdarg.h>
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
typedef float f4 __attribute__((vector_size(16)));
[[cccc::comptime]] Node *reversed(Node *a) { return Quote("__builtin_shufflevector($1, $1, 3, 2, 1, 0)", a); }
[[cccc::comptime]] Node *floats(Node *a) { return Quote("__builtin_convertvector($1 + 1, f4)", a); }
static int second(i4 v) { return v[1]; }
static i4  result(i4 v) { return id(v); }
static i4  last(int n, ...) {
    va_list ap;
    va_start(ap, n);
    i4 v = {0};
    while (n--) v = va_arg(ap, i4);
    va_end(ap);
    return v;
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
    if (reversed(a)[0] != 4 || floats(a)[3] != 5.0f) return 15;
    int (*fp)(i4) = second;
    if (second(id(a)) != 2 || fp(id(b)) != 20 || result(a)[2] != 3) return 16;
    if (last(2, id(a), id(b))[1] != 20) return 17;
    return 42;
}
