#ifndef TEAM_JSON_H
#define TEAM_JSON_H

#include <stdbool.h>
#include <stddef.h>

/* A validated JSON value borrows storage from the full line. */
typedef struct {
    const char *begin;
    const char *end;
} Json;

Json json_parse(const char *line);
Json json_member(Json object, const char *key);
Json json_items(Json array);
Json json_next(Json *items);
bool json_is(Json value, const char *literal);
bool json_empty_array(Json value);
bool json_has_string(Json value);
char *json_string(Json value);

#endif
