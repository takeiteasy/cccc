// The borrow checker: cccc run examples/borrow/list.c
// Remove a free, or free a node before reading `next`, to see it report.
#include <cccc/borrow.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct node {
    struct node *next;
    char        *name @owned;
};

// The caller owns the result, which may be null.
static struct node *@owned @nullable push(struct node *list, const char *name) {
    struct node *n = malloc(sizeof *n);
    if (!n)
        return NULL;
    n->name = strdup(name);
    if (!n->name) {
        free(n);
        return NULL;
    }
    n->next = list;
    return n;
}

static void drop(struct node *list @owned) {
    while (list) {
        struct node *next = list->next;
        free(list->name);
        free(list);
        list = next;
    }
}

@borrowed static size_t letters(const struct node *list) {
    size_t n = 0;
    for (; list; list = list->next)
        n += strlen(list->name);
    return n;
}

@borrowed static bool set_name(struct node *n, const char *name) {
    char *copy = strdup(name);
    if (!copy)
        return false;
    free(n->name);
    n->name = copy;
    return true;
}

// The length of the old name.
@borrowed static size_t replace_name(struct node *n, const char *name) {
    const char *old    = n->name;
    size_t      length = strlen(old);
    if (!set_name(n, name))
        return 0;
    return length; // reading `old` here is an error: set_name may free it
}

int main(void) {
    struct node *list = NULL;
    for (int i = 0; i < 3; i++) {
        struct node *n = push(list, "fourteen chars");
        if (!n) {
            drop(list);
            return 1;
        }
        list = n;
    }
    size_t n   = letters(list);
    size_t old = replace_name(list, "short");
    drop(list);
    printf("%zu %zu\n", n, old);
    return n == 42 && old == 14 ? 42 : 1;
}
