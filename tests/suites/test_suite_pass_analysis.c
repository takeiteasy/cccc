// CCCC_FLAGS: --testing
// PASS_ANALYSIS reads each body as it was written, before any function pass,
// and the readers a flow analysis needs.

#include <cccc/reflection.h>
#include <cccc/testing.h>
#include <setjmp.h>
#include <stdlib.h>
#include <string.h>

#pragma cccc comptime begin
static int calls, groups, declared, statics, locals, cleanups, stops, order;

[[cccc::comptime]] void look(Node *n) {
    if (NodeKind(n) == NK_FUNCALL) {
        calls++;
        stops += CallIsNoreturn(n);
    }
    groups += NodeIsDeclGroup(n);
    for (int i = 0; i < NodeDeclCount(n); i++) {
        Obj *var = NodeDeclAt(n, i);
        declared++;
        if (ObjIsLocal(var))
            locals++;
        else
            statics++;
        Obj *f = ObjCleanup(var);
        cleanups += f && !strcmp(ObjName(f), "drop");
    }
    int count = NodeChildCount(n);
    for (int i = 0; i < count; i++)
        look(NodeChildAt(n, i));
}
[[cccc::comptime]] void analyse(Obj *fn) {
    if (!strcmp(ObjName(fn), "subject"))
        look(FnBody(fn));
}
// Registered first, and still runs after every analysis pass.
[[cccc::comptime]] Node *rewrite(Obj *fn) {
    const char *name = ObjName(fn);
    if (!strcmp(name, "subject"))
        return Quote("{ return 7; }");
    int *from = !strcmp(name, "calls_seen")      ? &calls
                : !strcmp(name, "groups_seen")   ? &groups
                : !strcmp(name, "declared_seen") ? &declared
                : !strcmp(name, "statics_seen")  ? &statics
                : !strcmp(name, "locals_seen")   ? &locals
                : !strcmp(name, "cleanups_seen") ? &cleanups
                : !strcmp(name, "stops_seen")    ? &stops
                                                 : NULL;
    return from ? Quote("{ return $1; }", MakeIntLiteral(*from)) : NULL;
}
[[cccc::comptime]] void install(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(rewrite));
    RegisterPass(PASS_ANALYSIS, __cccc_reflect(analyse));
}
#pragma cccc comptime end
install();

int calls_seen(void) { return -1; }
int groups_seen(void) { return -1; }
int declared_seen(void) { return -1; }
int statics_seen(void) { return -1; }
int locals_seen(void) { return -1; }
int cleanups_seen(void) { return -1; }
int stops_seen(void) { return -1; }

static jmp_buf      place;
static void         drop(int *p) { *p = 0; }
[[noreturn]] void   stop(void) { exit(3); }
static int          plain(int x) { return x; }

int subject(int c) {
    int        a = plain(1), b = 2;
    static int kept;
    [[gnu::cleanup(drop)]] int d = 4;
    if (c == 1)
        abort();
    if (c == 2)
        stop();
    if (c == 3)
        longjmp(place, 1);
    {
        int inner = a + b + d + kept;
        return inner;
    }
}

[[cccc::test]] void test_runs_before_function_passes(void) {
    AssertEq(subject(0), 7);
    AssertEq(calls_seen(), 4);
}
[[cccc::test]] void test_declarations(void) {
    AssertEq(groups_seen(), 4);
    AssertEq(declared_seen(), 5);
    AssertEq(statics_seen(), 1);
    AssertEq(locals_seen(), 4);
}
[[cccc::test]] void test_cleanup_and_noreturn(void) {
    AssertEq(cleanups_seen(), 1);
    AssertEq(stops_seen(), 3);
}
