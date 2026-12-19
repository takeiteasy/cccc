// CCCC_FLAGS: -Wno-multichar
#if 'ab' != 0x6162
#error wrong value
#endif
#if 0
int dropped = u'ab';
#endif
int main(void) {
    return 42;
}
