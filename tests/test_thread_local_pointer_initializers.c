// A thread-local pointer may start at a constant address.

int g = 7;
_Thread_local int *to_global   = &g;
_Thread_local int *to_literal  = &(int){5};
_Thread_local int *to_constant = (int *)0;

int main(void) {
    return to_global == &g && *to_global == 7 && *to_literal == 5 &&
                   !to_constant
               ? 42
               : 1;
}
