// CCCC_FLAGS: --std=c23 -Wattributes
// CCCC_EXPECT_STDERR: 'aligned' attribute ignored after the closing brace
// CCCC_EXPECT_STDERR: 'packed' attribute ignored after the closing brace
struct a {
    int x;
} [[gnu::aligned(16)]];

struct p {
    char c;
    int  x;
} [[gnu::packed]];

int main(void) {
    return sizeof(struct a) == 4 && sizeof(struct p) == 8 ? 42 : 1;
}
