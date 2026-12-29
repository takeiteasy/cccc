// cccc run examples/constructors_shapes.c
#include <cccc/constructors.h>
#include <stdio.h>

typedef struct {
    float x, y = 0;
} Vec2;

typedef struct {
    enum { CIRCLE, BOX } kind;
    union {
        float radius;
        Vec2  size;
    };
    Vec2 at       = Vec2(0);
    char name[12] = "unnamed";
} Shape;

typedef struct {
    int numerator, denominator;
} Ratio;

@ctor
Ratio ratio_make(int n, int d @default(1)) {
    int a = n, b = d;
    while (b) {
        int rest = a % b;
        a        = b;
        b        = rest;
    }
    return (Ratio){n / a, d / a};
}

static Shape shapes[] = {
    Shape(CIRCLE, 2),
    Shape(BOX, .size = Vec2(4, 3), .name = "box"),
    Shape(CIRCLE, 1, Vec2(5), "far"),
};

int main(void) {
    for (int i = 0; i < 3; i++)
        printf("%-8s at %g,%g\n", shapes[i].name, shapes[i].at.x, shapes[i].at.y);
    Ratio r = Ratio(4, 8);
    printf("%d/%d, %d/%d\n", r.numerator, r.denominator, Ratio(3).numerator,
           Ratio(3).denominator);
    return 0;
}
