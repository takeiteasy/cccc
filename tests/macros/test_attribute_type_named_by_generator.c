// A type that a file-scope generator looks up has its handlers run once.
#include <cccc/derive.h>
#include <cccc/reflection.h>

@comptime(attribute("counted")) void counted(AttrTarget *target) {
    static int runs;
    Obj       *fn = MakeFunction("times_run", GetType("int"));
    PublishNode(fn);
    WithFn(fn) { FnSetBody(fn, Quote("return $1;", MakeIntLiteral(++runs))); }
}

@counted
@equals
typedef struct Pair {
    int a, b;
} Pair;

enum Color { RED, GREEN };

@comptime void make(void) {
    Obj *fn = MakeFunction("sum", GetType("int"));
    FnAddParam(fn, "pair", MakePointer(GetType("Pair")));
    FnAddParam(fn, "color", GetType("enum Color"));
    PublishNode(fn);
    WithFn(fn) {
        FnSetBody(fn, Quote("return $1->a + $1->b + (int)$2;",
                            MakeParamRef(fn, "pair"), MakeParamRef(fn, "color")));
    }
}
make();

int main(void) {
    Pair p = {40, 1}, q = p;
    if (!(p == q) || times_run() != 1)
        return 1;
    return sum(&p, GREEN);
}
