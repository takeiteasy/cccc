// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: cannot use the '' namespace
[[cccc::comptime(attribute("", "tag"))]] void h(AttrTarget *t) {
    (void)t;
}

int main(void) {
    return 42;
}
