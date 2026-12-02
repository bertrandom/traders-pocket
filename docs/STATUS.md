# Status (2026-12-01, intro film added)

Built and simulated; **not yet run on a real Pocket.**

## What has been checked, and how

| | |
|---|---|
| firmware on the SoC | Verilator (`make sim`): the whole SoC RTL (Hazard3, caches, SDRAM controller against a chip model with timing checks, video, audio) runs the firmware. FXDRIVER goes resident on INT 64h, T.EXE starts, the loading screen, the main menu (about 8 s after power-on without the film, 12.8 s with it), Return starts a game of four computer players: the Weekly Balance, the island, the players' units moving. No SDRAM protocol errors, no CPU exceptions. Frames from the video port in `sim/frames*`. |
| the intro film | Verilator, firmware 2026-12-01: T.EXE EXECs SHOWFILM.EXE 0.3 s after its start, the film plays in mode 0Dh (the "L" drawn, the white flash and fade, the LINEL title) and exits after about 4.2 s, as on the desktop (4.3 s), then the loading screen; the main menu fades in about 12.8 s after power-on. The film's two native routines agree with their lifted bodies on every call (`TRAD_NATIVE_CHECK` in traders-decomp, the VGA planes included). With the Core Setting "Skip intro film" on (`Vsky_soc --settings 0:1`) the EXEC is answered as done and the game goes on loading |
| the buttons | Verilator with the testbench pressing Pocket buttons (`make -C firmware sim-buttons`, `Vsky_soc --keys`), the intro skipped (`--settings 0:1`). Main menu: Up makes Player 1 HUMAN, Right moves the human to Player 2 (Player 1 back to COMPUTER), Right again leaves all four to the computer, Down makes Player 3 HUMAN; X opens Preferences and Start goes back, Select opens the disk menu and B goes back; Start opens the Control Menu, which shows the human player on POCKET D-PAD + A; Start there starts the game, to the Weekly Balance (runs 15-17). The renamed menu text, every menu: desktop build on a pack's files (screenshots). A button pressed while a menu is still fading in is ignored, as a key tapped then was in the original |
| the pause | Verilator (run 18: `Vsky_soc --settings 0:1 --keys 9000:8000,9150:0,14000:8000,14150:0,16500:8000,16650:0 --wav`): Start begins a game of four computer players; on the Weekly Balance Start pauses: the picture dims with GAME PAUSED in the heading font (the frame 0.46% like the one before), and the audio is silent (RMS 0.0, against 4.3 before and 1,410 after); Start again: the picture back, 100.00% identical to the one before the pause, and the sound back |
| save states (sleep) | the whole core in Verilator (`make -C sim sleep`, the firmware without scripted keys, `traders_fw_simb.bin`, firmware of 2026-12-01 17:29): the film skipped, the state saved on the main menu at 11.9 s ([00A0], 637,824 bytes packed: the RAM and the heap as runs of zero words and literals; it was 4.75 MB before), read out over the bridge (0 of 318,912 half words differ from the SDRAM), the core powered off; a new core, the state written back ([00A4]) before Reset Exit or after it (`--wake-late`): the picture is back 550 ms / 400 ms after waking (800 / 550 before), 100% identical to the main menu it was saved on (a fresh start at that moment: 5%), and Start then starts a game |
| sound | the simulated I2S output (`--wav`): silence while loading, the menu music once the menu is up (peaks around half scale), effects at the start of a game (`sim/audio7.wav`, not listened to) |
| timing in the game | INT 8 at 72.8 Hz of simulated time, FXDRIVER's timer at 18.2 Hz while a song plays, the 70 Hz retrace |
| speed | the profile (`sim/profile.py`, 1 kHz samples): in play about 60% of the CPU is the game waiting for the vertical retrace, so play runs at the game's own pace. Loading: about 5 s from T.EXE's start to the main menu (the desktop build: about 3 s, most of it the game's own waits); of that, about 1.3 s is FXDRIVER reading a CMF file through Borland's text-mode `read()` |
| the native routines | `traders-decomp`, `-DTRAD_NATIVE_CHECK=ON`: every call also runs the lifted original on a copy of the machine; registers and all 1 MB agree from boot through a game |
| the desktop build after the shared changes | the same dispatch, INT 8 and FXDRIVER counts and the same pictures as before the host split |
| the whole core over the APF bridge | Verilator (`make -C sim core`, about 30 min): `core_top.v` with the template's bridge command handler; the firmware, the pack (at 16 MiB) and a save written over the bridge as the Pocket does it, the CPU starts, the game boots to its loading screen, then [0010] and the save read back: identical, the data slot table saying 4 KiB. PASS |
| the file layer | `make -C firmware test-vfs`: the pack, SAVEGAME.DAT written, through the save RAM and a power cycle, read back the same |
| bitstream | Quartus Prime Lite 18.1 in `raetro/quartus:pocket` (Docker, x86 emulation, ~20 min): 5,496 ALMs (30%), 204 of 308 block RAMs, 12 DSP blocks; timing met at every corner with seed 1 (worst setup +0.575 ns at 49.152 MHz, worst hold +0.126 ns), on a project fresh from `make project`, in CI (seeds 1-10 on 2026-12-02: 1, 2, 3, 7 and 9 meet timing; 4, 5, 6, 8 and 10 miss, 8 by 0.201 ns: its +0.686 ns before was a hand-edited project, and which seeds meet timing depends even on the order of the project's lines) |
| JSON files | adapted from the SkyRoads core's (checked against Analogue's documentation there) |

## Not checked

- **The real Pocket.** The SoC, the SDRAM timing (data caught on the falling
  edge) and the bridge are SkyRoads', which play on the Pocket; what is new
  is the save RAM's size (4 KiB), the pack's address (16 MiB) and a 6 MB
  firmware.
- **Saving and loading a game** from the game's disk menu (F8) has not been
  exercised end to end; the file layer under it has (`test-vfs`).
- **Sound** has not been listened to, only measured.
- **Playing a whole game by hand**: only the first screens of a game with a
  human player have been simulated.

## Known limits

- The intro film cannot be skipped with a button (as in the original:
  SHOWFILM reads no keys), only left out with the Core Setting "Skip intro
  film". It plays without sound (the game loads its music after it).
- Quit (Q in the main menu) is not on a button; there is no DOS to return to.
- Boot: the Pocket loads 6.8 MB from the SD card before the core starts,
  then the loading screen: about 8 s to the main menu (about 13 s with
  the film, when "Skip intro film" is turned off).

## Next

1. Run it on a Pocket: copy `build/package` to the SD card.
2. If the picture is wrong or black, the SkyRoads core's status screen
   (`fpga/core_top.v`, after 5 s without a palette write) says how far the
   start-up got.
3. Faster loading: FXDRIVER's CMF loader (`fx_03657`, `fx_0146D`) could run
   natively like the decrunch.
4. Sleep and Memories on a real Pocket (save states pass in the core
   simulation, both ways of waking).
