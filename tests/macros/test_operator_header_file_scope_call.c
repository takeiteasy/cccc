// A file-scope comptime call sees the header's operators in the code it
// generates and in comptime code.

#include <cccc/operators.h>
#include <cccc/reflection.h>

struct Point { int x, y; };

[[cccc::comptime]]
void generate(void) {
    Obj *fn = MakeFunction("use", GetType("int"));
    int size = TypeSize(^^Point) + (7 <=> 3);
    WithFn(fn) {
        FnSetBody(fn, Quote("{ return $1 + (2 <=> 1); }", MakeIntLiteral(size)));
    }
}

generate();

int main(void) { return use() == 10 ? 42 : 1; }
