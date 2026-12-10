/* The switches the launcher and gl_env.txt hand over, as NAME=VALUE pairs.
 *
 * Two things on the phone set environment variables that the runtime reads: the
 * launcher's graphics settings (jni.c -> android_config.switches) and gl_env.txt in
 * the game folder. Both arrive as text and both mean the same thing, so the parsing
 * lives in one place here — and it is in a file of its own so that it can be tested
 * on a PC (test/env_check.c) without a phone.
 */
#ifndef ANDROID_ENV_H
#define ANDROID_ENV_H
#include <stddef.h>

/* Called once per pair, in the order they appear in the text. */
typedef void (*AndroidEnvFn)(const char *name, const char *value, void *arg);

/* Walks the pairs in text: one per line, or separated by ';'. Leading and trailing
 * spaces go, "NAME = VALUE" is as good as "NAME=VALUE", '\r' at the end of a line
 * (a file written on Windows) is dropped, a line starting with '#' is a comment, and
 * a line without '=' is skipped. Returns how many pairs were passed to fn.
 *
 * Nothing is put into the environment here: that is the caller's business, so that
 * the parser itself can be tested anywhere. */
int android_env_each(const char *text, AndroidEnvFn fn, void *arg);

#endif
