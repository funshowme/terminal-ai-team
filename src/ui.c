#include "ui.h"
#include "ui_terminal.h"
#include "ui_view.h"
#include "relay.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    UiEntry *data;
    size_t count, capacity;
    bool failed;
} Index;

static void collect(void *context, const char *file)
{
    Index *index = context;
    if (index->failed || strlen(file) != RUN_ID_LENGTH + 5 || strcmp(file + RUN_ID_LENGTH, ".json"))
        return;
    UiEntry entry = {0};
    memcpy(entry.id, file, RUN_ID_LENGTH);
    if (!run_id_valid(entry.id)) return;
    if (index->count == index->capacity) {
        size_t next = index->capacity ? index->capacity * 2 : 32;
        if (next < index->capacity || next > SIZE_MAX / sizeof(entry)) {
            index->failed = true;
            return;
        }
        UiEntry *data = realloc(index->data, next * sizeof(entry));
        if (!data) {
            index->failed = true;
            return;
        }
        index->data = data;
        index->capacity = next;
    }
    index->data[index->count++] = entry;
}

static int newest_first(const void *a, const void *b)
{
    return strcmp(((const UiEntry *)b)->id, ((const UiEntry *)a)->id);
}

static void summary(UiEntry *entry, const RunRecord *r)
{
    entry->loaded = true;
    entry->readable = r->id[0] != 0;
    entry->status = r->status;
    entry->editor = r->editor;
    entry->reviewer = r->reviewer;
}

static bool select_entry(UiView *v, const RunStore *store)
{
    run_record_free(&v->record);
    v->scroll = 0;
    if (v->count) {
        UiEntry *entry = &v->entries[v->selected];
        run_record_read(&v->record, store, entry->id);
        summary(entry, &v->record);
    }
    return ui_details(v);
}

static int reload(UiView *v, const RunStore *store, const char *id, bool required)
{
    Index index = {0};
    if (run_files_list(store->directory, collect, &index) < 0 || index.failed) {
        free(index.data);
        return 125;
    }
    if (index.count) qsort(index.data, index.count, sizeof(*index.data), newest_first);
    size_t i = 0;
    if (id) {
        while (i < index.count && strcmp(id, index.data[i].id)) i++;
        if (i == index.count && required) {
            fputs("team: task record not found\n", stderr);
            free(index.data);
            return 1;
        }
    }
    free(v->entries);
    v->entries = index.data;
    v->count = index.count;
    v->selected = i < index.count ? i : 0;
    return select_entry(v, store) ? 0 : 125;
}

/* Only open files represented in the viewport. The selected record owns its full timeline. */
static void read_visible(UiView *v, const RunStore *store, int height)
{
    size_t first = v->selected > (size_t)height ? v->selected - (size_t)height : 0;
    for (size_t i = first; i < v->count && i <= v->selected + (size_t)height; i++) {
        UiEntry *entry = &v->entries[i];
        if (!entry->loaded) {
            RunRecord r = {0};
            run_record_read(&r, store, entry->id);
            summary(entry, &r);
            run_record_free(&r);
        }
    }
}

static bool choose_agent(const char *prompt, AgentKind *agent, bool *supplied)
{
    char name[64];
    if (!ui_line(prompt, name, sizeof(name))) return false;
    *supplied = *name != 0;
    if (!*supplied || agent_kind_parse(name, agent)) return true;
    puts("Choose codex, claude, agy or opencode.");
    return false;
}

/* Split in place. Quoted paths preserve spaces and Windows backslashes. */
static size_t split_paths(char *input, char **paths)
{
    char *read = input, *write = input;
    size_t n = 0;
    while (*read) {
        read += strspn(read, " \t");
        if (!*read) break;
        paths[n++] = write;
        char quote = 0;
        while (*read && (quote || (*read != ' ' && *read != '\t'))) {
            char ch = *read++;
            if (!quote && (ch == '"' || ch == '\'')) quote = ch;
            else if (quote && ch == quote) quote = 0;
            else *write++ = ch;
        }
        if (quote || write == paths[n - 1]) return 0;
        read += strspn(read, " \t");
        *write++ = 0;
    }
    return n;
}

static int new_task(const RunOptions *options)
{
    char task[16386], paths_text[16386], rounds[16];
    if (!ui_line("Task: ", task, sizeof(task)) || strlen(task) > 16384
        || !task[strspn(task, " \t")] || !ui_line("Paths (space-separated, quote names with spaces): ", paths_text, sizeof(paths_text))) return 2;
    AgentKind editor = AGENT_CODEX, reviewer = AGENT_CLAUDE;
    bool supplied;
    if (!choose_agent("Editor [codex]: ", &editor, &supplied)
        || !choose_agent("Reviewer [claude]: ", &reviewer, &supplied)
        || !ui_line("Max rounds [1]: ", rounds, sizeof(rounds))) return 2;
    unsigned long n = *rounds ? strtoul(rounds, NULL, 10) : 1;
    if (rounds[strspn(rounds, "0123456789")] || n < 1 || n > 10) return 2;
    char **paths = calloc(strlen(paths_text) / 2 + 2, sizeof(*paths));
    if (!paths) return 125;
    size_t count = split_paths(paths_text, paths);
    int code = count ? run_relay(options, editor, reviewer, task, paths, (unsigned)n) : 2;
    free(paths);
    return code;
}

static int continue_task(const RunOptions *options, const char *id, bool send)
{
    char message[16386];
    AgentKind editor = AGENT_CODEX, reviewer = AGENT_CLAUDE;
    bool set_editor = false, set_reviewer = false;
    if (send && (!ui_line("Message: ", message, sizeof(message)) || !message[strspn(message," \t")]
        || strlen(message) > 16384 || !choose_agent("Editor [keep]: ", &editor, &set_editor))) return 2;
    if (!choose_agent("Reviewer [keep]: ", &reviewer, &set_reviewer)) return 2;
    return run_continue(options, id, send ? message : NULL, set_editor ? &editor : NULL,
                        set_reviewer ? &reviewer : NULL, 1);
}

static int action(UiView *v, const RunOptions *options, const RunStore *store, int key,
                  void (*clear_cancel)(void))
{
    if (key != 'n' && !v->record.id[0]) {
        v->notice = "Select a readable run first.";
        return 0;
    }
    if (key == 'r' && !run_can_retry(&v->record)) {
        v->notice = "Only failed or canceled reviews can be retried.";
        return 0;
    }
    if (key == 's' && v->record.status == RUN_RUNNING) {
        v->notice = "This run is still active.";
        return 0;
    }
    ui_leave();
    int result = key == 'n' ? new_task(options) : continue_task(options, v->record.id, key == 's');
    printf("Action exit: %d\n", result);
    clear_cancel();
    if (options->interrupted()) return 130;
    clearerr(stdin);
    char enter[128];
    if (!ui_line("Press Enter to return. ", enter, sizeof(enter))) return options->interrupted() ? 130 : 1;
    char id[RUN_ID_LENGTH+1];
    memcpy(id, v->record.id, sizeof(id));
    int code = reload(v, store, key == 'n' && result != 2 ? NULL : id, false);
    if (code) return code;
    return ui_enter() ? 0 : 125;
}

int run_ui(const RunOptions *options, const char *id, bool once, int width, int height,
           void (*clear_cancel)(void))
{
    RunStore store = {0};
    UiView view = {0};
    Buffer root = {0};
    int code = resolve_store(options, &store, false);
    if (code) goto done;
    code = reload(&view, &store, id, id != NULL);
    if (code) goto done;
    const char *repo = options->cwd;
    char *args[] = {"git", "rev-parse", "--show-toplevel", NULL};
    if (capture_git(options, args, &root) == 0 && root.size) {
        root.data[strcspn(root.data, "\r\n")] = 0;
        const char *slash = strrchr(root.data, '/');
        repo = slash && slash[1] ? slash + 1 : root.data;
    }
    bool interactive = !once && ui_is_terminal();
    if (interactive && !ui_enter()) {
        fputs("team: could not enter terminal mode\n", stderr);
        code = 125;
        goto done;
    }
    bool dirty = true;
    int previous_w = 0, previous_h = 0;
    for (;;) {
        if (options->interrupted()) { code = 130; break; }
        int w, h;
        ui_dimensions(&w, &h);
        w = width ? width : w > 300 ? 300 : w;
        h = height ? height : h > 120 ? 120 : h;
        bool too_small = w < 60 || h < 14;
        if (dirty || w != previous_w || h != previous_h) {
            if (too_small) {
                fputs(interactive ? "\033[H\033[JResize to at least 60x14 (q to quit)." :
                                    "Resize to at least 60x14.\n", stdout);
                fflush(stdout);
            } else {
                read_visible(&view, &store, h);
                ui_frame(&view, repo, w, h, interactive);
            }
            previous_w = w;
            previous_h = h;
            dirty = false;
        }
        if (!interactive) break;
        int key = ui_key();
        if (key == UI_EXIT || key == 'q') {
            if (options->interrupted()) code = 130;
            break;
        }
        if (key == UI_IDLE || too_small) continue;
        dirty = true;
        view.notice = NULL;
        if ((key == 'j' && view.selected + 1 < view.count) || (key == 'k' && view.selected)) {
            if (key == 'j') view.selected++; else view.selected--;
            if (!select_entry(&view, &store)) code = 125;
        } else if (key == 'u' || key == 'd') {
            size_t page = (size_t)(h - 6);
            view.scroll = key == 'd' ? view.scroll + page : view.scroll > page ? view.scroll - page : 0;
        } else if (key == 'R') {
            code = reload(&view, &store, view.record.id, false);
        } else if (key == 'n' || key == 's' || key == 'r') {
            code = action(&view, options, &store, key, clear_cancel);
        }
        if (code) break;
    }
done:
    ui_leave();
    run_record_free(&view.record);
    free(view.entries);
    free(view.detail.data);
    free(root.data);
    run_store_close(&store);
    return code;
}
