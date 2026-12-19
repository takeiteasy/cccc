// A generated block can call a function an earlier call generated, through
// the program's prototype of it.

#pragma cccc comptime include <cccc/reflection.h>
int base(void);

[[cccc::comptime]]
Node *make_base(void) {
    return Quote("{ int base(void) { return 40; } }");
}

[[cccc::comptime]]
Node *make_answer(void) {
    return Quote("{ int answer(void) { return base() + 2; } }");
}
make_base();
make_answer();

int main(void) {
    return answer();
}
