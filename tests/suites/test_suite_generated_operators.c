// CCCC_FLAGS: --testing
// Operators and weak linkage on functions an attribute handler generates, and
// asking for the operators and methods of a type.
#include <cccc/operators.h>
#include <cccc/reflection.h>
#include <cccc/testing.h>
#include <string.h>

#pragma cccc comptime begin
#include <stdio.h>

@comptime(attribute("same_id")) void same_id(AttrTarget *target) {
    Type *ty = AttrTargetType(target);
    char  name[64];
    snprintf(name, sizeof name, "%s_same", AttrTargetName(target));
    Obj *fn = MakeFunction(name, GetType("_Bool"));
    FnAddParam(fn, "a", MakePointer(MakeConst(ty)));
    FnAddParam(fn, "b", MakePointer(MakeConst(ty)));
    AddAttribute(fn, "gnu::weak");
    AddAttribute(fn, "cccc::operator(\"==\")");
    PublishNode(fn);
    RegisterMethod(fn, ty, "same");
    WithFn(fn) {
        FnSetBody(fn, Quote("return $1->id == $2->id;", MakeParamRef(fn, "a"),
                            MakeParamRef(fn, "b")));
    }
}

// Defines what the file has already declared.
@comptime(attribute("answer")) void answer(AttrTarget *target) {
    Obj *fn = MakeFunction("declared", GetType("int"));
    FnAddParam(fn, "a", MakePointer(MakeConst(AttrTargetType(target))));
    FnSetBody(fn, Quote("return $1->n;", MakeParamRef(fn, "a")));
    PublishNode(fn);
}

@comptime Node *is_vector(Node *type_name) {
    return MakeIntLiteral(TypeIsVector(GetType(StringLiteralValue(type_name))));
}

@comptime Node *operator_name(Node *type_name, Node *symbol) {
    Obj *fn = TypeOperator(GetType(StringLiteralValue(type_name)),
                           StringLiteralValue(symbol));
    return MakeStringLiteral(fn ? ObjName(fn) : "none");
}

@comptime Node *method_name(Node *type_name, Node *name) {
    Obj *fn = TypeMethod(GetType(StringLiteralValue(type_name)),
                         StringLiteralValue(name));
    return MakeStringLiteral(fn ? ObjName(fn) : "none");
}
#pragma cccc comptime end

@same_id
typedef struct { int id, other; } Item;
typedef struct { int v; } By;

@operator("==")
bool by_value(By a, By b) { return a.v % 10 == b.v % 10; }
@operator("==")
bool by_int(By a, int b) { return a.v == b; }

@test void generated_operator(void) {
    Item a = {1, 2}, b = {1, 3}, c = {2, 2};
    AssertTrue(a == b);
    AssertTrue(a != c);
    AssertTrue(a.same(&b));
}

struct Declared;
int declared(const struct Declared *a);
@answer
struct Declared { int n; };

@test void declared_first(void) {
    struct Declared d = {42};
    AssertEq(declared(&d), 42);
}

typedef float float4 __attribute__((vector_size(16)));

@test void vectors(void) {
    AssertTrue(is_vector("float4"));
    AssertFalse(is_vector("float"));
}

@test void lookups(void) {
    AssertStrEq(operator_name("Item", "=="), "Item_same");
    AssertStrEq(operator_name("By", "=="), "by_value");
    AssertStrEq(operator_name("Item", "<=>"), "none");
    AssertStrEq(method_name("Item", "same"), "Item_same");
    AssertStrEq(method_name("By", "same"), "none");
}
