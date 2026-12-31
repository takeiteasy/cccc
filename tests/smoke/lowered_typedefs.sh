# Lowered output declares each typedef that generated code uses, once.
. "$(dirname "$0")/lib.sh"

gcc=$(find_family gcc gcc-16 gcc-15 gcc-14 gcc-13 gcc /opt/homebrew/bin/gcc-16) &&
    hosts="$(real_cc) $gcc" || hosts=$(real_cc)
main='int main(void) { return helper(41); }'

# check NAME TYPES BODY [PARAM] [RETURN]: helper(a) gets BODY. TYPES go in the
# main file, then in a header with a cccc mark, which lowered output does not
# include.
check() {
    mkdir "$1"
    (
        cd "$1" || exit 1
        cat >gen.h <<EOS
#include <cccc/reflection.h>
[[cccc::comptime]] void gen(void) {
    Obj *fn = MakeFunction("helper", GetType("${5:-int}"));
    FnAddParam(fn, "a", GetType("${4:-int}"));
    WithFn(fn) { FnSetBody(fn, Quote("$3", MakeParamRef(fn, "a"))); }
    PublishNode(fn);
}
EOS
        { echo "$2"; printf '#include "gen.h"\ngen();\n%s\n' "$main"; } >main.c
        cat >marked.h <<EOS
#pragma once
#include <cccc/ownership.h>
$2
typedef struct Marked { int *p @owned; } Marked;
EOS
        printf '#include "marked.h"\n#include "gen.h"\ngen();\n%s\n' "$main" >header.c
        for form in main header; do
            expect_exit 42 "$CCCC" run $form.c
            expect_exit 0 "$CCCC" --emit=lowered -o lowered.c $form.c
            [ -z "$(grep '^typedef.*;$' lowered.c | sort | uniq -d)" ] ||
                fail "$1: a typedef is printed twice"
            echo "$main" >>lowered.c
            for cc in $hosts; do
                expect_exit 0 "$cc" -w lowered.c -o lowered
                expect_exit 42 ./lowered
            done
        done
    ) || exit 1
}

check number 'typedef unsigned Num;' '{ Num n = $1; return (int)n + 1; }'
check signature 'typedef unsigned Num; typedef int Out;' 'return (int)$1 + 1;' Num Out
check chain 'typedef short Base; typedef Base Mid; typedef Mid Num;' \
    'return (Num)$1 + 1;'
check pointer 'typedef int I; typedef I *Ip; typedef I Pair[2];' \
    '{ Pair v = {$1, 1}; Ip p = v; return p[0] + p[1]; }'
check member 'typedef unsigned Num; struct S { Num n; struct S *next; };' \
    '{ struct S s = {$1 + 1}; return (int)s.n; }'
check callback 'typedef long L; typedef L Fn(L); typedef Fn *Cb;' \
    '{ Cb f = 0; return $1 + (f == 0); }'
check vector 'typedef int V4 __attribute__((vector_size(16)));' \
    '{ V4 v = {$1, 1}; return v[0] + v[1]; }'
check aligned 'typedef int Al __attribute__((aligned(32)));' \
    '{ Al v = $1; return v + 1 + (int)((unsigned long)&v % 32); }'
check two_names 'typedef struct { int x; } T, U; typedef T W;' \
    '{ W w = {$1}; U u = {1}; T t = {0}; return w.x + u.x + t.x; }'
check two_aligned \
    'typedef struct { int x; } T, U __attribute__((aligned(16))); typedef U W;' \
    '{ W w = {$1 + 1}; return w.x; }'
check const_body 'typedef const struct { int x; } T; typedef T U;' \
    '{ U u = {$1 + 1}; return u.x; }'
check enum_name 'typedef enum { ONE = 1 } E; typedef E F;' \
    '{ F f = ONE; return $1 + f; }'
check enum_base 'typedef unsigned char U8; enum E : U8 { ONE = 1 };' \
    '{ enum E e = ONE; return $1 + e; }'
check opaque 'typedef struct O O;' '{ O *o = 0; return $1 + (o == 0); }'
check local 'typedef int Num;' \
    '{ typedef unsigned Num; typedef struct { Num n; } S; S s = {$1}; return (int)s.n + 1; }'
check included '#include <stdint.h>
typedef uint8_t Byte;' '{ Byte b = 1; uint32_t n = $1; return (int)(n + b); }'
check block '#pragma cccc emit begin
typedef int In;
#pragma cccc emit end
typedef In Out;' '{ Out o = 1; return $1 + o; }'

# Types from standard headers agree with the host's own.
cat >std.h <<'EOS'
#pragma once
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/types.h>
#include <time.h>
#include <wchar.h>
EOS
cat >log.h <<'EOS'
#pragma once
#include "std.h"
#include <cccc/derive/equality.h>
@equals typedef struct {
    int64_t   a;
    uintmax_t b;
    size_t    c;
    ptrdiff_t d;
    wchar_t   e;
    off_t     f;
    time_t    g;
    FILE     *h;
    fpos_t   *i;
    pthread_t *j;
} Log;
EOS
use='int main(void) { Log a = {1}, b = {1}; return Log_equals(&a, &b) ? 42 : 1; }'
printf '#include "log.h"\n%s\n' "$use" >std.c
expect_exit 0 "$CCCC" --emit=lowered -o std_lowered.c std.c
printf '#include "std.h"\n%s\n' "$use" >>std_lowered.c
for cc in $hosts; do
    expect_exit 0 "$cc" -w std_lowered.c -o std
    expect_exit 42 ./std
done

echo 'typedef unsigned Unused; typedef int Num;' >unused.c
cat number/gen.h >>unused.c
printf 'gen();\n%s\n' "$main" >>unused.c
expect_exit 0 "$CCCC" --emit=lowered -o lowered.c unused.c
! grep -q Unused lowered.c || fail "an unused typedef was printed"
exit 0
