/* As much of the C library as the server needs, to build it for Windows on Linux without the Windows kit. */
#ifndef SMALL_STRING_H
#define SMALL_STRING_H
#include <stddef.h>
void *memmove(void *to, const void *from, size_t size);
void *memcpy(void *to, const void *from, size_t size);
void *memset(void *to, int value, size_t size);
int memcmp(const void *a, const void *b, size_t size);
size_t strlen(const char *text);
char *strchr(const char *text, int letter);
int strcmp(const char *a, const char *b);
int strncmp(const char *a, const char *b, size_t size);
const char *strstr(const char *text, const char *part);
#endif
