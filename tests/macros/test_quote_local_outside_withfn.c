// A local declared by a Quote that ran before WithFn belongs to the function
// whose body names it.
#pragma cccc comptime include <cccc/reflection.h>
typedef struct {
    int a, b, c, d;
} Quad;

Quad quad(void) {
    return (Quad){1, 2, 3, 4};
}

[[cccc::comptime]] void install(const char *name, Node *body) {
    Obj *fn = MakeFunction(name, GetType("int"));
    WithFn(fn) { FnSetBody(fn, body); }
    PublishNode(fn);
}

[[cccc::comptime]] void gen(void) {
    install("plain", Quote("{ int t = 4; return t; }"));
    install("zeroed", Quote("{ int a[4] = {}; return a[3] + 5; }"));
    install("returned", Quote("{ return quad().d + 2; }"));

    Node *late  = Quote("{ int u = 7; return u; }");
    Node *block = Quote("{ }");
    Obj  *fn    = MakeFunction("added_later", GetType("int"));
    WithFn(fn) { FnSetBody(fn, block); }
    BlockAddStmt(block, late);
    PublishNode(fn);
}
gen();

int plain(void);
int zeroed(void);
int returned(void);
int added_later(void);

int main(void) {
    if (plain() != 4)
        return 1;
    if (zeroed() != 5)
        return 2;
    if (returned() != 6)
        return 3;
    if (added_later() != 7)
        return 4;
    return 42;
}
