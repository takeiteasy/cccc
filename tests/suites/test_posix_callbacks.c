// CCCC_FLAGS: --testing
// POSIX calls that take your functions: the host calls them back.

#include <cccc/testing.h>
#include <dirent.h>
#include <fcntl.h>
#include <ftw.h>
#include <glob.h>
#include <limits.h>
#include <search.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char dir[PATH_MAX];

static void make_tree(void) {
    snprintf(dir, sizeof dir, "/tmp/cccc_cb_XXXXXX");
    AssertTrue(mkdtemp(dir) != NULL);
    char path[PATH_MAX];
    const char *names[] = {"b.txt", "a.txt", "c.log"};
    for (int i = 0; i < 3; i++) {
        snprintf(path, sizeof path, "%s/%s", dir, names[i]);
        close(creat(path, 0600));
    }
    snprintf(path, sizeof path, "%s/sub", dir);
    AssertEq(mkdir(path, 0700), 0);
    snprintf(path, sizeof path, "%s/sub/d.txt", dir);
    close(creat(path, 0600));
}

static void remove_tree(void) {
    char cmd[PATH_MAX + 16];
    snprintf(cmd, sizeof cmd, "rm -r %s", dir);
    AssertEq(system(cmd), 0);
}

static int  files, dirs, max_level;
static int  visit(const char *path, const struct stat *sb, int flag,
                  struct FTW *w) {
    (void)path;
    files += flag == FTW_F && S_ISREG(sb->st_mode);
    dirs  += flag == FTW_D;
    if (w->level > max_level)
        max_level = w->level;
    return 0;
}

[[cccc::test]]
void nftw_visits_every_entry(void) {
    make_tree();
    files = dirs = max_level = 0;
    AssertEq(nftw(dir, visit, 8, FTW_PHYS), 0);
    AssertEq(files, 4);
    AssertEq(dirs, 2);
    AssertEq(max_level, 2);
    remove_tree();
}

static int stop_at_first(const char *path, const struct stat *sb, int flag,
                         struct FTW *w) {
    (void)path, (void)sb, (void)flag, (void)w;
    return 7;
}

[[cccc::test]]
void nftw_returns_the_callback_value(void) {
    make_tree();
    AssertEq(nftw(dir, stop_at_first, 8, FTW_PHYS), 7);
    remove_tree();
}

static int old_style_files;
static int old_visit(const char *path, const struct stat *sb, int flag) {
    (void)path, (void)sb;
    old_style_files += flag == FTW_F;
    return 0;
}

[[cccc::test]]
void ftw_walks_a_tree(void) {
    make_tree();
    old_style_files = 0;
    AssertEq(ftw(dir, old_visit, 8), 0);
    AssertEq(old_style_files, 4);
    remove_tree();
}

static int only_txt(const struct dirent *e) {
    size_t n = strlen(e->d_name);
    return n > 4 && strcmp(e->d_name + n - 4, ".txt") == 0;
}

[[cccc::test]]
void scandir_filters_and_sorts(void) {
    make_tree();
    struct dirent **list = NULL;
    int             n    = scandir(dir, &list, only_txt, alphasort);
    AssertEq(n, 2);
    AssertEq(strcmp(list[0]->d_name, "a.txt"), 0);
    AssertEq(strcmp(list[1]->d_name, "b.txt"), 0);
    for (int i = 0; i < n; i++)
        free(list[i]);
    free(list);
    remove_tree();
}

static int by_name_descending(const struct dirent **a, const struct dirent **b) {
    return strcmp((*b)->d_name, (*a)->d_name);
}

[[cccc::test]]
void scandir_takes_a_guest_comparator(void) {
    make_tree();
    struct dirent **list = NULL;
    int             n    = scandir(dir, &list, only_txt, by_name_descending);
    AssertEq(n, 2);
    AssertEq(strcmp(list[0]->d_name, "b.txt"), 0);
    for (int i = 0; i < n; i++)
        free(list[i]);
    free(list);
    remove_tree();
}

static int errors;
static int on_error(const char *path, int err) {
    (void)path, (void)err;
    errors++;
    return 0;
}

[[cccc::test]]
void glob_matches_a_pattern(void) {
    make_tree();
    char pattern[PATH_MAX + 8];
    snprintf(pattern, sizeof pattern, "%s/*.txt", dir);
    glob_t g;
    AssertEq(glob(pattern, 0, on_error, &g), 0);
    AssertEq(g.gl_pathc, 2);
    AssertTrue(strstr(g.gl_pathv[0], "a.txt") != NULL);
    globfree(&g);

    snprintf(pattern, sizeof pattern, "%s/*.zzz", dir);
    AssertEq(glob(pattern, 0, on_error, &g), GLOB_NOMATCH);
    AssertEq(errors, 0);
    remove_tree();
}

static int compared;
static int compare_strings(const void *a, const void *b) {
    compared++;
    return strcmp(a, b);
}

static int walked;
static void count_key(const void *node, VISIT v, int depth) {
    (void)node, (void)depth;
    walked += v == postorder || v == leaf;
}

[[cccc::test]]
void tsearch_keeps_a_sorted_tree(void) {
    void *root = NULL;
    char *keys[] = {"pear", "apple", "fig", "apple"};
    for (int i = 0; i < 4; i++)
        AssertTrue(tsearch(keys[i], &root, compare_strings) != NULL);
    AssertGt(compared, 0);
    twalk(root, count_key);
    AssertEq(walked, 3);
    AssertTrue(tfind("fig", &root, compare_strings) != NULL);
    AssertTrue(tdelete("fig", &root, compare_strings) != NULL);
    AssertTrue(tfind("fig", &root, compare_strings) == NULL);
    tdelete("pear", &root, compare_strings);
    tdelete("apple", &root, compare_strings);
    AssertTrue(root == NULL);
}

static int compare_ints(const void *a, const void *b) {
    return *(const int *)a - *(const int *)b;
}

[[cccc::test]]
void lfind_and_lsearch_scan_an_array(void) {
    int    list[4] = {5, 7, 9};
    size_t count   = 3;
    int    key     = 9;
    int   *hit     = lfind(&key, list, &count, sizeof(int), compare_ints);
    AssertTrue(hit == &list[2]);

    key = 11;
    AssertTrue(lfind(&key, list, &count, sizeof(int), compare_ints) == NULL);
    hit = lsearch(&key, list, &count, sizeof(int), compare_ints);
    AssertTrue(hit == &list[3]);
    AssertEq(count, 4);
}
