/* Minimal freestanding <string.h> stub for the Northstar compile line.
 * Only the prototypes the tested Northstar .c calls are declared; real
 * libc string functions are NOT implemented here.  Used only when the
 * host has no i386 musl/glibc sysroot headers available. */
#ifndef FS_STRING_H
#define FS_STRING_H
#include <stddef.h>
char  *strchr(const char *s, int c);
char  *strrchr(const char *s, int c);
size_t strlen(const char *s);
#endif
