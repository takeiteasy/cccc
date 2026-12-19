// CCCC_FLAGS: --std=c17
// Below C23 alignas and alignof are ordinary identifiers.
int alignof(int x) { return x + 1; }
int alignas = 41;

int main(void) {
    return alignof(alignas);
}
