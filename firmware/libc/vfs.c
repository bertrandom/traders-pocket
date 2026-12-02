/* The files the game sees, for the bare-metal firmware: stdio's fopen and
 * friends, opendir/readdir, stat and fnmatch over one flat directory.
 *
 * Two kinds of file:
 *   - the data pack (data slot 1, tools/mkpack.py), read-only, in SDRAM:
 *     "TRDPACK1", u32 count, then count x { char name[16]; u32 off, size; };
 *   - files in RAM, writable, made by fopen for writing (an existing pack
 *     file is copied in first).
 * Directories in a path are ignored (DOS's C:\TRADERS is the only one), and
 * names compare without case, as on DOS.
 *
 * One file is kept across power-off: SAVEGAME.DAT, in the save RAM (data
 * slot 2, the Pocket's traders.sav): "TRS1", u32 length, the file. It is
 * read at start-up and written back each time the game closes it. */
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <dirent.h>
#include <sys/stat.h>
#include <fnmatch.h>
#include <time.h>
#include "file.h"
#include "vfs.h"

#define MAX_NODES   96
#define MAX_FILES   24
#define RAM_FILE_CAP (64 * 1024)        /* a DOS read or write is under 64 KiB */

typedef struct vfs_node {
    char name[16];
    uint8_t *data;
    uint32_t size, cap;                 /* cap 0: read-only (the pack) */
    int used;
} vfs_node;

static vfs_node s_nodes[MAX_NODES];
static struct _pocket_file s_files[MAX_FILES];
static uint8_t *s_save;
static uint32_t s_save_size;

#define SAVE_MAGIC 0x31535254u          /* "TRS1" */
static const char *const s_persist = "SAVEGAME.DAT";

static int name_eq(const char *a, const char *b)
{
    for (;; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'a' && x <= 'z') x = (char)(x - 32);
        if (y >= 'a' && y <= 'z') y = (char)(y - 32);
        if (x != y) return 0;
        if (!x) return 1;
    }
}

static const char *base_name(const char *path)
{
    const char *b = path;
    for (const char *p = path; *p; p++) if (*p == '/' || *p == '\\' || *p == ':') b = p + 1;
    return b;
}

static vfs_node *find(const char *path)
{
    const char *n = base_name(path);
    for (int i = 0; i < MAX_NODES; i++)
        if (s_nodes[i].used && name_eq(s_nodes[i].name, n)) return &s_nodes[i];
    return NULL;
}

static vfs_node *add(const char *name)
{
    for (int i = 0; i < MAX_NODES; i++)
        if (!s_nodes[i].used) {
            vfs_node *v = &s_nodes[i];
            memset(v, 0, sizeof *v);
            v->used = 1;
            strncpy(v->name, base_name(name), sizeof v->name - 1);
            return v;
        }
    return NULL;
}

/* a RAM copy of v (or an empty file), writable */
static int make_writable(vfs_node *v)
{
    if (v->cap) return 1;
    uint8_t *d = malloc(RAM_FILE_CAP);   /* the bump allocator never frees: */
    if (!d) return 0;                    /* each name is made writable once */
    uint32_t n = v->size < RAM_FILE_CAP ? v->size : RAM_FILE_CAP;
    if (n) memcpy(d, v->data, n);
    v->data = d; v->size = n; v->cap = RAM_FILE_CAP;
    return 1;
}

int vfs_init(const uint8_t *pack, uint8_t *save, uint32_t save_size)
{
    s_save = save; s_save_size = save_size;
    memset(s_nodes, 0, sizeof s_nodes);
    memset(s_files, 0, sizeof s_files);
    if (memcmp(pack, "TRDPACK1", 8) != 0) return -1;
    uint32_t n;
    memcpy(&n, pack + 8, 4);
    for (uint32_t i = 0; i < n && i < MAX_NODES; i++) {
        struct { char name[16]; uint32_t off, size; } e;
        memcpy(&e, pack + 12 + i * sizeof e, sizeof e);
        e.name[15] = 0;
        vfs_node *v = add(e.name);
        if (!v) break;
        v->data = (uint8_t *)pack + e.off;
        v->size = e.size;
    }
    vfs_reload_save();
    return 0;
}

/* the saved game from the save RAM (at start, and after a save state was
 * loaded: the save RAM is not in a save state, and holds the latest) */
void vfs_reload_save(void)
{
    uint32_t magic, len;
    if (!s_save) return;
    memcpy(&magic, s_save, 4);
    memcpy(&len, s_save + 4, 4);
    if (magic == SAVE_MAGIC && len > 0 && len <= s_save_size - 8) {
        vfs_node *v = find(s_persist);
        if (!v) v = add(s_persist);
        if (v && make_writable(v)) { memcpy(v->data, s_save + 8, len); v->size = len; }
    }
}

static void persist(vfs_node *v)
{
    if (!s_save || !name_eq(v->name, s_persist) || v->size > s_save_size - 8) return;
    uint32_t magic = SAVE_MAGIC, len = v->size;
    memcpy(s_save + 8, v->data, len);
    memcpy(s_save + 4, &len, 4);
    memcpy(s_save, &magic, 4);
}

/* ---- stdio ---------------------------------------------------------- */

FILE *fopen(const char *name, const char *mode)
{
    int wr = strchr(mode, 'w') || strchr(mode, '+') || strchr(mode, 'a');
    vfs_node *v = find(name);
    if (!v) {
        if (!wr || mode[0] == 'r') return NULL;      /* "r", "r+" need the file */
        if (!(v = add(name))) return NULL;
    }
    /* "r+" (the game opens its data files read-write) copies the file into
     * RAM only when it is written to (fwrite): an untouched copy would be
     * 64 KiB of every save state */
    if (wr && mode[0] != 'r' && !make_writable(v)) return NULL;
    if (mode[0] == 'w') v->size = 0;
    for (int i = 0; i < MAX_FILES; i++)
        if (!s_files[i].fd) {
            FILE *f = &s_files[i];
            f->fd = 3; f->node = v; f->writable = wr;
            f->pos = mode[0] == 'a' ? v->size : 0;
            return f;
        }
    return NULL;
}

int fclose(FILE *f)
{
    if (!f || f->fd != 3) return 0;
    if (f->writable) persist(f->node);
    f->fd = 0;
    return 0;
}

size_t fread(void *p, size_t s, size_t n, FILE *f)
{
    if (!f || f->fd != 3 || s == 0) return 0;
    vfs_node *v = f->node;
    uint32_t want = (uint32_t)(s * n), left = f->pos < v->size ? v->size - f->pos : 0;
    if (want > left) want = left - left % (uint32_t)s;
    memcpy(p, v->data + f->pos, want);
    f->pos += want;
    return want / s;
}

size_t fwrite(const void *p, size_t s, size_t n, FILE *f)
{
    if (!f) return 0;
    if (f->fd == 1 || f->fd == 2) {
        const char *c = p;
        for (size_t i = 0; i < s * n; i++) fputc(c[i], f);
        return n;
    }
    if (f->fd != 3 || !f->writable || s == 0) return 0;
    vfs_node *v = f->node;
    if (!v->cap && !make_writable(v)) return 0;
    uint32_t want = (uint32_t)(s * n);
    if (f->pos >= v->cap) return 0;
    if (want > v->cap - f->pos) want = (v->cap - f->pos) / (uint32_t)s * (uint32_t)s;
    if (f->pos > v->size) memset(v->data + v->size, 0, f->pos - v->size);
    memcpy(v->data + f->pos, p, want);
    f->pos += want;
    if (f->pos > v->size) v->size = f->pos;
    return want / s;
}

int fseek(FILE *f, long off, int whence)
{
    if (!f || f->fd != 3) return -1;
    long base = whence == SEEK_END ? (long)f->node->size : whence == SEEK_CUR ? (long)f->pos : 0;
    if (base + off < 0) return -1;
    f->pos = (uint32_t)(base + off);
    return 0;
}

long ftell(FILE *f) { return f && f->fd == 3 ? (long)f->pos : -1; }

int remove(const char *name)
{
    vfs_node *v = find(name);
    if (!v) return -1;
    v->used = 0;
    return 0;
}

int fscanf(FILE *f, const char *fmt, ...) { (void)f; (void)fmt; return EOF; }

/* ---- directories ------------------------------------------------------ */

struct _pocket_dir { int next; struct dirent ent; };
static struct _pocket_dir s_dir;

DIR *opendir(const char *path) { (void)path; s_dir.next = 0; return &s_dir; }

struct dirent *readdir(DIR *d)
{
    while (d->next < MAX_NODES) {
        vfs_node *v = &s_nodes[d->next++];
        if (v->used) { memcpy(d->ent.d_name, v->name, sizeof v->name); return &d->ent; }
    }
    return NULL;
}

int closedir(DIR *d) { (void)d; return 0; }

int stat(const char *path, struct stat *st)
{
    const char *b = base_name(path);
    if (!*b || strcmp(b, ".") == 0) { st->st_mode = S_IFDIR; st->st_size = 0; return 0; }
    vfs_node *v = find(path);
    if (!v) return -1;
    st->st_mode = S_IFREG;
    st->st_size = (long)v->size;
    return 0;
}

/* '*' and '?' (FindFirst's patterns), exact case */
int fnmatch(const char *p, const char *s, int flags)
{
    (void)flags;
    for (; *p; p++, s++) {
        if (*p == '*') {
            while (p[1] == '*') p++;
            if (!p[1]) return 0;
            for (; *s; s++) if (fnmatch(p + 1, s, 0) == 0) return 0;
            return FNM_NOMATCH;
        }
        if (!*s || (*p != '?' && *p != *s)) return FNM_NOMATCH;
    }
    return *s ? FNM_NOMATCH : 0;
}

/* ---- time: no clock on the SoC; the game only shows the date ----------- */
time_t time(time_t *t) { if (t) *t = 0; return 0; }
struct tm *localtime(const time_t *t)
{
    static struct tm tm = { 0, 0, 12, 24, 0, 92, 5, 23, 0 };   /* 24 Jan 1992, noon */
    (void)t;
    return &tm;
}
