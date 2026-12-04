// A weak symbol nothing defines has a null address.
// Apple's linker wants weak_import for this, so there is no native run on macOS.
// CCCC_NATIVE_SKIP: the host linker decides what a missing weak symbol is
extern int missing(void) __attribute__((weak));
extern int gone __attribute__((weak));

int (*missing_pointer)(void) = missing;
int *gone_address = &gone;

int main(void) {
    if (missing || &gone || missing_pointer || gone_address)
        return 1;
    if (missing != 0)
        return 2;
    return 42;
}
