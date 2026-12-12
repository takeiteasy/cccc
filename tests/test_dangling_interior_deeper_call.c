// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=dangling
// The same through an interior pointer (&arr[i]) computed at run time: STKTAG ties the array's range to its frame's epoch.
int *get_local(int i) {
    int arr[8];
    arr[i] = 42;
    return &arr[i]; // runtime offset -- not a single LEA3
}

void use(int *p) {
    int pad[8];  // match get_local's frame depth to defeat the range check
    pad[0] = 0;
    int y  = *p; // not caught by the range check or the exact tag; the STKTAG range is dead
    (void)y;
    (void)pad;
}

int main(void) {
    int *p = get_local(3);
    use(p);
    return 0;
}
