#ifndef XL_TEST_H
#define XL_TEST_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int checks;
extern int failures;

#define CHECK(what)                                                                                                    \
    do {                                                                                                               \
        checks++;                                                                                                      \
        if (!(what)) {                                                                                                 \
            failures++;                                                                                                \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #what);                                                          \
        }                                                                                                              \
    } while (0)

#endif
