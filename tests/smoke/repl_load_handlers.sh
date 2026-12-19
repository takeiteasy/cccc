# cccc -r: a :load-ed file's syntax macros and pragma handlers apply to it and
# to later lines, and its errors name its own lines.
. "$(dirname "$0")/lib.sh"

cat >handlers.c <<'C'
#pragma cccc comptime include <cccc/reflection.h>
[[cccc::comptime(syntax("forty"))]]
Token *forty(TokCursor *c) {
    return `40`;
}

[[cccc::comptime(pragma("demo", "keep"))]]
Token *keep(TokCursor *args, Token *body) {
    return body;
}

#pragma demo keep begin
int kept_a = 1;
int kept_b = forty;
#pragma demo keep end
C
cat >broken.c <<'C'
int fine = 1;

int bad = nope;
C
printf '%s\n' ':load handlers.c' 'kept_a + kept_b + 1' 'forty + 2' \
    ':load broken.c' >session
"$CCCC" repl <session >out.txt 2>err.txt || fail "-r exited $?"
[ "$(grep -cxF '(int) 42' out.txt)" -eq 2 ] || {
    cat out.txt err.txt >&2
    fail "the handlers did not apply"
}
grep -q 'broken.c:3:' err.txt || {
    cat err.txt >&2
    fail "the error does not name line 3"
}
exit 0
