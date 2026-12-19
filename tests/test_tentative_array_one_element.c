// CCCC_EXPECT_STDERR: array 'a' assumed to have one element
// CCCC_EXPECT_STDERR: array 'm' assumed to have one element

int        a[];
static int m[][3];
int        b[];
int        b[3];

int main(void) {
    a[0]    = 20;
    m[0][2] = 10;
    b[2]    = 0;
    return a[0] + m[0][2] + (int)sizeof b + b[2];
}
