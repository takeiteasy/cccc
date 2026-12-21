// CCCC_FLAGS: --comptime-allow=fs,process
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#pragma cccc comptime end

[[cccc::comptime]]
int probe(void) {
    int ok = 0;

    FILE *w = popen("cat >/dev/null", "w");
    ok += w != NULL && fprintf(w, "hello %d\n", 5) > 0;
    ok += pclose(w) == 0;

    FILE *g = fdopen(open("/dev/null", O_WRONLY), "w");
    ok += g != NULL && fprintf(g, "z") > 0 && fclose(g) == 0;

    FILE *r = popen("echo abc", "r");
    char  line[16];
    ok += r != NULL && fgets(line, sizeof line, r) != NULL;
    pclose(r);

    char  *buf = NULL;
    size_t cap = 0;
    FILE  *h   = fopen("/dev/null", "r");
    ok += getline(&buf, &cap, h) == -1;
    free(buf);
    fclose(h);
    return ok;
}

[[cccc::comptime]]
void gen(void) {
    Obj *fn = MakeFunction("result", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral(probe() == 5 ? 42 : probe())));
}

gen();

int main(void) {
    return result();
}
