// CCCC_FLAGS: tests/fixtures/header_static_per_input_b.c
// Each input has its own copy of a header's static objects, of the header's
// static functions that use them, and of those functions' static locals.
#include "fixtures/header_static_per_input.h"

int header_static_per_input_other(int *oh, int *ot, int *ob, int *oc);

int main(void) {
    h = 4;
    t = 5;
    bump();
    bump();
    counter();
    counter();
    int oh, ot, ob, oc;
    int p = header_static_per_input_other(&oh, &ot, &ob, &oc);
    bool ok = h == 4 && t == 5 && n == 2 && bump() == 3 && counter() == 3 &&
              oh == 1 && ot == 1 && ob == 1 && oc == 1 && p == 2 &&
              pure(1) == 2;
    return ok ? 42 : 1;
}
