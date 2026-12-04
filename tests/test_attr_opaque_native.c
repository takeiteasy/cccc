// Attributes passed on to the host compiler still build and run.
static __attribute__((used)) int kept = 2;
__attribute__((visibility("hidden"))) int hidden = 3;
static __inline__ __attribute__((always_inline)) int forced(void) {
    return 30;
}
__attribute__((noinline, cold)) int seldom(void) {
    return 4;
}
__attribute__((hot, flatten)) int often(void) {
    return forced();
}
int relabelled __asm__("cccc_test_relabelled") = 3;

int main(void) {
    static __attribute__((used)) int local;
    return kept + hidden + often() + seldom() + relabelled + local;
}
