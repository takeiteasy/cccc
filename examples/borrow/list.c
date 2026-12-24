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
    size_t n = letters(list);
    drop(list);
    printf("%zu\n", n);
    return n == 42 ? 42 : 1;
}
