// CCCC_FLAGS: -Wall -Wextra
// CCCC_REJECT_STDERR: warning:
_Atomic int x;
int main(void) {
    x = 42;
    return x;
}
