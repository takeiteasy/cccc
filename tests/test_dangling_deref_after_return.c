// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=dangling
// A dereference of a pointer to a returned frame's local is an error.
int *get_local(void) {
    int x = 42;
    return &x;
}

int main(void) {
    int *p = get_local();
    return *p;
}
