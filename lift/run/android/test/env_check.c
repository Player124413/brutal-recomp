/* The NAME=VALUE parser behind the launcher's graphics switches and gl_env.txt.
 *
 * Everything the phone tries out (LIBGL_FB, LIBGL_SHRINK, GL4ES=0, NOFLUSH) goes
 * through this one function, from two directions, so the mistakes that would be
 * silent on a phone are worth pinning down here: a switch that is not applied, a
 * comment that is, or a trailing '\r' from a file written on Windows that becomes
 * part of the value ("2\r" is not "2" and gl4es would fall back to its default).
 *
 * Run by run_tests.sh; prints what it checks and counts failures.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include "../env.h"

static int failures, seen;
static char got[64][160];

static void collect(const char *name, const char *value, void *arg) {
    (void)arg;
    if (seen < 64) snprintf(got[seen], sizeof got[seen], "%s=%s", name, value);
    seen++;
}

/* the pairs of text, joined with '|', for one line of output */
static const char *parse(const char *text) {
    static char all[1024];
    seen = 0;
    all[0] = 0;
    int n = android_env_each(text, collect, 0);
    for (int i = 0; i < seen; i++) {
        if (i) strcat(all, "|");
        strcat(all, got[i]);
    }
    if (n != seen) snprintf(all, sizeof all, "count says %d, callbacks %d", n, seen);
    return all;
}

static void check(const char *what, const char *text, const char *want) {
    const char *have = parse(text);
    if (strcmp(have, want)) {
        printf("  FAILED: %s\n    got  \"%s\"\n    want \"%s\"\n", what, have, want);
        failures++;
        return;
    }
    printf("  %-52s %s\n", what, *want ? want : "(nothing)");
}

int main(void) {
    check("one pair", "LIBGL_FB=2", "LIBGL_FB=2");
    check("semicolons, as jni.c sends them", "GL4ES=0;NOFLUSH=1", "GL4ES=0|NOFLUSH=1");
    check("newlines, as gl_env.txt is written", "GL4ES=0\nNOFLUSH=1\n", "GL4ES=0|NOFLUSH=1");
    check("spaces around the '='", "  LIBGL_FB = 2  ", "LIBGL_FB=2");
    check("a value with spaces", "RES=16 x 9", "RES=16 x 9");
    check("a CRLF file", "GL4ES=0\r\nNOFLUSH=1\r\n", "GL4ES=0|NOFLUSH=1");
    check("comments and blank lines",
          "# what the launcher does not show\n\nLIBGL_FB=1\n  # indented comment\nLIBGL_SHRINK=2\n",
          "LIBGL_FB=1|LIBGL_SHRINK=2");
    check("a line without '='", "LIBGL_FB=1\nnonsense\nLIBGL_USEVBO=0", "LIBGL_FB=1|LIBGL_USEVBO=0");
    check("an empty value is kept", "GL4ES=", "GL4ES=");
    check("no name", "=2", "");
    check("two switches on one line are a mistake", "LIBGL_FB=1 LIBGL_SHRINK=2", "");
    check("empty text", "", "");
    check("only whitespace", "  \n\t\n", "");
    check("a very long name is dropped",
          "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=1", "");
    check("the last word wins in the caller, both are passed on",
          "GL4ES=0;GL4ES=1", "GL4ES=0|GL4ES=1");

    /* the empty value case must not lose the name: setenv("GL4ES", "") is how a
       switch is switched off for one run */
    parse("GL4ES=");
    if (strcmp(got[0], "GL4ES=")) { printf("  FAILED: empty value kept as a pair\n"); failures++; }

    printf("%d checks, %d failed\n", 17, failures);
    return failures ? 1 : 0;
}
