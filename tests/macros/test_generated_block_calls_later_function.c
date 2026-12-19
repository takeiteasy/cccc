// A generated block can call a function the program defines after the call.

#pragma cccc comptime include <cccc/reflection.h>
int base(void);

[[cccc::comptime]]
Node *make_answer(void) {
    return Quote("{ int answer(void) { return base() + 2; } }");
}
make_answer();

int main(void) {
    return answer();
}

int base(void) {
    return 40;
}
