# -ffreestanding: refused with --testing, and the host compiler sees it.
. "$(dirname "$0")/lib.sh"

printf '%s\n' 'int main(void) { return 0; }' >a.c
expect_exit 1 "$CCCC" --testing -ffreestanding a.c

printf '%s\n' '#include <stdio.h>' \
    'int main(void) { printf("%d\n", __STDC_HOSTED__); return 0; }' >hosted.c
"$CCCC" run hosted.c >out.txt || fail "hosted run"
grep -qx 1 out.txt || fail "__STDC_HOSTED__ is not 1 by default"
"$CCCC" run -ffreestanding -lc hosted.c >out.txt || fail "freestanding run"
grep -qx 0 out.txt || fail "__STDC_HOSTED__ is not 0 under -ffreestanding"
"$CCCC" -ffreestanding -o hosted hosted.c || fail "native build"
./hosted >out.txt || fail "native run"
grep -qx 0 out.txt || fail "the host compiler did not see -ffreestanding"
