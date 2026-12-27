// Main's thread-locals keep their values from the first constructor to the last
// destructor.
// CCCC_EXPECT_STDOUT: ^constructor 3, main 4, second 5, first 6 6, destructor 7$
#include <stdio.h>
#include <stdlib.h>

static _Thread_local int t = 3;
static int              *address;

[[gnu::constructor]]
static void set_up(void) {
    address = &t;
    printf("constructor %d, ", t++);
}

[[gnu::destructor]]
static void tear_down(void) {
    printf("destructor %d\n", t);
}

static void first(void) {
    printf("first %d %d, ", t, *address);
    t++;
}

static void second(void) {
    printf("second %d, ", t++);
}

int main(void) {
    printf("main %d, ", t++);
    atexit(first);
    atexit(second);
    return 42;
}
