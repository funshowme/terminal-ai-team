#include "ui_view.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool append(Buffer *text, const char *value)
{
    return buffer_append_text(text, value, 32 * 1024 * 1024);
}

static bool field(Buffer *text, const char *name, const char *value)
{
    return append(text, name) && append(text, value) && append(text, "\n");
}

bool ui_details(UiView *view)
{
    Buffer *text = &view->detail;
    text->size = 0;
    if (text->data) text->data[0] = 0;
    RunRecord *r = &view->record;
    if (!view->count) return append(text, "No runs yet. Press [n] to start a task.");
    if (!r->id[0]) return append(text, "Could not read the selected run.");
    char summary[160];
    snprintf(summary, sizeof(summary), "%s   round %u / %u   %s -> %s\n", run_status_name(r->status),
             r->round, r->round_limit, agent_kind_name(r->editor), agent_kind_name(r->reviewer));
    if (!field(text, "run: ", r->id) || !append(text, summary) || !append(text, "paths: ")) return false;
    for (size_t i = 0; r->paths[i]; i++) {
        if ((i && !append(text, ", ")) || !append(text, r->paths[i])) return false;
    }
    if (!append(text, "\n") || !field(text, "task: ", r->task)
        || (r->error && !field(text, "error: ", r->error)) || !append(text, "\nTimeline\n")) return false;
    if (!r->turn_count && !append(text, "(no recorded turns)\n")) return false;
    for (size_t i = 0; i < r->turn_count; i++) {
        RunTurn *t = &r->turns[i];
        snprintf(summary, sizeof(summary), "%u ", t->round);
        if (!append(text, summary) || !append(text, t->role) || !append(text, " ")
            || !append(text, t->agent) || !append(text, " [") || !append(text, t->status)
            || !append(text, "]")) return false;
        if (t->handoff_to && (!append(text, !strcmp(t->role,"review") ? " HANDOFF: @" : " -> @")
                              || !append(text, t->handoff_to))) return false;
        if (!field(text, "  ", t->message)) return false;
    }
    return !r->review || field(text, "\nLatest review\n", r->review);
}

/* Decode one scalar. Replace malformed data and terminal controls before rendering. */
typedef struct { size_t bytes; int cells; bool replace; } Glyph;

static Glyph glyph(const unsigned char *p)
{
    uint32_t cp = *p;
    size_t bytes = 1;
    if (cp >= 128) {
        bytes = cp < 0xe0 ? 2 : cp < 0xf0 ? 3 : 4;
        if (cp < 0xc2 || cp > 0xf4) return (Glyph){1,1,true};
        cp &= (1u << (7 - bytes)) - 1;
        for (size_t i = 1; i < bytes; i++) {
            if ((p[i] & 0xc0) != 0x80) return (Glyph){1,1,true};
            cp = (cp << 6) | (p[i] & 63);
        }
        if ((bytes == 3 && cp < 0x800) || (bytes == 4 && cp < 0x10000)
            || (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff) return (Glyph){1,1,true};
    }
    if (cp < 32 || (cp >= 127 && cp < 160)) return (Glyph){bytes,1,true};
    if ((cp >= 0x300 && cp <= 0x36f) || (cp >= 0xfe00 && cp <= 0xfe0f) || cp == 0x200d)
        return (Glyph){bytes,0,false};
    bool wide = (cp >= 0x1100 && cp <= 0x115f) || (cp >= 0x2e80 && cp <= 0xa4cf)
        || (cp >= 0xac00 && cp <= 0xd7a3) || (cp >= 0xf900 && cp <= 0xfaff)
        || (cp >= 0xfe10 && cp <= 0xfe6f) || (cp >= 0xff01 && cp <= 0xff60)
        || (cp >= 0xffe0 && cp <= 0xffe6) || (cp >= 0x1f300 && cp <= 0x1faff)
        || (cp >= 0x20000 && cp <= 0x3fffd);
    return (Glyph){bytes,wide ? 2 : 1,false};
}

static const char *segment(const char *text, int width, bool paint)
{
    int used = 0;
    while (*text && *text != '\n') {
        Glyph g = glyph((const unsigned char *)text);
        if (used + g.cells > width) break;
        if (paint) {
            if (g.replace) putchar('?');
            else fwrite(text, 1, g.bytes, stdout);
        }
        used += g.cells;
        text += g.bytes;
    }
    if (paint) while (used++ < width) putchar(' ');
    return *text == '\n' ? text + 1 : text;
}

static const char *badge(RunStatus status)
{
    static const char *const names[] = {"[RUN]", "[FAIL]", "[FAIL]", "[OK]", "[STOP]", "[LIMIT]"};
    return names[status];
}

static void end_row(bool interactive)
{
    fputs(interactive ? "\r\n" : "\n", stdout);
}

void ui_frame(UiView *view, const char *repo, int width, int height, bool interactive)
{
    static const char keys[] = "[Up/Down,j/k] Select  [u/d] Scroll  [n] New  [s] Send  [r] Retry  [R] Refresh  [q] Quit";
    char line[128];
    int left = width * 3 / 10;
    if (left < 24) left = 24;
    int right = width - left - 3;
    int footer = width >= (int)strlen(keys) ? 1 : 2;
    int rows = height - 3 - footer - (view->notice != NULL);
    size_t slots = (size_t)rows / 2;
    size_t first = view->selected < slots ? 0 : view->selected - slots + 1;
    if (interactive) fputs("\033[H", stdout);
    snprintf(line, sizeof(line), "Terminal AI Team   Runs: %zu   ", view->count);
    fputs(line, stdout);
    segment(repo, width - (int)strlen(line), true);
    end_row(interactive);
    segment("Agents: codex / claude / agy / opencode", width, true);
    end_row(interactive);
    segment("Runs", left, true);
    fputs(" | ", stdout);
    segment("Task details", right, true);
    end_row(interactive);

    const char *detail = view->detail.data;
    size_t total = 0;
    for (const char *p = detail; *p; p = segment(p, right, false)) total++;
    size_t last = total > (size_t)rows ? total - (size_t)rows : 0;
    if (view->scroll > last) view->scroll = last;
    for (size_t i = 0; i < view->scroll; i++) detail = segment(detail, right, false);
    for (int row = 0; row < rows; row++) {
        if (!row && !view->count) {
            segment(detail, width, true);
            detail += strlen(detail);
            end_row(interactive);
            continue;
        }
        size_t index = first + (size_t)row / 2;
        bool selected = index == view->selected && index < view->count;
        line[0] = 0;
        if (index < view->count) {
            UiEntry *entry = &view->entries[index];
            if (row % 2 == 0) {
                snprintf(line, sizeof(line), "%c %s %.8s %.6s", selected ? '>' : ' ',
                         entry->readable ? badge(entry->status) : "[?]", entry->id, entry->id+9);
            } else if (entry->readable) {
                snprintf(line, sizeof(line), "  %s->%s", agent_kind_name(entry->editor),
                         agent_kind_name(entry->reviewer));
            }
        }
        if (interactive && selected) fputs("\033[7m", stdout);
        segment(line, left, true);
        if (interactive && selected) fputs("\033[0m", stdout);
        fputs(" | ", stdout);
        detail = segment(detail, right, true);
        end_row(interactive);
    }
    if (view->notice) {
        segment(view->notice, width, true);
        end_row(interactive);
    }
    if (footer == 1) {
        segment(keys, width, true);
    } else {
        segment("[Up/Down,j/k] Select  [u/d] Scroll  [n] New  [s] Send", width, true);
        end_row(interactive);
        segment("[r] Retry  [R] Refresh  [q] Quit", width, true);
    }
    if (!interactive) putchar('\n');
    fflush(stdout);
}
