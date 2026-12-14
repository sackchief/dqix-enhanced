#!/usr/bin/env python3
"""The functions the build wraps so that code mods switch while the game runs (runtime/livepatch.c).

  livepatch.py <project folder> <generated C folder>
  livepatch.py --empty <generated C folder>     no code mods (the cheat list couldn't be made)

From DQIX-Enhanced-AR by mogelpeter (GPL-3.0; its apply_runtime_mod.py), as a step of
the game's build here (tools/build-game.sh), after the code was recompiled once:

  game/cheats/livepatch.txt        the instruction sites, numbered (catalog.py reads it)
  <generated C>/mod_livepatch_tab.c  the table livepatch.c uses, and wrap_lp<n> for each function
  build/cheats-wrap.txt            the wrap lines for those functions (USA addresses; region.py moves them)

A function wrap.txt hooks by name is wrapped all the same: the recompiler chains the two,
with the hook outside. A function the runtime replaces (a wrap.txt line without a name), a
Thumb function and anything that isn't in a known function is left out: the code mods that
touch those can't be switched live, and the Cheats menu doesn't offer them.

Prints "changed" when the wrap lines differ from the last build's (the code has to be
recompiled again with them), else "same".
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))


def read(path):
    with open(path, encoding="utf-8", newline="") as f:
        return f.read()


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="") as f:
        f.write(text)


def plan(root):
    import catalog
    rom = catalog.Rom(root)
    _, entries, _ = catalog.build(root)
    fixed = set()      # the functions the runtime replaces (no name: it defines them itself, so nothing can chain)
    for line in read(os.path.join(root, "wrap.txt")).splitlines():
        w = line.split("#")[0].split()
        if len(w) == 2:
            fixed.add((w[0], int(w[1], 16)))
    found, words = {}, {}
    for e in entries:
        if e["id"].startswith("launch:") or not (e["kind"] == "code" or e.get("lp")):
            continue
        for n, a, w in e["patch"]:
            m = rom.by_name.get(n)
            if m is None or a & 3:
                continue
            f = rom.func_at(m, a)
            if f is None or f[2]:
                continue
            usa = rom.from_rom(f[0]) if n == "main" else f[0]
            if (n, usa) not in fixed:
                found[(n, a)] = (f[0], usa)
                words.setdefault((n, a), set()).add(w)
    sites = sorted(found)
    fns = sorted({(n, found[(n, a)][0], found[(n, a)][1]) for n, a in sites})
    num = {(n, st): i for i, (n, st, usa) in enumerate(fns)}
    return fns, [(n, a, num[(n, found[(n, a)][0])], sorted(words[(n, a)])) for n, a in sites]


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 1
    root, gen = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    fns, sites = ([], []) if sys.argv[1] == "--empty" else plan(root)
    tab = ["/* written by tools/cheats/livepatch.py: the functions that live code mods can patch (see runtime/livepatch.c) */",
           "#include <stdint.h>", '#include "cpu.h"',
           "void lp_call(unsigned, Cpu*, void (*)(Cpu*));"]
    tab.append("const unsigned g_lp_nfn = %d, g_lp_nsite = %d;" % (len(fns), len(sites)))
    first, count = {}, {}
    for k, (n, a, fi, ws) in enumerate(sites):
        first.setdefault(fi, k)
        count[fi] = count.get(fi, 0) + 1

    def arr(t, name, vals):
        return "const %s %s[%d] = { %s };" % (t, name, max(1, len(vals)), ", ".join(vals) if vals else "0")
    tab.append(arr("uint32_t", "g_lp_entry", ["0x%08xu" % st for n, st, usa in fns]))
    tab.append(arr("uint16_t", "g_lp_first", [str(first.get(i, 0)) for i in range(len(fns))]))
    tab.append(arr("uint16_t", "g_lp_count", [str(count.get(i, 0)) for i in range(len(fns))]))
    tab.append(arr("uint16_t", "g_lp_site_fn", [str(fi) for n, a, fi, ws in sites]))
    tab.append(arr("uint32_t", "g_lp_site_addr", ["0x%08xu" % a for n, a, fi, ws in sites]))
    # the only instruction words a site may be patched with: the ones the catalog's code mods use
    # (a player in a session can't make the interpreter run anything else)
    allw, wfirst = [], []
    for n, a, fi, ws in sites:
        wfirst.append(len(allw))
        allw += ["0x%08xu" % x for x in ws]
    tab.append(arr("uint32_t", "g_lp_words", allw))
    tab.append(arr("uint16_t", "g_lp_wfirst", [str(x) for x in wfirst]))
    tab.append(arr("uint8_t", "g_lp_wcount", [str(len(ws)) for n, a, fi, ws in sites]))
    for i in range(len(fns)):
        tab.append("void wrap_lp%d_orig(Cpu* c); void wrap_lp%d(Cpu* c) { lp_call(%d, c, wrap_lp%d_orig); }" % (i, i, i, i))
    text = "\n".join(tab) + "\n"
    dst = os.path.join(gen, "mod_livepatch_tab.c")
    if not os.path.isfile(dst) or read(dst) != text:
        write(dst, text)
    if sys.argv[1] == "--empty":
        return 0
    lp = ["# The instruction sites the built game can patch while it runs (tools/cheats/livepatch.py): number, module, address, function"]
    lp += ["%d %s %08x %08x" % (k, n, a, fns[fi][1]) for k, (n, a, fi, ws) in enumerate(sites)]
    write(os.path.join(root, "game", "cheats", "livepatch.txt"), "\n".join(lp) + "\n")
    wrap = "".join("%s %08x lp%d\n" % (n, usa, i) for i, (n, st, usa) in enumerate(fns))
    wpath = os.path.join(root, "build", "cheats-wrap.txt")
    old = read(wpath) if os.path.isfile(wpath) else None
    if old != wrap:
        write(wpath, wrap)
    print("changed" if old != wrap else "same")
    print(f"   code mods that switch live: {len(sites)} places in {len(fns)} functions", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
