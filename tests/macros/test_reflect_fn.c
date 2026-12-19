// Test __cccc_reflect(identifier) reflect operator: __cccc_reflect(fn_name)
// yields a non-NULL Obj*

#pragma cccc comptime include <cccc/reflection.h>
int helper(int x) {
    return x + 1;
}

[[cccc::comptime]]
Node *reflect_fn(void) {
    Obj *obj = __cccc_reflect(helper);
    if (!obj)
        return MakeIntLiteral(1);
    return MakeIntLiteral(42);
}

int main(void) {
    return reflect_fn();
}
