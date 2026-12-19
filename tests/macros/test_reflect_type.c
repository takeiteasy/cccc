// Test __cccc_reflect(identifier) reflect operator: __cccc_reflect(SomeStruct)
// yields a Type* Verified by passing it to TypeKind and checking TK_STRUCT.

#pragma cccc comptime include <cccc/reflection.h>
typedef struct {
    int x;
    int y;
} Point;

[[cccc::comptime]]
Node *reflect_type_kind(void) {
    Type *ty = __cccc_reflect(Point);
    if (TypeKind(ty) != TK_STRUCT)
        return MakeIntLiteral(1);
    return MakeIntLiteral(42);
}

int main(void) {
    return reflect_type_kind();
}
