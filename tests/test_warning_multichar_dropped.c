// CCCC_FLAGS: -Wmultichar -Werror
#if 0
int a = 'ab';
#endif
#define UNUSED 'ab'
#define DROP(x) 0
#define STR(x) #x

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmultichar"
static int ignored = 'ab';
#pragma GCC diagnostic pop

int main(void) {
    const char *s = STR('ab');
    return ignored && s[0] == '\'' ? DROP('ab') + 42 : 1;
}
