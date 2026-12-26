// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=alignment
// A struct that is not packed keeps its alignment.
struct S { int i; };
int main(void) { char b[16] = {0}; struct S *s = (struct S *)(b + 1); return s->i ? 1 : 42; }
