// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: cannot use the 'gnu' namespace
[[cccc::comptime(attribute("gnu", "tag"))]] void h(AttrTarget *t) {
    (void)t;
}

int main(void) {
    return 42;
}
