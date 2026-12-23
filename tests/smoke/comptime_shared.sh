# Inputs share one comptime program: a declaration two of them queue with the
# same text counts once, and a different one is an error.
. "$(dirname "$0")/lib.sh"

# value() is 21 at compile time, from declarations of every kind that C does
# not let one unit repeat.
body() {
    cat <<'END'
typedef enum { LOW = 3, HIGH } Level;
typedef struct { int a[4]; } Box;
struct Holder { enum { HELD = 5 } kind; };
enum { PLAIN = 8 };
END
}
user() {
    cat <<'END'
[[cccc::comptime]] Node *value(void) {
    return MakeIntLiteral(HIGH + HELD + PLAIN + (int)(sizeof(Box) / 4));
}
END
}

{
    echo '#ifndef BLOCK_H'
    echo '#define BLOCK_H'
    echo '#include <cccc/reflection.h>'
    echo '#pragma cccc comptime begin'
    body
    echo '#pragma cccc comptime end'
    user
    echo '#endif'
} >block.h
{
    echo '#ifndef BARE_H'
    echo '#define BARE_H'
    echo '#pragma cccc comptime'
    echo '#include <cccc/reflection.h>'
    body
    user
    echo '#endif'
} >bare.h

for header in block.h bare.h; do
    printf '#include "%s"\nint other(void);\nint main(void) { return value() + other(); }\n' \
        $header >a.c
    printf '#include "%s"\nint other(void) { return value(); }\n' $header >b.c
    expect_exit 42 "$CCCC" run a.c b.c
    expect_exit 42 "$CCCC" run b.c a.c
done

# The enumerators of an X-macro list.
cat >list.h <<'END'
#ifndef LIST_H
#define LIST_H
#include <cccc/reflection.h>
#pragma cccc comptime begin
#define COLOURS(X) X(RED) X(GREEN) X(BLUE)
#define AS_ENUM(n) n,
typedef enum { COLOURS(AS_ENUM) COUNT } Colour;
#undef AS_ENUM
#pragma cccc comptime end
[[cccc::comptime]] Node *count(void) { return MakeIntLiteral(COUNT * 7); }
#endif
END
printf '#include "list.h"\nint other(void);\nint main(void) { return count() + other(); }\n' >a.c
printf '#include "list.h"\nint other(void) { return count(); }\n' >b.c
expect_exit 42 "$CCCC" run a.c b.c

# A --plugin header reaches every input.
cat >plugin.h <<'END'
#include <cccc/reflection.h>
#pragma cccc comptime begin
typedef enum { ANSWER = 21 } Answer;
#pragma cccc comptime end
[[cccc::comptime]] Node *answer(void) { return MakeIntLiteral(ANSWER); }
END
printf 'int other(void);\nint main(void) { return answer() + other(); }\n' >a.c
printf 'int other(void) { return answer(); }\n' >b.c
expect_exit 42 "$CCCC" run --plugin=plugin.h a.c b.c

# A header without a guard, included from each file's own block.
echo 'enum { K = 21 };' >bare_enum.h
unit() { # file function rest
    {
        echo '#include <cccc/reflection.h>'
        printf '#pragma cccc comptime begin\n#include "bare_enum.h"\n#pragma cccc comptime end\n'
        echo "[[cccc::comptime]] Node *$2(void) { return MakeIntLiteral(K); }"
        echo "$3"
    } >"$1"
}
unit a.c k 'int other(void); int main(void) { return k() + other(); }'
unit b.c k2 'int other(void) { return k2(); }'
expect_exit 42 "$CCCC" run a.c b.c
expect_exit 42 "$CCCC" run b.c a.c

# Including it twice in one file is an error, shared with another file or not.
sed 's/^#include "bare_enum.h"$/&\n&/' a.c >twice.c
expect_fail "$CCCC" run twice.c b.c
grep -q "redeclaration of enumerator 'K'" err.txt || fail "twice: wrong error"
expect_fail "$CCCC" run b.c twice.c

# A header each file configures declares something else for each.
echo 'enum { NAME = VALUE };' >param.h
unit() { # file name value rest
    {
        echo '#include <cccc/reflection.h>'
        printf '#pragma cccc comptime begin\n#define NAME %s\n#define VALUE %s\n' "$2" "$3"
        printf '#include "param.h"\n#undef NAME\n#undef VALUE\n#pragma cccc comptime end\n'
        echo "[[cccc::comptime]] Node *get$2(void) { return MakeIntLiteral($2); }"
        echo "$4"
    } >"$1"
}
unit a.c KA 20 'int other(void); int main(void) { return getKA() + other(); }'
unit b.c KB 22 'int other(void) { return getKB(); }'
expect_exit 42 "$CCCC" run a.c b.c
expect_exit 42 "$CCCC" run b.c a.c

# Different values, from two inputs or twice in one file, stay errors.
block() {
    printf '#pragma cccc comptime begin\n%s\n#pragma cccc comptime end\n' "$1"
}
use_comptime='[[cccc::comptime]] void unused(void) {} unused();'
{ block 'enum { K = 21 };'; echo 'int other(void);'; echo 'int main(void) { return other(); }'; echo "$use_comptime"; } >a.c
{ block 'enum { K = 20 };'; echo 'int other(void) { return 42; }'; } >b.c
expect_fail "$CCCC" run a.c b.c
grep -q "redeclaration of enumerator 'K'" err.txt || fail "different values: wrong error"
{ block 'enum { K = 21 };'; block 'enum { K = 21 };'; echo "$use_comptime"; echo 'int main(void) { return 42; }'; } >a.c
expect_fail "$CCCC" run a.c
grep -q "redeclaration of enumerator 'K'" err.txt || fail "one file: wrong error"

# A reload of one of the two files queues its block again.
printf '#include "block.h"\nint other(void);\nstatic void stop(void) {}\nint system(const char *c);\nint main(void) { system("cp b.new b.c"); stop(); return value() + other(); }\n' >a.c
printf '#include "block.h"\nint other(void) { return value() + 1; }\n' >b.c
printf '#include "block.h"\nint other(void) { return value(); }\n' >b.new
printf 'break stop\ncontinue\nreload b.c\ncontinue\nquit\n' |
    "$CCCC" debug a.c b.c >out.txt 2>&1
got=$?
[ $got -eq 42 ] || { cat out.txt >&2; fail "reload of one input: exit $got"; }

# Twice in a row, and of the first input.
printf '#include "block.h"\nint other(void);\nstatic void stop(void) {}\nint system(const char *c);\nint main(void) { system("cp a.new a.c"); stop(); return value() + other(); }\n' >a.c
sed 's/system("cp a.new a.c"); //' a.c >a.new
printf '#include "block.h"\nint other(void) { return value(); }\n' >b.c
for files in 'a.c a.c' 'b.c b.c' 'a.c b.c'; do
    set -- $files
    printf '#include "block.h"\nint other(void);\nstatic void stop(void) {}\nint system(const char *c);\nint main(void) { system("cp a.new a.c"); stop(); return value() + other(); }\n' >a.c
    printf 'break stop\ncontinue\nreload %s\nreload %s\ncontinue\nquit\n' "$1" "$2" |
        "$CCCC" debug a.c b.c >out.txt 2>&1
    got=$?
    [ $got -eq 42 ] || { cat out.txt >&2; fail "reload $files: exit $got"; }
    [ "$(grep -c 'reloaded ' out.txt)" -eq 2 ] || { cat out.txt >&2; fail "reload $files: refused"; }
done
exit 0
