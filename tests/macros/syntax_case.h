#pragma once
#pragma cccc comptime include <cccc/reflection.h>

[[cccc::comptime(syntax("answer"))]]
Token *answer_from_header(TokCursor *c) {
    return `42`;
}
