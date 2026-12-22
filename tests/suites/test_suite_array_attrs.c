// CCCC_FLAGS: --testing
// Custom attributes on arrays reach the variable, and array parameters keep
// their bounds.

#include <cccc/reflection.h>
#include <cccc/testing.h>

#pragma cccc comptime begin
[[cccc::comptime(attribute("tag"))]] void tag_handler(AttrTarget *t) {}

[[cccc::comptime]] Node *stripped(Node *n) {
    while (NodeKind(n) == NK_CAST || NodeKind(n) == NK_ADDR)
        n = NodeLhs(n);
    return n;
}

// The bound of parameter `i` of `fn`: a constant, -100 - k for parameter k, or
// -1 for none.
[[cccc::comptime]] int bound_of(Node *fn, int i) {
    Obj  *obj   = NodeVarObj(fn);
    Node *bound = ParamArrayBound(TypeParamAt(ObjType(obj), i));
    if (!bound)
        return -1;
    bound = stripped(bound);
    if (NodeParamIndex(bound) >= 0)
        return -100 - NodeParamIndex(bound);
    return (int)NodeIntValue(bound);
}

// Answers the probe calls, on the typed tree.
[[cccc::comptime]] void answer(Node *n) {
    int count = NodeChildCount(n);
    for (int i = 0; i < count; i++)
        answer(NodeChildAt(n, i));
    if (NodeKind(n) != NK_FUNCALL || NodeKind(NodeLhs(n)) != NK_VAR)
        return;
    const char *name = ObjName(NodeVarObj(NodeLhs(n)));
    if (!strcmp(name, "tagged")) {
        Node *array = stripped(CallArgAt(n, 0));
        // A member's attributes are on the member.
        ReplaceNode(n, MakeIntLiteral(
                           NodeKind(array) == NK_MEMBER
                               ? MemberHasAttr(NodeMember(array), "tag")
                               : ParamHasAttr(NodeType(array), "tag")));
    } else if (!strcmp(name, "bound")) {
        Node *which = stripped(CallArgAt(n, 1));
        ReplaceNode(n, MakeIntLiteral(bound_of(stripped(CallArgAt(n, 0)),
                                               (int)NodeIntValue(which))));
    }
}

[[cccc::comptime]] Node *probe_pass(Obj *fn) {
    answer(FnBody(fn));
    return 0;
}

[[cccc::comptime]] void install(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(probe_pass));
}
#pragma cccc comptime end
install();

int tagged(const void *array);
int bound(const void *fn, int param);

typedef int Row[3] @tag;

int global_sized[] @tag = {1, 2};
char global_text[] @tag = "ab";
extern int declared_first[4] @tag;
int declared_first[4];
int declared_last[4];
extern int declared_last[4] @tag;
Row global_typedef;
@tag int global_specifier[3];

struct Holder {
    Row row;
    @tag int inner[2];
};

static int by_typedef(Row p) { return tagged(p); }
static int by_specifier(@tag int p[3]) { return tagged(p); }

static void constant_bound(int p[10]) { (void)p; }
static void earlier_bound(int n, int p[n]) { (void)p; }
static void no_bound(int p[], int *q) { (void)p; (void)q; }
static void inherited(int p[7] @tag);
static void inherited(int *p) { (void)p; }

#pragma cccc suite begin "array attributes"

[[cccc::test]] void completed_length(void) {
    int  sized[] @tag = {1, 2};
    char text[] @tag  = "ab";
    AssertEq(tagged(sized), 1);
    AssertEq(tagged(text), 1);
    AssertEq(tagged(global_sized), 1);
    AssertEq(tagged(global_text), 1);
}

[[cccc::test]] void redeclaration(void) {
    AssertEq(tagged(declared_first), 1);
    AssertEq(tagged(declared_last), 1);
}

[[cccc::test]] void typedefs_and_specifiers(void) {
    Row          local;
    @tag int     specifier[3];
    static Row   kept;
    struct Holder holder;
    AssertEq(tagged(local), 1);
    AssertEq(tagged(specifier), 1);
    AssertEq(tagged(kept), 1);
    AssertEq(tagged(global_typedef), 1);
    AssertEq(tagged(global_specifier), 1);
    AssertEq(tagged(holder.row), 1);
    AssertEq(tagged(holder.inner), 1);
}

[[cccc::test]] void parameters(void) {
    Row row = {0};
    AssertEq(by_typedef(row), 1);
    AssertEq(by_specifier(row), 1);
}

[[cccc::test]] void bounds(void) {
    AssertEq(bound((const void *)constant_bound, 0), 10);
    AssertEq(bound((const void *)earlier_bound, 1), -100);
    AssertEq(bound((const void *)no_bound, 0), -1);
    AssertEq(bound((const void *)no_bound, 1), -1);
    AssertEq(bound((const void *)inherited, 0), 7);
}

#pragma cccc suite end
