// cccc run examples/methods/vec.c
#include <cccc/methods.h>
#include <math.h>
#include <stdio.h>

typedef struct Vec2 {
    float x, y;

    static Vec2 make(float x, float y) { return (Vec2){x, y}; }
    float len(const Vec2 *self) { return sqrtf(self->x * self->x + self->y * self->y); }
    void scale(Vec2 *self, float k) {
        self->x *= k;
        self->y *= k;
    }
} Vec2;

@method(dot) float vec2_dot(const Vec2 *a, const Vec2 *b) {
    return a->x * b->x + a->y * b->y;
}

int main(void) {
    Vec2 v = Vec2.make(3, 4);
    v.scale(2);
    printf("%g %g\n", v.len(), v.dot(&v)); // 10 100
    return v.len() == 10 ? 42 : 1;
}
