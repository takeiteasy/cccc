// CCCC_FLAGS: --testing
// Suite: custom attributes on returns, locals and pointer types, arguments
// that name later parameters and members, and the builtins that read them.

#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
#include <string.h>

// Records where it ran; the argument is read by the pass below.
[[cccc::comptime(attribute("len"))]] void len_attr(AttrTarget *target,
                                                   Node       *n) {
    if (AttrTargetKind(target) == ATTR_TARGET_LOCAL &&
        !HasAttr(ObjType(AttrTargetObj(target)), "len"))
        MacroErrorAt(0, "a local's type should carry the attribute");
    if (AttrTargetKind(target) == ATTR_TARGET_MEMBER &&
        (!NodeSiblingName(n) || strcmp(NodeSiblingName(n), "count")))
        MacroErrorAt(0, "a member argument should name the later member");
}

[[cccc::comptime]] int argument_code(Node *a) {
    while (NodeKind(a) == NK_CAST)
        a = NodeLhs(a);
    if (NodeParamIndex(a) >= 0)
        return 100 + NodeParamIndex(a);
    if (NodeSiblingName(a))
        return 200 + (int)strlen(NodeSiblingName(a));
    if (NodeKind(a) == NK_NUM)
        return (int)NodeIntValue(a);
    return -1;
}

[[cccc::comptime]] bool HasAttr(Type *t, const char *name) {
    return ParamHasAttr(t, name);
}

[[cccc::comptime]] int count_rmw(Node *n) {
    if (!n)
        return 0;
    int found = NodeIsRmwAddress(n);
    for (int i = 0; i < NodeChildCount(n); i++)
        found += count_rmw(NodeChildAt(n, i));
    return found;
}

// `probe_` functions report what the pass sees on their first parameter and
// return type, and how many compound assignments their body holds.
[[cccc::comptime]] Node *probe_pass(Obj *fn) {
    if (strncmp(ObjName(fn), "probe_", 6))
        return NULL;
    Type *ty   = ObjType(fn);
    int   code = 0;
    if (TypeParamCount(ty) && ParamHasAttr(TypeParamAt(ty, 0), "len"))
        code = argument_code(ParamAttrArg(TypeParamAt(ty, 0), "len", 0));
    if (ParamHasAttr(TypeReturnType(ty), "len"))
        code +=
            1000 * argument_code(ParamAttrArg(TypeReturnType(ty), "len", 0));
    return Quote("{ if (out) *out = $1 + 1000000 * $2; $@3; }",
                 MakeIntLiteral(code), MakeIntLiteral(count_rmw(FnBody(fn))),
                 NodeBody(FnBody(fn)));
}

[[cccc::comptime]] void register_probe(void) {
    RegisterPass(PASS_FUNCTION, __cccc_reflect(probe_pass));
}
register_probe();

static int *out;

void probe_later(int *p @len(n), int n) {
    (void)p;
    (void)n;
}
void probe_after_star(int n, int * @len(n) p) {
    (void)p;
}
void probe_specifier(@len(n) int *p, int n) {
    (void)p;
}
int * @len(n) probe_return(int n) {
    (void)n;
    return 0;
}
void probe_prototype(int *p @len(n), int n);
void probe_prototype(int *q, int m) {
    (void)q;
    (void)m;
}
void probe_repeated(int *p @len(n), int n);
void probe_repeated(int *q @len(m), int m) {
    (void)q;
    (void)m;
}
void probe_compound(int *p @len(3)) {
    p[0] += 2;
    p[1]++;
    p[2] = 1;
}

struct pair {
    int x;
    int bits : 4;
};

// Every one of these hoists the address it updates, `p` alone among them not.
void probe_hoists(struct pair *p @len(1), _Atomic int *a, _Bool *b) {
    p->x += 1;
    p[0].x++;
    p->bits += 1;
    a[0] += 1;
    b[0]++;
}

[[cccc::test]]
void test_arguments_name_later_parameters(void) {
    static int slot;
    out = &slot;
    probe_later(0, 0);
    AssertEq(slot, 101);
    probe_after_star(0, 0);
    AssertEq(slot, 0); // the attribute is on the second parameter
    probe_specifier(0, 0);
    AssertEq(slot, 101);
}

[[cccc::test]]
void test_return_and_prototype_attributes(void) {
    static int slot;
    out = &slot;
    probe_return(0);
    AssertEq(slot, 100 * 1000);
    probe_prototype(0, 0);
    AssertEq(slot, 101);
    probe_repeated(0, 0);
    AssertEq(slot, 101);
}

[[cccc::test]]
void test_compound_assignments_are_marked(void) {
    static int slot;
    int        v[3] = {0};
    out             = &slot;
    probe_compound(v);
    AssertEq(slot, 3 + 1000000 * 2);
    AssertEq(v[0], 2);
    struct pair pr = {0};
    _Atomic int at = 0;
    _Bool       bo = 0;
    probe_hoists(&pr, &at, &bo);
    AssertEq(slot / 1000000, 6); // `_Bool ++` hoists twice
    AssertEq(pr.x, 2);
}

struct later_names {
    int *data @len(count);
    int  count;
};

extern int redeclared_global;
extern int * @len(3) redeclared_pointer;
static int read_redeclared(void) {
    return redeclared_global + (redeclared_pointer != 0);
}
int redeclared_global = 41;
int * @len(3) redeclared_pointer;

// A handler runs while the file is still being parsed; the declarations before
// it stay the same objects.
[[cccc::test]]
void test_declarations_survive_a_handler(void) {
    AssertEq(read_redeclared(), 41);
}

typedef int * @len(4) four_ints;

typedef @len(4) int *specifier_ints;

static int self_buf[3];
int       *self_global @len(self_global + 3) = self_buf;

[[cccc::test]]
void test_arguments_name_the_object_itself(void) {
    int  buf[3]               = {1, 2, 3};
    int *p @len(p + 3)        = buf;
    static int *s @len(s + 1) = 0;
    specifier_ints t          = buf;
    AssertEq(*p + (s == 0) + *t + (self_global == self_buf), 4);
}

[[cccc::test]]
void test_locals(void) {
    int         n       = 2;
    int         x       = 7;
    int        *a @len(n) = &x;
    int * @len(n) b = &x;
    static int * @len(2) c;
    four_ints d = &x;
    AssertEq(*a + *b + (c == 0) + *d, 22);
}
