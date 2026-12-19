// The second input of test_reader_inputs.c.

#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(reader("here"))]]
Token *here(const char *text, Reader *r) {
    return `1`;
}

int from_other_input(void) {
    return here``;
}
