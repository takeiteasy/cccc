// CCCC_FLAGS: tests/fixtures/header_static_two_b.c
// Two inputs include different headers that define the same static object and
// static function; each input sees its own.
#include "fixtures/header_static_two_a.h"

int header_static_two_other(void);

int main(void) {
    h = 10;
    bool ok = get_h() == 10 && header_static_two_other() == 40 && h == 10;
    return ok ? 42 : 1;
}
