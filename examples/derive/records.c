// A file of binary records, each after its size.
// Run: ./cccc run examples/derive/records.c
#include <cccc/derive.h>
#include <stdio.h>
#include <stdlib.h>

@binary
@lifecycle
@dump
typedef struct {
    int    id;
    char  *name @owned;
    int    count;
    float *samples @owned(count);
} Record;

static bool save(FILE *file, const Record *record) {
    size_t size = record->serialize(NULL, 0);
    void  *data = malloc(size);
    bool   done = data && record->serialize(data, size) == size &&
                fwrite(&size, sizeof size, 1, file) == 1 &&
                fwrite(data, 1, size, file) == size;
    free(data);
    return done;
}

// False at the end of the file, or for a damaged record.
static bool load(FILE *file, Record *record) {
    size_t size;
    if (fread(&size, sizeof size, 1, file) != 1 || size > 1 << 20)
        return false;
    void *data = malloc(size);
    long  at   = -1;
    if (data && fread(data, 1, size, file) == size)
        at = Record.deserialize(data, size, record);
    if (at)
        printf("mistake at byte %ld\n", at);
    free(data);
    return !at;
}

int main(void) {
    float  low[] = {0.5f, 1.25f}, high[] = {100};
    Record records[] = {{1, "low", 2, low}, {2, "high", 1, high}, {3, "none"}};
    FILE  *file      = tmpfile();
    if (!file)
        return 1;
    for (int i = 0; i < 3; i++)
        if (!save(file, &records[i]))
            return 1;

    rewind(file);
    int    count = 0;
    Record record;
    while (load(file, &record)) {
        record.dump(stdout);
        puts("");
        record.destroy();
        count++;
    }
    fclose(file);
    return count == 3 ? 42 : 1;
}
