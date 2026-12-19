// Code built by a file-scope call reads a constexpr global, in constant
// expressions too.

#pragma cccc comptime include <cccc/reflection.h>
constexpr int    size = 5;
constexpr int    tag  = 7;
constexpr double half = 0.5;

struct Pair {
    int a, b;
};
constexpr struct Pair pair = {2, 3};
constexpr auto        deduced = 4;

[[cccc::comptime]]
void generate(void) {
    Obj *fn = MakeFunction("constants", GetType("int"));
    WithFn(fn) {
        FnSetBody(fn,
                  Quote("{ int a[size]; static_assert(tag == 7);"
                        "  switch (7) { case tag: break; default: return 0; }"
                        "  return (int)sizeof(a) + (int)(half * 4) + pair.b"
                        "         + deduced; }"));
    }
    Obj *address = MakeFunction("address",
                                MakePointer(GetType("int")));
    WithFn(address) {
        FnSetBody(address, Quote("return &size;"));
    }
}
generate();

int main(void) {
    // 20 + 2 + 3 + 4
    if (constants() != 29 || address() != &size)
        return 1;
    return 42;
}
