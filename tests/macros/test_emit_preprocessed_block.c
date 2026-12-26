// CCCC_FLAGS: --emit=preprocessed
// CCCC_EXPECT_STDOUT: int emitted;
// CCCC_REJECT_STDOUT: __builtin_emit
#pragma cccc emit begin
#define UNSEEN 1
int emitted;
#pragma cccc emit end

int main(void) {
    return 42;
}
