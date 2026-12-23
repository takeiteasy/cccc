# A reload of a file that declares a function the compiler also knows as a
# built-in (free, signal, raise, dlopen, ...) finishes and runs the new body.
. "$(dirname "$0")/lib.sh"

# A regression loops, so each run is stopped after this many seconds.
limit() { perl -e 'alarm shift; exec @ARGV or die' 30 "$@"; }

# lib HEADER BASE: value() uses HEADER's functions and returns BASE.
lib() {
    case $1 in
        stdlib.h) body='void *p = malloc(8); free(p);' ;;
        signal.h) body='signal(SIGINT, on_int); raise(SIGINT);' ;;
        dlfcn.h) body='(void)dlerror();' ;;
        none) body='release(malloc_or_null());' ;;
    esac
    if [ "$1" = none ]; then
        cat <<END
static void (*release)(void *) = free;
static void *malloc_or_null(void) { return 0; }
int value(void) { $body return $2; }
END
        return
    fi
    echo "#include <$1>"
    [ "$1" = signal.h ] && echo 'static void on_int(int sig) { (void)sig; }'
    echo "int value(void) { $body return $2; }"
}

cat >main.c <<'END'
int system(const char *command);
int value(void);
static void stop(void) {}
int main(void) {
    system("cp first.new lib.c");
    stop();
    system("test ! -f second.new || cp second.new lib.c");
    stop();
    return value();
}
END

# session CODE NAME COMMAND...
session() {
    want=$1 name=$2
    shift 2
    printf '%s\n' "break stop" "continue" "$@" "quit" |
        limit "$CCCC" debug main.c lib.c >out.txt 2>&1
    got=$?
    [ $got -eq $want ] || { cat out.txt >&2; fail "$name: exit $got, expected $want"; }
}

for header in stdlib.h signal.h dlfcn.h none; do
    lib $header 1 >lib.c
    lib $header 2 >first.new
    rm -f second.new
    session 2 "debugger, $header" "reload lib.c" "continue" "continue"

    # A second reload of the same file.
    lib $header 1 >lib.c
    lib $header 3 >second.new
    session 3 "two reloads, $header" "reload lib.c" "continue" "reload lib.c" \
        "continue"
done

# The reload adds the include.
echo 'int value(void) { return 1; }' >lib.c
lib stdlib.h 4 >first.new
rm -f second.new
session 4 "a reload adding the include" "reload lib.c" "continue" "continue"

# A refused reload, then a good one.
lib stdlib.h 1 >lib.c
{ lib stdlib.h 2; echo 'int broken(void) { return undeclared_name; }'; } >first.new
lib stdlib.h 5 >second.new
session 5 "a good reload after a refused one" "reload lib.c" "continue" \
    "reload lib.c" "continue"
grep -q "undeclared_name" out.txt || { cat out.txt >&2; fail "no refusal"; }

for header in stdlib.h signal.h dlfcn.h; do
    lib $header 6 >lib.c
    printf '%s\n' ":load lib.c" "value()" ":reload lib.c" ":reload lib.c" \
        "value() + 1" ":quit" | limit "$CCCC" repl >out.txt 2>&1
    got=$?
    [ $got -eq 0 ] && grep -q "(int) 7" out.txt ||
        { cat out.txt >&2; fail "repl :reload, $header: exit $got"; }
done

# --watch waits for another save after the program ends, so it is stopped once
# the result is out.
lib stdlib.h 1 >lib.c
lib stdlib.h 8 >lib.new
cat >w.c <<'END'
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
int value(void);
int main(void) {
    int before = value();
    system("sleep 1; cp lib.new lib.c");
    for (int i = 0; i < 20; i++)
        usleep(100000);
    printf("values %d %d\n", before, value());
    fflush(stdout);
    return 0;
}
END
limit "$CCCC" run --watch w.c lib.c </dev/null >out.txt 2>&1 &
watcher=$!
i=0
while [ $i -lt 100 ] && ! grep -q values out.txt; do
    sleep 0.2
    i=$((i + 1))
done
kill $watcher 2>/dev/null
wait $watcher 2>/dev/null
grep -q "values 1 8" out.txt || { cat out.txt >&2; fail "--watch did not reload"; }
exit 0
