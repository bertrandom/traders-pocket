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
 * the code and constant data, and a load with another one is ignored.
 *
 * The RAM and the heap are packed, as the Pocket reads the whole blob over
 * its bridge and writes it to the card: much of it is zero (the DOS memory
 * above the game, buffers). Words, in records: a word (zeros << 16 | literals),
 * that many zero words, then the literal words. They are unpacked in C, as
 * that code's own variables are on the stack, not in what it unpacks; the
 * stack (a few hundred bytes) stays as it is, for ss_resume. */
#include "pocket_hw.h"
#include <stdint.h>
#include <string.h>

#define SS_MAGIC   0x53535254u          /* 'TRSS' */
#define SS_VERSION 2u
#define SS_NREG    3

typedef struct { uint32_t dst, len, src, plen; } SsRegion;  /* plen: packed bytes, 0 raw */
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

/* n words at src packed to dst, at most cap bytes: the bytes written, or 0 */
static uint32_t pack(uint32_t *dst, const uint32_t *src, uint32_t n, uint32_t cap)
{
    uint32_t *o = dst, *end = dst + cap / 4, i = 0;
    while (i < n) {
        uint32_t z = 0, l = 0;
        while (i + z < n && z < 0xFFFF && src[i + z] == 0) z++;
        uint32_t j = i + z;
        /* literals up to a pair of zero words (one alone is cheaper inline) */
        while (j + l < n && l < 0xFFFF &&
               !(src[j + l] == 0 && (j + l + 1 >= n || src[j + l + 1] == 0))) l++;
        if (o + 1 + l > end) return 0;
        *o++ = z << 16 | l;
        for (uint32_t k = 0; k < l; k++) *o++ = src[j + k];
        i = j + l;
    }
    return (uint32_t)(o - dst) * 4;
}

/* the other way; 1 when the records filled exactly n words */
static int unpack(uint32_t *dst, const uint32_t *src, uint32_t n, uint32_t plen)
{
    const uint32_t *in = src, *in_end = src + plen / 4;
    uint32_t i = 0;
    while (i < n) {
        if (in >= in_end) return 0;
        uint32_t t = *in++, z = t >> 16, l = t & 0xFFFF;
        if (z + l > n - i || (uint32_t)(in_end - in) < l) return 0;
        while (z--) dst[i++] = 0;
        while (l--) dst[i++] = *in++;
    }
    return in == in_end;
}

/* the changing RAM into a blob at base (a header, then the regions):
 * .data to the heap's end (packed), and the stack from here up (this
 * function's callers included: noinline, so that its frame is below
 * theirs) */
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
        SsRegion *r = &h->reg[i];
        r->src = base + at;
        r->plen = 0;
        if (i < 2) {                    /* the RAM and the heap: packed */
            r->plen = pack((uint32_t *)(uintptr_t)r->src, (const uint32_t *)(uintptr_t)r->dst,
                           r->len / 4, STAGE_SIZE - at);
            if (!r->plen) return STAGE_SIZE + 1;            /* (never: it shrinks) */
            at = (at + r->plen + 15) & ~15u;
        } else {
            memcpy((void *)(uintptr_t)r->src, (const void *)(uintptr_t)r->dst, r->len);
            at = (at + r->len + 15) & ~15u;
        }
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
    uint32_t stored = r->plen ? r->plen : r->len;
    return r->len % 4 == 0 && r->dst % 4 == 0 && r->src % 4 == 0 && r->plen % 4 == 0 &&
           r->dst >= ram0 && r->dst <= ram1 && r->len <= ram1 - r->dst &&
           r->src >= STAGE_BASE && stored <= STAGE_SIZE && r->src - STAGE_BASE <= STAGE_SIZE - stored;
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
        if (!region_ok(&h->reg[i]) || (i < 2) != (h->reg[i].plen != 0)) return;
    /* from here the RAM is being replaced: no going back. The packed
     * regions first (this code's variables are on the stack, which they do
     * not include), then the stack itself in ss_resume, which returns into
     * the poll that saved. */
    __asm__ volatile ("csrci mstatus, 8");
    for (uint32_t i = 0; i < 2; i++) {
        const SsRegion *r = &h->reg[i];
        if (!unpack((uint32_t *)(uintptr_t)r->dst, (const uint32_t *)(uintptr_t)r->src, r->len / 4, r->plen)) {
            hw_wr(R_SS_CTRL, 2);
            for (;;) { }                /* half loaded: nothing sane to return to */
        }
    }
    ss_resume(&h->reg[2], 1, &s_ctx);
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
