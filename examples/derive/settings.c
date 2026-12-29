// Loading settings from JSON, changing them and writing them back.
//
//     cccc run examples/derive/settings.c
#include <cccc/constructors.h>
#include <cccc/derive.h>

@text
typedef enum { QUIET, NORMAL, DEBUG } Level;

@json
@destroy
typedef struct {
    char *host @owned;
    int   port = 8080;
    Level level = NORMAL;
} Server;

@json
@destroy
typedef struct {
    int     version;
    int     count @skip("json");           // the length of `servers`
    Server *servers @owned(count);
    double  timeout @json_name("timeout-seconds") = 2.5;
} Settings;

static const char *file =
    "{\n"
    "  \"version\": 3,\n"
    "  \"servers\": [\n"
    "    {\"host\": \"a.example\", \"level\": \"DEBUG\"},\n"
    "    {\"host\": \"b.example\", \"port\": 9000}\n"
    "  ]\n"
    "}\n";

// Prints the line and column of a position in `text`.
static void report(const char *text, long at) {
    int line = 1, column = 1;
    for (long i = 1; i < at; i++, column++)
        if (text[i - 1] == '\n') {
            line++;
            column = 0;
        }
    printf("mistake at line %d, column %d\n", line, column);
}

int main(void) {
    Settings settings;
    long     at = Settings.from_json(file, &settings);
    if (at) {
        report(file, at);
        return 1;
    }
    for (int i = 0; i < settings.count; i++) {
        Server *s = &settings.servers[i];
        printf("%s:%d %s\n", s->host, s->port, Level_to_string(s->level));
    }

    settings.servers[1].level = QUIET;
    size_t length = settings.to_json(NULL, 0);
    char  *text   = malloc(length + 1);
    if (!text)
        return 1;
    settings.to_json(text, length + 1);
    puts(text);
    free(text);
    settings.destroy();

    const char *wrong = "{\n  \"version\": \"3\"\n}\n";
    report(wrong, Settings.from_json(wrong, &settings));
    return 42;
}
