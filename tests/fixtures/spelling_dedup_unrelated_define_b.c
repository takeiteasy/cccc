// TU B for tests/test_serialize_spelling_dedup_unrelated_define.c
//. Includes config.h under a DIFFERENT spelling ("config.h",
// relative to this file's own directory) than the test file (TU A,
// command-line input 0) uses ("fixtures/config.h", relative to
// tests/) -- both resolve to the same on-disk file, routing the dedup
// through cc_serialize_program's own canonical-path mechanism
// rather than push_emit_directive's identical-text dedup (own
// route, tests/test_serialize_shared_header_unrelated_define.c).
#include "config.h"

int cfg_1306_helper(int x) {
    return x;
}

int spelling_dedup_1306_call_a(void);

int main(void) {
    return spelling_dedup_1306_call_a() + 34;
}
