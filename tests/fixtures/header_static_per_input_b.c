#include "header_static_per_input.h"

int header_static_per_input_other(int *oh, int *ot, int *ob, int *oc) {
    h   = 1;
    t   = 1;
    *oh = h;
    *ot = t;
    *ob = bump();
    *oc = counter();
    return pure(1);
}
