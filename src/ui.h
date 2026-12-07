#ifndef TEAM_UI_H
#define TEAM_UI_H

#include "runner.h"

int run_ui(const RunOptions *options, const char *id, bool once, int width, int height,
           void (*clear_cancel)(void));

#endif
