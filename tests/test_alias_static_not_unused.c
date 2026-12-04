// CCCC_FLAGS: -Wall -Wextra -Werror
static int impl(void) {
    return 42;
}
int aliased(void) __attribute__((alias("impl")));

int main(void) {
    return aliased();
}
