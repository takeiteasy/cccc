// Removing duplicates from a list and sorting it, with `==`, a hash, an order and
// printing generated from the struct.
//
//     cccc run examples/derive/tasks.c
#include <cccc/derive.h>
#include <stdio.h>
#include <stdlib.h>

typedef enum { TODO, DOING, DONE } State;

@hashable
@compare
@dump
typedef struct {
    const char *title @content;
    State       state @compare_order(1) @compare_desc; // finished tasks first
    int        *hours @content(days);
    int         days;
    int         line @skip("equals", "dump"); // where it was read
} Task;

#define SLOTS 16

// Adds `task` unless an equal one is there.
static bool add(const Task *slots[SLOTS], const Task *task) {
    unsigned at = task->hash() % SLOTS;
    for (; slots[at]; at = (at + 1) % SLOTS)
        if (*slots[at] == *task)
            return false;
    slots[at] = task;
    return true;
}

static int by_task(const void *a, const void *b) {
    return Task_compare(a, b);
}

int main(void) {
    int  monday[] = {3, 5}, again[] = {3, 5};
    char title[] = "write docs";
    Task tasks[] = {
        {"write docs", DOING, monday, 2, 1},
        {"fix the bug", TODO, .line = 2},
        {title, DOING, again, 2, 3},
        {"write docs", DONE, monday, 2, 4},
    };

    const Task *slots[SLOTS] = {0};
    int         added        = 0;
    for (int i = 0; i < 4; i++) {
        bool is_new = add(slots, &tasks[i]);
        added += is_new;
        printf("%s ", is_new ? "added    " : "duplicate");
        tasks[i].dump(stdout);
        printf("\n");
    }

    qsort(tasks, 4, sizeof *tasks, by_task);
    printf("\nsorted:\n");
    for (int i = 0; i < 4; i++) {
        tasks[i].dump(stdout);
        printf("\n");
    }
    return added == 3 && tasks[0].state == DONE && tasks[3].state == TODO ? 42 : 1;
}
