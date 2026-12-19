// A partial VLA brace initializer bypasses lvar_initializer (create_vla_init
// builds the alloca and init directly), so it must zero the omitted elements
// itself: the second row is omitted entirely.
int main(void) {
    int n = 2, m = 2;
    int v[n][m] = {{1, 2}}; // second row omitted entirely
    int omitted = v[1][1];
    return omitted == 0 ? 42 : 1;
}
