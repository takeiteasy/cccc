// Expected return: 42
// An object aligned beyond 64 bytes is placed at its alignment, up to a page:
// globals, statics, locals and a by-value parameter's copy.
#include <stdint.h>

typedef struct {
    char b[4];
} __attribute__((aligned(128))) S128;
typedef struct {
    char b[4];
} __attribute__((aligned(4096))) Page;
typedef int I1k __attribute__((aligned(1024)));

_Alignas(128) int g128;
_Alignas(4096) char gpage[10];
Page gp;

static int bad(const void *p, unsigned long n) {
    return (uintptr_t)p % n != 0;
}

static int byval(char c, S128 s, Page p, I1k i) {
    (void)c;
    return bad(&s, 128) + bad(&p, 4096) + bad(&i, 1024);
}

int main(void) {
    _Alignas(2048) char l2k;
    S128 ls = {{1}};
    Page lp = {{1}};
    I1k  li = 1;
    static _Alignas(512) char s512;
    int r = bad(&g128, 128) + bad(gpage, 4096) + bad(&gp, 4096) +
            bad(&l2k, 2048) + bad(&ls, 128) + bad(&lp, 4096) +
            bad(&li, 1024) + bad(&s512, 512);
    r += byval(1, ls, lp, li);
    return r ? 20 + r : 42;
}
