# The REPL calls POSIX functions and reads libc data once a POSIX header is
# included.
. "$(dirname "$0")/lib.sh"

printf '%s\n' \
    '#include <unistd.h>' \
    '#include <stdio.h>' \
    'extern char **environ;' \
    'int cccc_not_in_libc(void);' \
    'printf("pid ok %d\n", getpid() > 0);' \
    'printf("environ ok %d\n", environ != 0);' \
    'printf("undefined %d\n", cccc_not_in_libc());' |
    "$CCCC" repl >out.txt 2>err.txt
grep -q "pid ok 1" out.txt || { cat out.txt err.txt >&2; fail "getpid not called"; }
grep -q "environ ok 1" out.txt || { cat out.txt err.txt >&2; fail "environ not read"; }
cat out.txt err.txt | grep -q "undefined function: cccc_not_in_libc" ||
    fail "a name libc lacks is not reported as undefined"
