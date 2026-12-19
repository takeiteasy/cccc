// A call can generate the definition of a prototyped function an earlier
// call's block named.

#pragma cccc comptime include <cccc/reflection.h>
int base(void);

[[cccc::comptime]]
Node *make_answer(void) {
    return Quote("{ int answer(void) { return base() + 2; } }");
}

[[cccc::comptime]]
Node *make_base(void) {
    return Quote("{ int base(void) { return 10; } int thrice(void) { return base() * 3; } }");
}
make_answer();
make_base();

int main(void) {
    return answer() + thrice();
}
