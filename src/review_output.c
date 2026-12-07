#include "review_output.h"

#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

static const char emphasis_style[] = "\x1b[1;4m";
static const char code[] = "\x1b[36m";
static const char reset[] = "\x1b[0m";

static void write_text(FILE *output, const char *start, const char *end)
{
    for (const char *p = start; p < end; p++) {
        unsigned char byte = (unsigned char)*p;
        if (byte == 0xc2 && end - p > 1
            && (unsigned char)p[1] >= 0x80 && (unsigned char)p[1] <= 0x9f) {
            p++;
        } else if (byte == '\n' || byte == '\t' || (byte >= 32 && byte != 127)) {
            fputc(byte, output);
        }
    }
}

static const char *find_delimiter(const char *start, const char *end, char marker, int width)
{
    for (const char *p = start; end - p >= width; p++) {
        if (*p == '\\' && end - p > 1) {
            p++;
        } else if (*p == marker && (width == 1 || p[1] == marker)) {
            return p;
        }
    }
    return NULL;
}

static void write_inline(FILE *output, const char *start, const char *end, bool emphasis)
{
    const char *plain = start;
    for (const char *p = start; p < end;) {
        if (*p == '\\' && end - p > 1
            && (p[1] == '*' || p[1] == '\x60' || p[1] == '\\')) {
            write_text(output, plain, p);
            fputc(p[1], output);
            plain = p += 2;
            continue;
        }

        int width = *p == '\x60' ? 1
            : emphasis && end - p > 1 && p[0] == '*' && p[1] == '*' ? 2 : 0;
        if (width == 0) {
            p++;
            continue;
        }

        const char *body = p + width;
        const char *closing = find_delimiter(body, end, *p, width);
        if (closing == NULL || closing == body) {
            p = body;
            continue;
        }
        write_text(output, plain, p);
        fputs(width == 2 ? emphasis_style : code, output);
        if (width == 2) {
            write_inline(output, body, closing, false);
        } else {
            write_text(output, body, closing);
        }
        fputs(reset, output);
        if (!emphasis) {
            fputs(emphasis_style, output);
        }
        plain = p = closing + width;
    }
    write_text(output, plain, end);
}

static size_t fence_width(const char *start, const char *end)
{
    const char *p = start;
    while (p < end && *p == '\x60') {
        p++;
    }
    return p - start >= 3 ? (size_t)(p - start) : 0;
}

static void write_formatted(FILE *output, const char *text)
{
    size_t fence = 0;
    for (const char *line = text; *line;) {
        const char *end = strchr(line, '\n');
        if (end == NULL) {
            end = line + strlen(line);
        }
        const char *body = line;
        while (body < end && *body == ' ' && body - line < 3) {
            body++;
        }
        size_t width = fence_width(body, end);
        if (width != 0 && fence == 0) {
            fence = width;
        } else if (fence != 0 && width >= fence
                   && body + width + strspn(body + width, " \t\r") == end) {
            fence = 0;
        } else {
            if (fence != 0) {
                fputs("  ", output);
                fputs(code, output);
                write_text(output, line, end);
                fputs(reset, output);
            } else {
                const char *heading = body;
                while (heading < end && *heading == '#' && heading - body < 6) {
                    heading++;
                }
                if (heading > body && heading < end && *heading == ' ') {
                    fputs(emphasis_style, output);
                    write_inline(output, heading + 1, end, false);
                    fputs(reset, output);
                } else if (end - body >= 2 && (body[0] == '-' || body[0] == '*' || body[0] == '+')
                           && body[1] == ' ') {
                    write_text(output, line, body);
                    fputs("\xe2\x80\xa2 ", output);
                    write_inline(output, body + 2, end, true);
                } else {
                    write_inline(output, line, end, true);
                }
            }
            if (*end == '\n') {
                fputc('\n', output);
            }
        }
        line = *end == '\n' ? end + 1 : end;
    }
}

void review_write_for(FILE *output, const char *reviewer, const char *text, bool formatted)
{
    const char *label = (reviewer != NULL && *reviewer != '\0') ? reviewer : "Claude Code";
    if (formatted) {
        fputs(emphasis_style, output);
        fputs(label, output);
        fputs(" review:", output);
        fputs(reset, output);
        fputc('\n', output);
        write_formatted(output, text);
    } else {
        fputs(label, output);
        fputs(" review:\n", output);
        write_text(output, text, text + strlen(text));
    }
    fputc('\n', output);
}

void review_write(FILE *output, const char *text, bool formatted)
{
    review_write_for(output, "Claude Code", text, formatted);
}

void review_print_for(const char *reviewer, const char *text)
{
    const char *term = getenv("TERM");
    bool plain = getenv("NO_COLOR") != NULL || (term != NULL && strcmp(term, "dumb") == 0);
#ifdef _WIN32
    HANDLE console = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    UINT code_page = GetConsoleOutputCP();
    bool formatted = !plain && code_page != 0 && GetConsoleMode(console, &mode)
        && SetConsoleMode(console, mode | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    if (formatted) {
        fflush(stdout);
        if (!SetConsoleOutputCP(CP_UTF8)) {
            SetConsoleMode(console, mode);
            formatted = false;
        }
    }
    review_write_for(stdout, reviewer, text, formatted);
    if (formatted) {
        fflush(stdout);
        SetConsoleOutputCP(code_page);
        SetConsoleMode(console, mode);
    }
#else
    review_write_for(stdout, reviewer, text, !plain && isatty(STDOUT_FILENO));
#endif
}

void review_print(const char *text)
{
    review_print_for("Claude Code", text);
}
