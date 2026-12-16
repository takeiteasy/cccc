# --prelude, --prelude-std and -include put #include lines ahead of every input,
# in the lowered C too.
. "$(dirname "$0")/lib.sh"

mkdir src inc
cat >mine.h <<'H'
#define MINE 40
H
# Beside the input: a prelude is looked up in the working directory instead.
echo '#define MINE 1' >src/mine.h
echo '#define FROM_INC 2' >inc/inc.h
cat >src/main.c <<'C'
int other(void);
int main(void) { return MINE + (int)strlen("ab") + other() - 40; }
C
echo 'int other(void) { return MINE; }' >src/other.c

set -- --prelude mine.h --prelude-std string.h
expect_exit 42 "$CCCC" run "$@" src/main.c src/other.c
expect_exit 42 "$CCCC" run -include mine.h -include='<string.h>' src/main.c src/other.c
expect_exit 0 "$CCCC" "$@" -o prog src/main.c src/other.c
expect_exit 42 ./prog
expect_exit 0 "$CCCC" "$@" --emit=expanded src/main.c src/other.c
grep -q '#include ".*/mine.h"' out.txt || fail "-m dropped the prelude"
grep -q '#include <string.h>' out.txt || fail "-m dropped the system prelude"
expect_exit 0 "$CCCC" --prelude mine.h --emit=preprocessed src/other.c
grep -q 'return 40' out.txt || fail "-E did not apply the prelude"

# A header only on the include paths.
echo 'int main(void) { return FROM_INC * 21; }' >inc.c
expect_exit 42 "$CCCC" run -I inc --prelude inc.h inc.c
expect_exit 42 "$CCCC" run --include-path inc --prelude inc.h inc.c

expect_exit 1 "$CCCC" run --prelude missing.h inc.c
expect_fail "$CCCC" build --prelude mine.h inc.c
grep -q 'cannot be combined with cccc build' err.txt || fail "build"
expect_fail "$CCCC" --prelude mine.h -fno-preprocess inc.c
grep -q 'cannot be combined with -fno-preprocess' err.txt || fail "-fno-preprocess"
