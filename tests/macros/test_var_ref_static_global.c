// Code built by a file-scope call binds to the program's static globals: what
// the program writes, the generated function reads.

#pragma cccc comptime include <cccc/reflection.h>
struct Pair {
    int a, b;
};

static int         s       = 1;
static struct Pair pair    = {1, 2};
static int         base    = 3;
static int        *ptr     = &base;
static int         arr[]   = {1, 2, 3};
static int         first, second = 4;
static int         tentative;
static int         tentative = 7;
static thread_local int local = 8;
static struct {
    int x;
} anon;

// Reading `s` here gives the comptime program a copy of its own.
[[cccc::comptime]]
Node *comptime_copy(void) {
    return MakeIntLiteral(s);
}

[[cccc::comptime]]
void generate(void) {
    Obj *fn = MakeFunction("by_builder", GetType("int"));
    WithFn(fn) {
        FnSetBody(fn, MakeReturn(MakeVarRef("s")));
    }
    Obj *quoted = MakeFunction("by_quote", GetType("int"));
    WithFn(quoted) {
        FnSetBody(quoted, Quote("return s + pair.a + pair.b + *ptr + arr[2] "
                                "+ (int)sizeof(arr) + first + second + anon.x "
                                "+ later + tentative + local;"));
    }
}
generate();

[[cccc::comptime]]
void generate_again(void) {
    Obj *fn = MakeFunction("write", GetType("void"));
    WithFn(fn) {
        FnSetBody(fn, Quote("{ s = 10; pair.b = 20; base = 30; first = 40; }"));
    }
}
generate_again();

static int later = 5;

[[cccc::comptime]]
Node *listed_once(void) {
    int times = 0;
    for (int i = 0; i < GlobalCount(); i++)
        if (strcmp(ObjName(GlobalAt(i)), "s") == 0)
            times++;
    return MakeIntLiteral(times == 1);
}

int main(void) {
    if (comptime_copy() != 1 || !listed_once())
        return 1;
    s = 100;
    if (by_builder() != 100)
        return 2;
    write();
    if (s != 10 || pair.b != 20 || base != 30 || first != 40)
        return 3;
    anon.x = 6;
    local  = 9;
    // 10 + 1 + 20 + 30 + 3 + 12 + 40 + 4 + 6 + 5 + 7 + 9
    if (by_quote() != 147)
        return 4;
    return 42;
}
