// CCCC_FLAGS: --testing
// VarInitExprs gives the expressions a static initializer was written with.

#include <cccc/reflection.h>
#include <cccc/testing.h>

#pragma cccc comptime begin
static int count_of[8];
static int adds_of[8];
static int short_ok = 1;

// A variable named `v<digit>` is counted in that slot.
[[cccc::comptime]] void look(Obj *var) {
    const char *name = ObjName(var);
    if (name[0] != 'v' || name[1] < '0' || name[1] > '7' || name[2])
        return;
    Node *expr[8] = {0};
    int   count   = VarInitExprs(var, expr, 8);
    count_of[name[1] - '0'] = count;
    for (int i = 0; i < count; i++)
        adds_of[name[1] - '0'] += NodeKind(expr[i]) == NK_ADD;
    // A shorter array gets the first and nothing past its end.
    Node *first[2] = {0, 0};
    if (VarInitExprs(var, 0, 0) != count ||
        (count > 1 && (VarInitExprs(var, first, 1) != count ||
                       first[0] != expr[0] || first[1])))
        short_ok = 0;
}
[[cccc::comptime]] void answer(void) {
    for (int i = 0; i < GlobalCount(); i++) {
        Obj *var = GlobalAt(i);
        if (strcmp(ObjName(var), "seen"))
            continue;
        int data[17];
        for (int k = 0; k < 8; k++) {
            data[k]     = count_of[k];
            data[k + 8] = adds_of[k];
        }
        data[16] = short_ok;
        GlobalVarSetInitData(var, data, sizeof data);
    }
}
[[cccc::comptime]] Node *seven(void) { return MakeIntLiteral(7); }
[[cccc::comptime]] void install(void) {
    RegisterPass(PASS_VARIABLE, __cccc_reflect(look));
    RegisterPass(PASS_UNIT, __cccc_reflect(answer));
}
#pragma cccc comptime end
install();

struct pair { int a, b; };

int         v0       = 1 + 2;
struct pair v1       = {1, 2 + 3};
int         v2[6]    = {[0 ... 4] = 4 + 5, 6};
struct pair v3[2]    = {{1, 2}, {.b = 3}};
int         v4;
int         v5[2]    = {seven(), 1 + 1};
constexpr int v6     = 3 + 4;
int         seen[17] = {1};

[[cccc::test]] void test_counts(void) {
    int want[7] = {1, 2, 2, 3, 0, 2, 1};
    for (int i = 0; i < 7; i++)
        AssertEq(seen[i], want[i]);
}
[[cccc::test]] void test_what_was_written(void) {
    int adds[7] = {1, 1, 1, 0, 0, 1, 1};
    for (int i = 0; i < 7; i++)
        AssertEq(seen[8 + i], adds[i]);
}
[[cccc::test]] void test_short_array(void) { AssertEq(seen[16], 1); }
[[cccc::test]] void test_data_is_unchanged(void) {
    AssertEq(v0, 3);
    AssertEq(v1.b, 5);
    AssertEq(v2[4], 9);
    AssertEq(v5[0], 7);
}
