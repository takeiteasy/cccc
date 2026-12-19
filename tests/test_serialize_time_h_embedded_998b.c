// CCCC_FLAGS: --emit=lowered -o /dev/stdout
// CCCC_EXPECT_STDOUT: struct tm \{
// CCCC_REJECT_STDOUT: #include <time\.h>
// CCCC_HOST_CC
// CCCC_NO_INCLUDE_DIR
// -c=generated for an embedded standard header reached only through #include
// [[cccc::comptime]] still derives its definition.
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
#include <time.h>
#pragma cccc comptime end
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
