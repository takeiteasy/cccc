// The C23 "0b" prefix of the wcstol family and of strtoimax/wcstoimax gives the
// same result in the VM and under -c=native, including the end pointer.
#include <inttypes.h>
#include <stdlib.h>
#include <wchar.h>

int main(void) {
    wchar_t *end;
    if (wcstol(L"0b1010xyz", &end, 0) != 10 || *end != L'x')
        return 1;
    if (wcstoll(L"-0B101", &end, 2) != -5 || *end != L'\0')
        return 2;
    if (wcstoul(L"  0b11", &end, 0) != 3 || *end != L'\0')
        return 3;
    if (wcstoull(L"0b111", NULL, 2) != 7)
        return 4;
    if (wcstol(L"0b", &end, 0) != 0 || *end != L'b')
        return 5;
    if (wcstol(L"0x1f", NULL, 0) != 31 || wcstol(L"12", NULL, 10) != 12)
        return 6;
    if (wcstoimax(L"0b110", &end, 0) != 6 || wcstoumax(L"0b110", NULL, 2) != 6)
        return 7;
    char *cend;
    if (strtoimax("0b101z", &cend, 0) != 5 || *cend != 'z' ||
        strtoumax("0B11", NULL, 0) != 3)
        return 8;
    intmax_t (*fn)(const wchar_t *, wchar_t **, int) = wcstoimax;
    if (fn(L"0b100", &end, 0) != 4)
        return 9;
    return 42;
}
