// Editing a copy of a list of notes, with copying, freeing and names generated.
//
//     cccc run examples/derive/notes.c
#include <cccc/derive.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

@to_string
@from_string
typedef enum { DRAFT, FINAL } State;

@lifecycle
@equals
@dump
typedef struct Note {
    State         state;
    char         *title @owned;
    int           n;
    char *@owned *tags @owned(n);
    struct Note  *next @owned;
} Note;

static void add_tag(Note *note, const char *tag) {
    char **tags = realloc(note->tags, (note->n + 1) * sizeof *tags);
    if (!tags)
        abort();
    note->tags            = tags;
    note->tags[note->n++] = strdup(tag);
}

static Note *add(Note *list, const char *title, const char *state) {
    Note *note = calloc(1, sizeof *note);
    if (!note || State_from_string(state, &note->state))
        abort();
    note->title = strdup(title);
    note->next  = list;
    return note;
}

int main(void) {
    Note *notes = add(add(0, "groceries", "DRAFT"), "letter", "FINAL");
    add_tag(notes, "post");

    [[gnu::cleanup(Note_destroy)]] Note copy;
    if (notes->clone(&copy))
        return 1;
    bool same = copy == *notes;
    add_tag(copy.next, "shop");
    copy.next->state = FINAL;

    for (const Note *n = &copy; n; n = n->next)
        printf("%s: %s, %d tag(s)\n", n->title, State_to_string(n->state), n->n);
    notes->dump(stdout);
    printf("\n");

    bool changed = copy != *notes && notes->next->n == 0;
    notes->destroy();
    free(notes);
    return same && changed ? 42 : 1;
}
