// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: test_reader_built_early\.c:15:
// CCCC_EXPECT_STDERR: 'later'
// A built definition is declared from the use on.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(reader("make"))]]
Token *make(const char *text, Reader *r) {
    Obj *fn = MakeFunction(text, GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral(0)));
    return NULL;
}

int early(void) {
    return later();
}

make`later`

int main(void) {
    return early();
}
