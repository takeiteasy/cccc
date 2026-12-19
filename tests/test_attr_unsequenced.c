// unsequenced and reproducible have no effect: a call whose result is unused
// still runs.
static int calls;

int unseq(int a) [[unsequenced]] {
    calls++;
    return a;
}
int repro(int a) [[reproducible]] {
    calls++;
    return a;
}
__attribute__((unsequenced)) int leading(int a) {
    calls++;
    return a;
}

int main(void) {
    int (*fp)(int) [[reproducible]] = unseq;
    unseq(1);
    repro(1);
    leading(1);
    fp(1);
    return calls == 4 ? 42 : calls;
}
