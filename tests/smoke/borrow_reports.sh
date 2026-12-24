# <cccc/borrow.h>: each `// want:` comment is an error its line must give, and
# no other line may give one. Correct code is in tests/suites/test_suite_borrow.c.
. "$(dirname "$0")/lib.sh"

cat > head.h <<'EOF'
#include <cccc/borrow.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct node { struct node *next; char *name; char *mine @owned; };
extern char *shared;
void  keep(char *p);
void  take(char *p @owned);
char *@owned make_name(void);
char *@owned @nullable find_name(void);
void  fill(char *@owned *out);
int   fetch(char *@owned *out);
EOF

# check NAME [option...]: compiles NAME.c and compares the errors.
check() {
    name=$1
    shift
    awk '{ line = $0
           while ((at = index(line, "// want: ")) > 0) {
               line = substr(line, at + 9)
               end = index(line, " // want: ")
               print NR ": " (end ? substr(line, 1, end - 1) : line)
               if (!end) break
           } }' "$name.c" | sort > want
    "$CCCC" --max-errors=200 "$@" --emit=lowered -o out.c "$name.c" \
        2> err || :
    awk -v file="$name.c:" '
        index($0, file) == 1 { split(substr($0, length(file) + 1), n, ":")
                               line = n[1] }
        /\^ (error|warning): / { sub(/.*\^ (error|warning): /, "")
                                 sub(/ \[-W[a-z-]*\]$/, "")
                                 print line ": " $0 }' err |
        sort > got
    diff want got > diff || {
        cat diff err >&2
        fail "borrow reports: $name $*"
    }
    [ -s want ] || fail "$name wants nothing"
}

cat > plain.c <<'EOF'
#include "head.h"
int after_free(int c) {
    int *p = malloc(4);
    if (!p)
        return 1;
    free(p);
    if (c > 5)
        return *p; // want: 'p' is used after it was freed
    return 0;
}
void twice(char *p) {
    free(p);
    free(p); // want: 'p' is freed twice
}
void twice_by_copy(char *p) {
    char *q = p;
    free(p);
    free(q); // want: 'q' is freed twice
}
void twice_unless_null(int c) {
    char *p = NULL;
    if (c)
        p = malloc(8);
    free(p);
    free(p); // want: 'p' is freed twice
}
void two_owners(struct node *n) {
    char *p = make_name();
    take(p);
    n->mine = p; // want: 'p' is used after it was handed on
}
int by_offset(void) {
    char *p = malloc(8);
    if (!p)
        return 1;
    char *q = p + 3;
    free(p);
    return *q; // want: 'q' is used after it was freed
}
int early_return(int c) {
    char *p = malloc(8);
    if (!p)
        return 1;
    if (c)
        return 2; // want: 'p' is not freed before this return
    free(p);
    return 0;
}
void scope_end(void) {
    {
        char *p = malloc(8); // want: 'p' is not freed before its scope ends
    }
}
void loop_body(int n) {
    while (n--) {
        char *p = strdup("x"); // want: 'p' is not freed before its scope ends
        puts(p);
    }
}
void break_out(int n) {
    for (int i = 0; i < n; i++) {
        char *p = strdup("x"); // want: 'p' is not freed before its scope ends
        if (i > 3)
            break;
        free(p);
    }
}
void set_again(void) {
    char *p = malloc(8);
    p = malloc(9); // want: 'p' is set again before what it points to is freed
    free(p);
}
void not_kept(void) {
    strdup("x"); // want: what this call returns is never freed
    puts(strcat(strdup("x"), "y")); // want: what this call returns is never freed
}
int missed_label(int c) {
    char *a = malloc(1), *b = malloc(2);
    if (!a || !b)
        goto out;
    if (c)
        goto out;
    free(b);
out:
    free(a);
    return 0;
}
int unset(void) {
    int *p;
    return *p; // want: 'p' is used before it is set
}
int null_branch(int *p) {
    if (!p)
        return *p; // want: 'p' is null here
    return 0;
}
int null_and(struct node *n) {
    return n == NULL && n->next; // want: 'n' is null here
}
int in_switch(int c) {
    char *p = strdup("x");
    if (!p)
        return 0;
    switch (c) {
        case 1:
            free(p);
            return p[0]; // want: 'p' is used after it was freed
        case 2:
            return 2; // want: 'p' is not freed before this return
        default:
            free(p);
    }
    return 0;
}
int moved(void) {
    char *p = malloc(8);
    if (!p)
        return 1;
    char *q = realloc(p, 16);
    if (q) {
        int c = p[0]; // want: 'p' is used after it was freed
        free(q);
        return c;
    }
    return 2; // want: 'p' is not freed before this return
}
int member(struct node *n) {
    free(n->name);
    return n->name[0]; // want: 'n->name' is used after it was freed
}
int whole(struct node *n) {
    free(n);
    return n->name[0]; // want: 'n' is used after it was freed
}
int global(void) {
    free(shared);
    return shared[0]; // want: 'shared' is used after it was freed
}
char *stale_result(char *p) {
    free(p);
    return p; // want: 'p' is used after it was freed
}
void closed(void) {
    FILE *f = fopen("x", "r");
    if (!f)
        return;
    fclose(f);
    fputs("x", f); // want: 'f' is used after it was freed
}
int handed(void) {
    char *p = make_name();
    take(p);
    return p[0]; // want: 'p' is used after it was handed on
}
void parameter(char *p @owned, int c) {
    if (c)
        return; // want: 'p' is not freed before this return
    free(p);
}
void out_parameter(void) {
    char *p; // want: nothing
    fill(&p); // want: 'p' is not freed before its scope ends
}
void local_owner(char *p) {
    char *mine @owned = p; // want: 'p' is not freed before its scope ends
}
int incremented(void) {
    char *p = malloc(8);
    if (!p)
        return 1;
    p[0]++;
    p += 1;
    return 3; // want: 'p' is not freed before this return
}
int statement_expression(void) {
    char *p = ({ char *q = malloc(8); q; });
    return 1; // want: 'p' is not freed before this return
}
int conditional(int c) {
    char *p = c ? malloc(1) : malloc(2);
    free(p);
    return *p; // want: 'p' is used after it was freed
}
@unsafe void still_certain_is_quiet_here(void) {
    char *p = malloc(8);
}
void certain_in_unsafe(char *p) {
    @unsafe {
        free(p);
        free(p); // want: 'p' is freed twice
    }
}
void compound(char *p) {
    free(p);
    p[2] += 1; // want: 'p' is used after it was freed
}
EOF
sed -i.bak 's| // want: nothing$||' plain.c
check plain
check plain --plugin-opt=borrow=warn
check plain -include cccc/checked.h

cat > strict.c <<'EOF'
#include "head.h"
#pragma cccc borrowed begin
int look(const char *p);
void untold(void) {
    char *p = make_name();
    keep(p); // want: nothing says whether this call keeps 'p'; declare it in @borrowed code, or the parameter @owned
}
void plain_member(struct node *n) {
    n->name = make_name(); // want: this value is owned, but is stored where nothing is declared @owned
}
char *plain_result(void) {
    return make_name(); // want: this value is owned, but the result of this function is not declared @owned
}
void not_owned(char *p) {
    free(p); // want: 'p' is not owned here
}
int untested(void) {
    char *p = malloc(8);
    p[0] = 1; // want: 'p' may be null here
    free(p);
    return 0;
}
int nullable(void) {
    char *p = find_name();
    int   c = look(p) + p[0]; // want: 'p' may be null here
    free(p);
    return c;
}
void nullable_parameter(int *p @nullable) {
    *p = 1; // want: 'p' may be null here
}
void one_way(int c) {
    char *p = make_name(); // want: 'p' may not be freed before its scope ends
    if (c)
        free(p);
}
int maybe_freed(int c) {
    char *p = make_name();
    if (c)
        free(p);
    int r = p[0]; // want: 'p' may be used after it was freed
    return r;     // want: 'p' may not be freed before this return
}
void tested_leak(void) {
    char *p = strdup("x"); // want: 'p' may not be freed before its scope ends
    if (p)
        puts(p);
}
void maybe_twice(int c) {
    char *p = make_name();
    if (c)
        free(p);
    free(p); // want: 'p' may already be freed
}
void lost_block(void) {
    char *p = malloc(8);
    p = realloc(p, 16); // want: 'p' is lost if this realloc fails
    free(p);
}
void address(void) {
    char  *p = make_name(); // want: 'p' cannot be followed, since its address is taken
    char **q = &p;
    free(*q);
}
long as_integer(void) {
    char *p = make_name();
    return (long)p; // want: 'p' cannot be followed from here
}
int maybe_unset(int c) {
    int *p, x = 1;
    if (c)
        p = &x;
    return *p; // want: 'p' may be used before it is set
}
#pragma cccc borrowed end
@borrowed int assembly(void) {
    __asm__(""); // want: assembly cannot be checked because of this
    return 0;
}
void block(void) {
    char *a = make_name();
    keep(a);
    @borrowed {
        char *b = make_name();
        keep(b); // want: nothing says whether this call keeps 'b'; declare it in @borrowed code, or the parameter @owned
    }
}
EOF
check strict

# The option takes two values, and the checker leaves the program alone.
if "$CCCC" --plugin-opt=borrow=no --emit=lowered -o out.c plain.c \
        2> err || ! grep -q "borrow is warn or error, not 'no'" err; then
    fail "--plugin-opt=borrow=no"
fi
printf '#include <stdlib.h>\nint main(void) { int *p = malloc(4); if (!p) return 1; *p = 42; int r = *p; free(p); return r; }\n' > same.c
"$CCCC" --emit=lowered -o a.c same.c > /dev/null
"$CCCC" --plugin=borrow --emit=lowered -o b.c same.c > /dev/null
cmp a.c b.c

# Two inputs share one pass.
printf '#include <cccc/borrow.h>\n#include <stdlib.h>\nvoid f(char *p) { free(p); free(p); }\n' > one.c
printf '#include <cccc/borrow.h>\n#include <stdlib.h>\nvoid g(char *q) { free(q); free(q); }\nint main(void) { return 42; }\n' > two.c
"$CCCC" run one.c two.c 2> err && fail "two inputs compiled"
[ "$(grep -c 'is freed twice' err)" = 2 ] || { cat err >&2; fail "two inputs"; }

# A reload checks what it reads, and keeps the old code when it refuses.
printf '%s\n' '#include <cccc/borrow.h>' '#include <stdlib.h>' \
    'int use(void) { char *p = malloc(4); free(p); return 41; }' > use.c
sed 's/return 41/free(p); return 40/' use.c > bad.new
sed 's/return 41/return 42/' use.c > good.new
cat > main.c <<'EOF'
#include <stdlib.h>
int use(void);
static void stop(void) {}
int main(void) {
    system("cp $NEXT use.c");
    stop();
    return use();
}
EOF
cp use.c first.c
for next in bad.new:41 good.new:42; do
    cp first.c use.c
    printf '%s\n' "break stop" "continue" "reload use.c" "continue" "quit" |
        NEXT=${next%:*} "$CCCC" debug use.c main.c > out.txt 2>&1
    got=$?
    [ $got -eq ${next#*:} ] || {
        cat out.txt >&2
        fail "reload of ${next%:*}: exit $got"
    }
done

# The REPL refuses the entry and goes on.
printf '%s\n' '#include <cccc/borrow.h>' '#include <stdlib.h>' \
    'void f(char *p) { free(p); free(p); }' \
    'int g(char *p) { free(p); return 41; }' 'g(malloc(2)) + 1' ':quit' |
    "$CCCC" repl > out.txt 2>&1
grep -q "'p' is freed twice" out.txt && grep -q '42' out.txt || {
    cat out.txt >&2
    fail "repl"
}
