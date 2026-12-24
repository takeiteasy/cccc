# A function with thousands of checked accesses or stores takes time in
# proportion to its size to build natively.
. "$(dirname "$0")/lib.sh"

# builds NAME: NAME.c builds well within the limit; a search of every local for
# each one takes minutes.
builds() {
    expect_exit 0 perl -e 'alarm 40; exec @ARGV' "$CCCC" -c "$1.c" -o "$1.o"
}

{
    echo '#include <cccc/checked.h>'
    echo 'int f(int *p @array @count(n), int n) { int x = 0;'
    awk 'BEGIN { for (i = 0; i < 4000; i++) print "x += p[" i % 4 "] + n;" }'
    echo 'return x; }'
} >accesses.c
builds accesses

{
    echo '#include <cccc/checked.h>'
    echo 'struct vec { int *data @array @count(len); int len; };'
    echo 'int four[4];'
    echo 'int f(struct vec *v @single) {'
    awk 'BEGIN { for (i = 0; i < 2000; i++) print "v->data = four; v->len = 4;" }'
    echo 'return v->len; }'
} >stores.c
builds stores
