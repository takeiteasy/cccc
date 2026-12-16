// CCCC_FLAGS: -- -O2
//
// Words after -- reach the host cc: -O2 builds the native output optimised.
// Covers the CLI accepting them; see docs/native.md's tail-call-elimination
// divergence row for a case that depends on the level.
int add(int a, int b) {
    return a + b;
}

int main(void) {
    return add(19, 23);
}
