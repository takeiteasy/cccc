// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: can handle only one attribute
[[cccc::comptime(attribute("a", "tag"), attribute("b", "tag"))]]
void h(AttrTarget *t) {
    (void)t;
}

int main(void) {
    return 42;
}
