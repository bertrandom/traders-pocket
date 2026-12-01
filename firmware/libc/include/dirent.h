#ifndef _POCKET_DIRENT_H
#define _POCKET_DIRENT_H
struct dirent { char d_name[16]; };
typedef struct _pocket_dir DIR;
DIR *opendir(const char *path);
struct dirent *readdir(DIR *d);
int closedir(DIR *d);
#endif
