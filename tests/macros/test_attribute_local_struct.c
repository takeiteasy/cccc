// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: custom attributes on a type are only supported on file-scope declarations
#include <cccc/reflection.h>

[[cccc::comptime(attribute("mark"))]] void mark(AttrTarget *target) {}

int main(void) {
    @mark
    struct Local { int a; };
    return 0;
}
