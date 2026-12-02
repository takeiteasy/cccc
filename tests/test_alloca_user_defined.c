// CCCC_NATIVE_SKIP: the host's gnu dialect treats `alloca` as a builtin
// TODO(#59): run natively once the host stops treating it as a builtin.
// A user's own `alloca` is an ordinary function, and a VLA beside it does not
// call it.
static int  calls;
static char buf[64];

void *alloca(unsigned long n) {
    calls++;
    return buf;
}

int main(void) {
    int n = 4;
    int vla[n];
    vla[n - 1] = 1;
    void *p    = alloca(8);
    return calls == 1 && p == buf && vla[n - 1] == 1 ? 42 : 1;
}
