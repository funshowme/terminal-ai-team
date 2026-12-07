#ifndef TEAM_UI_TERMINAL_H
#define TEAM_UI_TERMINAL_H

#include <stdbool.h>
#include <stddef.h>

enum { UI_IDLE = 256, UI_EXIT, UI_REFRESH };
bool ui_is_terminal(void);
void ui_dimensions(int *width, int *height);
bool ui_enter(void);
void ui_leave(void);
int ui_key(void);
/* Reads one complete UTF-8 line in normal console mode. */
bool ui_line(const char *prompt, char *text, size_t capacity);

#endif
