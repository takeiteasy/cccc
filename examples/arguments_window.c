// cccc run examples/arguments_window.c
#include <cccc/arguments.h>
#include <stdbool.h>
#include <stdio.h>

typedef struct Window {
    const char *title;
    int         w, h;
    bool        resizable;
} Window;

Window open_window(const char *title, int w @default(640),
                   int h @default(w * 3 / 4), bool resizable @default(true));

static void show(Window win) {
    printf("%-8s %4d x %4d%s\n", win.title, win.w, win.h, win.resizable ? "" : " fixed");
}

int main(void) {
    show(open_window("plain"));
    show(open_window("wide", 1600));
    show(open_window("strip", .h = 40));
    show(open_window(.resizable = false, .w = 320, .title = "dialog"));
    return 0;
}

Window open_window(const char *title, int w, int h, bool resizable) {
    return (Window){title, w, h, resizable};
}
