// A block a file-scope call generates can call a function of the program.

#pragma cccc comptime include <cccc/reflection.h>
int base(void) {
    return 40;
}

[[cccc::comptime]]
Node *make_answer(void) {
    return Quote("{ int answer(void) { return base() + 2; } }");
}
make_answer();

int main(void) {
    return answer();
}
