#!/usr/bin/env python3
"""Keep only the $ORIGIN parts of a Linux program's library search path.

    python3 tools/rpath_origin.py game/dqix game/dqixcore.so

BUILD.sh's own build tools (conda-forge gcc, see packaging/linux/environment.yml)
add "-rpath <build-tools>/env/lib" to everything they link, whatever the build
asks for (their gcc's specs file ends with %{!static:-rpath $PREFIX/lib}). The
game then asks for "$ORIGIN:<build-tools>/env/lib" as an old-style DT_RPATH,
which comes before LD_LIBRARY_PATH and the system's libraries. That folder has
the build tools' own libGL, libEGL, libdrm, libX11, libvulkan..., so SDL loaded
those instead of the system's graphics drivers: software rendering (llvmpipe), a
black screen in Steam's Game Mode (sackchief/dqix-enhanced issue #72).

This rewrites the path in place to its $ORIGIN parts only (next to the game,
where tools/build-game.sh puts SDL2), or to $ORIGIN if it has none (the game's
code library, dqixcore.so, got only the build tools' path). The new text is
never longer than the old, so it fits where the old one was; nothing else in
the file moves. A path that is only $ORIGIN parts already is left as it is. Refuses anything
that isn't a 64-bit little-endian ELF file (x86_64, aarch64) or whose path text
is shared with another entry. Changes the files in place (they are this
build's own output, not inputs).
"""
import struct
import sys

PT_LOAD, PT_DYNAMIC = 1, 2
DT_NULL, DT_NEEDED, DT_STRTAB, DT_STRSZ, DT_SONAME, DT_RPATH, DT_RUNPATH = 0, 1, 5, 10, 14, 15, 29


def fix(path):
    with open(path, "rb") as f:
        d = bytearray(f.read())
    if d[:4] != b"\x7fELF" or d[4] != 2 or d[5] != 1:
        raise SystemExit(f"{path}: not a 64-bit little-endian ELF file; left as it is")
    phoff, = struct.unpack_from("<Q", d, 0x20)
    phentsize, phnum = struct.unpack_from("<HH", d, 0x36)
    loads, dyn = [], None
    for i in range(phnum):
        p_type, _, p_offset, p_vaddr, _, p_filesz, _, _ = struct.unpack_from("<IIQQQQQQ", d, phoff + i * phentsize)
        if p_type == PT_LOAD:
            loads.append((p_vaddr, p_offset, p_filesz))
        elif p_type == PT_DYNAMIC:
            dyn = (p_offset, p_filesz)
    if not dyn:
        return f"{path}: no dynamic section (left as it is)"
    entries = []
    for o in range(dyn[0], dyn[0] + dyn[1], 16):
        tag, val = struct.unpack_from("<qQ", d, o)
        if tag == DT_NULL:
            break
        entries.append((tag, val))
    strtab = next((v for t, v in entries if t == DT_STRTAB), None)
    strsz = next((v for t, v in entries if t == DT_STRSZ), None)
    if strtab is None or strsz is None:
        raise SystemExit(f"{path}: no string table; left as it is")
    base = next((off + strtab - va for va, off, sz in loads if va <= strtab < va + sz), None)
    if base is None:
        raise SystemExit(f"{path}: string table outside the file's segments; left as it is")
    out = []
    for tag, val in entries:
        if tag not in (DT_RPATH, DT_RUNPATH):
            continue
        a = base + val
        e = d.index(b"\0", a)
        old = bytes(d[a:e]).decode("utf-8", "replace")
        parts = old.split(":")
        keep = [p for p in parts if p.startswith("$ORIGIN")] or ["$ORIGIN"]   # (none: the game's folder)
        if keep == parts:
            out.append(f"{path}: {'RPATH' if tag == DT_RPATH else 'RUNPATH'} {old} (left as it is)")
            continue
        # another entry's text inside this one (the linker can share string tails): don't touch it
        for t2, v2 in entries:
            if t2 in (DT_NEEDED, DT_SONAME, DT_RPATH, DT_RUNPATH) and (t2, v2) != (tag, val) and val <= v2 <= val + (e - a):
                raise SystemExit(f"{path}: the library path's text is shared with another entry; left as it is")
        new = ":".join(keep).encode()
        d[a:e] = new + b"\0" * (e - a - len(new))
        out.append(f"{path}: {'RPATH' if tag == DT_RPATH else 'RUNPATH'} {old} -> {new.decode()}")
    with open(path, "r+b") as f:
        f.write(d)
    return "\n".join(out) or f"{path}: no library path (left as it is)"


if __name__ == "__main__":
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    for p in sys.argv[1:]:
        print(fix(p))
