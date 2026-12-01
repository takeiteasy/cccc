// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: is not a comptime function
struct __attribute__((vhooks)) V {
    float x;
};

int plain(void) {
    return 1;
}

[[cccc::comptime(attribute("vhooks"))]] void reg(AttrTarget *target, ...) {
    __builtin_register_member_hook(AttrTargetType(target), "f",
                                   FindGlobal("plain"));
}

int main(void) {
    struct V v = {1};
    return v.f();
    return 0;
}
