// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=alignment
// A pointer to a packed member has the type of an aligned one.
struct [[gnu::packed]] P { char c; int i; };
int main(void) { struct P p = {0}; int *ip = &p.i; return *ip ? 1 : 42; }
