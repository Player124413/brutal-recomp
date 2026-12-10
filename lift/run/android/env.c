/* env.c: see env.h. */
#include <string.h>
#include "env.h"

enum { NAME_MAX = 64, VALUE_MAX = 256 };

static int space(char c) { return c == ' ' || c == '\t'; }

int android_env_each(const char *text, AndroidEnvFn fn, void *arg) {
    int count = 0;
    const char *p = text;
    if (!text || !fn) return 0;
    while (*p) {
        const char *end = p;
        while (*end && *end != '\n' && *end != ';') end++;
        const char *line = p;
        p = *end ? end + 1 : end;
        while (line < end && space(*line)) line++;
        while (end > line && (space(end[-1]) || end[-1] == '\r')) end--;
        if (line == end || *line == '#') continue;
        const char *eq = memchr(line, '=', (size_t)(end - line));
        if (!eq) continue;
        const char *name_end = eq;
        while (name_end > line && space(name_end[-1])) name_end--;
        /* a name with a space inside it is not a name: two switches on one line are
           a mistake worth skipping rather than half applying */
        for (const char *s = line; s < name_end; s++)
            if (space(*s)) { name_end = line; break; }
        if (name_end == line) continue;
        const char *value = eq + 1;
        while (value < end && space(*value)) value++;
        /* a second '=' means two switches on one line, which is a mistake worth
           skipping: "LIBGL_FB=1 LIBGL_SHRINK=2" would otherwise become the value
           "1 LIBGL_SHRINK=2", which is not a number and silently does nothing */
        if (memchr(value, '=', (size_t)(end - value))) continue;
        if ((size_t)(name_end - line) >= NAME_MAX || (size_t)(end - value) >= VALUE_MAX) continue;
        char name[NAME_MAX], body[VALUE_MAX];
        memcpy(name, line, (size_t)(name_end - line));
        name[name_end - line] = 0;
        memcpy(body, value, (size_t)(end - value));
        body[end - value] = 0;
        fn(name, body, arg);
        count++;
    }
    return count;
}
