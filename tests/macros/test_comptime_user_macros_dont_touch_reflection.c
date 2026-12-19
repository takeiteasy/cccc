// User macros named like the comptime API do not expand inside reflection.h:
// the typedef names, the enum constants and its own wrapper macros survive.
#pragma cccc comptime include <cccc/reflection.h>
#define Obj      long
#define Type     X
#define Member   Y
#define TK_INT   7
#define NK_ADD   8
#define VM       1
#define WithFn() oops

[[cccc::comptime]] Node *answer(void) {
    return MakeIntLiteral(42);
}

int main(void) {
    return answer();
}
