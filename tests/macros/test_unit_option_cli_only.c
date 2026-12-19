// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --comptime-allow=fs
// CCCC_EXPECT_STDERR: error: UnitOption: '--show-config' is a command-line option
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime include <cccc/driver.h>

[[cccc::comptime]]
Node *probe(void) {
    Unit *u = UnitNew();
    UnitOption(u, "--show-config");
    UnitFree(u);
    return MakeIntLiteral(42);
}

int main(void) {
    return probe();
}
