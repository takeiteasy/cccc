#!/bin/sh
# Comptime code sees the macros in force where it is written, in its own file.
. "$(dirname "$0")/lib.sh"

R='#include <cccc/reflection.h>'
BEGIN='#pragma cccc comptime begin'
END='#pragma cccc comptime end'
# fn NAME VALUE: a comptime function returning VALUE.
fn() { printf '[[cccc::comptime]] Node *%s(void) { return MakeIntLiteral(%s); }\n' "$1" "$2"; }
MAIN='int other(void); int main(void) { return fa() * 2 + other(); }'

# pair A B: A.c's K is 20 and B.c's is 2, however they are ordered.
pair() {
    for files in 'a.c b.c' 'b.c a.c'; do
        set -- $files
        expect_exit 42 "$CCCC" run "$@"
    done
}

# Defines at file scope and in a block, and comptime variables.
{ echo "$R"; echo '#define K 20'; fn fa K; echo "$MAIN"; } >a.c
{ echo "$R"; echo '#define K 2'; fn fb K; echo 'int other(void) { return fb(); }'; } >b.c
pair
{ echo "$R"; printf '%s\n#define K 20\n%s\n' "$BEGIN" "$END"; fn fa K; echo "$MAIN"; } >a.c
{ echo "$R"; printf '%s\n#define K 2\n%s\n' "$BEGIN" "$END"; fn fb K; echo 'int other(void) { return fb(); }'; } >b.c
pair
{ echo "$R"; printf '%s\n#define K 20\nint va = K;\n%s\n' "$BEGIN" "$END"; fn fa va; echo "$MAIN"; } >a.c
{ echo "$R"; printf '%s\n#define K "a" "b"\nint vb = sizeof K - 1;\n%s\n' "$BEGIN" "$END"; fn fb vb; echo 'int other(void) { return fb(); }'; } >b.c
pair

# A file's own define, with another file after it on the command line.
{ echo "$R"; echo '#define K 42'; fn fa K; echo 'int main(void) { return fa(); }'; } >a.c
echo 'int unused;' >b.c
pair

# Another file's block define is not in force.
{ echo "$R"; printf '%s\n#define K 20\n%s\n' "$BEGIN" "$END"; fn fa K; echo "$MAIN"; } >a.c
{ echo "$R"; fn fb K; echo 'int other(void) { return fb(); }'; } >b.c
expect_fail "$CCCC" run a.c b.c
grep -q "undefined variable 'K'" err.txt || fail "another file's define: wrong error"

# Within one file a definition counts from where it is written.
{ echo "$R"; echo '#define K 21'; fn fa K; echo '#undef K'; echo '#define K 2'; fn fb K; echo '#undef K'; echo 'int main(void) { return fa() * fb(); }'; } >a.c
expect_exit 42 "$CCCC" run a.c
{ echo "$R"; printf '%s\n#define K 21\n%s\n' "$BEGIN" "$END"; fn fa K; printf '%s\n#undef K\n#define K 2\n%s\n' "$BEGIN" "$END"; fn fb K; echo 'int main(void) { return fa() * fb(); }'; } >a.c
expect_exit 42 "$CCCC" run a.c
# The file defining it again replaces what a block left.
{ echo "$R"; printf '%s\n#define K 1\n%s\n' "$BEGIN" "$END"; fn fa K; echo '#define K 41'; fn fb K; echo 'int main(void) { return fa() + fb(); }'; } >a.c
expect_exit 42 "$CCCC" run a.c
{ echo "$R"; fn fa LATE; echo '#define LATE 42'; echo 'int main(void) { return fa(); }'; } >a.c
expect_fail "$CCCC" run a.c

# A block over a file's define, or two defines in one block, outlives the block.
M='int main(void) { return fa() + 40; }'
{ echo "$R"; echo '#define K 1'; printf '%s\n#undef K\n#define K 2\n%s\n' "$BEGIN" "$END"; fn fa K; echo "$M"; } >a.c
expect_exit 42 "$CCCC" run a.c
{ echo "$R"; printf '%s\n#define K 1\n#define K 2\n%s\n' "$BEGIN" "$END"; fn fa K; echo "$M"; } >a.c
expect_exit 42 "$CCCC" run a.c
# An #undef in the file ends what a block defined.
for after in '#undef K' '#define K 5
#undef K'; do
    { echo "$R"; printf '%s\n#define K 2\n%s\n' "$BEGIN" "$END"; echo "$after"; fn fa K; echo "$M"; } >a.c
    expect_fail "$CCCC" run a.c
    grep -q "undefined variable 'K'" err.txt || fail "#undef after a block: wrong error"
done

# A comptime include changes what the block defined before it.
printf '#undef K\n#define K 42\n' >k.h
for where in inside after; do
    {
        echo "$R"
        printf '%s\n#define K 2\n#include "k.h"\n' "$BEGIN"
        printf '#define J 1\n'
        [ $where = inside ] && fn fa K
        echo "$END"
        [ $where = after ] && fn fa K
        echo 'int main(void) { return fa(); }'
    } >a.c
    expect_exit 42 "$CCCC" run a.c
done

# A reload keeps each file's own view of a header both include.
printf '#pragma once\n%s\n#undef K\n#define K 2\n%s\n' "$BEGIN" "$END" >k2.h
{ echo "$R"; echo '#define K 1'; echo '#include "k2.h"'; fn fa K; echo 'int other(void);'; echo 'static void stop(void) {}'; echo 'int main(void) { stop(); return fa() * 20 + other(); }'; } >a.c
{ echo "$R"; echo '#define K 1'; echo '#include "k2.h"'; fn fb K; echo 'int other(void) { return fb(); }'; } >b.c
printf 'break stop\ncontinue\nreload a.c\ncontinue\nquit\n' | "$CCCC" debug a.c b.c >out.txt 2>&1
got=$?
grep -q "0 changed" out.txt || { cat out.txt >&2; fail "reload with a shared block: no '0 changed'"; }
grep -q "'fb' changed" out.txt && { cat out.txt >&2; fail "reload with a shared block: b.c changed"; }
[ $got -eq 42 ] || [ $got -eq 21 ] || { cat out.txt >&2; fail "reload with a shared block: exit $got"; }

# A guarded header, its macro and enum used by both files.
printf '#ifndef G_H\n#define G_H\n#define TWICE(x) ((x) * 2)\nenum { BASE = 10 };\n#endif\n' >g.h
{ echo "$R"; printf '%s\n#include "g.h"\n%s\n' "$BEGIN" "$END"; fn fa 'TWICE(BASE)'; echo "$MAIN"; } >a.c
{ echo "$R"; printf '%s\n#include "g.h"\n%s\n' "$BEGIN" "$END"; fn fb 'TWICE(1)'; echo 'int other(void) { return fb(); }'; } >b.c
pair
# Included by the file itself and by its block too.
{ echo "$R"; echo '#include "g.h"'; printf '%s\n#include "g.h"\n%s\n' "$BEGIN" "$END"; fn fa 'TWICE(BASE)'; echo "$MAIN"; } >a.c
pair

# The comptime pass reads a header once, whoever included it in between.
printf '#include "g.h"\n' >x.h
printf '#include "g.h"\n' >y.h
for first in g.h x.h; do
    { echo "$R"; printf '%s\n#include "%s"\n%s\n' "$BEGIN" $first "$END"; echo '#include "g.h"'; printf '%s\n#include "y.h"\n%s\n' "$BEGIN" "$END"; fn fa 'BASE + 32'; echo 'int main(void) { return fa(); }'; } >a.c
    expect_exit 42 "$CCCC" run a.c
done

# A file's macro that does not expand in a bundled header is not one it uses.
for f in a b; do
    { echo "#define flags $f"; echo '#include <cccc/checked.h>'; } >$f.c
done
echo 'int other(void); int main(void) { return other(); }' >>a.c
echo 'int other(void) { return 42; }' >>b.c
pair

# A --plugin file is an input of its own: its macros are not the program's.
printf '%s\n#define P 20\n' "$R" >p.h
fn pf P >>p.h
{ echo "$R"; echo '#define P 2'; fn fa P; echo 'int main(void) { return pf() * 2 + fa(); }'; } >a.c
expect_exit 42 "$CCCC" run --plugin=p.h a.c

# A header function every file shares: its macros must agree.
printf '#pragma once\n%s\n' "$R" >cfg.h
fn hf 'CFG' >>cfg.h
{ echo '#define CFG 14'; echo '#include "cfg.h"'; echo 'int other(void); int main(void) { return hf() * 2 + other(); }'; } >a.c
{ echo '#define CFG 14'; echo '#include "cfg.h"'; echo 'int other(void) { return hf(); }'; } >b.c
pair
sed 's/14/2/' b.c >b2.c
expect_fail "$CCCC" run a.c b2.c
grep -q "comptime function 'hf' uses macro 'CFG', defined differently for a.c and b2.c" err.txt ||
    fail "differing CFG: wrong error"
# Only one file defines it.
echo '#include "cfg.h"
int other(void) { return hf(); }' >b.c
pair
# Twice in one file.
sed '/pragma once/d' cfg.h >twice.h
{ echo '#define CFG 14'; echo '#include "twice.h"'; echo '#undef CFG'; echo '#define CFG 2'; echo '#include "twice.h"'; echo 'int main(void) { return hf(); }'; } >a.c
expect_fail "$CCCC" run a.c
grep -q "uses macro 'CFG', defined differently" err.txt || fail "twice: wrong error"

# A debugger reload of the header keeps what its includer defines.
{ echo "$R"; fn hf 'CFG + 1'; echo 'static int from_h(void) { return 0; }'; } >h.h
{ echo '#define CFG 20'; echo '#include "h.h"'; echo 'int system(const char *c);'; echo 'static void stop(void) {}'; echo 'int value(void) { return hf() + from_h(); }'; echo 'int main(void) { system("cp h.new h.h"); stop(); return value(); }'; } >a.c
sed 's/CFG + 1/CFG * 2 + 2/' h.h >h.new
printf 'break stop\ncontinue\nreload h.h\nreload a.c\ncontinue\nquit\n' | "$CCCC" debug a.c >out.txt 2>&1
got=$?
grep -q "reloaded h.h" out.txt || { cat out.txt >&2; fail "header reload refused"; }
[ $got -eq 42 ] || { cat out.txt >&2; fail "header reload: exit $got"; }

# Reloading one of two sharing files: a different CFG is refused, and a later
# good reload works.
printf '#pragma once\n%s\n' "$R" >h.h
fn hf CFG >>h.h
{ echo '#define CFG 14'; echo '#include "h.h"'; echo 'int system(const char *c);'; echo 'int other(void);'; echo 'static void stop(void) {}'; echo 'int value(void) { return hf(); }'; echo 'int main(void) { system("cp a.bad a.c"); stop(); system("cp a.good a.c"); stop(); return value() + other(); }'; } >a.c
sed 's/CFG 14/CFG 2/' a.c >a.bad
sed 's/return hf(); }/return hf() * 2; }/' a.c >a.good
{ echo '#define CFG 14'; echo '#include "h.h"'; echo 'int other(void) { return hf(); }'; } >b.c
printf 'break stop\ncontinue\nreload a.c\ncontinue\nreload a.c\ncontinue\nquit\n' |
    "$CCCC" debug a.c b.c >out.txt 2>&1
got=$?
grep -q "defined differently for a.c and b.c" out.txt || { cat out.txt >&2; fail "reload: not refused"; }
[ $got -eq 42 ] || { cat out.txt >&2; fail "reload after a refusal: exit $got"; }

# Files keep their own values through a reload of one, and an unchanged file
# changes nothing.
{ echo "$R"; echo '#define K 20'; fn fa K; echo 'int system(const char *c);'; echo 'int other(void);'; echo 'static void stop(void) {}'; echo 'int value(void) { return fa(); }'; echo 'int main(void) { system("cp a.new a.c"); stop(); return value() + other(); }'; } >a.c
sed 's/K 20/K 40/' a.c >a.new
{ echo "$R"; echo '#define K 2'; fn fb K; echo 'int other(void) { return fb(); }'; } >b.c
printf 'break stop\ncontinue\nreload b.c\nreload a.c\ncontinue\nquit\n' |
    "$CCCC" debug a.c b.c >out.txt 2>&1
got=$?
grep -q "0 changed" out.txt || { cat out.txt >&2; fail "unchanged file: no '0 changed'"; }
[ $got -eq 42 ] || { cat out.txt >&2; fail "reload of one value: exit $got"; }

# A redefinition typed at the REPL leaves an earlier function alone.
{ echo '#include <cccc/reflection.h>'; echo '#define K 40'; fn early K; echo '#undef K'; echo '#define K 2'; fn late K; echo 'early() + late()'; echo ':quit'; } |
    "$CCCC" repl >out.txt 2>&1
grep -qx '.*42' out.txt || { cat out.txt >&2; fail "REPL redefinition"; }
exit 0
