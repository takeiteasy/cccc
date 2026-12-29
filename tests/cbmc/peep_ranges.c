// The peephole pass's range facts never claim more than is true.
#include "codegen_peep.c"
#include "reference.h"

static bool holds(int fact, long long v) {
    switch (fact) {
        case X_SX1:
            return v == ref_convert(8, false, v);
        case X_SX2:
            return v == ref_convert(16, false, v);
        case X_SX4:
            return v == ref_convert(32, false, v);
        case X_ZX1:
            return v == ref_convert(8, true, v);
        case X_ZX2:
            return v == ref_convert(16, true, v);
        case X_ZX4:
            return v == ref_convert(32, true, v);
    }
    return false;
}

static const int FACTS[] = {X_SX1, X_SX2, X_SX4, X_ZX1, X_ZX2, X_ZX4};

int main(void) {
    long long lo = nondet_ll(), hi = nondet_ll(), v = nondet_ll();
    if (lo <= v && v <= hi) {
        int facts = ext_of_range(lo, hi);
        for (int i = 0; i < 6; i++)
            __CPROVER_assert(!(facts & FACTS[i]) || holds(FACTS[i], v),
                             "ext_of_range claims only what every value has");
        if (lo == hi)
            for (int i = 0; i < 6; i++)
                __CPROVER_assert((facts & FACTS[i]) || !holds(FACTS[i], v),
                                 "ext_of_range finds all facts of one value");
    }

    int  facts = nondet_int();
    bool all   = true;
    for (int i = 0; i < 6; i++)
        all = all && (!(facts & FACTS[i]) || holds(FACTS[i], v));
    range_of_ext(facts, &lo, &hi);
    __CPROVER_assert(!all || (lo <= v && v <= hi),
                     "range_of_ext holds every value with the facts");

    __CPROVER_assert(widen_down(v) <= v, "widen_down goes down");
    __CPROVER_assert(widen_up(v) >= v, "widen_up goes up");
    __CPROVER_assert(widen_down(widen_down(v)) == widen_down(v) &&
                         widen_up(widen_up(v)) == widen_up(v),
                     "widening again changes nothing");
}
