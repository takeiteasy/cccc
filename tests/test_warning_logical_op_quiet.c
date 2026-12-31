// CCCC_FLAGS: -Wlogical-op
// CCCC_REJECT_STDERR: warning:
// Constants that are not a number written in the condition.
#define FOO 4
#define BAR 2
#define BOTH(a, b) ((a) && (b))
enum { MASK = 4 };

int main(void) {
    int x = 1;
    if (FOO && BAR && x && MASK && sizeof(int) == 4 && 1 && true)
        x = 2;
    if (BOTH(x, FOO) && (0 || x) && FOO == 4)
        return 42;
    return 1;
}
