// A comptime function that causes another to run keeps its locals.
#include <cccc/methods.h>
#include <cccc/reflection.h>

typedef struct P {
    int a;
    int get(P *self);
} P;

@comptime int kept(int a, double b, Type *type) {
    return a == 7 && b == 2.5 && StructMemberCount(type) == 1;
}

@comptime void make(void) {
    int    before[64];
    double half = 0.5;
    for (int i = 0; i < 64; i++)
        before[i] = i;
    // The methods of `P` are declared by a handler that runs inside this call.
    int  ok = kept(before[7], half + 2, GetType("P"));
    int  sum = 0;
    for (int i = 0; i < 64; i++)
        sum += before[i];
    Obj *fn = MakeFunction("result", GetType("int"));
    PublishNode(fn);
    WithFn(fn) {
        FnSetBody(fn, Quote("return $1;", MakeIntLiteral(ok && half == 0.5 && sum == 2016 ? 42 : 1)));
    }
}
make();

int P_get(P *self) {
    return self->a;
}

int main(void) {
    P p = {result()};
    return p.get();
}
