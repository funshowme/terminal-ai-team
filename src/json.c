#include "json.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static const char *space(const char *p)
{
    return p + strspn(p, " \t\r\n");
}

static int hex(char c)
{
    const char digits[] = "0123456789abcdefABCDEF";
    const char *digit = c == '\0' ? NULL : strchr(digits, c);
    if (digit == NULL) {
        return -1;
    }
    int index = (int)(digit - digits);
    return index < 16 ? index : index - 6;
}

static int hex4(const char *p)
{
    int value = 0;
    for (int i = 0; i < 4; i++) {
        int digit = hex(p[i]);
        if (digit < 0) {
            return -1;
        }
        value = value * 16 + digit;
    }
    return value;
}

static const char *string_end(const char *p)
{
    for (p++; *p != '"'; p++) {
        if ((unsigned char)*p < 32) {
            return NULL;
        }
        if (*p != '\\') {
            continue;
        }
        p++;
        if (*p == 'u') {
            if (hex4(p + 1) < 0) {
                return NULL;
            }
            p += 4;
        } else if (*p == '\0' || strchr("\"\\/bfnrt", *p) == NULL) {
            return NULL;
        }
    }
    return p + 1;
}

static bool digit(char c)
{
    return c >= '0' && c <= '9';
}

static const char *number_end(const char *p)
{
    p += *p == '-';
    if (*p == '0') {
        p++;
    } else {
        if (!digit(*p)) {
            return NULL;
        }
        while (digit(*p)) {
            p++;
        }
    }
    if (*p == '.') {
        if (!digit(*++p)) {
            return NULL;
        }
        while (digit(*p)) {
            p++;
        }
    }
    if (*p == 'e' || *p == 'E') {
        p++;
        p += *p == '+' || *p == '-';
        if (!digit(*p)) {
            return NULL;
        }
        while (digit(*p)) {
            p++;
        }
    }
    return p;
}

static const char *value_end(const char *p, int depth)
{
    if (depth >= 64) {
        return NULL;
    }
    const char *literal = NULL;
    switch (*p) {
    case '"':
        return string_end(p);
    case 't':
        literal = "true";
        break;
    case 'f':
        literal = "false";
        break;
    case 'n':
        literal = "null";
        break;
    case '{':
    case '[': {
        bool object = *p == '{';
        char close = object ? '}' : ']';
        p = space(p + 1);
        if (*p == close) {
            return p + 1;
        }
        for (;;) {
            if (object) {
                if (*p != '"' || (p = string_end(p)) == NULL) {
                    return NULL;
                }
                p = space(p);
                if (*p != ':') {
                    return NULL;
                }
                p = space(p + 1);
            }
            p = value_end(p, depth + 1);
            if (p == NULL) {
                return NULL;
            }
            p = space(p);
            if (*p == close) {
                return p + 1;
            }
            if (*p != ',') {
                return NULL;
            }
            p = space(p + 1);
        }
    }
    default:
        return number_end(p);
    }
    size_t length = strlen(literal);
    return strncmp(p, literal, length) == 0 ? p + length : NULL;
}

Json json_parse(const char *line)
{
    const char *begin = space(line);
    const char *end = value_end(begin, 0);
    return end != NULL && *space(end) == '\0' ? (Json){begin, end} : (Json){0};
}

Json json_member(Json object, const char *key)
{
    if (object.begin == NULL || *object.begin != '{') {
        return (Json){0};
    }
    size_t length = strlen(key);
    for (const char *p = space(object.begin + 1); *p == '"'; p = space(p + 1)) {
        const char *key_end = string_end(p);
        bool match = (size_t)(key_end - p) == length + 2 && memcmp(p + 1, key, length) == 0;
        const char *begin = space(space(key_end) + 1);
        const char *end = value_end(begin, 0);
        if (match) {
            return (Json){begin, end};
        }
        p = space(end);
        if (*p == '}') {
            break;
        }
    }
    return (Json){0};
}

/* Protocol enums and keys are emitted as plain ASCII by both CLIs. */
bool json_is(Json value, const char *literal)
{
    size_t length = strlen(literal);
    return value.begin != NULL && (size_t)(value.end - value.begin) == length
        && memcmp(value.begin, literal, length) == 0;
}

Json json_items(Json array)
{
    return array.begin != NULL && *array.begin == '['
        ? (Json){space(array.begin + 1), array.end} : (Json){0};
}

Json json_next(Json *items)
{
    const char *begin = items->begin;
    if (begin == NULL || *begin == ']') {
        return (Json){0};
    }
    const char *end = value_end(begin, 0);
    const char *delimiter = space(end);
    items->begin = *delimiter == ',' ? space(delimiter + 1) : delimiter;
    return (Json){begin, end};
}

bool json_empty_array(Json value)
{
    return value.begin != NULL && *value.begin == '[' && *space(value.begin + 1) == ']';
}

bool json_has_string(Json value)
{
    return value.begin != NULL && *value.begin == '"';
}

static char *utf8(char *out, uint32_t code)
{
    if (code == 0 || (code >= 0xd800 && code <= 0xdfff)) {
        code = 0xfffd;
    }
    if (code < 0x80) {
        *out++ = (char)code;
        return out;
    }
    if (code >= 0x10000) {
        *out++ = (char)(0xf0 | (code >> 18));
        *out++ = (char)(0x80 | ((code >> 12) & 0x3f));
    } else if (code >= 0x800) {
        *out++ = (char)(0xe0 | (code >> 12));
    }
    *out++ = (char)((code < 0x800 ? 0xc0 : 0x80) | ((code >> 6) & 0x3f));
    *out++ = (char)(0x80 | (code & 0x3f));
    return out;
}

char *json_string(Json value)
{
    if (!json_has_string(value)) {
        return NULL;
    }
    char *text = malloc((size_t)(value.end - value.begin));
    if (text == NULL) {
        return NULL;
    }
    char *out = text;
    const char *end = value.end - 1;
    for (const char *p = value.begin + 1; p < end; p++) {
        if (*p != '\\') {
            *out++ = *p;
            continue;
        }
        p++;
        if (*p == 'u') {
            uint32_t code = (uint32_t)hex4(p + 1);
            p += 4;
            if (code >= 0xd800 && code <= 0xdbff && end - p >= 7
                && p[1] == '\\' && p[2] == 'u') {
                uint32_t low = (uint32_t)hex4(p + 3);
                if (low >= 0xdc00 && low <= 0xdfff) {
                    code = 0x10000 + ((code - 0xd800) << 10) + low - 0xdc00;
                    p += 6;
                }
            }
            out = utf8(out, code);
        } else {
            const char escapes[] = "\"\\/bfnrt";
            *out++ = "\"\\/\b\f\n\r\t"[strchr(escapes, *p) - escapes];
        }
    }
    *out = '\0';
    return text;
}
