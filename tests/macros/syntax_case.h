#pragma once

[[cccc::comptime(syntax("answer"))]]
Token *answer_from_header(TokCursor *c) {
    return `42`;
}
