// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: operands of <=> at file scope must be constant

static int a = 1;
static int b = a <=> 2;
int main(void) { return 42; }
