#define STR(x) #x
int main(void) {
    const char *s = STR(ÿ);
    return s[0] == '\xff' && !s[1] ? 42 : 1;
}
