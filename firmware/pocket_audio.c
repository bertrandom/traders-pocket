/* Sound on the Pocket: the guest's AdLib and PC speaker ports, against the
 * SoC's jtopl2 (OPL2) and speaker square wave (../rtl/audio.v).
 *
 * Replaces ../traders-decomp/src/host/audio.c (the software OPL2 and SDL).
 * The chip is in the FPGA; what the firmware keeps is the part the guest can
 * read back: the status register's timer flags, which AdLib detection uses
 * (start timer 1, wait, expect bits 7 and 6). The timers run on the host
 * clock plus a microsecond per port access, as audio.c does, because a
 * detection loop's own reads of 388h are what it counts on for its delay. */
#include "host.h"
#include "pocket_hw.h"

static uint8_t  s_index;
static uint8_t  s_t1, s_t2, s_ctrl, s_status;
static uint64_t s_t1_start, s_t2_start;
static uint64_t s_port_us;              /* +1 us per AdLib port access */
static uint32_t s_sys_hz;
static uint8_t  s_opl[256];             /* what the chip was told (save states) */

static uint64_t chip_us(void) { return host_us() + s_port_us; }

static void timers_update(void)
{
    uint64_t now = chip_us();
    if ((s_ctrl & 1) && !(s_ctrl & 0x40) && now - s_t1_start >= (uint64_t)(256 - s_t1) * 80)
        s_status |= 0xC0;
    if ((s_ctrl & 2) && !(s_ctrl & 0x20) && now - s_t2_start >= (uint64_t)(256 - s_t2) * 320)
        s_status |= 0xA0;
}

static void opl_write(uint8_t reg, uint8_t val)
{
    switch (reg) {
    case 2: s_t1 = val; return;
    case 3: s_t2 = val; return;
    case 4:
        if (val & 0x80) { s_status = 0; return; }       /* reset the flags */
        if ((val & 1) && !(s_ctrl & 1)) s_t1_start = chip_us();
        if ((val & 2) && !(s_ctrl & 2)) s_t2_start = chip_us();
        s_ctrl = val;
        return;
    }
    s_opl[reg] = val;
    while (hw_rd(R_OPL_FREE) == 0) { }
    hw_wr(R_OPL, (uint32_t)reg << 8 | val);
}

/* PC speaker: PIT channel 2 square wave, gated by port 61h bits 0 and 1 */
static uint8_t  s_p61;
static unsigned s_spk_div = 0x10000;
static int      s_spk_hi_next;
static uint8_t  s_spk_lo;

static void speaker_update(void)
{
    uint32_t half = s_spk_div > 40 ? (uint32_t)((uint64_t)s_spk_div * s_sys_hz / (2u * 1193182u)) : 0;
    hw_wr(R_SPK_HALF, half);
    hw_wr(R_SPK_ON, (s_p61 & 3) == 3);
}

/* the master volume; 0 while the game is paused (pocket.c) */
static int s_muted;
static void volume_update(void) { hw_wr(R_VOLUME, s_muted ? 0 : 256 * 7 / 10); }
void audio_mute(int on) { s_muted = on; volume_update(); }

void audio_init(int want_device)
{
    (void)want_device;
    s_sys_hz = hw_rd(R_SYS_HZ);
    volume_update();
    for (unsigned r = 1; r < 256; r++)                   /* the chip quiet */
        if (r != 2 && r != 3 && r != 4) opl_write((uint8_t)r, 0);
    speaker_update();
}

/* after a save state was loaded (pocket.c): the chip and the speaker as
 * they were. The registers go to the chip again in order, the key-on bits
 * (B0-B8) last, so that a note sounding then starts again with its voice
 * already set up. */
void audio_restore(void)
{
    volume_update();
    for (unsigned r = 1; r < 256; r++) {
        if (r == 2 || r == 3 || r == 4 || (r >= 0xB0 && r <= 0xB8)) continue;
        while (hw_rd(R_OPL_FREE) == 0) { }
        hw_wr(R_OPL, (uint32_t)r << 8 | s_opl[r]);
    }
    for (unsigned r = 0xB0; r <= 0xB8; r++) {
        while (hw_rd(R_OPL_FREE) == 0) { }
        hw_wr(R_OPL, (uint32_t)r << 8 | s_opl[r]);
    }
    speaker_update();
}

void audio_close(void) {}
void audio_pump(void) {}

int audio_port_out(uint16_t port, uint8_t val)
{
    if (port == 0x61) { s_p61 = val; speaker_update(); return 0; }   /* others want 61h too */
    if (port == 0x43 && (val & 0xC0) == 0x80) { s_spk_hi_next = 0; return 0; }
    if (port == 0x42) {
        if (!s_spk_hi_next) { s_spk_lo = val; s_spk_hi_next = 1; }
        else { unsigned d = s_spk_lo | (val << 8); s_spk_div = d ? d : 0x10000; s_spk_hi_next = 0; speaker_update(); }
        return 1;
    }
    if (port == 0x388 || port == 0x228) { s_port_us++; s_index = val; return 1; }
    if (port == 0x389 || port == 0x229) { s_port_us++; opl_write(s_index, val); return 1; }
    return 0;
}

int audio_port_in(uint16_t port, uint8_t *val)
{
    if (port == 0x61) { *val = s_p61; return 1; }
    if (port == 0x388 || port == 0x228) { s_port_us++; timers_update(); *val = s_status; return 1; }
    if (port == 0x389 || port == 0x229) { s_port_us++; *val = 0xFF; return 1; }
    return 0;
}
