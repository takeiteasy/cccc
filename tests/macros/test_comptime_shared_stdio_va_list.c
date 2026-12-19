// A shared <stdio.h> still declares va_list for a file-scope comptime call.
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc shared begin
#include <stdio.h>
#pragma cccc shared end

[[cccc::comptime]]
void gen(void) {
    Obj *fn = MakeFunction("answer", GetType("int"));
    WithFn(fn) {
        FnSetBody(fn, Quote("{ return 42; }"));
    }
}
gen();

int main(void) {
    return answer();
}
