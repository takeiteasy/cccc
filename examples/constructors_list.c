// cccc run examples/constructors_list.c
#include <cccc/derive.h>
#include <cccc/new.h>
#include <stdio.h>
#include <string.h>

@destroy
typedef struct Task {
    char        *title @owned;
    int          priority = 1;
    struct Task *next @owned = NULL;
} Task;

static bool add(Task **list, const char *title, int priority) {
    Task *task = new Task(strdup(title), priority, *list);
    if (!task)
        return false;
    *list = task;
    return true;
}

int main(void) {
    Task *list = NULL;
    if (!add(&list, "write", 2) || !add(&list, "test", 3))
        return 1;
    for (Task *t = list; t; t = t->next)
        printf("%d %s\n", t->priority, t->title);
    delete list;    // with every task after it
    return 0;
}
