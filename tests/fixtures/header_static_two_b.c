#include "header_static_two_b.h"

int header_static_two_other(void) {
    h = 20;
    return get_h() + h;
}
