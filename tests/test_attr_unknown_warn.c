// An unknown unscoped or foreign-namespace attribute is a warning, as C23
// requires.
// CCCC_FLAGS: -Wattributes
// CCCC_EXPECT_STDERR: 2 warnings generated

#if __has_attribute(bogus) || __has_attribute(vector_size) ||                  \
    __has_attribute(may_alias) || __has_attribute(nothrow)
#error an unmodelled attribute is reported as recognized
#endif

[[bogus_a]] int a;
[[foo::bogus_b]] int b;

int main(void) {
    return 42 + a + b;
}
