// CCCC_FLAGS: -ffreestanding -lm
// CCCC_NATIVE_SKIP: the host linker supplies library functions
// -lm gives back the math functions the program declares.
extern double cbrt(double);

int main(void) {
    return (int)cbrt(27.0) == 3 ? 42 : 1;
}
