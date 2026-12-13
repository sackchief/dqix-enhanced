#!/usr/bin/env python3
"""A player's own R4 cheat database (usrcheat.dat) for the Cheats menu.

  usrcheat.py <usrcheat.dat> <game code> [crc]     prints that game's codes as text
                                                   (the format of cheats/codes/r4-*.txt)

catalog.py reads game/cheats/usrcheat.dat (or cheats/usrcheat.dat) with this, next to the
R4 list that comes with the game: the codes it has that the list doesn't are added.

The file (as R4 / TWiLight Menu++ / nds-bootstrap read it): "R4 CheatCode" at the start; from
0x100 an index of 16 bytes a game (its code, the checksum R4 gives the ROM, where its codes
start as 64 bits), ended by an entry starting at 0. A game's codes: its title (text ending in
a 0), up to a multiple of 4 bytes; a word whose low 28 bits are the number of items; 8 words
(the "master code"); then the items. An item's first word: bit 28 set = a folder (the low 24
bits: how many codes it holds; 0x11 in the top byte: only one of them at a time), else a code
(the low 24 bits: the item's size in words after this one). Then its name and its note (each
ending in a 0), up to a multiple of 4; a code then has the number of words and the words
(address, value pairs, as in an Action Replay code).
"""
import struct
import sys


def _text(b):
    for enc in ("utf-8", "cp1252"):
        try:
            return b.decode(enc)
        except UnicodeDecodeError:
            pass
    return b.decode("latin-1")


def _cstr(d, p):
    e = d.find(b"\0", p)
    if e < 0:
        e = len(d)
    return _text(d[p:e]).strip(), e + 1


def _align(p):
    return (p + 3) & ~3


def games(data):
    """-> [(game code, crc, start, end)] from the index."""
    if not data.startswith(b"R4 CheatCode"):
        raise ValueError("not an R4 cheat database (no \"R4 CheatCode\" at its start)")
    out, p = [], 0x100
    while p + 16 <= len(data):
        code, crc, off = struct.unpack_from("<4sIQ", data, p)
        if not off:
            break
        out.append([code.decode("latin-1"), crc, off, None])
        p += 16
    for i, g in enumerate(out):
        nxt = out[i + 1][2] if i + 1 < len(out) else 0
        g[3] = nxt if nxt > g[2] else len(data)
    return [tuple(g) for g in out]


def find(data, game, crc=None):
    """-> (start, end, crc) of this game's codes: the checksum that matches, else the first of that code."""
    found = [g for g in games(data) if g[0] == game]
    exact = [g for g in found if crc is not None and g[1] == crc]
    g = (exact or found or [None])[0]
    return None if g is None else (g[2], g[3], g[1])


def folders(data, start, end):
    """-> (title, [folder]) with folder = dict(name, note, one, codes=[dict(name, note, ops)]) as catalog.read_database."""
    d = data[start:end]
    title, p = _cstr(d, 0)
    p = _align(p)
    count = struct.unpack_from("<I", d, p)[0] & 0x0FFFFFFF
    p += 4 * 9
    out, top, done = [], None, 0

    def code_at(p):
        flags = struct.unpack_from("<I", d, p)[0]
        name, q = _cstr(d, p + 4)
        note, q = _cstr(d, q)
        q = _align(q)
        n = struct.unpack_from("<I", d, q)[0] if q + 4 <= len(d) else 0
        words = struct.unpack_from("<%dI" % n, d, q + 4) if n and q + 4 + 4 * n <= len(d) else ()
        ops = [(words[i], words[i + 1]) for i in range(0, len(words) - 1, 2)]
        return dict(name=name, note=note, ops=ops), p + 4 * ((flags & 0x00FFFFFF) + 1)

    while done < count and p + 4 <= len(d):
        flags = struct.unpack_from("<I", d, p)[0]
        if (flags >> 28) & 1:
            n = flags & 0x00FFFFFF
            name, q = _cstr(d, p + 4)
            note, q = _cstr(d, q)
            f = dict(name=name, note=note, one=(flags >> 24) == 0x11, codes=[])
            out.append(f)
            p = _align(q)
            done += 1
            for _ in range(n):
                if p + 4 > len(d):
                    break
                c, p = code_at(p)
                f["codes"].append(c)
                done += 1
        else:
            c, p = code_at(p)
            if top is None:
                top = dict(name="", note="", one=False, codes=[])
                out.insert(0, top)
            top["codes"].append(c)
            done += 1
    return title, out


def read(path, game, crc=None):
    """-> (game, crc, title, folders) as catalog.read_database, or None when the file has no codes for this game."""
    data = open(path, "rb").read()
    at = find(data, game, crc)
    if at is None:
        return None
    title, f = folders(data, at[0], at[1])
    return game, at[2], title, f


def as_text(game, crc, title, fs):
    out = [f"@game {game} {crc:08X} {title}", ""]
    for f in fs:
        if f["name"]:
            out.append(f"@folder {f['name']}")
            if f["one"]:
                out.append("@one")
            if f["note"]:
                out.append(f"@note {f['note']}")
        for c in f["codes"]:
            out.append(f"@code {c['name']}")
            if c["note"]:
                out.append(f"@note {c['note']}")
            out += [f"{a:08X} {b:08X}" for a, b in c["ops"]]
        if f["name"]:
            out.append("@end")
        out.append("")
    return "\n".join(out)


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    r = read(sys.argv[1], sys.argv[2], int(sys.argv[3], 16) if len(sys.argv) > 3 else None)
    if r is None:
        sys.exit(f"no codes for {sys.argv[2]} in {sys.argv[1]}")
    print(as_text(*r))
