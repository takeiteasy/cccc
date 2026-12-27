// CCCC_FLAGS: --comptime-allow=fs
#pragma cccc comptime include <cccc/reflection.h>
#pragma cccc comptime begin
#include <ftw.h>
#include <fcntl.h>
#include <glob.h>
#include <search.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#pragma cccc comptime end

[[cccc::comptime]]
int entries;

[[cccc::comptime]]
int count(const char *path, const struct stat *sb, int flag, struct FTW *w) {
    entries += flag == FTW_F;
    return 0;
}

[[cccc::comptime]]
int by_name(const void *a, const void *b) {
    return strcmp(a, b);
}

[[cccc::comptime]]
int probe(void) {
    int ok = 0;
    char dir[] = "/tmp/cccc_ct_XXXXXX";
    char file[64];
    mkdtemp(dir);
    snprintf(file, sizeof file, "%s/f", dir);
    close(creat(file, 0600));
    ok += nftw(dir, count, 4, FTW_PHYS) == 0 && entries == 1;
    unlink(file);
    rmdir(dir);

    void *root = 0;
    tsearch("b", &root, by_name);
    tsearch("a", &root, by_name);
    ok += tfind("a", &root, by_name) != 0;

    tdelete("a", &root, by_name);
    tdelete("b", &root, by_name);
    glob_t g;
    ok += glob("/*", 0, 0, &g) == 0 && g.gl_pathc > 0;
    globfree(&g);
    return ok;
}

[[cccc::comptime]]
void gen(void) {
    Obj *fn = MakeFunction("result", GetType("int"));
    FnSetBody(fn, MakeReturn(MakeIntLiteral(probe() == 3 ? 42 : probe())));
}

gen();

int main(void) {
    return result();
}
