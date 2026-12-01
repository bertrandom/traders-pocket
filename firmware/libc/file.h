/* The FILE behind stdio (libc.c's console streams, vfs.c's files). */
#ifndef _POCKET_FILE_H
#define _POCKET_FILE_H
#include <stdint.h>
struct vfs_node;
struct _pocket_file {
    int fd;                     /* 1 stdout, 2 stderr: the debug register; 3 a file */
    struct vfs_node *node;
    uint32_t pos;
    int writable;
};
#endif
