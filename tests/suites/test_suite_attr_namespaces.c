// CCCC_FLAGS: --testing
// Suite: attribute handlers keyed by namespace and name, and the @ shorthand.

#include <cccc/testing.h>
#pragma cccc comptime include <cccc/reflection.h>
#include <stdlib.h>
#include <stdnoreturn.h>

[[cccc::comptime]] void define_getter(AttrTarget *target, const char *prefix, int value) {
    char name[64];
    strcpy(name, prefix);
    strcat(name, AttrTargetName(target));
    Obj *fn = MakeFunction(name, GetType("int"));
    WithFn(fn) {
        FnSetBody(fn, MakeReturn(MakeIntLiteral(value)));
    }
    PublishNode(fn);
}

[[cccc::comptime(attribute("liba", "tag"))]] void a_tag(AttrTarget *t) {
    define_getter(t, "liba_", 1);
}

[[cccc::comptime(attribute("libb", "tag"))]] void b_tag(AttrTarget *t) {
    define_getter(t, "libb_", 2);
}

[[cccc::comptime(attribute("tag"))]] void own_tag(AttrTarget *t, Node *n) {
    int64_t v = 0;
    if (!ConstIntValue(n, &v))
        MacroErrorAt(n, "tag expects an integer");
    define_getter(t, "cccc_", (int)v);
}

// The registry knows `cold` as a GNU attribute only.
[[cccc::comptime(attribute("acme", "cold"))]] void acme_cold(AttrTarget *t) {
    define_getter(t, "acme_", 4);
}

// One handler under two names, told which one was used.
[[cccc::comptime(attribute("first")), cccc::comptime(attribute("acme", "second"))]]
void either(AttrTarget *t) {
    int got = 0;
    if (!strcmp(AttrTargetNamespace(t), "cccc") &&
        !strcmp(AttrTargetSpelling(t), "first"))
        got = 1;
    if (!strcmp(AttrTargetNamespace(t), "acme") &&
        !strcmp(AttrTargetSpelling(t), "second"))
        got = 2;
    define_getter(t, "either_", got);
}

@comptime(attribute("third"))
@maybe_unused
@comptime(attribute("fourth"))
void separated(AttrTarget *t) {
    define_getter(t, "separated_", AttrTargetSpelling(t)[0]);
}

@first
int six;

@acme::second
int seven;

@third
int eight;

@fourth
int nine;

[[cccc::comptime(attribute("report"))]] void report(AttrTarget *target) {
    Type   *ty  = AttrTargetType(target);
    Member *m   = StructMemberFind(ty, "field");
    int     got = MemberHasAttr(m, "liba::tag") * 100 +
              MemberHasAttr(m, "libb::tag") * 10 + MemberHasAttr(m, "tag");
    define_getter(target, "member_", got);
}

[[cccc::comptime(attribute("params"))]] void params(AttrTarget *target) {
    Type *p = TypeParamAt(AttrTargetType(target), 0);
    define_getter(target, "param_",
                  ParamHasAttr(p, "liba::tag") * 10 + ParamHasAttr(p, "tag"));
}

@params
int takes(int a @liba::tag);

@liba::tag
int one;

@libb::tag
int two;

@tag(3)
int three;

[[cccc::tag(5)]]
int five;

@acme::cold
int four;

struct @report Holder {
    int field @liba::tag;
};

@maybe_unused
static int unused_global;

@noreturn
static void stop(void) {
    abort();
}

struct @gnu::packed Packed {
    char c;
    int  i;
};

@comptime
Node *answer(void) {
    @maybe_unused int local;
    return MakeIntLiteral(42);
}

#define LOCAL_MARK @maybe_unused

@test
void test_same_name_two_namespaces(void) {
    AssertEq(liba_one(), 1);
    AssertEq(libb_two(), 2);
}

@test
void test_several_names_on_one_handler(void) {
    AssertEq(either_six(), 1);
    AssertEq(either_seven(), 2);
    AssertEq(separated_eight(), 't');
    AssertEq(separated_nine(), 'f');
}

@test
void test_cccc_forms(void) {
    AssertEq(cccc_three(), 3);
    AssertEq(cccc_five(), 5);
}

@test
void test_namespace_over_builtin_name(void) {
    AssertEq(acme_four(), 4);
}

@test
void test_member_names_are_qualified(void) {
    AssertEq(member_Holder(), 100);
    AssertEq(param_takes(), 10);
}

@test
void test_standard_and_vendor_shorthand(void) {
    LOCAL_MARK int local = 0;
    AssertEq(sizeof(struct Packed), 5);
    AssertEq(answer(), 42);
    if (answer() != 42)
        stop();
}
