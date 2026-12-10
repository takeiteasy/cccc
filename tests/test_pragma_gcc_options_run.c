// The option pragmas are accepted in a run and when lowered.
#pragma GCC push_options
#pragma GCC optimize("O0")
int f(void) { return 40; }
#pragma GCC pop_options
__attribute__((optimize("O1"))) int g(void) { return 2; }
int main(void) { return f() + g(); }
