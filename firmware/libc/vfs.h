/* vfs.c: the game's files (data pack + RAM files + the saved game). */
#ifndef _POCKET_VFS_H
#define _POCKET_VFS_H
#include <stdint.h>
/* 0, or -1 if the pack is not there */
int vfs_init(const uint8_t *pack, uint8_t *save, uint32_t save_size);
void vfs_reload_save(void);     /* SAVEGAME.DAT from the save RAM again */
#endif
