// A global initialized with a static function's address links to that
// function's definition when comptime code names the global.
#pragma cccc comptime include <cccc/reflection.h>
static int tw(int a);
static int tw(int a) {
    return 2 * a;
}
int (*fp)(int) = tw;
static int (*sfp)(int) = &tw;

static int twice_again(int a) {
    return tw(a);
}

[[cccc::comptime]]
void gen(void) {
    Obj *fn = MakeFunction("get", GetType("int"));
    FnSetBody(fn, Quote("return fp(10) + sfp(5) + tw(1);"));
}
gen();

int main(void) {
    return get() == 32 && twice_again(1) == 2 ? 42 : 1;
}
