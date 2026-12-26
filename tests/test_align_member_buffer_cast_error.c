// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=alignment
// A byte buffer in a struct says nothing about an int read out of it.
struct S { long l; char buf[16]; };
static struct S g;
int main(void) { struct S *q = &g; return *(int *)(q->buf + 1) ? 1 : 42; }
