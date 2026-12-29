// EXPECT_COMPILE_ERROR
// CCCC_FLAGS: --emit=expanded
// CCCC_EXPECT_STDERR: 'raw' in native mode: no single member of a union in it holds all of its bytes
// Bytes in the padding of each member, which another one names.
#include <cccc/reflection.h>

union Split {
    struct { char c; int i; } a;
    struct { int i; char c; } b;
};

[[cccc::comptime]] void raw_union(void) {
    Obj *var = GlobalVar("raw", GetType("union Split"));
    GlobalVarSetInitData(var, "\1\2\3\4\5\6\7\1", 8);
}
raw_union();

int main(void) {
    return raw.a.i;
}
