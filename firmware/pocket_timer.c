/* The PIT half of pcrecomp's hal/timer.c, without its floating point (the
 * SoC's CPU has no FPU and the firmware no soft-float library).  The rate
 * the game's INT 8 runs at is tracked by dos_host.c; this only keeps the
 * reload value and the BIOS tick for dos_compat.c. */
#include "hal/timer.h"
#include <string.h>

void timer_init(TimerState *ts) { memset(ts, 0, sizeof *ts); ts->pit_reload = 0; }
void timer_update(TimerState *ts, uint64_t current_ms) { (void)current_ms; ts->tick_count++; }
uint32_t timer_get_ticks(const TimerState *ts) { return ts->tick_count; }

static int s_lohi;
void timer_port_write(TimerState *ts, uint16_t port, uint8_t value)
{
    if (port == 0x43) { s_lohi = 0; return; }
    if (port == 0x40) {
        if (!s_lohi) ts->pit_reload = (uint16_t)((ts->pit_reload & 0xFF00) | value);
        else ts->pit_reload = (uint16_t)((ts->pit_reload & 0x00FF) | (value << 8));
        s_lohi ^= 1;
    }
}

uint8_t timer_port_read(TimerState *ts, uint16_t port) { (void)ts; (void)port; return 0; }
