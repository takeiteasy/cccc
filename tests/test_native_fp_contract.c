// `a*b+c` is two rounded operations under the VM and -c=native alike.
int main(void) {
    volatile double a = 0.1, b = 10.0, c = -1.0;
    double          x = a, y = b, z = c;
    return x * y + z == 0.0 ? 42 : 1;
}
