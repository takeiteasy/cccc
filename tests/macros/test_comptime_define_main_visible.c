// A file-scope #define is visible inside comptime function bodies.
#pragma cccc comptime include <cccc/reflection.h>
#define FROM_MAIN 77

[[cccc::comptime]] int get_val(void) {
    return FROM_MAIN;
}

[[cccc::comptime]]
Node *call_get(void) {
    return MakeIntLiteral(get_val());
}

int main(void) {
    return call_get() == 77 ? 42 : 1;
}
