/* Traders on the Analogue Pocket: the firmware's front end.
 *
 * The game is the lifted T.EXE and FXDRIVER.EXE (../traders-decomp,
 * src/recomp/gen and gen_fx) on the same machine the desktop build runs
 * (src/host/dos_host.c, vga.c, crt_native.c and pcrecomp's dos_compat.c),
 * compiled for the SoC's RV32 CPU. This file replaces the desktop's
 * main.c (SDL) and audio.c:
 *
 *   - time from the SoC's cycle counter;
 *   - the poll every lifted loop makes (RECOMP_TICK): buttons -> keys, the
 *     picture to the VRAM and the palette to the SoC at each 70 Hz retrace,
 *     then dos_host.c's INT 8 / INT 9 delivery;
 *   - the game's files from the data pack and SAVEGAME.DAT in the save RAM
 *     (libc/vfs.c).
 *
 * There are no interrupts: the CPU only ever runs the game, which polls.
 * Save states (the Pocket's sleep and Memories) are saved and loaded in
 * that poll too (savestate.c; ss_platform_save/restore below).
 *
 * The screen: the SoC's 64 KiB VRAM is mapped at g_mem + 0xA0000, the DOS
 * VGA memory. In mode 13h the game draws there directly; unchained (Mode X,
 * which Traders uses) its planes are in vga.c and vga_compose() copies the
 * displayed page there, once per retrace and only after a change. */
#include "recomp/cpu.h"
#include "recomp/runtime16.h"
#include "gen/recomp_all.h"
#include "host.h"
#include "pocket_hw.h"
#include "libc/vfs.h"
#include "host/gamefont.h"

#include <stdio.h>
#include <string.h>

void fx_dump_misses(const char *path);
extern int g_vga_dirty;

static CPU g_cpu_storage;
/* the DOS memory, 64 KiB aligned so that A0000 is a VRAM_BASE */
static uint8_t g_mem_raw[MEM_SIZE] __attribute__((aligned(65536)));
static uint32_t s_sys_hz;

/* ---- time ------------------------------------------------------------------ */

static uint64_t raw_cycles(void)
{
    uint32_t lo = hw_rd(R_CYCLES_LO);   /* latches HI */
    return ((uint64_t)hw_rd(R_CYCLES_HI) << 32) | lo;
}

/* the game's clock: the cycle counter, carried on across a save state
 * (waking starts the counter again at 0) */
static uint64_t s_cyc_off, s_cyc_saved;
static uint64_t cycles(void) { return raw_cycles() + s_cyc_off; }

/* microseconds: cycles * 1e6 / SYS_HZ, kept up incrementally so that each
 * call is a 32-bit division of the cycles since the last one (the CPU has no
 * 64-bit divide). Exact: the remainder is carried. */
uint64_t host_us(void)
{
    static uint64_t last_c, us;
    static uint32_t rem;                /* cycles not yet a whole microsecond */
    static uint32_t per_us;
    if (!per_us) { per_us = s_sys_hz / 1000u; last_c = cycles(); }
    uint64_t c = cycles();
    uint64_t d = c - last_c;
    last_c = c;
    if (d > 0x3FFFFFFFu) d = 0x3FFFFFFFu;            /* (never: polled far more often) */
    /* d * 1000 / per_ms with per_ms = SYS_HZ / 1000 (49152): in 32 bits for
     * d < 4M cycles, so split larger steps */
    uint32_t dd = (uint32_t)d;
    while (dd) {
        uint32_t step = dd > 4000000u ? 4000000u : dd;
        dd -= step;
        uint32_t t = step * 1000u + rem;
        us += t / per_us;
        rem = t % per_us;
    }
    return us;
}

/* ---- the end --------------------------------------------------------------- */

void plat_halt(int code);               /* crt0.S */

void host_on_exit(CPU *cpu)
{
    (void)cpu;
#ifdef POCKET_SIM
    fprintf(stderr, "[pocket] the game quit to DOS\n");
    plat_halt(0);
#endif
    /* On the Pocket there is no DOS to go back to (no button sends Q, the
     * main menu's Quit): keep the last picture. */
    for (;;) { }
}

void pocket_exception(uint32_t cause, uint32_t pc, uint32_t tval)
{
    fprintf(stderr, "exception %lu at pc %08lx (mtval %08lx)\n",
            (unsigned long)cause, (unsigned long)pc, (unsigned long)tval);
    plat_halt(128 + (int)(cause & 31));
}
#ifdef POCKET_SIM
/* profile (simulation): a 1 kHz timer interrupt counts where it found the
 * CPU, in 16-byte buckets of the firmware's code, and prints the counts
 * every 2 s ("prof <addr> <n>"; ../sim/profile.py sums them per function) */
#define PROF_BUCKETS (8u * 1024 * 1024 / 16)
static uint16_t s_prof[PROF_BUCKETS];
void pocket_timer_irq(void)
{
    static unsigned n;
    uint32_t pc;
    hw_wr(R_TIMER_ACK, 1);
    __asm__ volatile ("csrr %0, mepc" : "=r"(pc));
    pc = (pc - SDRAM_BASE) / 16;
    if (pc < PROF_BUCKETS && s_prof[pc] < 0xffff) s_prof[pc]++;
    if (++n % 2000 == 0) {
        fprintf(stderr, "prof-window %u\n", n / 2000);
        for (unsigned i = 0; i < PROF_BUCKETS; i++)
            if (s_prof[i]) { fprintf(stderr, "prof %08lx %u\n", (unsigned long)(SDRAM_BASE + i * 16), s_prof[i]); s_prof[i] = 0; }
    }
}
#else
void pocket_timer_irq(void) { hw_wr(R_TIMER_ACK, 1); }
#endif

/* ---- buttons -> keys ---------------------------------------------------------
 *
 * The game reads its own key table (its INT 9 handler: held keys by scancode)
 * and, in a few places, the BIOS buffer. Each menu reads its own few keys, so
 * the buttons send different keys on each one: g_screen (host/screen.h) says
 * which menu loop is running, set by the wrappers tools/lift_traders.py puts
 * around them; everything else is SCREEN_PLAY. The menus' text names the
 * buttons (tools/pocket_text.txt, applied to GERMAN.TXT in the data pack).
 *
 *   main menu     D-pad: players 1-4 (Up 1, Right 2, Down 3, Left 4), one
 *                 of them human at most (see players(), below)
 *                 Y difficulty (F6), X preferences (F7), Select disk menu
 *                 (F8), R info (F9), A or Start: start the game (Return)
 *   difficulty    A level (F1); at the custom level X Y L R Up Down set the
 *                 six items (F5-F10); B or Start back (Return)
 *   preferences   A B X Y L R: F1-F6, D-pad the playfield (cursor keys),
 *                 Select sound (S), Start back (Return)
 *   disk menu     A save (S), Y load (L), B or Start back (Return)
 *   warning       A continue the old game (V), Y new game (N)
 *   info          A, B or Start: back (Return)
 *   control menu  A or Start: continue (Return); the control sets are fixed
 *                 (a human player is on the D-pad and A: see players())
 *   calibration   B or Start: abort (Esc)
 *   play          D-pad cursor keys, A fire (Ins and Space), B Return,
 *                 Select Backspace (on the Weekly Balance: back to the main
 *                 menu), Start pause (P), hold L slower (keypad -), hold R
 *                 faster (keypad +), L + R + Start end the game (F10)
 *
 * A released button releases the keys it sent when it was pressed, whatever
 * the screen is by then.
 */
typedef struct { uint8_t sc[2]; uint8_t ascii; } Key;
#define K1(s, a)     { { s, 0 }, a }
#define K2(s, t, a)  { { s, t }, a }

enum { B_UP, B_DOWN, B_LEFT, B_RIGHT, B_A, B_B, B_X, B_Y, B_L, B_R, B_SELECT, B_START, NB };
static const uint32_t s_bit[NB] = { KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_A, KEY_B,
                                    KEY_X, KEY_Y, KEY_L1, KEY_R1, KEY_SELECT, KEY_START };

/* scancodes */
enum { SC_ESC = 0x01, SC_BKSP = 0x0E, SC_P = 0x19, SC_RET = 0x1C, SC_S = 0x1F, SC_L = 0x26,
       SC_V = 0x2F, SC_N = 0x31, SC_SPACE = 0x39, SC_F1 = 0x3B, SC_F2, SC_F3, SC_F4, SC_F5,
       SC_F6, SC_F7, SC_F8, SC_F9, SC_F10, SC_KPMINUS = 0x4A, SC_KPPLUS = 0x4E,
       SC_UP = 0x48, SC_LEFT = 0x4B, SC_RIGHT = 0x4D, SC_DOWN = 0x50, SC_INS = 0x52 };
#define RET   K1(SC_RET, 13)
#define NONE  K1(0, 0)

/*                        Up              Down            Left            Right
 *                        A               B               X               Y
 *                        L               R               Select          Start */
static const Key s_map[SCREEN_COUNT][NB] = {
    [SCREEN_PLAY] = {     K1(SC_UP, 0),   K1(SC_DOWN, 0), K1(SC_LEFT, 0), K1(SC_RIGHT, 0),
                          K2(SC_INS, SC_SPACE, ' '), RET, NONE,           NONE,
                          K1(SC_KPMINUS, '-'), K1(SC_KPPLUS, '+'), K1(SC_BKSP, 8), K1(SC_P, 'p') },
    [SCREEN_MAIN] = {     NONE,           NONE,           NONE,           NONE,   /* players() */
                          RET,            NONE,           K1(SC_F7, 0),   K1(SC_F6, 0),
                          NONE,           K1(SC_F9, 0),   K1(SC_F8, 0),   RET },
    [SCREEN_DIFFICULTY] = { K1(SC_F9, 0), K1(SC_F10, 0),  NONE,           NONE,
                          K1(SC_F1, 0),   RET,            K1(SC_F5, 0),   K1(SC_F6, 0),
                          K1(SC_F7, 0),   K1(SC_F8, 0),   NONE,           RET },
    [SCREEN_PREFS] = {    K1(SC_UP, 0),   K1(SC_DOWN, 0), K1(SC_LEFT, 0), K1(SC_RIGHT, 0),
                          K1(SC_F1, 0),   K1(SC_F2, 0),   K1(SC_F3, 0),   K1(SC_F4, 0),
                          K1(SC_F5, 0),   K1(SC_F6, 0),   K1(SC_S, 's'),  RET },
    [SCREEN_DISK] = {     NONE,           NONE,           NONE,           NONE,
                          K1(SC_S, 's'),  RET,            NONE,           K1(SC_L, 'l'),
                          NONE,           NONE,           NONE,           RET },
    [SCREEN_INFO] = {     NONE,           NONE,           NONE,           NONE,
                          RET,            RET,            NONE,           NONE,
                          NONE,           NONE,           NONE,           RET },
    [SCREEN_WARNING] = {  NONE,           NONE,           NONE,           NONE,
                          K1(SC_V, 'v'),  NONE,           NONE,           K1(SC_N, 'n'),
                          NONE,           NONE,           NONE,           NONE },
    [SCREEN_CONTROL] = {  NONE,           NONE,           NONE,           NONE,
                          RET,            NONE,           NONE,           NONE,
                          NONE,           NONE,           NONE,           RET },
    [SCREEN_CALIBRATE] = { NONE,          NONE,           NONE,           NONE,
                          NONE,           K1(SC_ESC, 27), NONE,           NONE,
                          NONE,           NONE,           NONE,           K1(SC_ESC, 27) },
};
static const Key s_end_game = K1(SC_F10, 0);   /* L + R + Start in play */

static Key s_down[NB];                   /* what each held button sent */

/* ---- one human player -------------------------------------------------------
 *
 * The Pocket has one controller, so at most one player is human, on control
 * set 4 (RIGHT KEYS: the cursor keys and Ins, which the D-pad and A send;
 * the menus call it POCKET D-PAD + A). The game's data (DS 2AD2, the
 * image's 29D2): 0840+i is player i's flag, 0 HUMAN or 1 COMPUTER, which
 * F1-F4 toggle in the main menu (2A18:037C, redrawing the line); 083C+i is
 * a human player's control set, 0-5, which F1-F4 step in the control menu.
 *
 * In the main menu the D-pad says which player should be human: Up 1,
 * Right 2, Down 3, Left 4. If that player is a computer, any other human
 * player is made a computer and that one human; if it is the human, it
 * becomes a computer (all four computers, as the original allows). The
 * changes are made with the game's own toggle: players() presses one F key
 * at a time and holds it until the player's flag has changed (or a second
 * has passed), so the menu redraws each line itself. While the main menu is
 * up, every control set is kept at 4, and more than one human (a game saved
 * elsewhere) is cut down to the first.
 */
#define GAME_DS     (0x29D2u + LOAD_SEG)
#define G_COMPUTER  0x0840               /* + player: 0 human, 1 computer */
#define G_CONTROL   0x083C               /* + player: control set */
#define CONTROL_POCKET 4                 /* RIGHT KEYS */

static const int8_t s_dpad_player[NB] = { [B_UP] = 0, [B_RIGHT] = 1, [B_DOWN] = 2, [B_LEFT] = 3,
                                          [B_A] = -1, [B_B] = -1, [B_X] = -1, [B_Y] = -1,
                                          [B_L] = -1, [B_R] = -1, [B_SELECT] = -1, [B_START] = -1 };
static int8_t s_want[4] = { -1, -1, -1, -1 };   /* the flag each player should get */
static int s_hold = -1, s_held_frames, s_gap;

static void choose_player(CPU *cpu, int k)
{
    const uint8_t *flag = cpu->mem + ((uint32_t)GAME_DS << 4) + G_COMPUTER;
    if (flag[k] == 0) {                  /* the human: becomes a computer */
        s_want[k] = 1;
        return;
    }
    for (int j = 0; j < 4; j++)
        s_want[j] = j == k ? 0 : flag[j] == 0 ? 1 : -1;
}

/* once a retrace */
static void players(CPU *cpu)
{
    uint8_t *ds = cpu->mem + ((uint32_t)GAME_DS << 4);
    uint8_t *flag = ds + G_COMPUTER;
    if (s_hold >= 0) {                   /* an F key down: until the game has toggled */
        if (flag[s_hold] == (uint8_t)s_want[s_hold] || ++s_held_frames > 70) {
            host_key((uint8_t)(SC_F1 + s_hold), 0, 0);
            s_want[s_hold] = -1;
            s_hold = -1;
            s_gap = 3;                   /* let the menu see the release */
        }
        return;
    }
    if (s_gap > 0) { s_gap--; return; }
    if (g_screen != SCREEN_MAIN) {
        for (int j = 0; j < 4; j++) s_want[j] = -1;
        return;
    }
    int humans = 0;
    for (int j = 0; j < 4; j++) {
        ds[G_CONTROL + j] = CONTROL_POCKET;
        if (flag[j] == 0 && humans++ && s_want[j] < 0) s_want[j] = 1;
    }
    /* computers first, then the new human */
    for (int pass = 1; pass >= 0; pass--)
        for (int j = 0; j < 4; j++) {
            if (s_want[j] != pass) continue;
            if (flag[j] == (uint8_t)pass) { s_want[j] = -1; continue; }
            host_key((uint8_t)(SC_F1 + j), 0, 1);
            s_hold = j;
            s_held_frames = 0;
            return;
        }
}

static void poll_buttons(CPU *cpu)
{
    static uint32_t last;
    uint32_t now = hw_rd(R_KEYS), changed = now ^ last;
    last = now;
    if (!changed) return;
    int scr = g_screen;
    if (scr < 0 || scr >= SCREEN_COUNT) scr = SCREEN_PLAY;
    for (int i = 0; i < NB; i++) {
        if (!(changed & s_bit[i])) continue;
        if (now & s_bit[i]) {
            if (scr == SCREEN_MAIN && s_dpad_player[i] >= 0) {
                choose_player(cpu, s_dpad_player[i]);
                continue;
            }
            const Key *k = &s_map[scr][i];
            if (scr == SCREEN_PLAY && i == B_START && (now & KEY_L1) && (now & KEY_R1))
                k = &s_end_game;
            s_down[i] = *k;
            for (int j = 0; j < 2; j++)
                if (k->sc[j]) host_key(k->sc[j], j == 0 ? k->ascii : 0, 1);
        } else {
            for (int j = 0; j < 2; j++)
                if (s_down[i].sc[j]) host_key(s_down[i].sc[j], 0, 0);
            memset(&s_down[i], 0, sizeof s_down[i]);
        }
    }
}

/* ---- the pause -------------------------------------------------------------
 *
 * While the game's pause routine waits for P (g_game_paused, host/screen.h)
 * the sound is muted and the picture shows GAME PAUSED, as the desktop's
 * Options do (here always). There is no overlay layer: the picture is dimmed
 * through the hardware palette (the game's own palette is left alone, so
 * nothing changes for the game), and the words are drawn into the frame in
 * the main menu's heading font (FONTS.PP, traders-decomp gamefont.c) with two
 * palette entries the frame does not use, white and black. The frame under
 * them is kept and put back when the game carries on. */
void audio_mute(int on);                /* pocket_audio.c */

static int s_paused;                    /* GAME PAUSED is up */
static int s_font_tried;
static int s_ink, s_shadow;             /* the palette entries of the words */
static uint8_t s_under[320 * 200];      /* the frame without the words */

typedef struct { uint8_t *vram; uint8_t colour; } Pen;
static void put_px(int x, int y, void *ctx)
{
    Pen *p = ctx;
    if (x >= 0 && x < 320 && y >= 0 && y < 200) p->vram[y * 320 + x] = p->colour;
}

static void fonts_load(void)
{
    s_font_tried = 1;
    FILE *f = fopen("FONTS.PP", "rb");
    if (!f) return;
    static uint8_t packed[1024];
    size_t n = fread(packed, 1, sizeof packed, f);
    fclose(f);
    if (!gamefont_load(packed, n)) fprintf(stderr, "traders: FONTS.PP not as expected\n");
}

/* the frame as the game left it into s_under, then the words over it */
static void pause_draw(uint8_t *vram)
{
    memcpy(s_under, vram, sizeof s_under);
    static uint16_t used[256];
    memset(used, 0, sizeof used);
    for (unsigned i = 0; i < sizeof s_under; i++) used[s_under[i]] += used[s_under[i]] < 0xFFFF;
    s_ink = -1; s_shadow = -1;                          /* the two least used */
    for (int i = 255; i >= 0; i--) {
        if (s_ink < 0 || used[i] < used[s_ink]) { s_shadow = s_ink; s_ink = i; }
        else if (s_shadow < 0 || used[i] < used[s_shadow]) s_shadow = i;
    }
    const GameFont *ft = gamefont_big();
    if (!ft) return;
    const char *t = "GAME PAUSED";
    int x = (320 - gamefont_width(ft, t)) / 2, y = (200 - ft->h) / 2;
    Pen p = { vram, (uint8_t)s_shadow };
    gamefont_draw(ft, x + 1, y + 1, t, put_px, &p);
    p.colour = (uint8_t)s_ink;
    gamefont_draw(ft, x, y, t, put_px, &p);
}

/* ---- the picture ----------------------------------------------------------- */

static uint32_t s_hw_pal[256];          /* what the hardware palette holds */
static int s_pal_valid;

/* 00RRGGBB, as the desktop's dark grey (32,32,32) at alpha 176 over it */
static uint32_t dim(uint32_t c)
{
    uint32_t o = 0;
    for (int s = 0; s <= 16; s += 8) o |= (((c >> s & 255) * 79 / 255) + 22) << s;
    return o;
}

static void present(CPU *cpu)
{
    uint8_t *vram = cpu->mem + 0xA0000;
    int composed = 0;
    if (g_vga_dirty && vga_unchained()) {
        g_vga_dirty = 0;
        vga_compose(cpu, vram);
        composed = 1;
    }
    if (g_game_paused && !s_paused) {                   /* the game has paused */
        if (!s_font_tried) fonts_load();
        pause_draw(vram);
        s_paused = 1;
        s_pal_valid = 0;
        audio_mute(1);
    } else if (g_game_paused && composed) {             /* it drew while paused */
        pause_draw(vram);
        s_pal_valid = 0;
    } else if (!g_game_paused && s_paused) {            /* it carries on */
        memcpy(vram, s_under, sizeof s_under);
        s_paused = 0;
        s_pal_valid = 0;
        audio_mute(0);
    }
    const uint8_t (*pal)[3] = g_dos.video.palette;
    for (int i = 0; i < 256; i++) {
        uint32_t r = (uint32_t)((pal[i][0] & 63) << 2 | (pal[i][0] & 63) >> 4);
        uint32_t g = (uint32_t)((pal[i][1] & 63) << 2 | (pal[i][1] & 63) >> 4);
        uint32_t b = (uint32_t)((pal[i][2] & 63) << 2 | (pal[i][2] & 63) >> 4);
        uint32_t c = r << 16 | g << 8 | b;
        if (s_paused) c = i == s_ink ? 0xFFFFFF : i == s_shadow ? 0 : dim(c);
        if (s_pal_valid && s_hw_pal[i] == c) continue;
        hw_wr(R_PALETTE + (uint32_t)i * 4, c);
        s_hw_pal[i] = c;
    }
    s_pal_valid = 1;
}

/* ---- save states (savestate.c) ---------------------------------------------
 *
 * What the RAM does not hold: the palette (sent again from the DOS state),
 * the OPL2 and the speaker (pocket_audio.c keeps what it wrote), the volume.
 * The VRAM is in the state already: the window onto it sits at
 * g_mem_raw + A0000, inside the RAM a state copies, so the copy reads it.
 * Loaded into a running game, the copy writes it back through the window;
 * loaded at start-up (waking), before the window is set, it lands in the
 * SDRAM under it, and is moved into the VRAM here. The save RAM
 * (traders.sav) is not in a save state: SAVEGAME.DAT is read from it again,
 * so that a disk save made since the state was saved is kept. */
void ss_poll(void);
void ss_boot(void);
void audio_restore(void);

void ss_platform_save(void)
{
    s_cyc_saved = cycles();
}

void ss_platform_restore(void)
{
    s_cyc_off = 0;
    s_cyc_off = s_cyc_saved - raw_cycles();
    uint32_t win = (uint32_t)(uintptr_t)(g_mem_raw + 0xA0000);
    if (hw_rd(R_VRAM_BASE) != win) {    /* waking: the picture is in the SDRAM */
        static uint8_t bounce[4096];
        for (uint32_t o = 0; o < 65536; o += sizeof bounce) {
            hw_wr(R_VRAM_BASE, 0xFFFF0000u);                /* the SDRAM */
            memcpy(bounce, g_mem_raw + 0xA0000 + o, sizeof bounce);
            hw_wr(R_VRAM_BASE, win);                        /* the VRAM */
            memcpy(g_mem_raw + 0xA0000 + o, bounce, sizeof bounce);
        }
    }
    hw_wr(R_VRAM_BASE, win);
    s_pal_valid = 0;                    /* present() sends every colour */
    g_vga_dirty = 1;
    audio_restore();
    vfs_reload_save();
}

/* ---- the poll every lifted loop makes -------------------------------------- */

int g_recomp_tick_budget = 1;

#ifdef POCKET_SIM
static void sim_report(void);
#endif

static void pump(CPU *cpu)
{
    static uint32_t last_retrace;
    uint32_t r = hw_rd(R_RETRACE);
    if (r != last_retrace) {
        last_retrace = r;
        ss_poll();                      /* a save state: saved or loaded here */
        poll_buttons(cpu);
        players(cpu);
        present(cpu);
#ifdef POCKET_SIM
        sim_report();
#endif
    }
    host_poll_irqs(cpu);
}

void recomp_tick(CPU *cpu)
{
    g_recomp_tick_budget = 256;
    pump(cpu);
}

static void poll_cb(void *plat, void *dos, const void *cpu)
{
    (void)plat; (void)dos;
    pump((CPU *)cpu);
}

/* ---- simulation: progress, and keys at given times --------------------------- */

#ifdef POCKET_SIM
/* the testbench's controller is idle: keys at given times instead
 * (sim_keys.h: SIM_KEYS, { ms, scancode (| 0x80: release), ascii }, ...) */
#include "sim_keys.h"
static void sim_report(void)
{
    static unsigned frames, ik;
    uint64_t ms = host_us() / 1000;
    static const struct { unsigned ms; uint8_t sc, ascii; } keys[] = { SIM_KEYS { 0, 0, 0 } };
    while (keys[ik].ms && ms >= keys[ik].ms) {
        fprintf(stderr, "[%lu ms] key %02x\n", (unsigned long)ms, keys[ik].sc);
        host_key(keys[ik].sc & 0x7F, keys[ik].ascii, !(keys[ik].sc & 0x80));
        ik++;
    }
    static int ss_shown;
    ++frames;
    if (!ss_shown && ms >= 9000) {      /* what a save state would hold now (the main menu) */
        ss_shown = 1;
        extern char __data_start[], _end[], _stack_top[];
        char *libc_brk(void);
        uint32_t sp;
        __asm__ volatile ("mv %0, sp" : "=r"(sp));
        fprintf(stderr, "[ss] data+bss %lu KB, heap %lu KB, stack %lu KB\n",
                (unsigned long)((uintptr_t)_end - (uintptr_t)__data_start) / 1024,
                (unsigned long)((uintptr_t)libc_brk() - (uintptr_t)_end) / 1024,
                (unsigned long)((uintptr_t)_stack_top - sp) / 1024);
    }
    if (frames % 35 == 0) {
        unsigned nz = 0, pal = 0;
        for (unsigned i = 0; i < 64000; i += 16) nz += g_cpu->mem[0xA0000 + i] != 0;
        for (unsigned i = 0; i < 256; i++) pal += g_dos.video.palette[i][0] + g_dos.video.palette[i][1] + g_dos.video.palette[i][2];
        fprintf(stderr, "[%lu ms] %u retraces, INT 8 x%lu, FX ticks %lu, mode %02x%s, vram %u/4000 set, palette sum %u\n",
                (unsigned long)ms, frames, g_int8_count, g_fx_ticks, g_cpu->mem[0x449],
                vga_unchained() ? " unchained" : "", nz, pal);
    }
}
#endif

/* ---- start ----------------------------------------------------------------- */

static void show_error(uint32_t rgb)
{
    hw_wr(R_VRAM_BASE, (uint32_t)(uintptr_t)(g_mem_raw + 0xA0000));
    memset(g_mem_raw + 0xA0000, 0, 320 * 200);
    hw_wr(R_PALETTE, rgb);
    for (;;) { }
}

/* Core Setting "Skip intro film" (interact.json, SETTINGS bit 0), read
 * when T.EXE asks for the film, not at boot: the Pocket may write the
 * settings after the core has started. */
static int film_skip(void) { return hw_rd(R_SETTINGS) & 1; }

int main(void)
{
    s_sys_hz = hw_rd(R_SYS_HZ);
    hw_wr(R_TIMER_PERIOD, 0);
    fprintf(stderr, "traders: firmware started, %lu Hz\n", (unsigned long)s_sys_hz);
    ss_boot();                          /* waking from sleep: does not return */
    if (vfs_init(hw_pack(), hw_save(), SAVE_SIZE) != 0) show_error(0xC00000);   /* red: no pack */

    CPU *cpu = &g_cpu_storage;
    cpu_init(cpu);
    memset(g_mem_raw, 0, sizeof g_mem_raw);
    cpu->mem = g_mem_raw;
    hw_wr(R_VRAM_BASE, (uint32_t)(uintptr_t)(cpu->mem + 0xA0000));

    strcpy(g_cmdtail, " VGA");
    dos_init(&g_dos, cpu, "");
    g_dos.poll_events = poll_cb;
    audio_init(1);
    g_showfilm_path = "SHOWFILM.EXE";     /* the intro T.EXE EXECs: unpacked, in the pack */
    g_film_skip = film_skip;
    if (host_boot(cpu, "T.EXE", "FXDRIVER.EXE") != 0) show_error(0xC0C000);  /* yellow: no T.EXE */
    fprintf(stderr, "traders: T.EXE loaded, running\n");
#ifdef POCKET_SIM
    hw_wr(R_TIMER_PERIOD, s_sys_hz / 1000);           /* the profile's samples */
    __asm__ volatile ("csrsi mstatus, 8" ::: "memory");
#endif
    fn_00000(cpu);
    host_on_exit(cpu);
    return 0;
}
