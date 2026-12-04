// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: 'cccc::operator' is a built-in attribute
[[cccc::comptime(attribute("operator"))]] void h(AttrTarget *t) {
    (void)t;
}

int main(void) {
    return 42;
}
