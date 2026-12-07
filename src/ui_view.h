#ifndef TEAM_UI_VIEW_H
#define TEAM_UI_VIEW_H

#include "run_store.h"

typedef struct {
    char id[RUN_ID_LENGTH + 1];
    RunStatus status;
    AgentKind editor, reviewer;
    bool loaded, readable;
} UiEntry;

typedef struct {
    UiEntry *entries;
    size_t count, selected, scroll;
    RunRecord record;
    Buffer detail;
    const char *notice;
} UiView;

bool ui_details(UiView *view);
void ui_frame(UiView *view, const char *repo, int width, int height, bool interactive);

#endif
