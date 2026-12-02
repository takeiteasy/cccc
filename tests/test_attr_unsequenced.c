// CCCC_NATIVE_SKIP: dropping an unused call is the VM's choice
// An unsequenced or reproducible function's call is dropped when its result is
// unused, unless it could write through a pointer.
static int calls;

struct holder {
    int  n;
    int *p;
};
struct plain {
    int n, m;
};

int unseq(int a) [[unsequenced]] {
    calls++;
    return a;
}
int repro(int a) [[reproducible]] {
    calls++;
    return a;
}
int proto(int) [[unsequenced]];
int proto(int a) {
    calls++;
    return a;
}
int late(int a);
int late(int a) [[reproducible]] {
    calls++;
    return a;
}
int by_value(struct plain s) [[unsequenced]] {
    calls++;
    return s.n;
}
int ptr(int *a) [[unsequenced]] {
    calls++;
    return *a;
}
int boxed(struct holder h) [[reproducible]] {
    calls++;
    return *h.p;
}
int variadic(int a, ...) [[unsequenced]] {
    calls++;
    return a;
}
__attribute__((unsequenced)) int leading(int a);
int leading(int a) {
    calls++;
    return a;
}
int __attribute__((reproducible)) inner(int a) {
    calls++;
    return a;
}
int impure(int a) {
    calls++;
    return a;
}

int main(void) {
    int           x = 1;
    struct holder h = {0, &x};
    struct plain  s = {1, 2};

    unseq(1);
    repro(1);
    proto(1);
    late(1);
    by_value(s);
    leading(1);
    inner(1);
    int (*gp)(int) __attribute__((unsequenced)) = impure;
    gp(1);
    int (*fp)(int) [[unsequenced]] = impure;
    fp(1);
    if (calls != 0)
        return 1;

    ptr(&x);
    boxed(h);
    variadic(1);
    impure(1);
    if (calls != 4)
        return 2;

    // A used result is always computed.
    int r = unseq(5) + repro(6);
    return r == 11 && calls == 6 ? 42 : 3;
}
