#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(pragma("hdr", "answer"))]]
Token *header_answer(TokCursor *args) {
    Token *name = TokExpectIdent(args);
    return `int ${name}(void) { return 42; }`;
}

#pragma hdr answer from_header_pragma
