#!/usr/bin/env python3
"""Where players spend their time, from the research sessions' places.txt (v36.7-nightly1 on).

  places.py <research-sessions folder> [the ROM (.nds), or maplist9.bin]

Prints the minutes spent on each map (and the share in battles), over every session that has a places.txt.
With the ROM (or its map/maplist9.bin) the maps get their names.
A session's places.txt: "frame overlays map" at each change (overlays: bit n = overlay n loaded, bit 0 a
battle; map: the USA version's map number, 0 on the European version).
"""
import collections, glob, os, re, struct, sys, zipfile


def rom_file(rom, want):
    """A file from a DS ROM's file system (NitroFS), by its name: its bytes, or None."""
    fnt_off, fnt_len, fat_off = struct.unpack_from("<III", rom, 0x40)
    fnt = rom[fnt_off:fnt_off + fnt_len]

    def walk(d):
        off, first = struct.unpack_from("<IH", fnt, (d & 0xFFF) * 8)
        q, fid = off, first
        while fnt[q]:
            n = fnt[q] & 0x7F; is_dir = fnt[q] & 0x80
            name = fnt[q + 1:q + 1 + n].decode("latin-1"); q += 1 + n
            if is_dir:
                sub = struct.unpack_from("<H", fnt, q)[0]; q += 2
                r = walk(sub)
                if r is not None:
                    return r
            else:
                if name == want:
                    a, b = struct.unpack_from("<II", rom, fat_off + 8 * fid)
                    return rom[a:b]
                fid += 1
        return None
    return walk(0xF000)


def map_names(path):
    """number -> name, from maplist9.bin: plain text after "2009/09/02 10:39:39", each name before its code."""
    names = {}
    if not path or not os.path.isfile(path):
        return names
    data = open(path, "rb").read()
    if path.lower().endswith(".nds"):
        data = rom_file(data, "maplist9.bin") or b""
    text = data.decode("latin-1")
    i = text.find("2009/09/02 10:39:39")
    text = text[i + 19:] if i >= 0 else text
    # a map's number from its code: C## towns ##00, S## 5000 + ##00, H## (wells, huts) 15000 + ##00, F## (the
    # world's areas) 20000 + ##; a room: the code + "M" + its number (S08M01 = 5801). Others (B, D, X, Z...: caves,
    # dungeons, grottos...) aren't known yet and keep their number.
    base = {"C": lambda n: n * 100, "S": lambda n: 5000 + n * 100, "H": lambda n: 15000 + n * 100, "F": lambda n: 20000 + n}
    name = None
    for tok in text.split("\0"):                       # names and codes, each ending in a 0: a name, then its codes
        m = re.fullmatch(r"([A-Z])(\d{2})(?:M(\d{2}))?", tok)
        if not m:
            if tok and not re.fullmatch(r"[A-Z]\d{2}(M\d{2,4})?|[A-Z]?\d+|-+|[A-Z]", tok):
                name = tok
            continue
        if not name or m.group(1) not in base or m.group(3):   # (a room: named after its place, below)
            continue
        num = base[m.group(1)](int(m.group(2))) + (int(m.group(3)) if m.group(3) else 0)
        names.setdefault(num, name)
    return names


def name_of(m, names):
    if m in names:
        return names[m]
    if m - m % 100 in names:                   # a room of a town or a building: its own number + the room
        return "%s (room %d)" % (names[m - m % 100], m % 100)
    return "map %d" % m


def main():
    folder = sys.argv[1]
    names = map_names(sys.argv[2] if len(sys.argv) > 2 else None)
    on_map = collections.Counter(); in_battle = collections.Counter(); sessions = collections.Counter()
    total = n = 0
    for p in sorted(glob.glob(os.path.join(folder, "*.zip"))):
        z = zipfile.ZipFile(p)
        pl = [x for x in z.namelist() if x.endswith("places.txt")]
        info = [x for x in z.namelist() if x.endswith("info.txt")]
        if not pl or not info:
            continue
        frames = int(re.search(r"frames: (\d+)", z.read(info[0]).decode()).group(1))
        rows = [l.split() for l in z.read(pl[0]).decode().splitlines() if l and not l.startswith("#")]
        rows = [(int(f), int(o, 16), int(m)) for f, o, m in rows]
        n += 1; total += frames
        seen = set()
        for i, (f, ov, m) in enumerate(rows):
            end = rows[i + 1][0] if i + 1 < len(rows) else frames
            if m:
                on_map[m] += end - f; seen.add(m)
                if ov & 1:
                    in_battle[m] += end - f
        for m in seen:
            sessions[m] += 1
    if not n:
        sys.exit("no sessions with places.txt (they start with v36.7-nightly1)")
    print("%d sessions, %.1f hours" % (n, total / 216000))
    print("%-40s %8s %9s %8s" % ("map", "minutes", "sessions", "battle"))
    for m, fr in on_map.most_common(60):
        print("%-40s %8.0f %9d %7.0f%%" % (name_of(m, names)[:40], fr / 3600, sessions[m], 100 * in_battle[m] / fr if fr else 0))


if __name__ == "__main__":
    main()
