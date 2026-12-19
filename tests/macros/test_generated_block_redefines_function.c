// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: redefinition of base
// A generated definition of a function the program defines is a redefinition.

#pragma cccc comptime include <cccc/reflection.h>
int base(void) {
    return 1;
}

[[cccc::comptime]]
Node *make_answer(void) {
    return Quote("{ int answer(void) { return base() + 2; } }");
}

[[cccc::comptime]]
Node *make_base(void) {
    return Quote("{ int base(void) { return 40; } }");
}
make_answer();
make_base();

int main(void) {
    return answer();
}
