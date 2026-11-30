// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: custom attributes on members are only supported in file-scope structs and unions

[[cccc::comptime(attribute("tag"))]] void tag_member(AttrTarget *target) {}

int main(void) {
    struct Local {
        int x __attribute__((tag));
    } l = {1};
    return l.x + 41;
}
