// Fixture for tests/test_serialize_shared_header_unrelated_define.c
//. A plain, non-IMPLEMENTATION-style shared header -- no macro
// configures it, unlike fixtures/vendored_multi_tu_include_lib.h/vendored_single_header_lib.h.
// #include'd identically by two TUs so push_emit_directive's
// identical-text dedup fires on it.
#ifndef PLAIN_CONFIG_1305_H
#define PLAIN_CONFIG_1305_H

#define CFG_1305_VAL 5

int cfg_1305_helper(int x);

#endif // PLAIN_CONFIG_1305_H
