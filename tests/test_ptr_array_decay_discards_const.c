// CCCC_EXPECT_STDERR: discards 'const' qualifier.*\[-Wdiscarded-qualifiers\]
static void take(int *p) { (void)p; }

int main(void) {
    const int c[2] = {0};
    take(c);
    return 42;
}
