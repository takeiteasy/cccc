// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: not a compile-time constant
// A _BitInt wider than 128 bits is never folded: an integer constant
// expression that needs one is an error.
_Static_assert((_BitInt(256))1 << 200 != 0, "needs a 256-bit value");
int main(void) {
    return 42;
}
