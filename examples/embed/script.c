// The guest program: compiled and run inside the host process.

void log_score(const char *who, double score);

static double total;
static int    count;

void add_score(const char *who, double score) {
    total += score;
    count++;
    log_score(who, score);
}

double average(void) {
    return count ? total / count : 0.0;
}

int main(void) {
    return 0;
}
