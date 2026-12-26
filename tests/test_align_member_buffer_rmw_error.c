// CCCC_NATIVE_SKIP: VM-only safety check
// EXPECT_RUNTIME_ERROR CCCC_FLAGS: --safety=alignment
struct S { long l; char rows[2][16]; };
static struct S g;
int main(void) { struct S *q = &g; *(int *)(q->rows[1] + 1) += 1; return 42; }
