// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: -j
// CCCC_EXPECT_STDERR: "line":19,"column":18,"message":"found a bang"
// CCCC_EXPECT_STDERR: "line":18,"column":12,"message":"in reader .bang. at 
// ReaderError counts the bytes of the text, across its pieces.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(reader("bang"))]]
Token *bang(const char *text, Reader *r) {
    for (int i = 0; text[i]; i++)
        if (text[i] == '!')
            ReaderError(r, i, "found a bang");
    return `0`;
}

int main(void) {
    // The error is in the second piece.
    return bang`one \`ok\``
           `t \` !`;
}
