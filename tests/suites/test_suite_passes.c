// CCCC_FLAGS: --testing
// A function pass rewrites the checked body of every function it chooses; a
// unit pass sees the whole program. Each pass picks its functions by prefix.

#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
#include <string.h>

static int g_calls;

int deref_ptr(int *p) {
    return *p;
}
int unit_count(void);
int literal_globals(void);
static int hidden_answer(void) {
    return 42;
}

[[cccc::comptime]] bool starts_with(Obj *fn, const char *prefix) {
    return strncmp(ObjName(fn), prefix, strlen(prefix)) == 0;
}

// Wraps the body so each call counts.
[[cccc::comptime]] Node *count_pass(Obj *fn) {
    if (!starts_with(fn, "counted_") && !starts_with(fn, "label_"))
        return NULL;
    return Quote("{ g_calls++; $@1; }", NodeBody(FnBody(fn)));
}

// Splices the body block itself as a statement, in a list and under an `if`.
[[cccc::comptime]] Node *splice_pass(Obj *fn) {
    if (starts_with(fn, "splice_list_"))
        return Quote("{ g_calls++; $1; }", FnBody(fn));
    if (starts_with(fn, "splice_copy_"))
        return Quote("{ $1; return 42; }", CopyNode(BlockAt(FnBody(fn), 0)));
    if (starts_with(fn, "splice_if_"))
        return Quote("{ if (++g_calls) $1; return 1; }", FnBody(fn));
    return NULL;
}

// Replaces the body with one that has its own locals.
[[cccc::comptime]] Node *locals_pass(Obj *fn) {
    if (!starts_with(fn, "locals_"))
        return NULL;
    return Quote("{ int a = 20; int b = 22; int c = a + b; return c; }");
}

// The tail call passes a pointer variable holding the address of a local.
[[cccc::comptime]] Node *tail_pass(Obj *fn) {
    if (!starts_with(fn, "tail_"))
        return NULL;
    Type *int_ty   = GetType("int");
    Node *v        = MakeLocalVarUnique(int_ty);
    Node *q        = MakeLocalVarUnique(MakePointer(int_ty));
    Node *stmts[3] = {
        MakeExprStmt(MakeAssign(v, MakeIntLiteral(42))),
        MakeExprStmt(MakeAssign(q, MakeUnary(NK_ADDR, CopyNode(v)))),
        MakeReturn(MakeFuncCall(MakeVarRef("deref_ptr"), &q, 1)),
    };
    return MakeBlock(stmts, 3);
}

// The first call to a static function nothing else uses.
[[cccc::comptime]] Node *static_pass(Obj *fn) {
    if (!starts_with(fn, "static_"))
        return NULL;
    return Quote("{ return hidden_answer(); }");
}

[[cccc::comptime]] Node *chain_first_pass(Obj *fn) {
    if (!starts_with(fn, "chain_"))
        return NULL;
    return Quote("{ return 20; }");
}

// Reads what the first pass left.
[[cccc::comptime]] Node *chain_second_pass(Obj *fn) {
    if (!starts_with(fn, "chain_"))
        return NULL;
    int64_t v   = 0;
    Node   *ret = BlockAt(FnBody(fn), 0);
    if (NodeKind(ret) != NK_RETURN ||
        !ConstIntValue(StripImplicit(NodeLhs(ret)), &v))
        return Quote("{ return 1; }");
    return Quote("{ return $1 + 22; }", MakeIntLiteral(v));
}

// Generates unit_count(), the number of unit_* functions.
[[cccc::comptime]] void unit_pass(void) {
    int n = 0;
    for (int i = 0; i < GlobalCount(); i++) {
        Obj *g = GlobalAt(i);
        if (ObjIsDefinition(g) && starts_with(g, "unit_") &&
            strcmp(ObjName(g), "unit_count") != 0)
            n++;
    }
    Obj *fn = MakeFunction("unit_count", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral(n)));
    PublishNode(fn);
}

// Generates literal_globals(), the number of string-literal globals listed.
[[cccc::comptime]] void literal_pass(void) {
    int n = 0;
    for (int i = 0; i < GlobalCount(); i++)
        if (starts_with(GlobalAt(i), ".L"))
            n++;
    Obj *fn = MakeFunction("literal_globals", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral(n)));
    PublishNode(fn);
}

[[cccc::comptime]] void register_passes(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(count_pass));
    RegisterPass(PASS_FUNCTION, __cccc_reflect(splice_pass));
    RegisterPass(PASS_FUNCTION, __cccc_reflect(locals_pass));
    RegisterPass(PASS_FUNCTION, __cccc_reflect(tail_pass));
    RegisterPass(PASS_FUNCTION, __cccc_reflect(static_pass));
    RegisterPass(PASS_FUNCTION, __cccc_reflect(chain_first_pass));
    RegisterPass(PASS_FUNCTION, __cccc_reflect(chain_second_pass));
    RegisterPass(PASS_UNIT, __cccc_reflect(unit_pass));
    RegisterPass(PASS_UNIT, __cccc_reflect(literal_pass));
}
register_passes();

int counted_add(int a, int b) {
    return a + b;
}

int label_loop(int n) {
    int sum = 0;
again:
    if (n > 0) {
        sum += n--;
        goto again;
    }
    return sum;
}

int splice_list_f(void) {
    return 42;
}
int splice_copy_f(void) {
    g_calls += 10;
    return 1;
}
int splice_if_f(void) {
    return 42;
}

int locals_f(void) {
    int unused = 1;
    return unused;
}
int tail_f(void) {
    return 0;
}
int static_f(void) {
    return 0;
}
int chain_f(void) {
    return 0;
}
int unit_a(void) {
    return 0;
}
int unit_b(void) {
    return 0;
}

[[cccc::test(return = 42)]]
int test_pass_wraps_the_body(void) {
    g_calls = 0;
    int r   = counted_add(20, 22);
    counted_add(0, 0);
    return g_calls == 2 ? r : 1;
}

[[cccc::test(return = 42)]]
int test_quote_splices_a_block_as_a_statement(void) {
    g_calls = 0;
    int a   = splice_list_f();
    int b   = splice_if_f();
    int c   = splice_copy_f();
    return g_calls == 12 && a == 42 && c == 42 ? b : 1;
}

[[cccc::test(return = 42)]]
int test_pass_keeps_labels_and_gotos(void) {
    g_calls = 0;
    int r   = label_loop(4);
    return g_calls == 1 && r == 10 ? 42 : 1;
}

[[cccc::test(return = 42)]]
int test_pass_adds_locals(void) {
    return locals_f();
}

[[cccc::test(return = 42)]]
int test_pass_tail_call_with_local_address(void) {
    return tail_f();
}

[[cccc::test(return = 42)]]
int test_pass_calls_an_unreferenced_static(void) {
    return static_f();
}

[[cccc::test(return = 42)]]
int test_later_pass_sees_earlier_rewrite(void) {
    return chain_f();
}

[[cccc::test(return = 42)]]
int test_unit_pass_generates_a_function(void) {
    return unit_count() == 2 ? 42 : 1;
}

[[cccc::test(return = 42)]]
int test_global_list_hides_string_literals(void) {
    const char *s = "a string literal";
    return s[0] == 'a' && literal_globals() == 0 ? 42 : 1;
}
