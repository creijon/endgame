#!/usr/bin/env python3
# Copyright (c) 2026 Jon Creighton
# SPDX-License-Identifier: AFL-3.0

"""Splits the chess set in the Godot project into an OBJ file for each piece.

    chesspieces.py [-i tools/godot/assets/models/chessPieces.obj] [-o tools/godot/assets/models]
                   [--crease 40]

chessPieces.obj is seven pieces in a row along x, standing on y = 0, in centimetres: pawn, rook,
knight, bishop, queen, king and a unicorn. Nothing in the file names them, and it has no normals.
This writes pawn.obj, rook.obj, knight.obj, bishop.obj, queen.obj and king.obj beside it, and
leaves the unicorn out. The files in the Godot project are this script's output with its
defaults; the project's export makes a .ems of each (pawn.tres and the rest).

What is done to a piece:

- It is found as the faces that hang together, with the parts that stand over one another taken
  as one piece: the queen's crown and the king's cross are separate shells.
- It is moved to stand over the origin: the middle of its base at x = z = 0, its lowest point at
  y = 0. Its size and the way it faces are left alone, so the knight looks along +x.
- Vertices at one position become one vertex, and the faces that leaves without area are dropped.
- Its faces, quads and larger polygons, some of them concave, are cut into triangles.
- It is given normals. Faces that meet at a vertex share a normal there when they are within
  --crease degrees of each other, so the turned surfaces come out smooth and the collars and
  battlements keep their edges.
"""

import argparse
import math
import os
import sys

# The pieces in the order they stand along x. None is one to leave out: the unicorn.
PIECES = ("pawn", "rook", "knight", "bishop", "queen", "king", None)

MODELS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "godot", "assets", "models")
DEFAULT_INPUT = os.path.join(MODELS, "chessPieces.obj")


def number(value):
    """The shortest text that reads back as the same float."""
    text = repr(float(value))
    if text in ("-0.0", "0.0"):
        return "0"
    return text[:-2] if text.endswith(".0") else text


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def add(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def scale(a, s):
    return (a[0] * s, a[1] * s, a[2] * s)


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def length(a):
    return math.sqrt(dot(a, a))


def normalised(a):
    size = length(a)
    return scale(a, 1 / size) if size > 0 else (0.0, 0.0, 0.0)


def read(path):
    """The positions of an OBJ file, with those at one place made one, and its faces as lists of
    indices into them. Whatever else the file has is not read."""
    positions = []
    index_of = {}
    welded = []  # the file's vertex number to ours
    faces = []
    with open(path) as source:
        for line in source:
            parts = line.split()
            if not parts:
                continue
            if parts[0] == "v":
                position = tuple(float(text) for text in parts[1:4])
                if position not in index_of:
                    index_of[position] = len(positions)
                    positions.append(position)
                welded.append(index_of[position])
            elif parts[0] == "f":
                face = []
                for corner in parts[1:]:
                    v = int(corner.split("/")[0])
                    v = welded[v - 1 if v > 0 else len(welded) + v]
                    if not face or face[-1] != v:
                        face.append(v)
                if len(face) > 1 and face[0] == face[-1]:
                    face.pop()
                if len(face) >= 3:
                    faces.append(face)
    return positions, faces


def newell(positions, face):
    """A polygon's normal, as long as twice its area, by Newell's method: it does not need the
    polygon to be flat or convex."""
    normal = (0.0, 0.0, 0.0)
    for i, v in enumerate(face):
        normal = add(normal, cross(positions[v], positions[face[(i + 1) % len(face)]]))
    return normal


def pieces_of(positions, faces):
    """The faces sorted into pieces: lists of faces, in the order the pieces stand along x."""
    parent = list(range(len(positions)))

    def find(v):
        while parent[v] != v:
            parent[v] = parent[parent[v]]
            v = parent[v]
        return v

    for face in faces:
        root = find(face[0])
        for v in face[1:]:
            parent[find(v)] = root
    shells = {}
    for face in faces:
        shells.setdefault(find(face[0]), []).append(face)

    def extent(shell):
        xs = [positions[v][0] for face in shell for v in face]
        return min(xs), max(xs)

    # shells whose extents along x overlap are one piece
    pieces = []
    for low, high, shell in sorted((*extent(shell), shell) for shell in shells.values()):
        if pieces and low <= pieces[-1][0]:
            pieces[-1][0] = max(pieces[-1][0], high)
            pieces[-1][1].extend(shell)
        else:
            pieces.append([high, list(shell)])
    return [piece for _, piece in pieces]


def triangles_of(positions, face, normal):
    """A polygon cut into triangles by clipping ears, the ear with the shortest cut first. That
    takes concave polygons, and gives a quad its shorter diagonal."""
    # the polygon in two dimensions, on the plane its normal gives
    axis = (1.0, 0.0, 0.0) if abs(normal[0]) < 0.9 else (0.0, 1.0, 0.0)
    u = normalised(cross(normal, axis))
    v = cross(normal, u)
    flat = {vertex: (dot(positions[vertex], u), dot(positions[vertex], v)) for vertex in face}

    def area(a, b, c):
        return (flat[b][0] - flat[a][0]) * (flat[c][1] - flat[a][1]) - (flat[b][1] - flat[a][1]) * (flat[c][0] - flat[a][0])

    def ear(ring, i):
        a, b, c = ring[i - 1], ring[i], ring[(i + 1) % len(ring)]
        if area(a, b, c) <= 0:
            return False
        for p in ring:
            if p not in (a, b, c) and area(a, b, p) >= 0 and area(b, c, p) >= 0 and area(c, a, p) >= 0:
                return False
        return True

    ring = list(face)
    triangles = []
    while len(ring) > 3:
        best = None
        for i in range(len(ring)):
            if ear(ring, i):
                cut = length(sub(positions[ring[i - 1]], positions[ring[(i + 1) % len(ring)]]))
                if best is None or cut < best[0]:
                    best = (cut, i)
        # a polygon too crooked to have an ear on its plane is cut as it comes
        i = best[1] if best else 0
        triangles.append((ring[i - 1], ring[i], ring[(i + 1) % len(ring)]))
        del ring[i]
    triangles.append(tuple(ring))
    return triangles


def corner_angle(positions, face, i):
    here = positions[face[i]]
    a = normalised(sub(positions[face[i - 1]], here))
    b = normalised(sub(positions[face[(i + 1) % len(face)]], here))
    return math.acos(max(-1.0, min(1.0, dot(a, b))))


def model(positions, faces, crease):
    """A piece as (vertices, normals, triangles): each triangle is three (vertex, normal) pairs
    of indices. The piece stands over the origin."""
    # faces without area go: the points of the queen's crown have some
    faces = [face for face in faces if length(newell(positions, face)) > 1e-9]
    normals = [normalised(newell(positions, face)) for face in faces]

    # the faces round each vertex, each with the angle it has there, which is its weight
    around = {}
    for f, face in enumerate(faces):
        for i, v in enumerate(face):
            around.setdefault(v, []).append((f, corner_angle(positions, face, i)))
    limit = math.cos(math.radians(crease))

    def normal_at(f, v):
        total = (0.0, 0.0, 0.0)
        for other, angle in around[v]:
            if other == f or dot(normals[f], normals[other]) >= limit:
                total = add(total, scale(normals[other], angle))
        return normalised(total)

    # where it stands: the middle of the base is the mean of the lowest ring, the centre of a
    # regular polygon whatever its number of sides
    used = sorted({v for face in faces for v in face})
    lowest = min(positions[v][1] for v in used)
    highest = max(positions[v][1] for v in used)
    base = [positions[v] for v in used if positions[v][1] <= lowest + 0.01 * (highest - lowest)]
    origin = (sum(p[0] for p in base) / len(base), lowest, sum(p[2] for p in base) / len(base))

    vertices = []
    vertex_index = {}
    normal_list = []
    normal_index = {}
    triangles = []
    for f, face in enumerate(faces):
        corners = {}
        for v in face:
            if v not in vertex_index:
                vertex_index[v] = len(vertices)
                vertices.append(tuple(round(c, 6) for c in sub(positions[v], origin)))
            normal = tuple(round(c, 5) for c in normal_at(f, v))
            if normal not in normal_index:
                normal_index[normal] = len(normal_list)
                normal_list.append(normal)
            corners[v] = (vertex_index[v], normal_index[normal])
        for triangle in triangles_of(positions, face, normals[f]):
            triangles.append(tuple(corners[v] for v in triangle))
    return vertices, normal_list, triangles


def obj(name, vertices, normals, triangles):
    lines = [
        "# The %s of the chess set in chessPieces.obj: %d triangles, standing over the origin on y = 0," % (name, len(triangles)),
        "# in centimetres. Written by tools/chesspieces.py: change that, not this.",
        "o %s" % name,
    ]
    lines.extend("v %s %s %s" % tuple(number(c) for c in vertex) for vertex in vertices)
    lines.extend("vn %s %s %s" % tuple(number(c) for c in normal) for normal in normals)
    lines.extend("f " + " ".join("%d//%d" % (v + 1, n + 1) for v, n in triangle) for triangle in triangles)
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("-i", "--input", default=DEFAULT_INPUT, help="the chess set")
    parser.add_argument("-o", "--output", default=MODELS, help="the directory for the pieces")
    parser.add_argument("--crease", type=float, default=40.0, help="the angle in degrees up to which faces are smoothed together")
    args = parser.parse_args()
    if not 0 <= args.crease <= 180:
        sys.exit("chesspieces.py: --crease is an angle from 0 to 180")

    positions, faces = read(args.input)
    pieces = pieces_of(positions, faces)
    if len(pieces) != len(PIECES):
        sys.exit("chesspieces.py: %s has %d pieces in its row, not the %d this script names" % (args.input, len(pieces), len(PIECES)))
    for name, piece in zip(PIECES, pieces):
        if name is None:
            continue
        vertices, normals, triangles = model(positions, piece, args.crease)
        path = os.path.join(args.output, name + ".obj")
        with open(path, "w") as out:
            out.write(obj(name, vertices, normals, triangles))
        height = max(v[1] for v in vertices)
        radius = max(math.hypot(v[0], v[2]) for v in vertices)
        counts = (len(triangles), len(vertices), len(normals))
        size = (number(round(height, 2)), number(round(2 * radius, 2)))
        print("%s: %d triangles, %d vertices, %d normals, %s high, %s across" % (path, *counts, *size))


if __name__ == "__main__":
    main()
