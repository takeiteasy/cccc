// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: 'scalar_storage_order' is not supported
// An unregistered layout attribute is refused, not dropped.
struct S {
    int x;
} __attribute__((scalar_storage_order("big-endian")));

int main(void) {
    return 42;
}
