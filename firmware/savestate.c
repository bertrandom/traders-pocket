/* Save states, for the Pocket's sleep (and its Memories).
 * (From the SkyRoads core's savestate.c, without its music player.)
 *
 * The machine is the firmware's RAM plus a little hardware. A save state
 * ("blob") is the RAM that changes, from .data to the heap's end (the DOS
 * memory, the lifted CPU, vga.c's planes, the files in RAM) and the stack
 * in use, copied into the SDRAM's staging area (STAGE_BASE), which the
 * Pocket reads over the bridge; the hardware that the CPU cannot read back
 * (the VRAM is copied into RAM first; the palette, the OPL2's registers,
 * the speaker, the volume) is put back by pocket.c and pocket_audio.c.
 *
 * Traders' firmware has no interrupts: everything happens in the poll the
 * lifted code makes (pocket.c, pump()), and that is where a state is saved
 * and loaded. ss_setjmp records where; loading copies the RAM back from the
 * staging area (ss_resume, crt0.S: no stack while the stack is overwritten)
 * and returns a second time from that ss_setjmp, so the poll that saved
 * returns into the game where it was. A load is taken at start-up (waking
 * from sleep: the core has just been loaded) or in the poll (a Memory
 * loaded while the game runs).
 *
 * The blob is only good for the same firmware: its header has a hash of
 * the code and constant data, and a load with another one is ignored. */
#include "pocket_hw.h"
#include <stdint.h>
#include <string.h>

#define SS_MAGIC   0x53535254u          /* 'TRSS' */
#define SS_VERSION 1u
#define SS_NREG    3

typedef struct { uint32_t dst, len, src; } SsRegion;
typedef struct {
    uint32_t magic, version, build, nreg;
    SsRegion reg[SS_NREG];
    uint32_t total;
} SsHeader;
typedef struct { uint32_t r[16]; } SsCtx;

int  ss_setjmp(SsCtx *ctx);                                     /* crt0.S */
void ss_resume(const SsRegion *r, uint32_t n, SsCtx *ctx);      /* crt0.S */
void ss_platform_save(void);                                    /* pocket.c */
void ss_platform_restore(void);
char *libc_brk(void);

extern char _start[], __data_start[], _end[], _stack_top[];

static SsCtx s_ctx;

/* FNV-1a over the code and constant data, a word at a time: about 6 MB
 * (the lifted game), so worked out once per start */
static uint32_t build_hash(void)
{
    static uint32_t hash;
    if (hash) return hash;
    const uint32_t *p = (const uint32_t *)(uintptr_t)_start;
    const uint32_t *e = (const uint32_t *)(uintptr_t)__data_start;
    uint32_t h = 2166136261u;
    while (p < e) h = (h ^ *p++) * 16777619u;
    return hash = h ? h : 1;
}

/* write the data cache back: it is direct mapped, 32 KiB of 16-byte
 * lines, so reading 32 KiB of the (read-only) data pack replaces every
 * line, writing back the dirty ones */
static void dcache_evict(void)
{
    const volatile uint32_t *p = (const volatile uint32_t *)(uintptr_t)PACK_BASE;
    for (uint32_t i = 0; i < 32768 / 4; i += 4) (void)p[i];
}

/* the changing RAM into a blob at base (a header, then the regions):
 * .data to the heap's end, and the stack from here up (this function's
 * callers included: noinline, so that its frame is below theirs) */
static __attribute__((noinline)) uint32_t snapshot(uint32_t base)
{
    SsHeader *h = (SsHeader *)(uintptr_t)base;
    uint32_t sp, at;
    __asm__ volatile ("mv %0, sp" : "=r"(sp));
    sp &= ~15u;
    h->reg[0].dst = (uint32_t)(uintptr_t)__data_start;
    h->reg[0].len = (uint32_t)((uintptr_t)_end - (uintptr_t)__data_start + 3) & ~3u;
    h->reg[1].dst = ((uint32_t)(uintptr_t)_end + 3) & ~3u;
    h->reg[1].len = (uint32_t)((uintptr_t)libc_brk() - h->reg[1].dst + 3) & ~3u;
    h->reg[2].dst = sp;
    h->reg[2].len = (uint32_t)(uintptr_t)_stack_top - sp;
    at = (sizeof *h + 15) & ~15u;
    for (uint32_t i = 0; i < SS_NREG; i++) {
        h->reg[i].src = base + at;
        memcpy((void *)(uintptr_t)h->reg[i].src, (const void *)(uintptr_t)h->reg[i].dst, h->reg[i].len);
        at = (at + h->reg[i].len + 15) & ~15u;
    }
    h->magic = SS_MAGIC;
    h->version = SS_VERSION;
    h->build = build_hash();
    h->nreg = SS_NREG;
    h->total = at;
    return at;
}

static void ss_save(void)
{
    ss_platform_save();
    if (ss_setjmp(&s_ctx)) {            /* the second return: a load */
        ss_platform_restore();
        return;
    }
    uint32_t total = snapshot(STAGE_BASE);
    if (total > STAGE_SIZE) {           /* (never: about 3 MB) */
        hw_wr(R_SS_CTRL, 2);
        return;
    }
    dcache_evict();                     /* the bridge reads the SDRAM */
    hw_wr(R_SS_SIZE, total);
    hw_wr(R_SS_CTRL, 1);
}

static int region_ok(const SsRegion *r)
{
    uint32_t ram0 = (uint32_t)(uintptr_t)__data_start, ram1 = (uint32_t)(uintptr_t)_stack_top;
    return r->len % 4 == 0 && r->dst % 4 == 0 && r->src % 4 == 0 &&
           r->dst >= ram0 && r->dst <= ram1 && r->len <= ram1 - r->dst &&
           r->src >= STAGE_BASE && r->len <= STAGE_SIZE && r->src - STAGE_BASE <= STAGE_SIZE - r->len;
}

/* a blob was written to the staging area: put it back and carry on from
 * where it was saved (does not return), or ignore it */
static void ss_load(void)
{
    const SsHeader *h = (const SsHeader *)(uintptr_t)STAGE_BASE;
    hw_wr(R_SS_CTRL, 4);
    dcache_evict();                     /* nothing stale of the staging area */
    if (h->magic != SS_MAGIC || h->version != SS_VERSION || h->nreg != SS_NREG ||
        h->build != build_hash())
        return;
    for (uint32_t i = 0; i < SS_NREG; i++)
        if (!region_ok(&h->reg[i])) return;
    ss_resume(h->reg, SS_NREG, &s_ctx);
}

/* pocket.c: in the poll, once a retrace */
void ss_poll(void)
{
    uint32_t st = hw_rd(R_SS_STATUS);
    if (st & 2) ss_load();
    if (st & 1) ss_save();
}

/* pocket.c: at start-up, before the game (a save request waits for the
 * poll, which is where a save must be made) */
void ss_boot(void)
{
    if (hw_rd(R_SS_STATUS) & 2) ss_load();
}
