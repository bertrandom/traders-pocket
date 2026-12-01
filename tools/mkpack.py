#!/usr/bin/env python3
"""The game's files into one data slot (firmware/libc/vfs.c reads it).

    mkpack.py GAME_DIR FXDRIVER_UNPACKED SHOWFILM_UNPACKED OUT [TEXT_CHANGES]

GAME_DIR is your copy of Traders (T.EXE, *.PP, *.CMF, GERMAN.TXT);
FXDRIVER_UNPACKED is FXDRIVER.EXE with its LZEXE packing removed and
SHOWFILM_UNPACKED is SHOWFILM.EXE (the intro film) with its EXEPACK packing
removed (see ../traders-decomp/README.md); both go in under their own names.
TEXT_CHANGES (tools/pocket_text.txt) changes
GERMAN.TXT and strings in T.EXE so that the menus name the Pocket's buttons;
each original is checked. The firmware
runs the lifted code of exactly these executables: use the same files the
lift was made from (their SHA-1s are printed to compare).

Format: "TRDPACK1", u32 count, count x { char name[16]; u32 offset; u32 size },
then the files, each at a 16-byte boundary; little endian.
"""
import hashlib
import os
import struct
import sys

SKIP_EXT = {".BAT", ".BA1", ".BAK"}
SKIP = {"SHOWFILM.EXE", "FXDRIVER.EXE"}      # these two come unpacked


TEXT_LIMIT = 4500       # the game stops reading GERMAN.TXT there (buffer 4,516)


def apply_changes(files, path):
    """GERMAN.TXT lines and T.EXE strings, as listed in path."""
    data = dict(files)
    text = data["GERMAN.TXT"].split(b"\r\n")
    exe = bytearray(data["T.EXE"])
    n = 0
    for no, raw in enumerate(open(path, encoding="ascii"), 1):
        raw = raw.rstrip("\n")
        if not raw.strip() or raw.lstrip().startswith("#"):
            continue
        where, orig, new = (p.strip() for p in raw.split("|"))
        orig, new = orig.encode(), new.encode()
        name, _, at = where.partition(":")
        if name == "GERMAN.TXT":
            i = int(at) - 1
            if text[i] != orig:
                sys.exit(f"{path}:{no}: GERMAN.TXT line {at} is {text[i]!r}, not {orig!r}")
            text[i] = new
        elif name == "T.EXE":
            o = int(at, 0)
            if exe[o:o + len(orig) + 1] != orig + b"\0" or len(new) > len(orig):
                sys.exit(f"{path}:{no}: T.EXE at {at} is not {orig!r}, or {new!r} is longer")
            exe[o:o + len(orig)] = new.ljust(len(orig), b"\0")
        else:
            sys.exit(f"{path}:{no}: unknown file {name}")
        n += 1
    out = b"\r\n".join(text)
    if len(out) > TEXT_LIMIT:
        sys.exit(f"GERMAN.TXT would be {len(out)} bytes; the game reads {TEXT_LIMIT}")
    print(f"text: {n} changes, GERMAN.TXT {len(data['GERMAN.TXT'])} -> {len(out)} bytes")
    return [(nm, out if nm == "GERMAN.TXT" else bytes(exe) if nm == "T.EXE" else d)
            for nm, d in files]


def main():
    if len(sys.argv) not in (5, 6):
        sys.exit(__doc__)
    game, fx, sf, out = sys.argv[1:5]
    files = []
    for name in sorted(os.listdir(game)):
        path = os.path.join(game, name)
        up = name.upper()
        if not os.path.isfile(path) or up in SKIP or os.path.splitext(up)[1] in SKIP_EXT:
            continue
        if len(up) > 15:
            continue
        files.append((up, open(path, "rb").read()))
    if not any(n == "T.EXE" for n, _ in files):
        sys.exit("no T.EXE in " + game)
    files.append(("FXDRIVER.EXE", open(fx, "rb").read()))
    files.append(("SHOWFILM.EXE", open(sf, "rb").read()))
    for n, d in files:
        if n.endswith(".EXE"):
            print(f"{n:14} {len(d):8} bytes  sha1 {hashlib.sha1(d).hexdigest()[:12]}")
    if len(sys.argv) == 6:              # after the SHA-1s: they are the lift's
        files = apply_changes(files, sys.argv[5])

    head = 12 + 24 * len(files)
    pos = (head + 15) & ~15
    table, blobs = b"", b""
    for n, d in files:
        table += struct.pack("<16sII", n.encode(), pos, len(d))
        pad = (-len(d)) % 16
        blobs += d + b"\0" * pad
        pos += len(d) + pad
    data = b"TRDPACK1" + struct.pack("<I", len(files)) + table
    data += b"\0" * (((head + 15) & ~15) - len(data)) + blobs
    open(out, "wb").write(data)
    print(f"{out}: {len(files)} files, {len(data)} bytes")


if __name__ == "__main__":
    main()
