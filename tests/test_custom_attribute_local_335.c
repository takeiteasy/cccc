// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: custom attributes are only supported on file-scope
// declarations

[[cccc::comptime(attribute("local_only"))]] void
local_only_attr(AttrTarget *target) {
    (void)target;
}

int main(void) {
    __attribute__((local_only)) int x = 1;
    return x;
}
