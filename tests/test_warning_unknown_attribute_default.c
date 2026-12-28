// CCCC_EXPECT_STDERR: test_warning_unknown_attribute_default.c:7:.*cold
// CCCC_EXPECT_STDERR: 'cold' is not a standard attribute; write \[\[gnu::cold\]\] \[-Wunknown-attributes\]
// CCCC_EXPECT_STDERR: test_warning_unknown_attribute_default.c:9:.*packed
// CCCC_EXPECT_STDERR: 'packed' ignored: it applies to a member or to the definition .* \[-Wunknown-attributes\]
// A known name where it has no effect warns by default.
struct P { int x; };
[[cold]] static int f(void) { return 40; }

@packed struct P p = {2};

int main(void) {
    return f() + p.x;
}
