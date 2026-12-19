// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: -j
// CCCC_EXPECT_STDERR: "line":\d+,"column":25,"message":"found a bang"

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(reader("bang"))]]
Token *bang(const char *text, Reader *r) {
    for (int i = 0; text[i]; i++)
        if (text[i] == '!')
            ReaderError(r, i, "found a bang");
    return `0`;
}
int main(void) {
    return bang```
        first \` second !
    ```;
}
