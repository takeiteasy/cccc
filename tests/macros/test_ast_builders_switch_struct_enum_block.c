// Generated switch cases, struct fields, enum constants and block statements.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime]]
Node *make_scoped_switch(void) {
    Type *int_ty = GetType("int");
    Obj  *fn     = MakeFunction("scoped_switch", int_ty);
    FnAddParam(fn, "x", int_ty);

    WithFn(fn) {
        Node *sw = MakeSwitch(MakeParamRef(fn, "x"));
        SwitchAddCase(sw, MakeIntLiteral(0), MakeReturn(MakeIntLiteral(10)));
        SwitchAddCase(sw, MakeIntLiteral(1), MakeReturn(MakeIntLiteral(20)));
        SwitchSetDefault(sw, MakeReturn(MakeIntLiteral(-1)));
        FnSetBody(fn, sw);
    }

    return MakeIntLiteral(0);
}
make_scoped_switch();

[[cccc::comptime]]
Node *make_explicit_switch(void) {
    Type *int_ty = GetType("int");
    Obj  *fn     = MakeFunction("explicit_switch", int_ty);
    FnAddParam(fn, "x", int_ty);

    WithFn(fn) {
        Node *sw = MakeSwitch(MakeParamRef(fn, "x"));
        SwitchAddCase(sw, MakeIntLiteral(0), MakeReturn(MakeIntLiteral(30)));
        SwitchSetDefault(sw, MakeReturn(MakeIntLiteral(-3)));
        FnSetBody(fn, sw);
    }

    return MakeIntLiteral(0);
}
make_explicit_switch();

[[cccc::comptime]]
Node *make_scoped_struct(void) {
    Type *int_ty = GetType("int");
    Type *point  = MakeStruct("ScopedPoint");
    StructAddField(point, "x", int_ty);
    StructAddField(point, "y", int_ty);

    Obj *fn = MakeFunction("scoped_point_sum", int_ty);
    FnAddParam(fn, "p", MakePointer(point));
    Node *p = MakeParamRef(fn, "p");
    Node *x = MakeMember(MakeUnary(NK_DEREF, p), "x");
    Node *y = MakeMember(MakeUnary(NK_DEREF, MakeParamRef(fn, "p")), "y");
    FnSetBody(fn, MakeReturn(MakeBinary(NK_ADD, x, y)));

    return MakeIntLiteral(0);
}
make_scoped_struct();

[[cccc::comptime]]
Node *make_scoped_enum(void) {
    Type *tag = MakeEnum("ScopedTag");
    EnumAddConstant(tag, "SCOPED_A", 4);
    EnumAddConstant(tag, "SCOPED_B", 8);
    return MakeIntLiteral(0);
}
make_scoped_enum();

[[cccc::comptime]]
Node *make_scoped_block(void) {
    Type *int_ty = GetType("int");
    Obj  *fn     = MakeFunction("scoped_block_value", int_ty);
    Node *block  = MakeBlock((Node *[]){0}, 0);

    BlockAddStmt(block, MakeReturn(MakeIntLiteral(6)));
    FnSetBody(fn, block);

    return MakeIntLiteral(0);
}
make_scoped_block();

int main(void) {
    if (scoped_switch(0) != 10)
        return 1;
    if (scoped_switch(1) != 20)
        return 2;
    if (scoped_switch(7) != -1)
        return 3;

    if (explicit_switch(0) != 30)
        return 4;
    if (explicit_switch(7) != -3)
        return 5;

    int point[2] = {3, 5};
    if (scoped_point_sum((void *)point) != 8)
        return 6;

    if (SCOPED_A != 4)
        return 7;
    if (SCOPED_B != 8)
        return 8;

    if (scoped_block_value() != 6)
        return 9;

    return 42;
}
