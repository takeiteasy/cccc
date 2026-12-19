// Expected return: 42
// A union parameter aligned to 64 is 64-aligned, whether or not the body
// reads it.
typedef union {
    char c;
    _Alignas(64) int i;
} Wide;

static int misaligned(const void *p) {
    return (unsigned long long)p % 64ULL != 0;
}

static int unused(char a, Wide w) {
    (void)a;
    return 0;
}

static int check(char a, Wide w) {
    return misaligned(&w) ? 1 : w.i == 5 ? 0 : 2;
}

int main(void) {
    Wide w = {.i = 5};
    int  r = unused(1, w) + check(1, w);
    return r ? 20 + r : 42;
}
