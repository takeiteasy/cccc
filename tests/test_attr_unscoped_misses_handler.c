// A handler is reached only through its namespace.
// CCCC_FLAGS: -Wattributes
// CCCC_EXPECT_STDERR: unknown attribute 'tag' ignored
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(attribute("tag"))]] void h(AttrTarget *t) {
    MacroErrorAt(MakeIntLiteral(0), "the handler ran");
}

[[tag]]
int a;

int main(void) {
    return 42;
}
