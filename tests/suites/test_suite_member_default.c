// MemberDefault in a generated function, TypeStaticMethod and TypeBitWidth.
#include <cccc/constructors.h>
#include <cccc/methods.h>
#include <cccc/reflection.h>
#include <cccc/testing.h>
#include <string.h>

int calls;
int next_id(void) { return ++calls; }

typedef struct Pair {
    int x, y = 2;
    static Pair of(int x) { return Pair(x); }
} Pair;

// `void T_defaults(T *to, bool all)` stores each default when `all` is set.
@comptime(attribute("defaults")) void make_defaults(AttrTarget *target) {
    Type *type = AttrTargetType(target);
    Obj  *fn   = MakeFunction("store_defaults", GetType("void"));
    FnAddParam(fn, "to", MakePointer(type));
    FnAddParam(fn, "all", GetType("bool"));
    PublishNode(fn);
    WithFn(fn) {
        Node *body = MakeBlock(0, 0);
        for (int i = 0; i < StructMemberCount(type); i++) {
            Member *m     = StructMemberAt(type, i);
            Node   *value = MemberDefault(m);
            if (!value)
                continue;
            Node *to  = MakeMember(MakeUnary(NK_DEREF, MakeParamRef(fn, "to")),
                                   MemberName(m));
            Node *all = MakeParamRef(fn, "all");
            BlockAddStmt(body, MemberIsBitfield(m)
                                   ? Quote("if ($1) $2 = $3;", all, to, value)
                                   : Quote("if ($1) memcpy((void *)&$2, &$3, "
                                           "sizeof $2);",
                                           all, to, value));
        }
        FnSetBody(fn, body);
    }
}

@defaults
typedef struct {
    int       none;
    int       port = (10 + 20);
    char      name[8] = "abc";
    int       v[3] @default({1, 2});
    Pair      pair = Pair(1);
    const int id = next_id();
    unsigned  bits : 3 = 5;
    char     *null = (void *)0;
    double    real = 1;
    int     (*call)(void) = next_id;
} Settings;

@test void defaults(void) {
    Settings s = {.none = 7};
    store_defaults(&s, false);
    AssertEq(calls, 0);
    AssertEq(s.port, 0);
    store_defaults(&s, true);
    AssertEq(calls, 1);
    AssertEq(s.none, 7);
    AssertEq(s.port, 30);
    AssertStrEq(s.name, "abc");
    AssertTrue(s.v[0] == 1 && s.v[1] == 2 && !s.v[2]);
    AssertTrue(s.pair.x == 1 && s.pair.y == 2);
    AssertEq(s.id, 1);
    AssertEq(s.bits, 5);
    AssertTrue(!s.null && s.real == 1 && s.call == next_id);
}

@comptime Node *static_names(void) {
    Type *type = GetType("Pair");
    return MakeIntLiteral(TypeStaticMethod(type, "of") && !TypeMethod(type, "of") &&
                          !TypeStaticMethod(type, "sum"));
}

@test void static_methods(void) { AssertEq(static_names(), 1); }

typedef _BitInt(70) Wide;
typedef __int128 Huge;

@comptime Node *widths(void) {
    return MakeIntLiteral(TypeBitWidth(GetType("Wide")) == 70 &&
                          TypeBitWidth(GetType("Huge")) == 128 &&
                          TypeBitWidth(GetType("short")) == 16 &&
                          TypeBitWidth(GetType("float")) == 0);
}

@test void bit_widths(void) { AssertEq(widths(), 1); }
