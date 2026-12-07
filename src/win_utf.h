#ifndef TEAM_WIN_UTF_H
#define TEAM_WIN_UTF_H

#include <wchar.h>

wchar_t *win_to_wide(const char *text);
char *win_to_utf8(const wchar_t *text);

#endif
