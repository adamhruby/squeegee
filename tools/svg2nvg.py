#!/usr/bin/env python3
"""Convert the Squeegee logo SVG into a nanoVG command table.

The module draws its logo from a flat float stream (see src/SqueegeeLogo.hpp)
so the glyph can be tinted with any palette colour instead of being rasterised.

Usage:
    python3 tools/svg2nvg.py "/Users/adamhruby/Design/Squeegee/Logo/squeegee_S-01.svg" \
        src/SqueegeeLogo.hpp

Command stream layout, one command per row:
    0 x y                 move to
    1 x y                 line to
    2 x1 y1 x2 y2 x y     cubic bezier to
    3                     close path
Coordinates are normalised to the logo bounding box, so the drawing code can
scale by min(w / SQUEEGEE_LOGO_W, h / SQUEEGEE_LOGO_H).
"""

import re
import sys


def tokenize(d):
    d = d.replace("\n", " ").replace("\t", " ")
    return re.findall(r"[MmLlHhVvCcSsQqTtAaZz]|-?\d*\.?\d+(?:[eE][-+]?\d+)?", d)


def parse_path(d):
    """SVG path -> list of (0|1|2|3, coords...) with absolute coordinates."""
    toks = tokenize(d)
    cmds = []
    i = 0
    cur = [0.0, 0.0]
    start = [0.0, 0.0]
    prev_c2 = None
    cmd = None

    def take(n):
        nonlocal i
        vals = [float(t) for t in toks[i:i + n]]
        i += n
        return vals

    while i < len(toks):
        t = toks[i]
        if re.match(r"[A-Za-z]", t):
            cmd = t
            i += 1
            if cmd in "Zz":
                cmds.append((3,))
                prev_c2 = None
                cur = list(start)
                continue
        elif cmd is None:
            raise ValueError("path data without a command")
        else:
            # Implicit repetition: M becomes L, everything else keeps its type.
            if cmd == "M":
                cmd = "L"
            elif cmd == "m":
                cmd = "l"
            elif cmd in "SsQqTt":
                cmd = cmd.upper()

        if cmd in ("M", "m"):
            x, y = take(2)
            if cmd == "m":
                x += cur[0]
                y += cur[1]
            cur = [x, y]
            start = list(cur)
            cmds.append((0, x, y))
            prev_c2 = None
        elif cmd in ("L", "l"):
            x, y = take(2)
            if cmd == "l":
                x += cur[0]
                y += cur[1]
            cur = [x, y]
            cmds.append((1, x, y))
            prev_c2 = None
        elif cmd in ("H", "h"):
            (x,) = take(1)
            if cmd == "h":
                x += cur[0]
            cur = [x, cur[1]]
            cmds.append((1,) + tuple(cur))
            prev_c2 = None
        elif cmd in ("V", "v"):
            (y,) = take(1)
            if cmd == "v":
                y += cur[1]
            cur = [cur[0], y]
            cmds.append((1,) + tuple(cur))
            prev_c2 = None
        elif cmd in ("C", "c"):
            x1, y1, x2, y2, x, y = take(6)
            if cmd == "c":
                x1 += cur[0]
                y1 += cur[1]
                x2 += cur[0]
                y2 += cur[1]
                x += cur[0]
                y += cur[1]
            cmds.append((2, x1, y1, x2, y2, x, y))
            prev_c2 = (x2, y2)
            cur = [x, y]
        elif cmd in ("S", "s"):
            x2, y2, x, y = take(4)
            if cmd == "s":
                x2 += cur[0]
                y2 += cur[1]
                x += cur[0]
                y += cur[1]
            p1 = (2 * cur[0] - prev_c2[0], 2 * cur[1] - prev_c2[1]) if prev_c2 else tuple(cur)
            cmds.append((2, p1[0], p1[1], x2, y2, x, y))
            prev_c2 = (x2, y2)
            cur = [x, y]
        elif cmd in ("Q", "q"):
            # Quadratic curves are promoted to cubics; nanoVG only draws cubics.
            x1, y1, x, y = take(4)
            if cmd == "q":
                x1 += cur[0]
                y1 += cur[1]
                x += cur[0]
                y += cur[1]
            c1 = (cur[0] + 2 / 3 * (x1 - cur[0]), cur[1] + 2 / 3 * (y1 - cur[1]))
            c2 = (x + 2 / 3 * (x1 - x), y + 2 / 3 * (y1 - y))
            cmds.append((2, c1[0], c1[1], c2[0], c2[1], x, y))
            prev_c2 = c2
            cur = [x, y]
        elif cmd in ("T", "t"):
            x, y = take(2)
            if cmd == "t":
                x += cur[0]
                y += cur[1]
            cmds.append((1, x, y))
            prev_c2 = None
            cur = [x, y]
        else:
            raise ValueError("unsupported SVG command: " + cmd)

    return cmds


def fmt(v):
    s = ("%.2f" % v).rstrip("0").rstrip(".")
    return s if s not in ("-0", "") else "0"


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 1

    src, dst = sys.argv[1], sys.argv[2]
    svg = open(src).read()
    vb = re.search(r'viewBox="0 0 ([\d.]+) ([\d.]+)"', svg)
    if not vb:
        raise SystemExit("no viewBox in " + src)

    cmds = []
    for d in re.findall(r'<path\s+d="([^"]+)"', svg):
        cmds += parse_path(d)
    if not cmds:
        raise SystemExit("no <path> elements in " + src)

    xs, ys = [], []
    for c in cmds:
        if c[0] in (0, 1):
            xs.append(c[1])
            ys.append(c[2])
        elif c[0] == 2:
            xs += [c[1], c[3], c[5]]
            ys += [c[2], c[4], c[6]]
    minx, miny = min(xs), min(ys)
    w, h = max(xs) - minx, max(ys) - miny

    rows = []
    for c in cmds:
        if c[0] == 3:
            rows.append("3")
        elif c[0] == 2:
            rows.append("2, " + ", ".join(fmt(v) for v in
                                          (c[1] - minx, c[2] - miny, c[3] - minx,
                                           c[4] - miny, c[5] - minx, c[6] - miny)))
        else:
            rows.append("%d, %s, %s" % (c[0], fmt(c[1] - minx), fmt(c[2] - miny)))

    body = ",\n\t".join(rows)
    out = """// Generated by tools/svg2nvg.py from %s
// Do not edit by hand: rerun the converter when the logo changes.
//
// Command stream, one command per row:
//   0 x y                  move to
//   1 x y                  line to
//   2 x1 y1 x2 y2 x y      cubic bezier to
//   3                      close path
// Coordinates are normalised to the logo bounding box.
#pragma once

static const float SQUEEGEE_LOGO_W = %sf;
static const float SQUEEGEE_LOGO_H = %sf;

static const float SQUEEGEE_LOGO_CMDS[] = {
\t%s
};

static const int SQUEEGEE_LOGO_CMD_LEN = (int) (sizeof(SQUEEGEE_LOGO_CMDS) / sizeof(float));
""" % (src, fmt(w), fmt(h), body)

    open(dst, "w").write(out)
    print("%s: %d commands, %.1f x %.1f" % (dst, len(cmds), w, h))
    return 0


if __name__ == "__main__":
    sys.exit(main())
