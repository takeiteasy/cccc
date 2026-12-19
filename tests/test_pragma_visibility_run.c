// A visibility region runs the same in the VM and under -c=native.
void f(void);
#pragma GCC visibility push(hidden)
int hidden_value = 40;
extern int later_value;
void g(void) {
    hidden_value += later_value;
}
#pragma GCC visibility pop
int later_value = 2;
void f(void) {
    g();
}
int main(void) {
    f();
    return hidden_value;
}
