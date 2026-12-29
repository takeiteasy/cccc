// A checked configuration: setters that refuse bad values, flags by name, and JSON.
// Run: ./cccc run examples/derive_config.c
#include <cccc/derive.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

@bitflags
typedef enum { READ = 1, WRITE = 2, ADMIN = 4 } Access;

@accessors
@validate
@clamp
@destroy
@json
typedef struct {
    int    port @range(1, 65535);
    double volume @range(0, 1);
    Access access;
    char  *name @owned;
} Config;

int main(void) {
    Config c = {.volume = 2.5};
    printf("bad member: %s\n", c.validate());
    c.clamp();
    printf("port %d, volume %g\n", c.get_port(), c.get_volume());

    if (!c.set_port(70000))
        puts("70000 is refused");
    c.set_port(8080);
    c.set_name(strdup("test"));
    c.set_name(strdup("main")); // frees "test"
    c.set_access(Access_set(READ, ADMIN));

    char text[128];
    c.to_json(text, sizeof text);
    puts(text);
    c.destroy();

    const char *bad = "{\"port\": 0, \"volume\": 1, \"access\": \"READ\", "
                      "\"name\": \"x\"}";
    printf("mistake at character %ld\n", Config.from_json(bad, &c));
    return 42;
}
