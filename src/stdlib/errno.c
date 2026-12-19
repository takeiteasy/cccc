// errno.h stdlib function registration
#include "../cccc.h"
#include <errno.h>

static int *wrap_errno_ptr(void) {
    return &errno;
}

void register_errno_functions(VirtualMachine *vm) {
    cc_register_cfunc(vm, "__cccc_errno_ptr", (void *)wrap_errno_ptr, 0, 0);
}
