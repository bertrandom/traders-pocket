/* libc/vfs.c natively on the Mac (make test-vfs): the pack, the saved game
 * through the save RAM and a power cycle, the directory and FindFirst's
 * pattern match. vfs.c is built against the firmware's own headers with its
 * stdio names prefixed vfs_ (see the Makefile). */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>
typedef struct _pocket_file VFILE;
typedef struct _pocket_dir VDIR;
struct vdirent { char d_name[16]; };
VFILE *vfs_fopen(const char *, const char *); int vfs_fclose(VFILE *);
size_t vfs_fread(void *, size_t, size_t, VFILE *); size_t vfs_fwrite(const void *, size_t, size_t, VFILE *);
int vfs_fseek(VFILE *, long, int); long vfs_ftell(VFILE *);
VDIR *vfs_opendir(const char *); struct vdirent *vfs_readdir(VDIR *);
int vfs_fnmatch(const char *, const char *, int);
int vfs_init(const uint8_t *, uint8_t *, uint32_t);
int main(void) {
    static uint8_t pack[256], save[4096]; memset(save, 0xFF, sizeof save);
    memcpy(pack, "TRDPACK1", 8); uint32_t n = 2; memcpy(pack + 8, &n, 4);
    struct { char name[16]; uint32_t off, size; } e[2] = {{"T.EXE", 64, 4}, {"V-MENU.PP", 68, 3}};
    memcpy(pack + 12, e, sizeof e); memcpy(pack + 64, "MZab", 4); memcpy(pack + 68, "PPx", 3);
    if (vfs_init(pack, save, 4096)) { puts("init failed"); return 1; }
    VFILE *f = vfs_fopen("/SAVEGAME.DAT", "rb"); printf("savegame before: %s\n", f ? "exists (BAD)" : "absent (ok)");
    char buf[16] = {0}; f = vfs_fopen("/t.exe", "rb"); vfs_fread(buf, 1, 4, f); vfs_fclose(f); printf("t.exe: %.4s\n", buf);
    vfs_fseek(f = vfs_fopen("/T.EXE", "rb"), -2, SEEK_END); printf("seek end-2 -> %ld\n", vfs_ftell(f)); vfs_fclose(f);
    uint8_t data[2304]; for (int i = 0; i < 2304; i++) data[i] = (uint8_t)(i * 13);
    f = vfs_fopen("/SAVEGAME.DAT", "wb"); size_t w = vfs_fwrite(data, 1, 2304, f); vfs_fclose(f);
    printf("wrote %zu; save RAM: %.4s len %u\n", w, save, save[4] | save[5] << 8);
    if (vfs_init(pack, save, 4096)) return 1;                       /* power cycle */
    uint8_t back[2400]; f = vfs_fopen("/SAVEGAME.DAT", "rb"); size_t r = f ? vfs_fread(back, 1, 2400, f) : 0;
    printf("after restart: read %zu, %s\n", r, r == 2304 && !memcmp(back, data, 2304) ? "same (ok)" : "DIFFERENT");
    vfs_fclose(f);
    /* a second save, as Turbo C's open(O_CREAT|O_TRUNC) does it once the file
     * exists: DOS 43h finds it (an "rb" probe), then 3Dh opens it "r+b" */
    for (int i = 0; i < 2304; i++) data[i] = (uint8_t)(i * 7 + 1);
    f = vfs_fopen("/SAVEGAME.DAT", "rb"); printf("43h probe: %s\n", f ? "found (ok)" : "MISSING"); vfs_fclose(f);
    f = vfs_fopen("/SAVEGAME.DAT", "r+b"); w = f ? vfs_fwrite(data, 1, 2304, f) : 0; vfs_fclose(f);
    if (vfs_init(pack, save, 4096)) return 1;                       /* power cycle */
    f = vfs_fopen("/SAVEGAME.DAT", "rb"); r = f ? vfs_fread(back, 1, 2400, f) : 0; vfs_fclose(f);
    printf("second save r+b: wrote %zu, read %zu, %s\n", w, r, r == 2304 && !memcmp(back, data, 2304) ? "same (ok)" : "DIFFERENT");
    VDIR *d = vfs_opendir("."); struct vdirent *de; int pp = 0;
    while ((de = vfs_readdir(d))) { char up[16]; strcpy(up, de->d_name); if (!vfs_fnmatch("*.PP", up, 0)) pp++; printf("dir: %s\n", de->d_name); }
    printf("*.PP matches %d (want 1)\n", pp);
    return 0;
}
