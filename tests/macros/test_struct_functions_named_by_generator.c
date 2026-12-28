// A file-scope generator can look up a struct with functions in its body, and
// call them in what it generates.
#include <cccc/constructors.h>
#include <cccc/methods.h>
#include <cccc/operators.h>
#include <cccc/reflection.h>

@comptime(attribute("counted")) void counted(AttrTarget *target) {
    static int runs;
    Obj       *fn = MakeFunction("times_run", GetType("int"));
    PublishNode(fn);
    WithFn(fn) { FnSetBody(fn, Quote("return $1;", MakeIntLiteral(++runs))); }
}

typedef struct Inner {
    int n @counted;
    int twice(Inner *self) { return self->n * 2; }
} Inner;

// Without a tag, and with a function before a member whose type has its own.
typedef struct {
    static int zero(void) { return 0; }
    Inner inner;
    int   b @default(1);

    int sum(Pair *self, int more @default(2)) {
        return self->inner.twice() + self->b + more + Pair.zero();
    }
    static int one(void) { return 1; }
    inline int in(Pair *self) { return self->b; }
    @operator("+")
    Pair plus(Pair x, Pair y) {
        return (Pair){{x.inner.n + y.inner.n}, x.b + y.b};
    }
} Pair;

@comptime void make(void) {
    Obj *fn = MakeFunction("total", GetType("int"));
    FnAddParam(fn, "pair", MakePointer(GetType("Pair")));
    PublishNode(fn);
    WithFn(fn) {
        FnSetBody(fn, Quote("{ Pair both = *$1 + *$1;"
                            "  return both.sum() + Pair.one() + both.in(); }",
                            MakeParamRef(fn, "pair")));
    }
}
make();

// A handler that looks up a later type leaves these methods alone.
@comptime(attribute("looks_ahead")) void looks_ahead(AttrTarget *target) {
    TypeExists("Later");
}

typedef struct {
    int n @looks_ahead;
    int get(Early *self) { return self->n; }
} Early;

typedef struct {
    int n;
} Later;

int main(void) {
    Early e = {5};
    if (e.get() != 5)
        return 2;
    Pair p = {{8}, 3};
    // both is {{16}, 6}: 32 + 6 + 2, then 1 and 6.
    return times_run() == 1 && total(&p) == 47 ? 42 : 1;
}
