#include "ui_terminal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif
#ifndef DISABLE_NEWLINE_AUTO_RETURN
#define DISABLE_NEWLINE_AUTO_RETURN 0x0008
#endif
#ifndef ENABLE_VIRTUAL_TERMINAL_INPUT
#define ENABLE_VIRTUAL_TERMINAL_INPUT 0x0200
#endif
static DWORD input_mode, output_mode;
static UINT output_cp;
static CONSOLE_CURSOR_INFO cursor;
static bool have_cursor;
static HANDLE input_handle(void) { return GetStdHandle(STD_INPUT_HANDLE); }
static HANDLE output_handle(void) { return GetStdHandle(STD_OUTPUT_HANDLE); }
#else
#include <errno.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
static struct termios original;
#endif

static bool active;

bool ui_is_terminal(void)
{
#ifdef _WIN32
    DWORD mode;
    return GetConsoleMode(input_handle(), &mode) && GetConsoleMode(output_handle(), &mode);
#else
    return isatty(STDIN_FILENO) && isatty(STDOUT_FILENO);
#endif
}

void ui_dimensions(int *width, int *height)
{
    *width = 100;
    *height = 28;
#ifdef _WIN32
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (GetConsoleScreenBufferInfo(output_handle(), &info)) {
        *width = info.srWindow.Right - info.srWindow.Left + 1;
        *height = info.srWindow.Bottom - info.srWindow.Top + 1;
    }
#else
    struct winsize size;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 && size.ws_col && size.ws_row) {
        *width = size.ws_col;
        *height = size.ws_row;
    }
#endif
}

bool ui_enter(void)
{
#ifdef _WIN32
    HANDLE in = input_handle();
    HANDLE out = output_handle();
    if (!GetConsoleMode(in, &input_mode) || !GetConsoleMode(out, &output_mode)) {
        return false;
    }
    output_cp = GetConsoleOutputCP();
    have_cursor = GetConsoleCursorInfo(out, &cursor) != 0;
    if (!SetConsoleMode(out, output_mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING | DISABLE_NEWLINE_AUTO_RETURN)) {
        return false;
    }
    if (!SetConsoleOutputCP(CP_UTF8) ||
        !SetConsoleMode(in, (input_mode | ENABLE_PROCESSED_INPUT | ENABLE_WINDOW_INPUT)
                            & ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_VIRTUAL_TERMINAL_INPUT))) {
        SetConsoleOutputCP(output_cp);
        SetConsoleMode(out, output_mode);
        return false;
    }
#else
    if (tcgetattr(STDIN_FILENO, &original) < 0) {
        return false;
    }
    struct termios mode = original;
    mode.c_lflag &= ~(ICANON | ECHO | IEXTEN);
    mode.c_lflag |= ISIG;
    mode.c_oflag &= ~OPOST;
    mode.c_iflag &= ~(IXON | ICRNL);
    mode.c_cc[VMIN] = 1;
    mode.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSANOW, &mode) < 0) {
        return false;
    }
#endif
    active = true;
    fputs("\033[?1049h\033[?25l", stdout);
    fflush(stdout);
    return true;
}

void ui_leave(void)
{
    if (!active) {
        return;
    }
    fputs("\033[0m\033[?25h\033[?1049l", stdout);
    fflush(stdout);
#ifdef _WIN32
    HANDLE out = output_handle();
    SetConsoleMode(input_handle(), input_mode);
    if (have_cursor) {
        SetConsoleCursorInfo(out, &cursor);
    }
    SetConsoleMode(out, output_mode);
    SetConsoleOutputCP(output_cp);
#else
    while (tcsetattr(STDIN_FILENO, TCSANOW, &original) < 0 && errno == EINTR) {}
#endif
    active = false;
}

#ifndef _WIN32
static int read_byte(int timeout)
{
    struct pollfd fd = {STDIN_FILENO, POLLIN, 0};
    int ready = poll(&fd, 1, timeout);
    if (!ready || (ready < 0 && errno == EINTR)) {
        return UI_IDLE;
    }
    unsigned char byte;
    return ready > 0 && read(STDIN_FILENO, &byte, 1) == 1 ? byte : UI_EXIT;
}
#endif

int ui_key(void)
{
#ifdef _WIN32
    HANDLE in = input_handle();
    DWORD ready = WaitForSingleObject(in, 150);
    if (ready == WAIT_TIMEOUT) {
        return UI_IDLE;
    }
    INPUT_RECORD event;
    DWORD count;
    if (ready != WAIT_OBJECT_0 || !ReadConsoleInputW(in, &event, 1, &count) || !count) {
        return UI_EXIT;
    }
    if (event.EventType == WINDOW_BUFFER_SIZE_EVENT) {
        return UI_REFRESH;
    }
    if (event.EventType != KEY_EVENT || !event.Event.KeyEvent.bKeyDown) {
        return UI_IDLE;
    }
    switch (event.Event.KeyEvent.wVirtualKeyCode) {
    case VK_UP: return 'k';
    case VK_DOWN: return 'j';
    case VK_PRIOR: return 'u';
    case VK_NEXT: return 'd';
    case VK_ESCAPE: return UI_EXIT;
    default: return event.Event.KeyEvent.uChar.UnicodeChar;
    }
#else
    int key = read_byte(150);
    if (key != 27) {
        return key;
    }
    key = read_byte(50);
    if (key == UI_IDLE || key == UI_EXIT) {
        return UI_EXIT;
    }
    if (key != '[' && key != 'O') {
        return UI_IDLE;
    }
    char seq[16];
    size_t n = 0;
    while (n + 1 < sizeof(seq)) {
        key = read_byte(50);
        if (key >= UI_IDLE) {
            return UI_IDLE;
        }
        seq[n++] = (char)key;
        if (key >= 0x40 && key <= 0x7e) {
            break;
        }
    }
    seq[n] = 0;
    if (!strcmp(seq, "A")) return 'k';
    if (!strcmp(seq, "B")) return 'j';
    if (!strcmp(seq, "5~")) return 'u';
    if (!strcmp(seq, "6~")) return 'd';
    return UI_IDLE;
#endif
}

bool ui_line(const char *prompt, char *text, size_t capacity)
{
    fputs(prompt, stdout);
    fflush(stdout);
#ifdef _WIN32
    HANDLE in = input_handle();
    wchar_t *wide = calloc(capacity + 1, sizeof(*wide));
    if (!wide) return false;
    DWORD n = 0;
    bool ok = ReadConsoleW(in, wide, (DWORD)capacity, &n, NULL) && n > 0;
    if (ok && wide[n - 1] != L'\n') {
        wchar_t rest[256];
        DWORD used;
        while (ReadConsoleW(in, rest, 256, &used, NULL) && used && rest[used - 1] != L'\n') {}
        ok = false;
    }
    while (n && (wide[n - 1] == L'\n' || wide[n - 1] == L'\r')) n--;
    wide[n] = 0;
    if (ok) ok = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide, -1, text,
                                      (int)capacity, NULL, NULL) != 0;
    free(wide);
    return ok;
#else
    if (!fgets(text, (int)capacity, stdin)) return false;
    size_t n = strcspn(text, "\r\n");
    if (!text[n]) {
        int ch;
        do { ch = getchar(); } while (ch != '\n' && ch != EOF);
        return false;
    }
    text[n] = 0;
    return true;
#endif
}
