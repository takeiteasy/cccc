// CCCC_EXPECT_STDERR: warning: declaration does not declare anything
// CCCC_EXPECT_STDERR: warning: typedef requires a name
// CCCC_EXPECT_STDERR: warning: 'static' ignored on this declaration
// CCCC_EXPECT_STDERR: warning: 'const' ignored on this declaration
int;
typedef long;
static struct S {
    int a;
};
const enum E { A };

struct W {
    void;
    enum F { B };
    int x;
};

int main(void) {
    return sizeof(struct W) == sizeof(int) ? 42 : 1;
}
