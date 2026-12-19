// The pragmas that keep their place are accepted in a run and when lowered.
#pragma STDC FENV_ACCESS ON
int sum(int n) {
    int s = 0;
#pragma GCC unroll 4
    for (int i = 0; i < n; i++) s += i;
    return s;
}
int main(void) { return sum(9) + 6; }
