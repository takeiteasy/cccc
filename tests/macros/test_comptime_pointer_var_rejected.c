// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: pointer/string variables are not supported yet
// fixed typedefs inside comptime-executed code (they are type
// declarations, not comptime variables). This must not widen
// deliberate restriction: a genuine pointer/string *comptime variable* --
// as opposed to a type declaration -- is still rejected.

#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
char *s = "hello";
#pragma cccc comptime end

int main(void) {
    return 42;
}
