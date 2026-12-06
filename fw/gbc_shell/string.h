/* string.h — the two functions the shell firmware and w1link use (main.c
 * defines them): there is no C library on the shell's controller. */
#ifndef GBC_SHELL_STRING_H
#define GBC_SHELL_STRING_H
#include <stddef.h>
void *memcpy(void *d, const void *s, size_t n);
void *memset(void *d, int c, size_t n);
#endif
