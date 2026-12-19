// CCCC_EXPECT_STDERR: warning: declaration does not declare anything
typedef struct {
    int a;
} BT;
struct Tg {
    int g;
};

struct W {
    BT;
    struct Tg;
    struct In {
        int i;
    };
    int x;
};

int main(void) {
    return sizeof(struct W) == sizeof(int) ? 42 : 1;
}
