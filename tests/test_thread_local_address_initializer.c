// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: thread-local declaration of 't' follows non-thread-local declaration
// A later thread-local definition cannot change what an earlier initializer
// took the address of.

extern int t;
int *q = &t;
_Thread_local int t = 4;

int main(void) {
    return *q == 4 ? 42 : 1;
}
