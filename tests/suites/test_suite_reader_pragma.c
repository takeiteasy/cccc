// CCCC_FLAGS: --testing
// `#pragma cccc reader`: a block of raw text, or a whole file.
// clang-format off: it does not understand backtick text.

#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
#include <string.h>

// The text, byte for byte, as a string literal.
[[cccc::comptime(reader("str"))]]
Token *str_reader(const char *text, Reader *r) {
    char src[512];
    int  n   = 0;
    src[n++] = '"';
    for (const char *p = text; *p; p++) {
        unsigned char b = *p;
        src[n++]        = '\\';
        src[n++]        = '0' + (b >> 6);
        src[n++]        = '0' + ((b >> 3) & 7);
        src[n++]        = '0' + (b & 7);
    }
    src[n++] = '"';
    src[n]   = 0;
    return Tokenize(src);
}

const char *at_file_scope =
#pragma cccc reader str
  // not a comment, `not` a quote, ' unbalanced \n
#define NOT_A_DIRECTIVE
#pragma cccc reader str "not a file"
  #  pragma cccc end
    ;

const char *whole_file =
#pragma cccc reader str "reader_pragma_input.txt"
    ;

[[cccc::test]]
void block_text_arrives_as_written(void) {
    AssertEq(strcmp(at_file_scope,
                    "  // not a comment, `not` a quote, ' unbalanced \\n\n"
                    "#define NOT_A_DIRECTIVE\n"
                    "#pragma cccc reader str \"not a file\"\n"),
             0);
}

[[cccc::test]]
void file_text_arrives_as_written(void) {
    AssertEq(strcmp(whole_file, "alpha beta\ngamma \"unbalanced ' quote\n"), 0);
}

[[cccc::test]]
void statement_position(void) {
    const char *got =
#pragma cccc reader str
x
#pragma cccc end // a comment may follow
        ;
    AssertEq(strcmp(got, "x\n"), 0);
}

#if 0
#pragma cccc reader str
#endif
#pragma cccc end
#endif
