// Code built by a file-scope call names the runtime unit's globals.

#pragma cccc comptime include <cccc/reflection.h>
struct Pair {
    int a, b;
};

int         g_val   = 40;
struct Pair g_pair  = {1, 1};
int        *g_ptr   = &g_val;
const char *g_str   = "xy";
int         g_arr[] = {1, 2, 3};

[[cccc::comptime]]
Node *array_size_at_compile_time(void) {
    return MakeIntLiteral((int)sizeof(g_arr));
}

[[cccc::comptime]]
void generate(void) {
    Obj *fn = MakeFunction("by_builder", GetType("int"));
    WithFn(fn) {
        FnSetBody(fn, MakeReturn(MakeVarRef("g_val")));
    }
    Obj *quoted = MakeFunction("by_quote", GetType("int"));
    WithFn(quoted) {
        FnSetBody(quoted, Quote("return g_val + g_pair.a + *g_ptr + g_str[0] "
                                "- 'x' + g_arr[2] + later;"));
    }
}
generate();

[[cccc::comptime]]
void generate_again(void) {
    Obj *fn = MakeFunction("by_later_run", GetType("int"));
    WithFn(fn) {
        FnSetBody(fn, Quote("return g_val + (int)sizeof(g_arr);"));
    }
}
generate_again();

int later = 3;

[[cccc::comptime]]
static int listed(const char *name) {
    int times = 0;
    for (int i = 0; i < GlobalCount(); i++)
        if (strcmp(ObjName(GlobalAt(i)), name) == 0)
            times++;
    return times;
}

// The extern a call declared and the definition are one global once linked.
[[cccc::comptime]]
Node *listed_once(void) {
    return MakeIntLiteral(listed("g_val") == 1 && listed("by_builder") == 1 &&
                          listed("main") == 1 &&
                          FindGlobal("by_builder") != NULL);
}

int main(void) {
    if (by_builder() != 40 || array_size_at_compile_time() != 12)
        return 1;
    if (by_quote() != 87 || by_later_run() != 52)
        return 2;
    if (!listed_once())
        return 3;
    g_val = 42;
    return by_builder();
}
