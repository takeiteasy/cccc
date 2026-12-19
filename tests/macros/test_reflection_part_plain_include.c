// A single API part includes on its own.
#include <cccc/comptime/macro.h>

[[cccc::comptime]] Node *forty_two(void) { return Quote("42"); }

int main(void) {
    return forty_two();
}
