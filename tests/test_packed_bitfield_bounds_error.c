// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=bounds
// CCCC_EXPECT_STDERR: Access offset: 1 bytes
// `b` runs into the byte after the allocation; `a`, which ends in its last one,
// is not reported.
#include <stdlib.h>

struct __attribute__((packed)) S {
    char c;
    int  a : 5;
    int  b : 9;
};

int main(void) {
    struct S *p = malloc(2);
    p->a        = 1;
    p->b        = 200;
    return 42;
}
