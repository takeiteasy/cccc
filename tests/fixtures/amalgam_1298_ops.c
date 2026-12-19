// Fixture for tests/test_serialize_included_c_amalgam_1298.c.
//
// Deliberately a plain, external-linkage (non-static) function -- mirrors
// src/core/vm.c's own `#include "ops.c"` amalgamation shape, where every one of
// ops.c's functions is ordinary external linkage. fix only covered a
// `static` function reached the same way (tests/fixtures/
// header_static_skip_999.h); this fixture is what proves fix
// extends it to external linkage without regressing anything didn't
// already cover.
int amalgam_1298_add(int x) {
    return x + 1;
}
