#include "runner.h"
#include "process.h"

#include <stdio.h>

int run_process(const RunOptions *options)
{
    Process process;
    if (options->interrupted()) {
        fputs("team: cancelled\n", stderr);
        return 130;
    }
    if (process_start(&process, options->cwd, options->args,
                      options->input, options->input_size) != 0) {
        fputs("team: could not start command or open its working directory\n", stderr);
        return 125;
    }

    FILE *streams[] = {stdout, stderr};
    bool ended[] = {false, false};
    bool cancelled = false;
    uint64_t start = process_now_ms();
    int result = 125;
    for (;;) {
        bool received = false;
        for (int stream = 0; stream < 2; stream++) {
            if (ended[stream]) {
                continue;
            }
            char buffer[4096];
            int length = process_read(&process, stream, buffer, sizeof(buffer));
            if (length == PROCESS_READ_ERROR) {
                fputs("team: could not read child output\n", stderr);
                goto done;
            }
            if (length == PROCESS_READ_EOF) {
                ended[stream] = true;
            }
            if (length > 0) {
                bool written = options->output != NULL
                    ? options->output(options->context, stream, buffer, (size_t)length)
                    : fwrite(buffer, 1, (size_t)length, streams[stream]) == (size_t)length
                      && fflush(streams[stream]) != EOF;
                if (!written) {
                    goto done;
                }
                received = true;
            }
        }

        int exit_code;
        int status = process_status(&process, &exit_code);
        if (status < 0) {
            fputs("team: could not read child exit status\n", stderr);
            goto done;
        }
        bool interrupted = options->interrupted();
        if (status > 0 && ended[0] && ended[1] && (!interrupted || cancelled)) {
            result = cancelled ? result : exit_code;
            break;
        }
        uint64_t elapsed = process_now_ms() - start;
        if (!cancelled && (interrupted || elapsed >= options->timeout_ms)) {
            if (process_cancel(&process) != 0) {
                fputs("team: could not terminate child processes\n", stderr);
                goto done;
            }
            result = interrupted ? 130 : 124;
            fputs(interrupted ? "team: cancelled\n" : "team: command timed out\n", stderr);
            start = process_now_ms();
            cancelled = true;
        } else if (cancelled && elapsed >= 2000) {
            break;
        }
        if (!received) {
            process_pause();
        }
    }

done:
    process_close(&process);
    return result;
}
