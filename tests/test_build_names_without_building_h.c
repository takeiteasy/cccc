// A file that does not include <cccc/building.h> may define functions named
// Build and Executable, two of building.h's macro-wrapped names.

int Build(void) {
    return 1;
}
int Executable(void) {
    return 2;
}

int main(void) {
    return (Build() + Executable() == 3) ? 42 : 1;
}
