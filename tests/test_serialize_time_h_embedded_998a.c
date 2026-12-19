// CCCC_FLAGS: --emit=lowered -o /dev/stdout
// CCCC_EXPECT_STDOUT: #include <time\.h>
// CCCC_EXPECT_STDOUT: use_it
// CCCC_REJECT_STDOUT: struct tm \{
// CCCC_HOST_CC
// CCCC_NO_INCLUDE_DIR
// -c=generated for an embedded standard header both [[cccc::comptime]]-routed
// and plainly included has no duplicate struct tm.
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
#include <time.h>
#pragma cccc comptime end
#include <time.h>
[[cccc::comptime]]
void gen(void) {
    Obj *fn = MakeFunction("use_it", GetType("int"));
    FnSetBody(fn, Quote("{ struct tm t; t.tm_year = 42; return t.tm_year; }"));
    PublishNode(fn);
}
gen();
int use_it(void);
int main(void) {
    return use_it();
}
