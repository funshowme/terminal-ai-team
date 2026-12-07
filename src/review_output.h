#ifndef TEAM_REVIEW_OUTPUT_H
#define TEAM_REVIEW_OUTPUT_H

#include <stdbool.h>
#include <stdio.h>

void review_write(FILE *output, const char *text, bool formatted);
void review_write_for(FILE *output, const char *reviewer, const char *text, bool formatted);
void review_print(const char *text);
void review_print_for(const char *reviewer, const char *text);

#endif
