// A mark on a function written in a struct runs once.
#include <cccc/methods.h>
#include <cccc/operators.h>
#include <cccc/reflection.h>
#include <cccc/testing.h>

@comptime int runs[16];
@comptime int early_runs[16];

@comptime(attribute("tally")) void tally(AttrTarget *target, Node *slot) {
    runs[NodeIntValue(slot)]++;
}

@comptime(attribute("early_tally"), before_body) void
early_tally(AttrTarget *target, Node *slot) {
    early_runs[NodeIntValue(slot)]++;
}

// Defines a function of the mark's name for it, so a second run fails.
@comptime(attribute("make"), tokens) void make(AttrTarget *target) {
    TokCursor *c  = TokOpen(AttrTargetTokens(target));
    Obj       *fn = MakeFunction(TokText(TokExpectIdent(c)), GetType("int"));
    PublishNode(fn);
    WithFn(fn) {
        FnSetBody(fn, Quote("return 42;"));
    }
}

@comptime(attribute("answer")) void answer(AttrTarget *target) {
    WithFn(AttrTargetObj(target)) {
        FnSetBody(AttrTargetObj(target), Quote("return 42;"));
    }
}

@comptime Node *has_tally(Node *fn) {
    return MakeIntLiteral(FnHasAttr(NodeVarObj(fn), "tally"));
}

@comptime void see_above(void) {
    GetType("Above");
}
see_above();

typedef struct Above {
    int a;
    @tally(0) @early_tally(0) int body(Above *self) {
        return self->a + self->bare();
    }
    @tally(1) @early_tally(1) int bare(Above *self);
} Above;

int Above_bare(Above *self) {
    return 1;
}

typedef struct Below {
    int a;
    @tally(2) @early_tally(2) int body(Below *self) { return self->a; }
    @tally(3) @early_tally(3) int bare(Below *self);
    @tally(4) static int make_one(void) { return 1; }
    @tally(5) inline int small(const Below *self) { return self->a; }
    @tally(6) Below operator+(Below x, Below y) { return (Below){x.a + y.a}; }
} Below;

int Below_bare(Below *self) {
    return 2;
}

@comptime void see_below(void) {
    GetType("Below");
}
see_below();

typedef union Either {
    int   i;
    float f;
    @tally(7) int get(Either *self) { return self->i; }
} Either;

struct First {
    int x;
    @tally(8) int get(struct First *self) { return self->x; }
};

struct Pair {
    struct Inner {
        int y;
        @tally(9) int get(struct Inner *self) { return self->y; }
    } inner;
    @tally(10) int get(struct Pair *self) { return self->inner.get(); }
};

// The early parse fails, because Later is not declared yet.
@comptime void see_late(void) {
    GetType("Late");
}
see_late();

typedef struct Later {
    int z;
} Later;

typedef struct Late {
    int a;
    @tally(13) @early_tally(13) int get(Late *self, Later l) {
        return self->a + l.z;
    }
} Late;

// Written on both by hand, so it runs for each.
typedef struct Twice {
    int a;
    @tally(11) int get(Twice *self);
} Twice;

@tally(11) int Twice_get(Twice *self) {
    return self->a;
}

typedef struct Made {
    int a;
    @make(made_by_body) int get(Made *self) { return self->a; }
    @make(made_by_bare) int bare(Made *self);
    int use(Made *self) { return made_by_bare(); }
    @answer int replaced(Made *self) { return 1; }
} Made;

int Made_bare(Made *self) {
    return 0;
}

// A caller above the body sees the mark.
typedef struct Seen {
    int a;
    int caller(Seen *self) { return has_tally(Seen_marked); }
    @tally(12) int marked(Seen *self) { return 1; }
} Seen;

@comptime Node *ran(Node *slot) {
    int i = NodeIntValue(slot);
    return MakeIntLiteral(runs[i] * 10 + early_runs[i]);
}

@test void once_with_gettype(void) {
    AssertEq(ran(0), 11);
    AssertEq(ran(1), 11);
    AssertEq(ran(2), 11);
    AssertEq(ran(3), 11);
    Above a = {4};
    AssertEq(a.body(), 5);
}

@test void failed_early_parse(void) {
    AssertEq(ran(13), 11);
    Late l = {1};
    AssertEq(l.get((Later){2}), 3);
}

@test void every_kind_of_function(void) {
    AssertEq(ran(4), 10);
    AssertEq(ran(5), 10);
    AssertEq(ran(6), 10);
    AssertEq(ran(7), 10);
    AssertEq(ran(8), 10);
    AssertEq(ran(9), 10);
    AssertEq(ran(10), 10);
    Below b = {3}, sum = b + b;
    AssertEq(sum.small() + Below.make_one(), 7);
}

@test void written_twice(void) {
    AssertEq(ran(11), 20);
}

@test void generated_functions(void) {
    Made m = {1};
    AssertEq(made_by_body(), 42);
    AssertEq(m.use(), 42);
    AssertEq(m.replaced(), 42);
}

@test void mark_seen_above_the_body(void) {
    Seen s = {1};
    AssertEq(s.caller(), 1);
    AssertEq(ran(12), 10);
}
