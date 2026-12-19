// Test __cccc_reflect(identifier) reflect operator: __cccc_reflect(some_var)
// yields a non-NULL Obj*

#pragma cccc comptime include <cccc/reflection.h>
int counter = 0;

[[cccc::comptime]]
Node *reflect_var(void) {
    Obj *obj = __cccc_reflect(counter);
    if (!obj)
        return MakeIntLiteral(1);
    return MakeIntLiteral(42);
}

int main(void) {
    return reflect_var();
}
