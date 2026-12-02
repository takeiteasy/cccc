// CCCC_REJECT_STDERR: unknown attribute
// An unscoped unknown name is not reported by default.
int x [[no_such_handler]];

int main(void) {
    return 42;
}
