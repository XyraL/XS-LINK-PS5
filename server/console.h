/* Text in and out, without ever waiting for it while the server runs. */
#ifndef CONSOLE_H
#define CONSOLE_H

#include <stddef.h>

void say(const char *format, ...);

/* Whether somebody can answer. */
int has_reader(void);
int ask(const char *question, char *out, size_t room);

/* Returns 1 when there is a new line. */
int read_line(char *out, size_t room);

void pause_for(int milliseconds);

#endif
