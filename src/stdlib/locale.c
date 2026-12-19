// locale.h stdlib function registration
#include "../cccc.h"
#include <locale.h>

// CCCC's guest-visible LC_* numbering (include/locale.h) doesn't match the
// hosts' real numbering, so the category is translated before the host call.
static int guest_to_host_lc(int guest_category) {
    switch (guest_category) {
        case 0:
            return LC_ALL;
        case 1:
            return LC_COLLATE;
        case 2:
            return LC_CTYPE;
        case 3:
            return LC_MONETARY;
        case 4:
            return LC_NUMERIC;
        case 5:
            return LC_TIME;
        default:
            return guest_category;
    }
}

static char *wrap_setlocale(int guest_category, const char *locale) {
    return setlocale(guest_to_host_lc(guest_category), locale);
}

void register_locale_functions(VirtualMachine *vm) {
    cc_register_cfunc(vm, "setlocale", (void *)wrap_setlocale, 2, 0);
    cc_register_cfunc(vm, "localeconv", (void *)localeconv, 0, 0);
}
