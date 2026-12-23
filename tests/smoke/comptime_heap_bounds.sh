# A comptime library call or struct copy stays inside its heap block.
. "$(dirname "$0")/lib.sh"

# program BODY: a comptime function g() holding BODY, returning 42.
program() {
    cat >p.c <<C
#include <cccc/reflection.h>
#pragma cccc comptime begin
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <wchar.h>
#include <stdarg.h>
struct Big { char c[64]; };
void put(char *d, const char *f, ...) {
    va_list ap;
    va_start(ap, f);
    vsprintf(d, f, ap);
    va_end(ap);
}
int g(void) { $1 return 42; }
Node *h(void) { return MakeIntLiteral(g()); }
#pragma cccc comptime end
int main(void) { return h(); }
C
}

# refused MESSAGE BODY
refused() {
    program "$2"
    expect_fail "$CCCC" run p.c
    cat out.txt err.txt | grep -q "$1" || {
        cat out.txt err.txt >&2
        fail "no '$1' for: $2"
    }
}
allowed() {
    program "$1"
    "$CCCC" run p.c >out.txt 2>err.txt
    [ $? -eq 42 ] || {
        cat out.txt err.txt >&2
        fail "refused: $1"
    }
}

past='runs past a 4-byte heap block'
four='char *p = malloc(4);'
refused "$past" "$four char s[64] = {0}; memcpy(p, s, 32);"
refused "$past" "$four char s[64]; memcpy(s, p, 32);"
refused "$past" "$four memset(p, 0, 8);"
refused "$past" "$four strcpy(p, \"0123456789012345\");"
refused "$past" "$four strncpy(p, \"ab\", 32);"
refused "$past" "$four strcpy(p, \"ab\"); strcat(p, \"0123456789\");"
refused "$past" "$four snprintf(p, 32, \"hi\");"
refused "$past" "$four sprintf(p, \"0123456789012345\");"
refused "$past" "$four sprintf(p, \"%d-%.1f-%s\", 12, 2.5, \"xy\");"
refused "$past" 'wchar_t *p = malloc(4); wcscpy(p, L"abc");'
refused 'runs past a 8-byte heap block' \
    'wchar_t *p = malloc(8); wcscpy(p, L"a"); wcscat(p, L"bcd");'
refused "$past" 'char *p = malloc(4);
    put(p, "%d-%.1f", 12, 2.5);'
refused 'call to .strcpy. argument 1: .* no NUL' \
    'char *s = malloc(4); memset(s, 65, 4); char d[64]; strcpy(d, s);'
refused 'call to .strcpy. argument 1: .* no NUL' \
    'char *s = malloc(4); memset(s, 65, 4); char *d = malloc(64); strcpy(d, s);'
refused "$past" "$four sscanf(\"0123456789\", \"%9s\", p);"
refused "$past" "$four memcpy(p, \"abcd\", 4); memchr(p, 'z', 32);"
refused "$past" "$four struct Big b = {0}; struct Big *q = (void *)p; *q = b;"
refused "$past" 'char *p = __builtin_alloca(4); memset(p, 0, 32);'
refused "$past" 'int n = 4; char p[n]; memset(p, 0, 32);'
refused "$past" 'char *p = malloc(64); p = realloc(p, 4); memset(p, 0, 64);'
refused 'runs past a 8-byte heap block' \
    'char *p = malloc(8); memset(p + 4, 0, 8);'
refused 'no NUL in its 16-byte heap block' \
    'char *p = malloc(16); memset(p, 65, 16); if (strlen(p)) return 1;'
refused 'no NUL in its' \
    'wchar_t *p = malloc(16); wmemset(p, 65, 16 / sizeof *p);
     if (wcslen(p)) return 1;'
refused 'not in a live heap block' \
    'char *p = malloc(8); free(p); memset(p, 0, 8);'

allowed 'char *p = malloc(4); p = realloc(p, 64); memset(p, 0, 64);'
allowed 'char *p = malloc(16); memset(p + 16, 0, 0);'
allowed "$four strcpy(p, \"ab\"); if (strncmp(p, \"abcdef\", 32) == 0) return 1;"
allowed "$four strcpy(p, \"ab\"); if (!memchr(p, 'a', 100)) return 1;"
allowed "$four strcpy(p, \"ab\"); char d[2]; memccpy(d, p, 'a', 100);"
allowed 'char *p = strdup("abc"); memset(p, 0, 4);'
allowed "$four snprintf(p, 4, \"%.32s\", \"abcdefgh\");"
allowed "$four sprintf(p, \"%d\", 123);"
allowed 'wchar_t *p = malloc(16); wcscpy(p, L"a"); wcscat(p, L"bc");'
two='char *p = malloc(2); strcpy(p, "a"); wchar_t w; mbstate_t st = {0};'
allowed "$two if (mbtowc(&w, p, 4) != 1 || mblen(p, 16) != 1) return 1;"
allowed "$two if (mbrtowc(&w, p, 16, &st) != 1) return 1;
    if (mbrlen(p, 16, &st) != 1) return 2;"
allowed "$four sprintf(p, \"%.1f\", 2.5); if (strcmp(p, \"2.5\")) return 1;"
allowed "$four sprintf(p, \"%*d\", 3, 7); if (strcmp(p, \"  7\")) return 1;"
allowed 'char *p = malloc(7); put(p, "%d-%.1f", 12, 2.5);
    if (strcmp(p, "12-2.5")) return 1;'
# The length is that of the formatter that writes, which differs by platform.
for args in '"%p", (void *)0' '"%p", (void *)text' '"%'\''d", 1234567'; do
    size="char text[64]; int n = sprintf(text, $args); char out[64];
    strcpy(out, text);"
    allowed "$size char *p = malloc(n + 1); sprintf(p, $args);"
    refused 'runs past a [0-9]*-byte heap block' \
        "$size char *p = malloc(n); sprintf(p, $args);"
done
allowed 'struct Big b = {0}; struct Big *q = malloc(sizeof *q); *q = b;'
exit 0
