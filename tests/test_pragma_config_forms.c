// CCCC_NATIVE_SKIP: #pragma cccc config safety checks are VM-only
// Every accepted form of #pragma cccc config(...): a level, a bare detector,
// `= true/false/1/0`, a hyphenated name spelled with `_`, and the `pointers`
// group.
#pragma cccc config(safety = 1)
#pragma cccc config(uaf, bounds = true, stack_canaries = 0, pointers)
#pragma cccc config(leaks = false, safety = 0)

int main(void) {
    return 42;
}
