// Each function takes only the locals its own body names, whatever else was
// quoted before FnSetBody.
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]] void gen(void) {
    Node *a = Quote("{ int x = 1; int pad[8] = {0}; return x + pad[7]; }");
    Node *b = Quote("{ int y = 2; return y; }");
    Obj  *f = MakeFunction("first", GetType("int"));
    Obj  *s = MakeFunction("second", GetType("int"));
    FnSetBody(f, a);
    FnSetBody(s, b);
    PublishNode(f);
    PublishNode(s);

    Node *c = Quote("{ int z = 3; return z; }");
    Obj  *t = MakeFunction("third", GetType("int"));
    WithFn(t) { FnSetBody(t, c); }
    PublishNode(t);

    Obj *o = MakeFunction("outer", GetType("int"));
    Obj *i = MakeFunction("inner", GetType("int"));
    WithFn(o) {
        Node *in_o = Quote("{ int v = 5; return v; }");
        WithFn(i) { FnSetBody(i, Quote("{ int w = 6; return w; }")); }
        FnSetBody(o, in_o);
    }
    PublishNode(o);
    PublishNode(i);
}
gen();

int first(void);
int second(void);
int third(void);
int outer(void);
int inner(void);

int main(void) {
    if (first() != 1 || second() != 2 || third() != 3)
        return 1;
    if (outer() != 5 || inner() != 6)
        return 2;
    return 42;
}
