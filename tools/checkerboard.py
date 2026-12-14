#!/usr/bin/env python3
# Copyright (c) 2026 Jon Creighton
# SPDX-License-Identifier: AFL-3.0

"""Writes the checkerboard that s02_clipping flies over, as an OBJ file with vertex colours.

    checkerboard.py [-o tools/godot/assets/models/checkerboard.obj] [--quads 64] [--size 1.0]

The board lies in the plane y = 0, centred on the origin, facing up: --quads squares a side, each
--size across, yellow and green in turn. Every square is a quad of its own, two triangles and four
vertices that carry its colour ("v x y z r g b"), so no two squares that share an edge share a
vertex. The file in the Godot project is this script's output with its defaults; the project's
export makes the .vum of it (tools/godot/assets/models/checkerboard.tres).

The square's size matters to the sample: its microprogram leaves the GS's scissor to cut the
triangles that cross the edge of the guard band, which works only while no triangle is much
longer than the near plane is far (samples/src/s02_clipping_vu1.h has the bound).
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


def checkerboard(quads, size):
    lines = [
        "# A checkerboard of %d x %d separate quads, each %s across, in the plane y = 0." % (quads, quads, number(size)),
        "# Written by tools/checkerboard.py: change that, not this.",
        "o checkerboard",
    ]
    half = quads * size / 2
    for row in range(quads):
        for column in range(quads):
            # the middle of each byte's range, so that the byte survives however a reader rounds
            r, g, b = (number(round((c + 0.5) / 255, 4)) for c in (YELLOW if (row + column) % 2 == 0 else GREEN))
            x0, x1 = column * size - half, (column + 1) * size - half
            z0, z1 = row * size - half, (row + 1) * size - half
            # anticlockwise seen from above, which is the front in an OBJ file
            for x, z in ((x0, z0), (x0, z1), (x1, z1), (x1, z0)):
                lines.append("v %s 0 %s %s %s %s" % (number(x), number(z), r, g, b))
    for quad in range(quads * quads):
        v = quad * 4 + 1
        lines.append("f %d %d %d" % (v, v + 1, v + 2))
        lines.append("f %d %d %d" % (v, v + 2, v + 3))
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("-o", "--output", default=DEFAULT_OUTPUT)
    parser.add_argument("--quads", type=int, default=64, help="squares along a side")
    parser.add_argument("--size", type=float, default=1.0, help="the side of a square")
    args = parser.parse_args()
    if args.quads < 1 or args.size <= 0:
        sys.exit("checkerboard.py: --quads and --size must be positive")
    with open(args.output, "w") as out:
        out.write(checkerboard(args.quads, args.size))
    print("%s: %d quads, %d triangles" % (args.output, args.quads**2, 2 * args.quads**2))


if __name__ == "__main__":
    main()
