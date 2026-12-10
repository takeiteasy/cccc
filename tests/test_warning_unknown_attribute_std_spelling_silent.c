// CCCC_FLAGS: -Wno-attributes
// CCCC_REJECT_STDERR: unknown attribute
// -Wno-attributes silences an unscoped unknown name.
int x [[no_such_handler]];

int main(void) {
    return 42;
}
