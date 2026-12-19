// CCCC_FLAGS: --emit=expanded
// CCCC_EXPECT_STDOUT: _Decimal32 d32;
// CCCC_EXPECT_STDOUT: _Decimal64 g64 = 1\.5dd;
// CCCC_EXPECT_STDOUT: d32 = \(_Decimal32\)2\.5df;
// CCCC_EXPECT_STDOUT: \(_Decimal64\)g64 \+ \(_Decimal64\)3\.25dd
// _Decimal literals and arithmetic are lowered as written, not folded: a
// global initializer is printed as its expression and no value is computed.
_Decimal64 g64 = 1.5dd;

int main(void) {
    _Decimal32 d32;
    d32            = 2.5df;
    _Decimal64 sum = g64 + 3.25dd;
    return sizeof(d32) + sizeof(sum) == 12 ? 42 : 1;
}
