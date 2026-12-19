// CCCC_FLAGS: --std=c23
// CCCC_EXPECT_STDERR: 'cleanup' attribute ignored
// CCCC_EXPECT_STDERR: 'aligned' attribute ignored on a type
void release(int *p) {
    (void)p;
}

static int s [[gnu::cleanup(release)]];
extern int e [[gnu::cleanup(release)]];
int (*fp)(void) [[gnu::aligned(16)]];

int main(void) {
    return 42;
}
