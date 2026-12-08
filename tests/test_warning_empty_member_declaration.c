// CCCC_EXPECT_STDERR: warning: declaration does not declare anything
struct W {
    struct never_defined;
    int x;
};
int main(void) {
    return sizeof(struct W) == sizeof(int) ? 42 : 1;
}
