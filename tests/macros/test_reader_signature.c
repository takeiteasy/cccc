// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: reader 'one' must be declared 'Token \*one_fn\(const char \*, Reader \*\)'

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(reader("one"))]]
Token *one_fn(const char *text) {
    return NULL;
}

int main(void) {
    return one`x`;
}
