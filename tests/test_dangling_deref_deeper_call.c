// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=dangling
// A pointer to a returned frame's local, dereferenced inside a deeper call that re-covers its address, is still dangling: the frame's epoch is no longer live.
int *get_local(void) {
    int x = 42;
    return &x;
}

void use(int *p) {
    int y = *p; // not caught by the range check alone; the epoch is dead
    (void)y;
}

int main(void) {
    int *p = get_local();
    use(p);
    return 0;
}
