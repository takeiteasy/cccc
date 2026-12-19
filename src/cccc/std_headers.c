// std_headers.c -- the comptime headers cccc injects, registered with core as
// private headers (see core's std_table.c for the standard ones).

#include "embed.h"
#include "lang.h"

EMBED_DECL(std_building_h, "include/cccc/building.h");
EMBED_DECL(std_driver_h, "include/cccc/driver.h");
EMBED_DECL(std_reflection_h, "include/cccc/reflection.h");
EMBED_DECL(std_testing_h, "include/cccc/testing.h");

void cccc_register_private_headers(void) {
    cc_register_private_header("building.h", std_building_h);
    cc_register_private_header("driver.h", std_driver_h);
    cc_register_private_header("reflection.h", std_reflection_h);
    cc_register_private_header("testing.h", std_testing_h);
    cc_register_private_tag("<implicit-reflection.h>", true);
    cc_register_private_tag("<building.h>", true);
    cc_register_private_tag("<testing.h>", true);
    cc_register_private_tag("<quote>", false);
}
