# tools/cccc-cc takes a gcc-style command line: a Makefile builds with CC=tools/cccc-cc.
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
DRIVER=$ROOT/tools/cccc-cc
PROJECT=$ROOT/tests/smoke/cc_driver
. "$(dirname "$0")/lib.sh"

command -v python3 >/dev/null 2>&1 || { echo "skip: no python3"; exit 0; }
command -v make >/dev/null 2>&1 || { echo "skip: no make"; exit 0; }
export CCCC

cp "$PROJECT"/* .

# The project builds and runs.
expect_exit 0 make -f make_Makefile CC="$DRIVER"
expect_exit 42 ./app
grep -q '^make_main.o: make_main.c' make_main.d || fail "make_main.d lacks the make_main.o rule"
grep -q '^make_worker.h:' make_main.d || fail "make_main.d lacks the -MP rule for make_worker.h"

# Header changes rebuild through the dependency files.
expect_exit 0 make -f make_Makefile -q CC="$DRIVER"
sleep 1 # make needs make_worker.h strictly newer than make_main.o
touch make_worker.h
expect_fail make -f make_Makefile -q CC="$DRIVER"
expect_exit 0 make -f make_Makefile CC="$DRIVER"
expect_exit 42 ./app

# Several sources with -c make one object each; -o needs a single source.
rm -f make_main.o make_worker.o
expect_exit 0 "$DRIVER" -c make_main.c make_worker.c
[ -f make_main.o ] && [ -f make_worker.o ] || fail "-c with two sources wrote no objects"
expect_fail "$DRIVER" -c make_main.c make_worker.c -o both.o

# Link-only, mixed and several-source links.
expect_exit 0 "$DRIVER" make_main.o make_worker.o -o linked -lm
expect_exit 42 ./linked
expect_exit 0 "$DRIVER" make_main.c make_worker.o -o mixed
expect_exit 42 ./mixed
expect_exit 0 "$DRIVER" make_main.c make_worker.c -o both
expect_exit 42 ./both

# -E, link options with -c, an assembler source and warning options.
expect_exit 0 "$DRIVER" -E make_main.c -o make_main.i
grep -q run_worker make_main.i || fail "-E wrote no preprocessed text"
expect_exit 0 "$DRIVER" -c make_worker.c -o extra.o -lfoo -L/nonexistent -Wl,-rpath,/x
: >empty.S
expect_exit 0 "$DRIVER" -c empty.S -o empty.o
expect_exit 0 "$DRIVER" -c make_worker.c -o w.o -O2 -g -fPIC -Wno-unused-parameter -Wformat=2 -pedantic
printf 'int main(void) { int unused; return 42; }\n' >warn.c
expect_exit 0 "$DRIVER" -Wall warn.c -o warn
expect_fail "$DRIVER" -Wall -Werror warn.c -o warn
"$DRIVER" --version | grep -q '^cccc ' || fail "--version does not name cccc"
