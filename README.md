# Traders on the Analogue Pocket

<p align="center">
  <img src="docs/pocket.png" height="400" alt="Traders' main menu on the Analogue Pocket's screen">
  <img src="docs/pocket-colony.png" height="400" alt="Traders, the colony map with the players' buildings, on the Analogue Pocket's screen">
  <img src="docs/pocket-trading.png" height="400" alt="Traders, the trading screen with its four goods tanks, on the Analogue Pocket's screen">
</p>

**Traders: The Intergalactic Trading Game** (1992, Linel) as an openFPGA
core. Like the [SkyRoads core](https://github.com/bertrandom/skyroads-pocket), which this one is built
from, it is not an emulator: the FPGA holds a small RISC-V computer (the
SkyRoads SoC: Hazard3 at 49.152 MHz, caches, SDRAM, a 320x200 VGA scan-out,
jtopl2 for the AdLib, a PC speaker), and that computer runs the game's own
code, statically recompiled from the DOS executables to C by
[traders-decomp](https://github.com/bertrandom/traders-decomp) and compiled for RISC-V.

```
  T.EXE, FXDRIVER.EXE, SHOWFILM.EXE ──lift (traders-decomp)──► C ──clang rv32──► traders_fw.bin (data slot 0)
  your game files ──tools/mkpack.py──► traders_data.bin (data slot 1)
  SAVEGAME.DAT ◄──► save RAM 4 KiB ◄──► traders.sav (data slot 2)
```

The game's files are not in this repository, and the firmware contains the
lifted game code, so neither is built here or in the releases.

How this repo and traders-decomp fit together:

```mermaid
flowchart LR
    game[("Traders game files<br/>archive.org release")]

    subgraph decomp["traders-decomp"]
        direction TB
        pcrecomp["vendor/pcrecomp<br/>(submodule)"]
        lift["lift tools<br/>tools/*.py"]
        gen["lifted C<br/>src/recomp/gen, gen_fx, gen_sf"]
        shared["shared host code<br/>src/recomp runtime, dos_host.c,<br/>vga.c, crt_native.c, gamefont.c"]
        desk["desktop front end<br/>main.c, audio.c, options.c"]
        bin["./build/traders<br/>(SDL2)"]
        pcrecomp --> lift --> gen
        gen --> bin
        shared --> bin
        desk --> bin
    end

    subgraph pocket["traders-pocket"]
        direction TB
        sub["decomp/<br/>(submodule, pinned commit)"]
        fwfront["firmware front end"]
        fw["traders_fw.bin<br/>(clang, RISC-V)"]
        mkpack["tools/mkpack.py"]
        data["traders_data.bin"]
        soc["SoC from the SkyRoads core<br/>Hazard3, jtopl2, VGA scan-out"]
        bit["bitstream<br/>(Quartus)"]
        sub --> fw
        fwfront --> fw
        mkpack --> data
        soc --> bit
    end

    game --> lift
    game --> bin
    game --> mkpack
    decomp -. "git submodule" .-> sub
    fw --> device["Analogue Pocket"]
    data --> device
    bit --> device
```

## Installing

1. The core: `Cores/` and `Platforms/` from this repository's
   [releases](https://github.com/bertrandom/traders-pocket/releases) (or
   build it, below), to the root of the Pocket's SD card.
2. The firmware and the game data: `traders_fw.bin` and `traders_data.bin`
   from the Internet Archive,
   [archive.org/details/traders_pocket](https://archive.org/details/traders_pocket)
   (or build both from your own copy of the game, below), to
   `Assets/traders/common/` on the card.

| File | Size | MD5 | SHA-1 |
|---|---|---|---|
| `traders_fw.bin` | 6,170,532 | `586148befd8ec725b76c2e142dba101e` | `f5826a536c46cbd09bfd70a7d1053fdebbbcdc7f` |
| `traders_data.bin` | 672,688 | `b8b4f033b710ce25b377041165ae5c84` | `d8eec97ea232a38ad3644be0194867e2b69b5ec0` |

Check a download with `md5sum` / `shasum` (on macOS `md5`). These are what
this repository builds (LLVM 22) from the 1992 release, with `decomp/` at
`0ddec5c`.

## Settings

Core Settings in the Pocket's menu: **Skip intro film** (on by default)
goes straight from power-on to the loading screen, saving about 4.5 s.
Turned off, the Linel film plays first. It is remembered, and takes effect
at the next start of the core.

## Controls

The game is keyboard-only, and each of its menus reads a few keys of its
own, so the buttons send different keys on each menu (`firmware/pocket.c`).
The menus name the buttons: the data pack carries the game's text with its
key names changed (`tools/pocket_text.txt`, applied by `tools/mkpack.py`).
The trading screens' sign says FAT-MIKE'S PRICE, not the German PREIS of
the original's pictures (repainted as the picture is unpacked, in
traders-decomp's `crt_native.c`).

    Main menu     D-pad       the human player: Up 1, Right 2, Down 3, Left 4
                  Y           difficulty         X        preferences
                  Select      disk menu          R        info
                  A, Start    start the game
    Difficulty    A           level (1-4, then U, your own)
                  at U:  X Y L R Up Down set the six items in turn
                  B, Start    back
    Preferences   A B X Y L R the six settings in turn
                  D-pad       playfield size     Select   sound on/off
                  Start       back
    Disk menu     A save      Y load             B, Start back
    Warning       A continue the old game        Y start a new one
    Info          A, B, Start back
    Control menu  A, Start    continue
    Playing       D-pad       move               A        fire / choose
                  B           Return             Start    pause / resume
                  hold L      slower             hold R   faster
                  Select      on the Weekly Balance: back to the main menu
                  L + R + Start                  end the game

To play: in the main menu, Up makes Player 1 HUMAN; Start begins, and
Start again past the Control Menu.

While the game is paused (Start), the sound is muted and the picture is
dimmed with GAME PAUSED across it, in the main menu's heading font; Start
again carries on. (The original keeps the music playing through a pause: it
still runs underneath, so it comes back where it has got to. The desktop
build has both as Options; here they are always on.)

One player at most is human, since the Pocket has one controller: choosing
another player (Right for Player 2, and so on) makes that one human and the
previous one a computer again; choosing the human player makes it a
computer, which leaves all four to the computer, as the original allows. The
human player is always on the D-pad and A: the Control Menu shows it as
POCKET D-PAD + A and does not change it. (The game's own control sets are
the cursor keys and Ins, the Q/A/Z/X keys and Space, two joysticks and a
mouse; the D-pad and A send the first.)

To save: the disk menu is only in the main menu. During a game, Select on
the Weekly Balance screen at the start of a week goes back to the main menu
with the game kept; then Select (disk menu) and A saves it, to SAVEGAME.DAT
and so `traders.sav`. To load: Select, Y, then Start; the game warns that a
game is in memory: A continues the loaded one. Leave the core through the
Pocket's menu so the save RAM is written to the card.

Ending the game (L + R + Start, the game's F10) shows the final standings
and then stops the program, as the original went back to DOS: the screen
stays as it is until you leave the core. There is no quit to DOS.

How it works: `tools/lift_traders.py` (`SCREENS`) wraps the lifted input loop
of each menu so that it tells the host which menu is running (`g_screen`,
`src/host/screen.h` in traders-decomp); anything else counts as playing. A
button that is let go releases the key it sent when it was pressed, so a
menu changing under a held button leaves nothing stuck.

## Building

Needs: Homebrew `llvm@22` (clang with the RISC-V target) and `lld`,
Python 3 with Pillow (for the platform image), Verilator for the
simulation, Docker with the `raetro/quartus:pocket` image for the bitstream,
and [traders-decomp](https://github.com/bertrandom/traders-decomp) with
its lift done. traders-decomp is a submodule, `decomp/`, pinned to the
commit this core is built against (and it has pcrecomp as its own
submodule): clone with `git clone --recursive`, or run
`git submodule update --init --recursive`. Then, in `decomp/`, put your
copy of the game in `original/Traders/` and run the lift as its README
says (`tools/analyze_traders.py`, `tools/lift_traders.py` for both
targets, `tools/lift_showfilm.py`, and FXDRIVER.EXE and SHOWFILM.EXE
unpacked to `work/unpacked/`).

    ./fetch-deps.sh     # Hazard3, jtopl, Analogue's core template into vendor/
    make                # build/traders_fw.bin, build/traders_data.bin
    make sim            # Verilator: the SoC runs the game; frames in sim/frames
    make project        # build/quartus
    docker run --rm --platform linux/amd64 --network none -v "$PWD:/w" \
        -w /w/build/quartus raetro/quartus:pocket quartus_sh --flow compile ap_core
    make package        # build/package: copy its contents to the SD card's root
    make package-core   # the same without Assets/: the core alone, no game files
    ./push.sh           # make package, then copy it to the Pocket over USB

`make` takes the lifted code from `decomp/` once its lift has been run
there; otherwise from a sibling checkout `../traders-decomp`, handy when
changing both at once (`DECOMP=` to choose). The game files come from that
checkout's `original/Traders`, the unpacked driver and film player from its
`work/unpacked/` (`GAME=`, `FX=` and `SF=` to change them). After a change
in traders-decomp, `git -C decomp pull` (or checkout) and commit the new
pointer here.

`push.sh` writes the package straight to the Pocket's card while the Pocket
shares it over USB (Tools > Developer > USB SD card access), with mtools,
because macOS often fails to mount that volume. It finds the disk called
"Pocket SD", lists what it will copy, asks, then copies with `sudo mcopy`
(`brew install gum mtools`). It writes only `Assets/`, `Cores/` and
`Platforms/`, so your saved game is left alone. `./push.sh some.zip` or
`./push.sh some/dir` copies that instead; `POCKET_DEVICE=/dev/diskNs1` (or a
FAT image file) skips the search.

### Releases

`.github/workflows/release.yml` builds the core on GitHub: the bitstream
in the same `raetro/quartus:pocket` image, a check that timing is met, and
a zip of `Cores/` and `Platforms/` (`make package-core`), with the
platform image, the game's logo (`dist/art/platform.png`, converted by
`tools/mkplatimage.py`). Apart from that logo, nothing in those comes
from the game. The firmware and the data pack do, so CI does not build
them and the release does not include them: get them from the Internet
Archive (Installing, above) or build them with `make` from your own copy,
and put them in `Assets/traders/common/` on the card.
Pushing a tag `vX.Y.Z` that matches `version` in
`dist/Cores/bertrandom.Traders/core.json` publishes the zip as a release;
running the workflow by hand builds only and keeps the zip as an artifact.

## How the game meets the hardware

- **Code.** `firmware/Makefile` compiles the lifted T.EXE, FXDRIVER.EXE and
  SHOWFILM.EXE (`src/recomp/gen`, `gen_fx`, `gen_sf`, about 6 MB of RISC-V
  code), pcrecomp's DOS (`src/recomp/dos_compat.c`) and the Traders host's
  machine (`src/host/dos_host.c`: loader, interrupts, the resident driver,
  the EXEC of the intro film; `vga.c`; `crt_native.c`, `sf_native.c`) from
  [traders-decomp](https://github.com/bertrandom/traders-decomp), unchanged, with
  `firmware/pocket.c` as the front end in place of the desktop's SDL
  `main.c`. The firmware is loaded at the SDRAM's start and runs in place.
- **No interrupts.** Every lifted loop polls (`RECOMP_TICK`): the poll reads
  the buttons and presents the picture at each 70 Hz retrace, then runs the
  game's INT 8 at the rate it programmed into the PIT (72.8 Hz, chained to
  the music driver at 18.2 Hz) and its INT 9 for each key, as on the desktop.
- **Shape.** As on a VGA monitor, the 320x200 picture is shown at 4:3, its
  pixels 1.2x as tall as wide: `video.v` sends 320x200 and `video.json`
  asks the Pocket's scaler for 4:3, which on its 1600x1440 screen is
  1600x1200, each pixel 5 wide and 6 tall.
- **Screen.** The VRAM (64 KiB of block RAM) is mapped at DOS `A000:0000`.
  Traders draws unchained (Mode X); `vga.c` keeps the four planes
  interleaved, one 32-bit word per byte address, which is chunky order, so
  presenting the displayed page is 200 row copies into the VRAM, done only
  after a change. The palette goes to the SoC's colour table when it changes.
- **Intro.** T.EXE EXECs SHOWFILM.EXE, the Linel logo film. The host runs
  its lift as the child process (in the memory below the music driver,
  saved and put back) in EGA mode 0Dh, which `vga.c` composes into the
  VRAM through the attribute palette. Its decrunch and its per-frame copy to
  the VGA run natively (`sf_native.c`), so the film plays at its own pace,
  about 4.3 s. The Core Setting **Skip intro film** (`interact.json`, bit 0
  of the settings word at 0x60000000, read by the firmware as `R_SETTINGS`
  when T.EXE asks for the film) answers the EXEC as if the film had played.
- **Sound.** The AdLib's writes go to jtopl2 through the SoC's OPL queue;
  the status register's timers (AdLib detection) are kept in the firmware
  (`pocket_audio.c`). The PC speaker (`BEEPER`) is the SoC's square wave.
- **Files.** `libc/vfs.c` gives the game's stdio its files: the data pack
  (read-only) and files in RAM; SAVEGAME.DAT (2,304 bytes) is written back to
  the save RAM each time the game closes it, and the Pocket keeps the save
  RAM as `traders.sav`.
- **Sleep and Memories.** The core supports the Pocket's save states.
  The firmware has no interrupts, so a state is saved and loaded in the
  poll every lifted loop makes, once a retrace (`firmware/savestate.c`,
  from the SkyRoads core). Saving records where (`ss_setjmp`), then copies
  the firmware's changing RAM (`.data` to the heap's end: the DOS memory
  with the VRAM, read through its window, the lifted CPU, the VGA planes,
  the files written to; and the stack in use) into the SDRAM's staging
  area, which the Pocket reads from 0x40000000. The RAM and the heap are
  packed as runs of zero words and literal words: a state on the main menu
  is about 640 KB, which the Pocket reads over the bridge and writes to the
  card. The heap holds only what is in use (`free` gives back the top of
  the heap: the EXE files once loaded), and a data file is copied into RAM
  only when the game writes to it. Loading (at start-up when waking, or in
  the poll for a Memory) unpacks the RAM, copies the stack back with no
  stack (`ss_resume`, crt0.S), returns a second time from `ss_setjmp` and
  puts back what the CPU cannot read: the VRAM when waking (it lands in
  the SDRAM under the window), the palette, the OPL2's registers (`pocket_audio.c`
  keeps what it wrote) and the speaker, the volume, and the cycle counter's
  offset, so the game's clock carries on. SAVEGAME.DAT is read again from
  the save RAM, which is not part of a state: a disk save made after a
  Memory is kept when the Memory is loaded. A state from another firmware
  build is ignored (a hash of the code).
- **Speed.** Three of the game's asm loops (the PowerPacker decrunch, a
  huge-pointer memcpy, the chunky-to-planar conversion) and two of the
  film's run natively
  (`crt_native.c`, checked against their lifted bodies with
  `TRAD_NATIVE_CHECK` in traders-decomp); lifted, a picture took over ten
  seconds to load on this CPU.

## Changes to the SkyRoads SoC

- The save RAM is 4 KiB (SAVEGAME.DAT is 2,304 bytes): `sky_soc.v`,
  `core_top.v` (bridge decode, read window, data slot table).
- Data slot 1 (the pack) at 16 MiB, since the firmware is about 6 MB.

## Status

See [docs/STATUS.md](docs/STATUS.md).

## AI usage

The firmware, the changes to the SoC, the tools and these docs were
written with [Claude Code](https://claude.com/claude-code), Anthropic's AI
coding agent (Claude Opus). Every commit in this repo carries a
`Co-Authored-By: Claude` line.

## Credits and licences

Traders is © 1992 Linel. The SoC is the SkyRoads core's; the bitstream
contains jtopl (GPL-3.0) and Hazard3 (Apache-2.0), so a distributed
bitstream is under the GPL-3.0. Analogue's template files come from
`vendor/core-template` at build time.
