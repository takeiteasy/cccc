// CCCC_EXPECT_STDERR: discards 'const' qualifier.*\[-Wdiscarded-qualifiers\]
int main(void) {
    const int  arr[2][3] = {{0}};
    const int (*cp)[3]   = arr;
    int       (*p)[3]    = cp;
    (void)p;
    return 42;
}
