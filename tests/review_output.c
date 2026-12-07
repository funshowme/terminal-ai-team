#include "review_output.h"

#include <stdio.h>
#include <string.h>

static const char sample[] =
    "# Review\n"
    "- **Check \x60hello.txt\x60** for trailing spaces.\n"
    "\n"
    "\x60\x60\x60" "diff\n"
    "-**literal**\n"
    "\x60\x60\x60\n"
    "Leave **unclosed and \\*escaped markers.\n";

static int check(const char *path, const char *input, bool formatted, const char *expected)
{
    char actual[1024] = {0};
    FILE *file = fopen(path, "w+b");
    if (file == NULL) {
        perror(path);
        return 1;
    }
    review_write(file, input, formatted);
    rewind(file);
    size_t length = fread(actual, 1, sizeof(actual) - 1, file);
    int error = ferror(file);
    fclose(file);
    remove(path);
    if (error || length != strlen(expected) || memcmp(actual, expected, length) != 0) {
        fprintf(stderr, "Unexpected review output:\n%s\n", actual);
        return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--terminal") == 0) {
        review_print(sample);
        return 0;
    }
    if (argc != 2) {
        return 2;
    }
    const char formatted[] =
        "\x1b[1;4mClaude Code review:\x1b[0m\n"
        "\x1b[1;4mReview\x1b[0m\n"
        "\xe2\x80\xa2 \x1b[1;4mCheck \x1b[36mhello.txt\x1b[0m\x1b[1;4m\x1b[0m for trailing spaces.\n"
        "\n"
        "  \x1b[36m-**literal**\x1b[0m\n"
        "Leave **unclosed and *escaped markers.\n\n";
    char raw[1024];
    snprintf(raw, sizeof(raw), "Claude Code review:\n%s\n", sample);
    const char controls[] = "**ok** \x1b[2J\xc2\x9b" "0m\n";
    return check(argv[1], sample, true, formatted)
        || check(argv[1], sample, false, raw)
        || check(argv[1], controls, true, "\x1b[1;4mClaude Code review:\x1b[0m\n\x1b[1;4mok\x1b[0m [2J0m\n\n");
}
