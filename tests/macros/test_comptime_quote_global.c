// A Quote() template in a file-scope call writes the runtime global it names.

#pragma cccc comptime include <cccc/reflection.h>
int gy = 1;

[[cccc::comptime]]
void gen(void) {
    Obj *fn = MakeFunction("set_gy", GetType("void"));
    WithFn(fn) {
        FnSetBody(fn, Quote("gy = 42;"));
    }
}
gen();

int main(void) {
    set_gy();
    return gy;
}
