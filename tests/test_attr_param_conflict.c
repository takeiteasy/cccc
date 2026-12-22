// EXPECT_COMPILE_ERROR: parameter attribute 'len' conflicts with an earlier declaration of 'f'
#pragma cccc comptime include <cccc/reflection.h>

[[cccc::comptime(attribute("len"))]] void len_attr(AttrTarget *t, Node *n) {
}

void f(int *p @len(a), int a, int b);
void f(int *p @len(b), int a, int b);

int main(void) {
    return 42;
}
