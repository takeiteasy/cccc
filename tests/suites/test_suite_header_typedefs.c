// CCCC_FLAGS: -Itests --testing
// Suite: typedefs of tagless structs, unions and enums a header defines.

#include <cccc/testing.h>
#include <stdlib.h>
#include "fixtures/header_types.h"

typedef div_t              Div;
typedef Div                DivAgain;
typedef const div_t        ConstDiv;
typedef volatile div_t     VolatileDiv;
typedef _Atomic(div_t)     AtomicDiv;
typedef typeof(div(1, 1))  TypeofDiv;
typedef ldiv_t             LongDiv;
typedef lldiv_t            LongLongDiv;
typedef div_t              WideDiv __attribute__((aligned(32)));
typedef const WideDiv      ConstWideDiv;
typedef Div                DivPair[2];
typedef Div               *DivPtr;

[[cccc::test]]
void test_alias_is_the_header_type(void) {
    Div         d = div(85, 2);
    DivAgain    a = d;
    ConstDiv    c = a;
    VolatileDiv v = c;
    TypeofDiv   t = v;
    AtomicDiv   m = t;
    div_t       back = m;
    AssertEq(back.quot, 42);
    AssertEq(back.rem, 1);
    AssertEq(_Generic(d, div_t: 1, default: 0), 1);
}

[[cccc::test]]
void test_same_shaped_header_types(void) {
    LongDiv      l  = ldiv(85, 2);
    LongLongDiv  ll = lldiv(87, 2);
    LooksLikeDiv o  = {1, 2};
    AssertEq(l.quot, 42);
    AssertEq(ll.quot, 43);
    AssertEq(o.rem, 2);
}

[[cccc::test]]
void test_alias_with_alignment(void) {
    WideDiv      w = div(85, 2);
    ConstWideDiv c = w;
    w              = c;
    AssertEq(_Alignof(WideDiv), 32);
    AssertEq(_Alignof(ConstWideDiv), 32);
    AssertEq(w.quot, 42);
}

[[cccc::test]]
void test_alias_in_a_function(void) {
    typedef div_t Local;
    Local         l = div(85, 2);
    div_t        *p = &l;
    AssertEq(p->quot, 42);
}

struct Holder {
    Div     d;
    DivPair pair;
    DivPtr  p;
};

static Div twice(Div x) {
    return (Div){x.quot * 2, x.rem * 2};
}

static div_t same(div_t x) {
    return x;
}

Div global_div = {1, 2};

[[cccc::test]]
void test_alias_in_members_and_functions(void) {
    struct Holder h = {div(5, 2), {div(9, 3), {1, 0}}, &global_div};
    div_t (*fp)(div_t) = twice;
    h.p->rem           = same(fp(h.d)).quot;
    AssertEq(global_div.rem, 4);
    AssertEq(h.pair[0].quot + h.pair[1].quot, 4);
}

typedef Pair      MyPair;
typedef PairAgain MyPair2;
typedef Order     MyOrder;
typedef Either    MyEither;
typedef Guarded   MyGuarded;

[[cccc::test]]
void test_alias_of_a_user_header(void) {
    MyPair    p = {40, 2};
    MyPair2   q = p;
    MyOrder   o = SECOND;
    MyEither  e = {.i = 7};
    MyGuarded g = {5};
    Guarded   h = g;
    AssertEq(pair_sum(q), 42);
    AssertEq(o, 4);
    AssertEq(e.i, 7);
    AssertEq(h.g, 5);
}

typedef struct {
    int z;
} Own __attribute__((aligned(16)));
typedef Own OwnAgain;

[[cccc::test]]
void test_const_local_of_an_aligned_struct(void) {
    const Own c = {42};
    OwnAgain  o = c;
    AssertEq(o.z, 42);
    AssertEq(_Alignof(OwnAgain), 16);
}
