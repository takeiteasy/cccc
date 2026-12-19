// CCCC_FLAGS: -3
// longjmp discards several frames at once; their epochs are retired, and the surviving frame's pointers stay valid.
#include <setjmp.h>

jmp_buf env;

void level3(int n) {
    int local3 = n * 3;
    (void)local3;
    longjmp(env, n + 1); // unwinds level3 + level2 + level1 in one jump
}

void level2(int n) {
    int local2 = n * 2;
    (void)local2;
    level3(n);
}

void level1(int n) {
    int local1 = n;
    (void)local1;
    level2(n);
}

int main(void) {
    int result = setjmp(env);
    if (result == 0) {
        level1(41);
        return 1; // unreachable
    }
    // Back in main after the multi-frame unwind. main's own locals (result)
    // must still be perfectly usable -- proves live_epochs wasn't corrupted.
    int check = result;
    return check == 42 ? 42 : 1;
}
