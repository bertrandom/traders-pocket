#ifndef _POCKET_SYS_STAT_H
#define _POCKET_SYS_STAT_H
#include <stdint.h>
struct stat { uint32_t st_mode; long st_size; };
#define S_IFREG 0100000
#define S_IFDIR 0040000
#define S_ISREG(m) (((m) & 0170000) == S_IFREG)
#define S_ISDIR(m) (((m) & 0170000) == S_IFDIR)
int stat(const char *path, struct stat *st);
#endif
