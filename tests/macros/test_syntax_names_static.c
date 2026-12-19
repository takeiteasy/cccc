// A syntax macro's output binds to the program's static globals.

#pragma cccc comptime include <cccc/reflection.h>
static int s = 1;

[[cccc::comptime(syntax("bump"))]]
Token *bump(TokCursor *c) {
    return `(++s)`;
}

[[cccc::comptime(syntax("reader"))]]
Token *reader(TokCursor *c) {
    Obj *fn = MakeFunction("read_s", GetType("int"));
    WithFn(fn) {
        FnSetBody(fn, Quote("return s;"));
    }
    return `read_s()`;
}

int main(void) {
    s = 40;
    if (bump != 41)
        return 1;
    s++;
    return reader;
}
