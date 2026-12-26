// CCCC_FLAGS: --emit=lowered -o /dev/stdout
// CCCC_EXPECT_STDOUT: #ifdef NOWHERE.#error not reached.#endif.int first = 1;
// CCCC_EXPECT_STDOUT: enum in_body \{.#ifdef NOWHERE.GONE,.#endif.KEPT.\};
// CCCC_EXPECT_STDOUT: #define LAST 1
// Lines and directives of an emit block come out in the order written.
#pragma cccc emit begin
#ifdef NOWHERE
#error not reached
#endif
int first = 1;
enum in_body {
#ifdef NOWHERE
    GONE,
#endif
    KEPT
};
#define LAST 1
#pragma cccc emit end

int main(void) {
    return 42;
}
