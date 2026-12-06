#!/usr/bin/env python3
"""Compares the functions that ran in two plays (coverage files: DQIX_COVER=file, or a research session's
coverage.txt / coverage-replay.txt):

  tracediff.py <a.txt> <b.txt> [--top N] [--from F --to T]

Lists the functions that ran only in b, only in a, and the ones that ran much more often in one of
them. Typical use: the same replay twice, once with one thing done differently (talk to someone,
enter a town): what only ran in that one is the code for it. --from/--to keep the functions whose
first run is in those frames (in both files).
"""
import sys


def load(path, lo, hi):
    d = {}
    for line in open(path, encoding="utf-8", errors="replace"):
        if line.startswith("#"):
            continue
        w = line.split(None, 5)
        if len(w) < 5:
            continue
        first = int(w[3])
        if lo <= first <= hi:
            d[(w[0], w[1])] = (int(w[2]), first, w[5].strip() if len(w) > 5 else "?")
    return d


def main():
    args = sys.argv[1:]
    top, lo, hi = 40, 0, 1 << 62
    for opt in ("--top", "--from", "--to"):
        if opt in args:
            i = args.index(opt)
            v = int(args[i + 1])
            del args[i:i + 2]
            if opt == "--top": top = v
            elif opt == "--from": lo = v
            else: hi = v
    if len(args) != 2:
        print(__doc__)
        return 1
    a, b = load(args[0], lo, hi), load(args[1], lo, hi)
    def show(title, keys, src):
        keys = sorted(keys, key=lambda k: src[k][1])
        print(f"== {title}: {len(keys)}")
        for k in keys[:top]:
            n, first, name = src[k]
            print(f"  {k[0]} {k[1]}  x{n:<8} first at frame {first:<8} {name}")
        if len(keys) > top:
            print(f"  ... {len(keys) - top} more (--top)")
    show("only in " + args[1], b.keys() - a.keys(), b)
    show("only in " + args[0], a.keys() - b.keys(), a)
    both = [k for k in a.keys() & b.keys() if max(a[k][0], b[k][0]) >= 4 * max(1, min(a[k][0], b[k][0]))]
    both.sort(key=lambda k: -max(a[k][0], b[k][0]) / max(1, min(a[k][0], b[k][0])))
    print(f"== in both, 4 times as often or more in one: {len(both)}")
    for k in both[:top]:
        print(f"  {k[0]} {k[1]}  {a[k][0]} vs {b[k][0]}  {a[k][2]}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
