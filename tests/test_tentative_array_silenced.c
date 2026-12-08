// CCCC_FLAGS: -Wno-tentative-definition-array
// CCCC_REJECT_STDERR: assumed to have one element

int a[];

int main(void) {
    a[0] = 42;
    return a[0];
}
