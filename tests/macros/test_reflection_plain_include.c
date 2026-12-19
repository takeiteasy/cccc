// A plain include of the reflection API keeps its names out of the runtime unit.
#include <cccc/reflection.h>

typedef int Token;

[[cccc::comptime]] Node *forty(void) { return MakeIntLiteral(40); }

int main(void) {
    Token two = 2;
    return forty() + two;
}
