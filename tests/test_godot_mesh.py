#!/usr/bin/env python3
# Copyright (c) 2026 Jon Creighton
# SPDX-License-Identifier: AFL-3.0

"""Checks the Godot mesh exporter (tools/godot/addons/endgame) through the command line the build
uses. Meshes made here go in as JSON, and the .ems files that come out are read back with vum.py,
which walks them as the PS2's DMAC and VIF1 would: the triangles drawn must be the mesh's
triangles, each once, wound as the mesh has them, carrying the attributes that were asked for and
no others. Then the project's own export is run, and the Stanford bunny it writes is compared with
the OBJ file it came from.

Positions and normals in a .ems file are in endgame's axes, z up ([t107]): the exporter turns
Godot's, y up, as it reads a Godot mesh, and writes a JSON mesh's as they are given.

Needs the Godot 4 mono binary in GODOT (tests/Makefile finds it), the plugin's assembly built and
the project imported (make -C tools/godot dll import). Without GODOT the tests are skipped."""

import json
import math
import os
import random
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import vum  # noqa: E402

ROOT = os.path.join(HERE, "..")
PROJECT = os.path.join(ROOT, "tools", "godot")
BUNNY_OBJ = os.path.join(PROJECT, "assets", "models", "stanford-bunny.obj")
CHECKERBOARD_OBJ = os.path.join(PROJECT, "assets", "models", "checkerboard.obj")
CHECKERBOARD_PY = os.path.join(ROOT, "tools", "checkerboard.py")
CHESSPIECES_PY = os.path.join(ROOT, "tools", "chesspieces.py")
MODELS = os.path.join(PROJECT, "assets", "models")
CHESS_PIECES = ("pawn", "rook", "knight", "bishop", "queen", "king")
ASSEMBLY = os.path.join(PROJECT, ".godot", "mono", "temp", "bin", "Debug", "endgame_tools.dll")
GODOT = os.environ.get("GODOT") or shutil.which("godot")

FLAGS = {"normals": "--normal", "st0": "--st0", "st1": "--st1", "colors": "--color"}
BITS = {"normals": vum.NORMAL, "st0": vum.ST0, "st1": vum.ST1, "colors": vum.COLOR}


def godot(*args):
    command = [GODOT, "--headless", "--path", PROJECT, "--script", "res://addons/endgame/ExportCli.cs", "--", *args]
    return subprocess.run(command, capture_output=True, text=True, timeout=300)


def endgame(point):
    """A point or a direction of Godot's, which has y up, in endgame's axes, which have z up: what
    the exporter does to the positions and normals of a Godot mesh (EgAxes.cs, [t107]). A mesh
    that goes in as JSON is in endgame's axes already."""
    x, y, z = point
    return (x, -z + 0.0, y)


# --- what the format says a vertex becomes, worked out here from the source mesh ---

def bits(value):
    """A float as the file holds it: single precision, and -0 the same as 0."""
    pattern = struct.unpack("<I", struct.pack("<f", value))[0]
    return 0 if pattern == 0x80000000 else pattern


def unit(x, y, z):
    length = math.sqrt(x * x + y * y + z * z)
    scale = 1.0 / length if length > 0 else 0.0
    return (x * scale, y * scale, z * scale)


def gs_byte(value, one):
    """A colour channel of 0..1 as the GS takes it, one being 255 for r, g, b and 0x80 for a."""
    scaled = struct.unpack("<f", struct.pack("<f", min(max(value, 0.0), 1.0) * one))[0]
    return int(math.floor(scaled + 0.5))


def expected_key(mesh, index, kept):
    """What vum.vertex_key gives for the mesh's vertex if only the kept attributes are exported."""
    single = [struct.unpack("<f", struct.pack("<f", v))[0] for v in mesh["positions"][index * 3:index * 3 + 3]]
    position = tuple(bits(v) for v in single)
    normal = st0 = st1 = color = None
    if "normals" in kept:
        n = [struct.unpack("<f", struct.pack("<f", v))[0] for v in mesh["normals"][index * 3:index * 3 + 3]]
        normal = tuple(bits(v) for v in unit(*n))
    if "st0" in kept:
        st0 = tuple(bits(v) for v in mesh["st0"][index * 2:index * 2 + 2])
    if "st1" in kept:
        st1 = tuple(bits(v) for v in mesh["st1"][index * 2:index * 2 + 2])
    if "colors" in kept:
        r, g, b, a = (struct.unpack("<f", struct.pack("<f", v))[0] for v in mesh["colors"][index * 4:index * 4 + 4])
        color = (gs_byte(r, 255.0), gs_byte(g, 255.0), gs_byte(b, 255.0), gs_byte(a, 128.0))
    return (position, normal, st0, st1, color)


def expected_triangles(mesh, kept):
    """The mesh's triangles as the exported vertices, less those with two corners the same, sorted."""
    out = []
    t = mesh["triangles"]
    for i in range(0, len(t), 3):
        a, b, c = (expected_key(mesh, v, kept) for v in t[i:i + 3])
        if a != b and b != c and c != a:
            out.append(vum.canonical((a, b, c)))
    return sorted(out)


def drawn_triangles(mesh):
    return sorted(vum.canonical(tuple(vum.vertex_key(v) for v in triangle)) for triangle in mesh.triangles())


# --- meshes ---

def grid(columns, rows, seed=1):
    """A sheet of quads, each cut in two one way or the other, with every attribute different at every vertex."""
    rnd = random.Random(seed)
    mesh = {"positions": [], "normals": [], "st0": [], "st1": [], "colors": [], "triangles": []}
    for y in range(rows + 1):
        for x in range(columns + 1):
            mesh["positions"] += [x * 0.5 - 1.0, y * 0.25, rnd.uniform(-0.5, 0.5)]
            mesh["normals"] += [rnd.uniform(-1, 1), rnd.uniform(-1, 1), 2.0 + rnd.random()]  # not unit length
            mesh["st0"] += [x / columns, y / rows]
            mesh["st1"] += [rnd.uniform(-4, 4), rnd.uniform(-4, 4)]
            mesh["colors"] += [rnd.randrange(256) / 255.0, rnd.randrange(256) / 255.0, rnd.randrange(256) / 255.0, rnd.randrange(129) / 128.0]
    for y in range(rows):
        for x in range(columns):
            a = y * (columns + 1) + x
            b, c, d = a + 1, a + columns + 1, a + columns + 2
            mesh["triangles"] += [a, c, b, b, c, d] if rnd.random() < 0.5 else [a, c, d, a, d, b]
    return mesh


def band(triangles):
    """One long strip: two rows of vertices and the triangles between them."""
    mesh = {"positions": [], "triangles": []}
    for i in range(triangles + 2):
        mesh["positions"] += [i * 0.5, float(i % 2), 0.0]
    for i in range(triangles):
        mesh["triangles"] += [i, i + 1, i + 2] if i % 2 == 0 else [i + 1, i, i + 2]
    return mesh


def fan(triangles):
    """Triangles round one vertex: a strip can only follow them by turning at every one."""
    mesh = {"positions": [0.0, 0.0, 0.0], "triangles": []}
    for i in range(triangles + 1):
        angle = i * 0.3
        mesh["positions"] += [math.cos(angle), math.sin(angle), 0.0]
    for i in range(triangles):
        mesh["triangles"] += [0, i + 1, i + 2]
    return mesh


def separate(count):
    """Triangles that share nothing, so each is a strip of its own."""
    mesh = {"positions": [], "triangles": []}
    for i in range(count):
        mesh["positions"] += [i * 2.0, 0.0, 0.0, i * 2.0 + 1.0, 0.0, 0.0, i * 2.0, 1.0, float(i)]
        mesh["triangles"] += [i * 3, i * 3 + 1, i * 3 + 2]
    return mesh


def cube():
    """Four vertices a face, so that normals, texture coordinates and colours break at the edges."""
    mesh = {"positions": [], "normals": [], "st0": [], "colors": [], "triangles": []}
    faces = [((1, 0, 0), (0, 1, 0), (0, 0, 1)), ((-1, 0, 0), (0, 0, 1), (0, 1, 0)), ((0, 1, 0), (0, 0, 1), (1, 0, 0)),
             ((0, -1, 0), (1, 0, 0), (0, 0, 1)), ((0, 0, 1), (1, 0, 0), (0, 1, 0)), ((0, 0, -1), (0, 1, 0), (1, 0, 0))]
    for number, (n, u, v) in enumerate(faces):
        first = len(mesh["positions"]) // 3
        for s, t in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
            mesh["positions"] += [n[i] + s * u[i] + t * v[i] for i in range(3)]
            mesh["normals"] += list(n)
            mesh["st0"] += [(s + 1) / 2, (t + 1) / 2]
            mesh["colors"] += [number / 5.0, 1.0 - number / 5.0, 0.5, 1.0]
        mesh["triangles"] += [first, first + 2, first + 1, first, first + 3, first + 2]
    return mesh


def soup(seed, vertices, triangles):
    """Triangles picked at random among a few vertices: edges with three triangles on them,
    triangles twice over, triangles facing both ways, triangles with a corner used twice."""
    rnd = random.Random(seed)
    mesh = {"positions": [rnd.uniform(-1, 1) for _ in range(vertices * 3)], "triangles": []}
    for _ in range(triangles):
        mesh["triangles"] += [rnd.randrange(vertices) for _ in range(3)]
    return mesh


@unittest.skipUnless(GODOT and os.path.exists(GODOT), "GODOT not set: the Godot mesh exporter is not checked")
class GodotMesh(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not os.path.exists(ASSEMBLY):
            raise unittest.SkipTest(f"{ASSEMBLY} not built: run make -C tools/godot dll")
        cls.tmp = tempfile.mkdtemp(prefix="endgame_mesh_")

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.tmp, ignore_errors=True)

    def run_encoder(self, mesh, name, kept=(), packet_vertices=None):
        source = os.path.join(self.tmp, name + ".json")
        output = os.path.join(self.tmp, name + ".ems")
        with open(source, "w") as out:
            json.dump(mesh, out)
        if os.path.exists(output):
            os.remove(output)
        args = ["encode-mesh", source, "-o", output, *[FLAGS[k] for k in kept]]
        if packet_vertices is not None:
            args += ["--packet-vertices", str(packet_vertices)]
        return godot(*args), output

    def encode(self, mesh, name, kept=(), packet_vertices=None, **parse):
        """The mesh through the exporter: (what vum.py reads back, the file's bytes, what was printed)."""
        result, output = self.run_encoder(mesh, name, kept, packet_vertices)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        with open(output, "rb") as inp:
            data = inp.read()
        return vum.parse(data, **parse), data, result.stdout

    def check(self, mesh, name, kept=(), packet_vertices=None, **parse):
        """Encodes, and checks everything that holds for any mesh. Returns what vum.py read."""
        read, data, _ = self.encode(mesh, name, kept, packet_vertices, **parse)
        header = read.header
        wanted = expected_triangles(mesh, kept)
        self.assertEqual(drawn_triangles(read), wanted, name)
        self.assertEqual(header.attributes, vum.POSITION | sum(BITS[k] for k in kept))
        self.assertEqual(header.triangle_count, len(wanted))
        self.assertEqual(header.packet_count, len(read.packets))
        self.assertEqual(header.vertex_count, sum(p.count for p in read.packets))
        self.assertEqual(header.packet_vertices, packet_vertices or 64)
        self.assertEqual([ident for ident, _ in read.tags], [vum.DMA_CNT] * (len(read.tags) - 1) + [vum.DMA_RET])
        self.assertEqual(sum(1 + qwc for _, qwc in read.tags), header.chain_qwords)
        if header.attributes & vum.COLOR:
            # V4-32 and V4-8 by skipping write, each with its STCYCL, and CL 1, WL 1 at the end ([t109])
            self.assertEqual(read.codes[2:6], ["nop", "itop", "stcycl", "unpack"], "after the tag's two NOPs")
            self.assertEqual(read.codes.count("stcycl"), 2 * len(read.packets) + 1)
            self.assertEqual({f for f, _ in read.vif_formats}, {"V4-32", "V4-8"})
        else:
            self.assertEqual(read.codes[2], "stcycl", "after the tag's two NOPs")
            self.assertEqual(read.codes.count("stcycl"), 1)
        self.assertEqual(read.codes.count("mscnt"), len(read.packets))
        self.assertEqual(read.codes.count("itop"), len(read.packets))
        for packet in read.packets:
            self.assertLessEqual(packet.count, header.packet_vertices)
            self.assertGreaterEqual(packet.count, 3)
            self.assertEqual(packet.vertices[-1].kick, vum.KICK, "a packet ends on a vertex that draws")
            self.assertEqual(len(packet.slots) % 4, 0)
            for padding in packet.padding:
                self.assertEqual(padding.kick, vum.NO_KICK)
                self.assertEqual(vum.vertex_key(padding), vum.vertex_key(packet.vertices[-1]))
        # The box and the sphere hold every vertex drawn.
        positions = {v.position for triangle in read.triangles() for v in triangle}
        points = [vum.floats(p) for p in positions]
        for axis in range(3):
            self.assertEqual(header.bounds_min[axis], min(p[axis] for p in points))
            self.assertEqual(header.bounds_max[axis], max(p[axis] for p in points))
        self.assertEqual((header.bounds_min[3], header.bounds_max[3]), (1.0, 1.0))
        furthest = max(math.dist(p, header.sphere[:3]) for p in points)
        self.assertGreaterEqual(header.sphere[3], furthest)
        self.assertLessEqual(header.sphere[3], furthest * 1.000001 + 1e-30)
        return read

    def test_one_triangle_is_these_bytes(self):
        mesh = {"positions": [0, 0, 0, 1, 0, 0, 0, 1, 0], "triangles": [0, 1, 2]}
        read, data, printed = self.encode(mesh, "one")
        no, one = 0x47008000, 0x3F800000
        radius = struct.unpack("<I", struct.pack("<f", math.sqrt(0.5)))[0] + 1  # rounded up
        expected = struct.pack("<4sHHIHHHHIII", b"VUMS", 3, 80, 7, 1, 4, 64, 64, 1, 3, 1)
        expected += struct.pack("<4f4f3fI", 0, 0, 0, 1, 1, 1, 0, 1, 0.5, 0.5, 0, radius)
        expected += struct.pack(
            "<28I",
            0x60000006, 0, 0, 0,                      # DMAtag ret of 6 qwords, two VIF NOPs
            0x01000101, 0x04000003, 0, 0x6C048000,    # STCYCL 1,1; ITOP 3; NOP; UNPACK V4-32 x4 to TOPS
            0, one, 0, 0,                             # x of the three vertices, and the third again
            0, 0, one, one,                           # y
            0, 0, 0, 0,                               # z
            no, no, 0, no,                            # only the third vertex draws
            0x17000000, 0, 0, 0)                      # MSCNT
        self.assertEqual(data.hex(), expected.hex())
        self.assertIn("1 triangle, 3 vertices (position) as 1 strip, 3 strip vertices (3.00 a triangle) in 1 packet of up to 64", printed)
        self.assertEqual(len(read.triangles()), 1)

    def test_a_group_with_every_attribute_is_these_words(self):
        mesh = {"positions": [0, 0, 0, 1, 0, 0, 0, 1, 0], "triangles": [0, 1, 2],
                "normals": [0, 0, 1, 0, 0, 1, 0, 0, 1],
                "st0": [0.25, 0.5, 0.75, 0.125, 0.375, 1.0],
                "st1": [2, 3, 4, 5, 6, 7],
                "colors": [1, 0, 0, 1, 0, 1, 0, 1, 0, 0, 1, 0.5]}
        _, data, _ = self.encode(mesh, "every", ("normals", "st0", "st1", "colors"))
        # attributes, qwords a group, vertices a packet, qwords a packet
        self.assertEqual(struct.unpack_from("<4H", data, 12), (31, 15, 64, 240))
        self.assertEqual(struct.unpack_from("<8I", data, 80),
                         (0x6000000F, 0, 0, 0,                        # DMAtag ret of 15 qwords
                          0, 0x04000003, 0x01000B0F, 0x6C0B8000))     # NOP; ITOP 3; STCYCL CL 15 WL 11; UNPACK of 11 qwords

        def floats(*values):
            return struct.pack("<4f", *values)

        def words(*values):
            return struct.pack("<4I", *values)

        no = 0x47008000
        group = b"".join((
            floats(0, 1, 0, 0), floats(0, 0, 1, 1), floats(0, 0, 0, 0),          # x, y, z: the third vertex again as padding
            words(no, no, 0, no),                                                # kick
            floats(0, 0, 0, 0), floats(0, 0, 0, 0), floats(1, 1, 1, 1),          # nx, ny, nz
            floats(0.25, 0.75, 0.375, 0.375), floats(0.5, 0.125, 1, 1),          # s, t of the first set
            floats(2, 4, 6, 6), floats(3, 5, 7, 7)))                             # s, t of the second
        self.assertEqual(data[112:288].hex(), group.hex())
        self.assertEqual(struct.unpack_from("<4I", data, 288),
                         (0, 0, 0x0100040F, 0x6E04C00B))              # STCYCL CL 15 WL 4; UNPACK V4-8 USN of 4 to 11
        self.assertEqual(struct.unpack_from("<4I", data, 304),       # r g b a, a word a vertex
                         (0x800000FF, 0x8000FF00, 0x40FF0000, 0x40FF0000))
        self.assertEqual(struct.unpack_from("<4I", data, 320), (0x17000000, 0x01000101, 0, 0))  # MSCNT; STCYCL 1, 1
        self.assertEqual(len(data), 80 + 16 * 16)
        # VU memory as before: the colours land in the group's last four qwords.
        read = vum.parse(data)
        self.assertEqual([v.color for v in read.packets[0].vertices], [(255, 0, 0, 128), (0, 255, 0, 128), (0, 0, 255, 64)])

    def test_every_choice_of_attributes(self):
        mesh = grid(5, 3)
        choices = [(), ("normals",), ("st0",), ("st1",), ("colors",), ("normals", "st0"),
                   ("st1", "colors"), ("normals", "st0", "st1", "colors")]
        for kept in choices:
            read = self.check(mesh, "grid_" + "_".join(kept), kept)
            self.assertEqual(read.header.group_qwords, 4 + 3 * ("normals" in kept) + 2 * ("st0" in kept)
                             + 2 * ("st1" in kept) + 4 * ("colors" in kept))
            for packet in read.packets:
                for vertex in packet.slots:
                    self.assertEqual(vertex.normal is not None, "normals" in kept)
                    self.assertEqual(vertex.st0 is not None, "st0" in kept)
                    self.assertEqual(vertex.st1 is not None, "st1" in kept)
                    self.assertEqual(vertex.color is not None, "colors" in kept)
                    if vertex.normal:
                        self.assertAlmostEqual(math.hypot(*vum.floats(vertex.normal)), 1.0, places=6)
                    if vertex.color:
                        self.assertTrue(all(0 <= c <= 255 for c in vertex.color[:3]) and 0 <= vertex.color[3] <= 0x80)

    def test_colours_become_gs_bytes(self):
        mesh = {"positions": [0, 0, 0, 1, 0, 0, 0, 1, 0], "triangles": [0, 1, 2],
                "colors": [0.0, 1.0, 0.5, 1.0, 2.0, -1.0, 0.25, 0.5, 1 / 255, 254 / 255, 0.999, 0.0]}
        read = self.check(mesh, "colours", ("colors",))
        colours = {vum.floats(v.position): v.color for v in read.packets[0].vertices}
        self.assertEqual(colours[(0.0, 0.0, 0.0)], (0, 255, 128, 0x80))
        self.assertEqual(colours[(1.0, 0.0, 0.0)], (255, 0, 64, 0x40), "clamped to 0..1 first")
        self.assertEqual(colours[(0.0, 1.0, 0.0)], (1, 254, 255, 0))

    def test_vertices_weld_by_what_is_exported(self):
        mesh = cube()
        # Eight corners; three normals or colours at each; and texture coordinates that two of a
        # corner's three faces sometimes agree on.
        for kept, distinct in (((), 8), (("normals",), 24), (("st0",), 20), (("colors",), 24)):
            read = self.check(mesh, "cube_" + "_".join(kept), kept)
            keys = {vum.vertex_key(v) for packet in read.packets for v in packet.vertices}
            self.assertEqual(len(keys), distinct, kept)
            self.assertEqual(keys, {expected_key(mesh, i, kept) for i in range(24)})
        # With positions alone the strips run round the cube's edges; with normals a face is all a strip can cover.
        plain = self.check(mesh, "cube_plain", ())
        split = self.check(mesh, "cube_split", ("normals",))
        self.assertLess(plain.header.vertex_count, split.header.vertex_count)
        self.assertEqual(split.header.vertex_count, 6 * 4, "six strips of two triangles")

        # A quad as two triangles that share no indices, and whose shared corners differ in colour only.
        quad = {"positions": [0, 0, 0, 0, 1, 0, 1, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0],
                "colors": [1, 0, 0, 1] * 3 + [0, 0, 1, 1] * 3, "triangles": [0, 1, 2, 3, 4, 5]}
        self.assertEqual(self.check(quad, "quad_plain", ()).header.vertex_count, 4)
        self.assertEqual(self.check(quad, "quad_colours", ("colors",)).header.vertex_count, 6)

        # -0 and 0 are one place.
        quad["positions"] = [-0.0 if v == 0 and i % 2 else v for i, v in enumerate(quad["positions"])]
        read = self.check(quad, "quad_zero", ())
        self.assertEqual(read.header.vertex_count, 4)
        self.assertFalse(any(0x80000000 in v.position for packet in read.packets for v in packet.slots))

    def test_degenerate_triangles_are_dropped(self):
        mesh = grid(2, 2)
        mesh["positions"] += mesh["positions"][0:3]  # a tenth vertex in the first one's place
        mesh["triangles"] += [4, 4, 5, 0, 9, 3]
        read, _, printed = self.encode(mesh, "degenerate")
        self.assertEqual(read.header.triangle_count, 8)
        self.assertIn("8 triangles (2 degenerate dropped)", printed)
        self.assertEqual(drawn_triangles(read), expected_triangles(mesh, ()))

        result, _ = self.run_encoder({"positions": [0, 0, 0, 1, 0, 0], "triangles": [0, 1, 1]}, "nothing")
        self.assertEqual(result.returncode, 1)
        self.assertIn("no triangles to draw", result.stderr)

    def test_strips_are_cut_into_packets(self):
        mesh = band(100)
        whole = self.check(mesh, "band", packet_vertices=128)
        self.assertEqual((whole.header.vertex_count, whole.header.packet_count), (102, 1), "one strip, no turns")
        for size in (4, 8, 20):
            read = self.check(mesh, f"band_{size}", packet_vertices=size)
            # Every packet but the last is full, and each takes the strip up from the two vertices before.
            self.assertEqual(read.header.packet_count, math.ceil(100 / (size - 2)))
            self.assertEqual(read.header.vertex_count, 100 + 2 * read.header.packet_count)
            self.assertTrue(all(p.count == size for p in read.packets[:-1]))
            for before, after in zip(read.packets, read.packets[1:]):
                self.assertEqual([v.kick for v in after.vertices[:2]], [vum.NO_KICK] * 2)
                self.assertEqual([vum.vertex_key(v) for v in after.vertices[:2]], [vum.vertex_key(v) for v in before.vertices[-2:]])
            self.assertEqual(read.header.packet_qwords, size)  # positions only: four qwords a group of four
            self.assertEqual(read.costs(), (100, 2, 0, 2 * (read.header.packet_count - 1)))

    def test_winding_goes_by_place_in_the_packet(self):
        mesh = separate(7)
        read = self.check(mesh, "separate")
        # Each triangle is a strip of three, so every other one starts at an odd place.
        self.assertEqual([v.kick for v in read.packets[0].vertices], [vum.NO_KICK, vum.NO_KICK, vum.KICK] * 7)
        # The other way round is a different mesh, and comes out the other way round.
        mirrored = dict(mesh, triangles=[i for t in range(0, 21, 3) for i in (mesh["triangles"][t], mesh["triangles"][t + 2], mesh["triangles"][t + 1])])
        other = self.check(mirrored, "separate_mirrored")
        self.assertNotEqual(drawn_triangles(read), drawn_triangles(other))
        self.assertEqual(drawn_triangles(other), sorted(vum.canonical((a, c, b)) for a, b, c in drawn_triangles(read)))
        # A packet of eight has room for two of them, the second at an odd place again.
        small = self.check(mesh, "separate_8", packet_vertices=8)
        self.assertEqual([p.count for p in small.packets], [6, 6, 6, 3])

    def test_a_fan_is_one_strip_that_turns(self):
        read = self.check(fan(12), "fan")
        self.assertEqual(read.header.packet_count, 1)
        drawn, starts, turns, carried = read.costs()
        self.assertEqual((drawn, starts, carried), (12, 2, 0))
        # Every triangle between the first two and the last makes the strip turn, and the second
        # does as well when the strip sets off the wrong way round.
        self.assertIn(turns, (9, 10))
        self.assertEqual(read.header.vertex_count, 14 + turns)

    def test_any_soup_of_triangles(self):
        for seed in range(4):
            mesh = soup(seed, 14, 60)
            for size in (4, 12, 64):
                self.check(mesh, f"soup_{seed}_{size}", packet_vertices=size)
        self.check(grid(40, 30, seed=7), "sheet", ("normals", "st0"), packet_vertices=128)

    def test_a_packet_longer_than_one_unpack(self):
        # 1020 vertices of positions alone are 1020 qwords: the whole of VU memory but four, so
        # the two buffers are given as one here.
        read = self.check(band(1200), "long", packet_vertices=1020, base=0, offset=0)
        self.assertEqual([p.count for p in read.packets], [1020, 184])
        self.assertEqual([(a, n) for a, n, _, _ in read.unpacks], [(0, 256), (256, 256), (512, 256), (768, 252), (0, 184)])
        self.assertEqual(read.codes[2:9], ["stcycl", "itop", "nop", "unpack", "nop", "nop", "nop"])
        # Anywhere the renderer puts its buffers will do.
        again = self.check(band(1200), "long_64", packet_vertices=64, base=100, offset=450)
        self.assertEqual({p.top for p in again.packets}, {100, 550})
        self.assertEqual([p.top for p in again.packets[:4]], [550, 100, 550, 100], "the renderer's own start took the first buffer")

    def test_the_same_mesh_gives_the_same_file(self):
        mesh = grid(12, 9, seed=3)
        _, first, _ = self.encode(mesh, "same_a", ("normals", "colors"), 32)
        _, second, _ = self.encode(mesh, "same_b", ("normals", "colors"), 32)
        self.assertEqual(first, second)

    def test_errors_are_reported(self):
        mesh = grid(2, 2)
        plain = {"positions": mesh["positions"], "triangles": mesh["triangles"]}

        def fails(text, mesh, name, kept=(), packet_vertices=None):
            result, output = self.run_encoder(mesh, name, kept, packet_vertices)
            self.assertEqual(result.returncode, 1, result.stdout)
            self.assertIn(text, result.stderr)
            self.assertFalse(os.path.exists(output), "nothing is written")

        fails("normal is to be exported, but the mesh has none", plain, "no_normals", ("normals",))
        fails("color is to be exported, but the mesh has none", plain, "no_colours", ("colors",))
        fails("a multiple of four vertices from 4 to 1020, not 6", plain, "packet_6", packet_vertices=6)
        fails("a multiple of four vertices from 4 to 1020, not 1024", plain, "packet_1024", packet_vertices=1024)
        fails("takes 1785 qwords, and VU1 memory holds 1024", mesh, "packet_big", ("normals",), packet_vertices=1020)
        fails("uses vertex 9, and the mesh has 9", dict(plain, triangles=[0, 1, 9]), "index")
        fails("do not make whole triangles", dict(plain, triangles=[0, 1, 2, 3]), "indices")
        fails("the mesh has 9 vertices but 4 numbers of ST0, not 18", dict(plain, st0=[0, 0, 1, 1]), "short", ("st0",))
        fails("the JSON mesh has no positions", {"triangles": [0, 1, 2]}, "empty")

        output = os.path.join(self.tmp, "error.ems")
        for text, source in (("no such file", os.path.join(self.tmp, "missing.json")),
                             ("no such resource", "res://assets/models/missing.obj"),
                             ("not a mesh", "res://assets/textures/uvmapping.png"),
                             ("a model has to be in the project", os.path.join(self.tmp, "mesh.obj"))):
            result = godot("encode-mesh", source, "-o", output)
            self.assertEqual(result.returncode, 1, result.stdout)
            self.assertIn(text, result.stderr)

    def test_a_godot_mesh_and_its_attributes(self):
        """One of Godot's own meshes, which has normals and both sets of texture coordinates: what
        the exporter reads out of Godot's arrays, where the JSON meshes do not go."""
        box = os.path.join(self.tmp, "box.tres")
        with open(box, "w") as out:
            out.write('[gd_resource type="BoxMesh" format=3]\n\n[resource]\nsize = Vector3(1, 2, 3)\nadd_uv2 = true\n')
        output = os.path.join(self.tmp, "box.ems")
        result = godot("encode-mesh", box, "-o", output, "--normal", "--st0", "--st1")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        read = vum.load(output)
        self.assertEqual(read.header.attributes, vum.POSITION | vum.NORMAL | vum.ST0 | vum.ST1)
        self.assertEqual((read.header.triangle_count, read.header.vertex_count), (12, 24), "six faces, a strip each")
        # Godot's box is 1 x 2 x 3 with y up; the file has z up, so its 2 is along z and its 3 along y.
        self.assertEqual((read.header.bounds_min[:3], read.header.bounds_max[:3]), ((-0.5, -1.5, -1.0), (0.5, 1.5, 1.0)))
        half = (0.5, 1.5, 1.0)
        faces = set()
        first, second = set(), set()
        for triangle in read.triangles():
            a, b, c = (vum.floats(v.position) for v in triangle)
            normals = {vum.floats(v.normal) for v in triangle}
            self.assertEqual(len(normals), 1, "a face has one normal")
            n = next(iter(normals))
            axis = max(range(3), key=lambda i: abs(n[i]))
            # Godot keeps normals in two 16-bit numbers, so they come back a hair off the axis.
            for got, want in zip(sorted(abs(x) for x in n), (0.0, 0.0, 1.0)):
                self.assertAlmostEqual(got, want, places=4)
            self.assertAlmostEqual(math.hypot(*n), 1.0, places=6)
            faces.add(n)
            for point in (a, b, c):
                self.assertEqual(point[axis] * math.copysign(1.0, n[axis]), half[axis], "the normal is the one of the face the vertex is on")
            # Clockwise seen from outside, which is Godot's front: the turn to z up is no mirror.
            u = [c[i] - a[i] for i in range(3)]
            v = [b[i] - a[i] for i in range(3)]
            cross = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
            self.assertGreater(sum(cross[i] * n[i] for i in range(3)), 0)
            for vertex in triangle:
                first.add(vum.floats(vertex.st0))
                second.add(vum.floats(vertex.st1))
        self.assertEqual(len(faces), 6)
        for coordinates in (first, second):
            self.assertGreater(len(coordinates), 4)
            self.assertTrue(all(0.0 <= s <= 1.0 and 0.0 <= t <= 1.0 for s, t in coordinates))
        self.assertNotEqual(first, second, "UV and UV2 are different layouts")

        # What a mesh does not have cannot be ticked.
        for flag, text in (("--color", "has no color"), ("--st1", "has no ST1 (UV2)")):
            sphere = os.path.join(self.tmp, "sphere.tres")
            with open(sphere, "w") as out:
                out.write('[gd_resource type="SphereMesh" format=3]\n\n[resource]\nradial_segments = 16\nrings = 8\n')
            result = godot("encode-mesh", sphere, "-o", os.path.join(self.tmp, "sphere.ems"), flag)
            self.assertEqual(result.returncode, 1, result.stdout)
            self.assertIn(text, result.stderr)

    def test_project_export_of_the_bunny(self):
        out = os.path.join(self.tmp, "export")
        result = godot("export", "--out", out)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("2 textures, 10 meshes and 4 scenes exported", result.stdout)
        read = vum.load(os.path.join(out, "stanford-bunny.ems"))
        header = read.header

        # The OBJ: positions to six decimals, triangles counter-clockwise, no normals. Its
        # positions are Godot's, with y up, and the file's are those in endgame's axes.
        positions, faces = [], []
        with open(BUNNY_OBJ) as obj:
            for line in obj:
                fields = line.split()
                if fields[:1] == ["v"]:
                    positions.append(endgame(tuple(float(f) for f in fields[1:4])))
                elif fields[:1] == ["f"]:
                    faces.append(tuple(int(f) - 1 for f in fields[1:4]))
        self.assertEqual((len(positions), len(faces)), (35947, 69451))

        def micro(point):
            """A position in whole millionths, which is what the OBJ gives and a float holds exactly enough of."""
            return tuple(round(c * 1e6) for c in point)

        # The resource asks for normals with the positions, in packets of 128.
        self.assertEqual(header.attributes, vum.POSITION | vum.NORMAL)
        self.assertEqual((header.group_qwords, header.packet_vertices, header.packet_qwords), (7, 128, 224))
        self.assertEqual(header.triangle_count, 69451)
        self.assertEqual(header.packet_count, len(read.packets))
        self.assertEqual(header.vertex_count, sum(p.count for p in read.packets))
        self.assertTrue(all(3 <= p.count <= 128 for p in read.packets))

        # Every triangle of the OBJ once, turned over: Godot's front faces are clockwise.
        triangles = read.triangles()
        drawn = sorted(vum.canonical(tuple(micro(vum.floats(v.position)) for v in t)) for t in triangles)
        wanted = sorted(vum.canonical((micro(positions[a]), micro(positions[c]), micro(positions[b]))) for a, b, c in faces)
        self.assertEqual(drawn, wanted)

        # Each vertex's normal is unit length and is the one that belongs to its position: the
        # mean of its triangles' normals, which is how Godot makes them for an OBJ without any.
        sums = {}
        for a, b, c in faces:
            pa, pb, pc = positions[a], positions[b], positions[c]
            u = [pb[i] - pa[i] for i in range(3)]
            v = [pc[i] - pa[i] for i in range(3)]
            n = unit(u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
            for corner in (pa, pb, pc):
                total = sums.setdefault(micro(corner), [0.0, 0.0, 0.0])
                for i in range(3):
                    total[i] += n[i]
        worst = 1.0
        seen = {}
        for packet in read.packets:
            for vertex in packet.slots:
                seen.setdefault(micro(vum.floats(vertex.position)), set()).add(vertex.normal)
        self.assertEqual(len(seen), 34834, "the vertices the OBJ's faces use")
        for position, normals in seen.items():
            self.assertEqual(len(normals), 1, "one normal a vertex")
            normal = vum.floats(next(iter(normals)))
            self.assertAlmostEqual(math.hypot(*normal), 1.0, places=5)
            smooth = unit(*sums[position])
            worst = min(worst, sum(normal[i] * smooth[i] for i in range(3)))
        self.assertGreater(worst, 0.9999, "a normal that is not its vertex's")

        # The bounds are those of the vertices in use.
        used = [positions[i] for i in sorted({i for face in faces for i in face})]
        for axis in range(3):
            self.assertAlmostEqual(header.bounds_min[axis], min(p[axis] for p in used), places=7)
            self.assertAlmostEqual(header.bounds_max[axis], max(p[axis] for p in used), places=7)
        self.assertGreaterEqual(header.sphere[3], max(math.dist(vum.floats(v.position), header.sphere[:3]) for t in triangles for v in t))
        self.assertLess(header.sphere[3], 0.11)

        # The chain is too long for one DMAtag, so it is several packets, cut between mesh packets.
        self.assertGreater(header.chain_qwords, 0xFFFF)
        self.assertGreater(len(read.tags), 1)
        self.assertEqual([ident for ident, _ in read.tags], [vum.DMA_CNT] * (len(read.tags) - 1) + [vum.DMA_RET])

        # And the strips are worth having: a list would be three vertices a triangle.
        self.assertLess(header.vertex_count / header.triangle_count, 1.25)

    def test_project_export_of_the_checkerboard(self):
        # The OBJ in the project is what tools/checkerboard.py writes.
        again = os.path.join(self.tmp, "checkerboard.obj")
        made = subprocess.run([sys.executable, CHECKERBOARD_PY, "-o", again], capture_output=True, text=True)
        self.assertEqual(made.returncode, 0, made.stderr)
        with open(again) as a, open(CHECKERBOARD_OBJ) as b:
            self.assertEqual(a.read(), b.read(), "tools/godot/assets/models/checkerboard.obj is stale")

        out = os.path.join(self.tmp, "board")
        result = godot("export", "--out", out)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        read = vum.load(os.path.join(out, "checkerboard.ems"))
        header = read.header

        # The resource asks for colours with the positions, in packets of 96.
        self.assertEqual(header.attributes, vum.POSITION | vum.COLOR)
        self.assertEqual((header.group_qwords, header.packet_vertices, header.packet_qwords), (8, 96, 192))
        self.assertEqual(header.triangle_count, 2 * 64 * 64)
        self.assertEqual(header.packet_count, len(read.packets))
        self.assertTrue(all(3 <= p.count <= 96 for p in read.packets))
        # flat on the ground, which is the xy plane
        self.assertEqual(tuple(header.bounds_min[:3]), (-32.0, -32.0, 0.0))
        self.assertEqual(tuple(header.bounds_max[:3]), (32.0, 32.0, 0.0))

        # Every square is two triangles of one colour, yellow and green in turn, with its corners
        # on whole numbers exactly (the model is imported without Godot's mesh compression), and
        # the vertex colours come through Godot as the bytes the script meant.
        yellow, green = (240, 200, 40, 128), (40, 150, 60, 128)
        squares = {}
        longest = 0.0
        for triangle in read.triangles():
            corners = [vum.floats(v.position) for v in triangle]
            self.assertTrue(all(c[2] == 0.0 and c[0] == int(c[0]) and c[1] == int(c[1]) for c in corners))
            colours = {v.color for v in triangle}
            self.assertEqual(len(colours), 1)
            square = (int(min(c[0] for c in corners)), int(min(c[1] for c in corners)))
            self.assertEqual(max(c[0] for c in corners) - square[0], 1.0)
            self.assertEqual(max(c[1] for c in corners) - square[1], 1.0)
            squares.setdefault(square, []).append(next(iter(colours)))
            longest = max(longest, max(math.dist(corners[i], corners[i - 1]) for i in range(3)))
        self.assertEqual(len(squares), 64 * 64)
        for (x, y), colours in squares.items():
            z = -y - 1  # the square's least z in Godot's axes, which the script lays it out in
            self.assertEqual(colours, [yellow if (x + z) % 2 == 0 else green] * 2)
        # The sample's near plane is set by this: s02_clipping.cpp's LONGEST_EDGE.
        self.assertAlmostEqual(longest, math.sqrt(2.0), places=6)

    def test_project_export_of_the_chess_set(self):
        # The OBJs in the project are what tools/chesspieces.py and tools/checkerboard.py write.
        again = os.path.join(self.tmp, "chess_models")
        os.makedirs(again)
        made = subprocess.run([sys.executable, CHESSPIECES_PY, "-o", again], capture_output=True, text=True)
        self.assertEqual(made.returncode, 0, made.stderr)
        board = ["--quads", "8", "--size", "6", "--divide", "6", "--colours", "fffff0", "5c4033",
                 "-o", os.path.join(again, "chessboard.obj")]
        made = subprocess.run([sys.executable, CHECKERBOARD_PY, *board], capture_output=True, text=True)
        self.assertEqual(made.returncode, 0, made.stderr)
        # six pieces and the board: the set's unicorn is left out
        self.assertEqual(sorted(os.listdir(again)), sorted(name + ".obj" for name in CHESS_PIECES + ("chessboard",)))
        for name in CHESS_PIECES + ("chessboard",):
            with open(os.path.join(again, name + ".obj")) as a, open(os.path.join(MODELS, name + ".obj")) as b:
                self.assertEqual(a.read(), b.read(), "tools/godot/assets/models/%s.obj is stale" % name)

        out = os.path.join(self.tmp, "chess")
        result = godot("export", "--out", out)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

        def micro(point):
            """A position in whole millionths, which is what the OBJ gives and a float holds exactly enough of."""
            return tuple(round(c * 1e6) for c in point)

        for name in CHESS_PIECES:
            # The OBJ: triangles counter-clockwise, every corner with a normal.
            positions, normals, faces = [], [], []
            with open(os.path.join(MODELS, name + ".obj")) as obj:
                for line in obj:
                    fields = line.split()
                    if fields[:1] == ["v"]:
                        positions.append(tuple(float(f) for f in fields[1:4]))
                    elif fields[:1] == ["vn"]:
                        normals.append(tuple(float(f) for f in fields[1:4]))
                    elif fields[:1] == ["f"]:
                        self.assertEqual(len(fields), 4, name)
                        faces.append(tuple(tuple(int(i) - 1 for i in corner.split("//")) for corner in fields[1:]))

            # The piece stands over the origin on y = 0, its base round the y axis.
            self.assertEqual(min(p[1] for p in positions), 0.0, name)
            base = [p for p in positions if p[1] == 0.0]
            self.assertGreaterEqual(len(base), 15, name)
            radii = [math.hypot(p[0], p[2]) for p in base]
            self.assertLess(max(radii) - min(radii), 1e-5, name)

            read = vum.load(os.path.join(out, name + ".ems"))
            header = read.header
            self.assertEqual(header.attributes, vum.POSITION | vum.NORMAL, name)
            self.assertEqual((header.group_qwords, header.packet_vertices), (7, 128), name)
            self.assertEqual(header.triangle_count, len(faces), name)
            # In the file the piece stands on z = 0: the OBJ's positions and normals in endgame's axes.
            self.assertEqual(header.bounds_min[2], 0.0, name)
            positions = [endgame(p) for p in positions]
            normals = [endgame(n) for n in normals]

            # Every triangle of the OBJ once, turned over: Godot's front faces are clockwise.
            triangles = read.triangles()
            drawn = sorted(vum.canonical(tuple(micro(vum.floats(v.position)) for v in t)) for t in triangles)
            wanted = sorted(vum.canonical(tuple(micro(positions[v]) for v, _ in (a, c, b))) for a, b, c in faces)
            self.assertEqual(drawn, wanted, name)

            # Each vertex has a normal the script gave its position, not one Godot made: at an
            # edge that the script kept, a position has several.
            given = {}
            for face in faces:
                for v, n in face:
                    given.setdefault(micro(positions[v]), set()).add(normals[n])
            self.assertTrue(any(len(at) > 1 for at in given.values()), name)
            for triangle in triangles:
                for vertex in triangle:
                    normal = vum.floats(vertex.normal)
                    self.assertAlmostEqual(math.hypot(*normal), 1.0, places=4, msg=name)
                    nearest = max(sum(normal[i] * g[i] for i in range(3)) for g in given[micro(vum.floats(vertex.position))])
                    self.assertGreater(nearest, 0.9999, name)

        # The board: 8 x 8 squares of 6, ivory and dark brown in turn, a1 dark (white's side is
        # at least y, Godot's greatest z, so a1 is the square of least x and least y: files run
        # along x and ranks along y). A square is 6 x 6 quads of 1, each two triangles of the
        # square's colour, with its corners on whole numbers.
        read = vum.load(os.path.join(out, "chessboard.ems"))
        header = read.header
        self.assertEqual(header.attributes, vum.POSITION | vum.COLOR)
        self.assertEqual((header.group_qwords, header.packet_vertices), (8, 96))
        self.assertEqual(header.triangle_count, 2 * 48 * 48)
        self.assertEqual(tuple(header.bounds_min[:3]), (-24.0, -24.0, 0.0))
        self.assertEqual(tuple(header.bounds_max[:3]), (24.0, 24.0, 0.0))
        ivory, brown = (255, 255, 240, 128), (92, 64, 51, 128)
        quads = {}
        longest = 0.0
        for triangle in read.triangles():
            corners = [vum.floats(v.position) for v in triangle]
            self.assertTrue(all(c[2] == 0.0 and c[0] == int(c[0]) and c[1] == int(c[1]) for c in corners))
            colours = {v.color for v in triangle}
            self.assertEqual(len(colours), 1)
            quad = (int(min(c[0] for c in corners)) + 24, int(min(c[1] for c in corners)) + 24)
            self.assertEqual(max(c[0] for c in corners) - min(c[0] for c in corners), 1.0)
            self.assertEqual(max(c[1] for c in corners) - min(c[1] for c in corners), 1.0)
            quads.setdefault(quad, []).append(next(iter(colours)))
            longest = max(longest, max(math.dist(corners[i], corners[i - 1]) for i in range(3)))
        self.assertEqual(len(quads), 48 * 48)
        for (x, y), colours in quads.items():
            self.assertEqual(colours, [brown if (x // 6 + y // 6) % 2 == 0 else ivory] * 2)
        self.assertEqual(quads[(0, 0)], [brown] * 2)  # a corner of a1
        # s05_chessboard's near plane is set by this: its LONGEST_EDGE.
        self.assertAlmostEqual(longest, math.sqrt(2.0), places=6)


if __name__ == "__main__":
    unittest.main()
