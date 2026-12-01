/* Keys the simulation build presses (pocket.c, POCKET_SIM): { ms, scancode
 * (| 0x80 for the release), ascii }. Default: Return in the main menu, which
 * starts a game of four computer players. */
#ifdef SIM_BUTTONS                  /* the buttons come from the testbench (--keys) */
#define SIM_KEYS
#else
#define SIM_KEYS { 18000, 0x1C, 13 }, { 18100, 0x9C, 0 },
#endif
