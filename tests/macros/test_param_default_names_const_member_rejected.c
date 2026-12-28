// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: a @default cannot name 'c', which has a const member

#include <cccc/arguments.h>

struct C {
    const int v;
};

int f(struct C c, int k @default(c.v));

int main(void) {
    return 42;
}
