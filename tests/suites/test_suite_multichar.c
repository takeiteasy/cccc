// CCCC_FLAGS: --testing -Wno-multichar

#include <cccc/testing.h>
static_assert('ab' == 0x6162);

[[cccc::test]] void bytes_are_big_endian(void) {
    AssertEq('ab', 0x6162);
    AssertEq('abcd', 0x61626364);
    AssertEq('\x41\377', 0x41ff);
    AssertEq('\377a', 0xff61);
    AssertEq('\377\377\377\377', -1);
}

[[cccc::test]] void long_constant_keeps_last_four(void) {
    AssertEq('abcde', 0x62636465);
}

[[cccc::test]] void utf8_counts_as_bytes(void) {
    AssertEq('é', 0xc3a9);
    AssertEq('aé', 0x61c3a9);
    AssertEq('é', 0xc3a9);
}

static_assert('\377' == -1);
#if '\377' != -1
#error "#if reads a char constant as unsigned"
#endif

[[cccc::test]] void one_character_stays_a_char(void) {
    AssertEq('\377', -1);
    AssertEq(L'é', 0xe9);
}
