#!/usr/bin/env python3
# Copyright (c) 2026 Jon Creighton
# SPDX-License-Identifier: AFL-3.0

"""Writes a checkerboard as an OBJ file with vertex colours: the one that s02_clipping flies over,
and the chessboard.

    checkerboard.py [-o tools/godot/assets/models/checkerboard.obj] [--quads 64] [--size 1.0]
                    [--colours f0c828 28963c] [--divide 1]

The board lies in the plane y = 0, centred on the origin, facing up: --quads squares a side, each
--size across, in the two --colours in turn (RRGGBB), yellow and green unless others are given.
The first colour is that of the square at the corner of least x and z. Every square is a quad of
its own, two triangles and four vertices that carry its colour ("v x y z r g b"), so no two
squares that share an edge share a vertex. With --divide N a square is N x N such quads, all of
its colour. The object in the file is named after the file.

Two files in the Godot project are this script's output, and the project's export makes a .ems
of each (checkerboard.tres and chessboard.tres beside them):

- checkerboard.obj, with the defaults.
- chessboard.obj, in ivory and dark brown, with squares of 6 for pieces that are in centimetres
  (tools/chesspieces.py), each square 6 x 6 quads:

      checkerboard.py --quads 8 --size 6 --divide 6 --colours fffff0 5c4033
                      -o tools/godot/assets/models/chessboard.obj

  With white's side at greatest z, a1 is the square of least x and greatest z, and is dark.

The quads' size matters to s02_clipping and to s05_chessboard, which draws the chessboard with the
same microprogram: it leaves the GS's scissor to cut the triangles that cross the edge of the
guard band, which works only while no triangle is much longer than the near plane is far
(samples/src/s02_clipping_vu1.h has the bound). That is what --divide is for: a board of large
squares made of quads that are small enough.
"""

import argparse
import os
import sys

YELLOW = (240, 200, 40)
GREEN = (40, 150, 60)

DEFAULT_OUTPUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "godot", "assets", "models", "checkerboard.obj")


def number(value):
    """The shortest text that reads back as the same float."""
    text = repr(float(value))
    return text[:-2] if text.endswith(".0") else text


def colour(text):
    """An RRGGBB argument as three bytes."""
    if len(text) != 6:
        raise argparse.ArgumentTypeError("%s is not RRGGBB" % text)
    try:
        return tuple(int(text[i : i + 2], 16) for i in (0, 2, 4))
    except ValueError:
        raise argparse.ArgumentTypeError("%s is not RRGGBB" % text)


def checkerboard(quads, size, colours=(YELLOW, GREEN), name="checkerboard", divide=1):
    if divide == 1:
        what = "%d x %d separate quads, each %s across" % (quads, quads, number(size))
    else:
        what = "%d x %d squares, each %s across and %d x %d separate quads" % (quads, quads, number(size), divide, divide)
    lines = [
        "# A checkerboard of %s, in the plane y = 0." % what,
        "# Written by tools/checkerboard.py: change that, not this.",
        "o %s" % name,
    ]
    half = quads * size / 2
    cells = quads * divide
    for row in range(cells):
        for column in range(cells):
            # the middle of each byte's range, so that the byte survives however a reader rounds
            square = colours[(row // divide + column // divide) % 2]
            r, g, b = (number(min(1.0, round((c + 0.5) / 255, 4))) for c in square)
            x0, x1 = column * size / divide - half, (column + 1) * size / divide - half
            z0, z1 = row * size / divide - half, (row + 1) * size / divide - half
            # anticlockwise seen from above, which is the front in an OBJ file
            for x, z in ((x0, z0), (x0, z1), (x1, z1), (x1, z0)):
                lines.append("v %s 0 %s %s %s %s" % (number(x), number(z), r, g, b))
    for quad in range(cells * cells):
        v = quad * 4 + 1
        lines.append("f %d %d %d" % (v, v + 1, v + 2))
        lines.append("f %d %d %d" % (v, v + 2, v + 3))
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("-o", "--output", default=DEFAULT_OUTPUT)
    parser.add_argument("--quads", type=int, default=64, help="squares along a side")
    parser.add_argument("--size", type=float, default=1.0, help="the side of a square")
    parser.add_argument("--colours", type=colour, nargs=2, default=[YELLOW, GREEN], metavar="RRGGBB", help="the squares' two colours")
    parser.add_argument("--divide", type=int, default=1, help="quads along the side of a square")
    args = parser.parse_args()
    if args.quads < 1 or args.size <= 0 or args.divide < 1:
        sys.exit("checkerboard.py: --quads, --size and --divide must be positive")
    name = os.path.splitext(os.path.basename(args.output))[0]
    with open(args.output, "w") as out:
        out.write(checkerboard(args.quads, args.size, args.colours, name, args.divide))
    cells = (args.quads * args.divide) ** 2
    print("%s: %d quads, %d triangles" % (args.output, cells, 2 * cells))


if __name__ == "__main__":
    main()
