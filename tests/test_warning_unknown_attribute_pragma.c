// CCCC_REJECT_STDERR: warning
#pragma cccc diagnostic push
#pragma cccc diagnostic ignored "-Wunknown-attributes"
[[cold]] int x;
#pragma cccc diagnostic pop

int main(void) {
    return 42;
}
