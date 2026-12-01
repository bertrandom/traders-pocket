#include <stdio.h>
#include <stdlib.h>
int vfs_fputc(int c, void *f) { (void)f; return putchar(c); }
void *vfs_malloc(size_t n) { return malloc(n); }
