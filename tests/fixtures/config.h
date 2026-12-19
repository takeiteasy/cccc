// Fixture for tests/test_serialize_spelling_dedup_unrelated_define.c
//. A plain, non-IMPLEMENTATION-style shared header -- like
// fixtures/plain_config_shared_header.h, but #include'd with TWO DIFFERENT
// spellings by its two TUs, routing through cc_serialize_program()'s own
// canonical-path dedup (serialize_program.c) rather than
// push_emit_directive's identical-text dedup (own route).
#ifndef CONFIG_1306_H
#define CONFIG_1306_H

#define CFG_1306_VAL 5

int cfg_1306_helper(int x);

#endif // CONFIG_1306_H
