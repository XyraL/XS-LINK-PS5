#include "console.h"

#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static void cut_end(char *line) {
    for (size_t size = strlen(line); size > 0 && (line[size - 1] == '\n' || line[size - 1] == '\r'); size--) {
        line[size - 1] = '\0';
    }
}

void say(const char *format, ...) {
    va_list values;
    va_start(values, format);
    vprintf(format, values);
    va_end(values);
    fflush(stdout);
}

int ask(const char *question, char *out, size_t room) {
    say("%s", question);
    if (!fgets(out, (int)room, stdin)) {
        return 0;
    }
    cut_end(out);
    return 1;
}

static int is_over;

int has_reader(void) {
    return isatty(0);
}

int read_line(char *out, size_t room) {
    struct pollfd input = {0, POLLIN, 0};
    if (is_over || poll(&input, 1, 0) <= 0) {
        return 0;
    }
    if (!fgets(out, (int)room, stdin)) {
        is_over = 1; /* started without one, as a service is */
        return 0;
    }
    cut_end(out);
    return 1;
}

void pause_for(int milliseconds) {
    const struct timespec length = {milliseconds / 1000, (long)(milliseconds % 1000) * 1000000L};
    nanosleep(&length, 0);
}
