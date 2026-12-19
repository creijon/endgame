#!/usr/bin/env python3
# Copyright (c) 2026 Jon Creighton
# SPDX-License-Identifier: AFL-3.0

"""Checks the Godot scene exporter (tools/godot/addons/endgame) through the command line the build
uses. Scenes are written here as .tscn text, exported to .esc, and then read twice: as the JSON
the file is, and through esc_dump, which is the engine's own loader (eg::scene::Scene) as a
command. What is checked is that a mesh ends up where Godot would draw it: this file works out
each node's place in the world from the numbers it wrote into the .tscn, with matrices, and the
loader's nodes must be there. Then the rules for the three trees (the "dynamic" group, instanced
scenes as prefabs), the materials (a drawable's own, an EgPrefab instance's over its prefab's,
[t005]), what is left out, and the scenes the exporter must refuse.

A .tscn is in Godot's axes, which have y up, and a .esc in endgame's, which have z up ([t107]):
endgame() below is the turn between them, and "where Godot would draw it" is that place turned.

Needs the Godot 4 mono binary in GODOT and esc_dump's path in ESC_DUMP (tests/Makefile sets
both), the plugin's assembly built and the project imported (make -C tools/godot dll import).
Without GODOT the tests are skipped."""

import json
import math
import os
import random
import shutil
import struct
import subprocess
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")
PROJECT = os.path.join(ROOT, "tools", "godot")
ASSEMBLY = os.path.join(PROJECT, ".godot", "mono", "temp", "bin", "Debug", "endgame_tools.dll")
GODOT = os.environ.get("GODOT") or shutil.which("godot")
ESC_DUMP = os.environ.get("ESC_DUMP")

# The meshes of the project that have an EgMeshExport resource, by the name that gives them.
MESHES = {"pawn": "res://assets/models/pawn.obj", "chessboard": "res://assets/models/chessboard.obj"}

# The project's materials that the scenes here use, by name, which is their file's: white and
# black are ShaderDTS, which the pawn's normals are for, and board is ShaderVT, which the
# chessboard's vertex colours are for.
MATERIALS = {name: f"res://assets/materials/{name}.tres" for name in ("white", "black", "board")}
OWN = {"pawn": "white", "chessboard": "board"}  # what a mesh node here is drawn in unless it says
WHITE = {"nme": "white", "dif": [0.871, 0.847, 0.761], "spp": 16}
BLACK = {"nme": "black", "dif": [0.227, 0.227, 0.259], "spp": 16}
BOARD = {"nme": "board", "shd": "vt"}
EG_MATERIAL = "res://addons/endgame/EgMaterial.cs"
EG_PREFAB = "res://addons/endgame/EgPrefab.cs"


def godot(*args):
    command = [GODOT, "--headless", "--path", PROJECT, "--script", "res://addons/endgame/ExportCli.cs", "--", *args]
    return subprocess.run(command, capture_output=True, text=True, timeout=300)


# --- transforms as matrices: (three rows of three, the origin), as Godot has them ---

def single(value):
    return struct.unpack("<f", struct.pack("<f", value))[0]


IDENTITY = (((1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0)), (0.0, 0.0, 0.0))


def compose(parent, child):
    """The child's transform in the space the parent's is in."""
    (a, ao), (b, bo) = parent, child
    rows = tuple(tuple(sum(a[r][k] * b[k][c] for k in range(3)) for c in range(3)) for r in range(3))
    origin = tuple(sum(a[r][k] * bo[k] for k in range(3)) + ao[r] for r in range(3))
    return rows, origin


def turn(axis, degrees):
    """The rotation about an axis, by Rodrigues' formula: no quaternions here."""
    length = math.sqrt(sum(v * v for v in axis))
    x, y, z = (v / length for v in axis)
    c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
    t = 1.0 - c
    return ((t * x * x + c, t * x * y - s * z, t * x * z + s * y),
            (t * x * y + s * z, t * y * y + c, t * y * z - s * x),
            (t * x * z - s * y, t * y * z + s * x, t * z * z + c))


def place(origin=(0.0, 0.0, 0.0), axis=(0.0, 1.0, 0.0), degrees=0.0, scale=1.0, scales=None):
    """A node's transform, with every number one a .tscn holds exactly."""
    sx, sy, sz = scales if scales else (scale, scale, scale)
    rows = turn(axis, degrees)
    rows = tuple((single(row[0] * sx), single(row[1] * sy), single(row[2] * sz)) for row in rows)
    return rows, tuple(single(v) for v in origin)


def from_trs(position, scale, rotation):
    """The matrix a position, a scale and a quaternion (x, y, z, w) are."""
    x, y, z, w = rotation
    rows = ((1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)),
            (2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)),
            (2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)))
    return tuple(tuple(v * scale for v in row) for row in rows), tuple(position)


def furthest(a, b):
    """How far apart two transforms are: the largest difference of any of their numbers, as a
    fraction of the largest of the numbers when that is over 1. The file's rotations are to six
    decimal places and the loader works in single precision, so the same place is within 1e-4."""
    size = max(1.0, max(abs(v) for row in b[0] for v in row), max(abs(v) for v in b[1]))
    return max(max(abs(p - q) for ra, rb in zip(a[0], b[0]) for p, q in zip(ra, rb)),
               max(abs(p - q) for p, q in zip(a[1], b[1]))) / size


SAME = 1e-4

# Godot's (x, y, z) is endgame's (x, -z, y): a quarter turn about x (EgAxes.cs).
TURN = ((1.0, 0.0, 0.0), (0.0, 0.0, -1.0), (0.0, 1.0, 0.0))
BACK = tuple(zip(*TURN))


def endgame(transform):
    """A transform of Godot's as the exporter writes it, in endgame's axes: the turn, the
    transform, and the turn back. Transforms multiply together turned as they did before, so a
    place worked out with Godot's numbers is turned once, at the end."""
    return compose(compose((TURN, (0.0, 0.0, 0.0)), transform), (BACK, (0.0, 0.0, 0.0)))


# --- scenes ---

class M:
    """A material kept in the scene file that uses it: an EgMaterial with those properties, as
    .tscn text, or with kind a material of Godot's own."""

    def __init__(self, kind="EgMaterial", texture=None, **properties):
        self.kind = kind
        self.texture = texture  # the path of a texture
        self.properties = properties


class N:
    """A node of a Godot scene to be written."""

    def __init__(self, name, *children, kind="Node3D", at=None, mesh=None, instance=None, groups=(), material="own",
                 **properties):
        self.name = name
        self.children = list(children)
        self.kind = "MeshInstance3D" if mesh and kind == "Node3D" else kind
        self.at = at  # None: not written, so the identity, or for an instance what its scene's root has
        self.mesh = mesh  # a key of MESHES, or the text of a resource
        self.instance = instance  # the path of the scene it instances
        self.groups = groups
        # A key of MATERIALS, an M, or None. A mesh's Material Override: left out, the one OWN
        # gives its mesh. An instance's or an EgPrefab's Material: left out, none.
        self.material = OWN.get(mesh, "white") if material == "own" and mesh else None if material == "own" else material
        self.properties = properties


def tscn(root, editable=()):
    """The text of a scene file."""
    resources, built_in, kept, lines = {}, [], [], []

    def resource(kind, path):
        return resources.setdefault((kind, path), f"r{len(resources) + 1}")

    def material(value):
        if value in MATERIALS:
            return f'ExtResource("{resource("ShaderMaterial", MATERIALS[value])}")'
        if value not in kept:
            kept.append(value)
            text = [f'[sub_resource type="{"ShaderMaterial" if value.kind == "EgMaterial" else value.kind}" id="mat{len(kept) - 1}"]']
            if value.kind == "EgMaterial":
                text.append(f'script = ExtResource("{resource("Script", EG_MATERIAL)}")')
            if value.texture:
                text.append(f'Texture = ExtResource("{resource("Texture2D", value.texture)}")')
            text += [f"{key} = {setting}" for key, setting in value.properties.items()]
            built_in.append("\n".join(text))
        return f'SubResource("mat{kept.index(value)}")'

    def write(node, parent):
        head = f'[node name="{node.name}"'
        if node.instance:
            head += f' parent="{parent}" instance=ExtResource("{resource("PackedScene", node.instance)}")'
        else:
            kind = "Node3D" if node.kind == "EgPrefab" else node.kind
            head += f' type="{kind}"' + (f' parent="{parent}"' if parent is not None else "")
        if node.groups:
            head += " groups=[" + ", ".join(f'"{g}"' for g in node.groups) + "]"
        lines.append(head + "]")
        if node.kind == "EgPrefab":
            lines.append(f'script = ExtResource("{resource("Script", EG_PREFAB)}")')
        if node.material is not None:
            lines.append(f'{"material_override" if node.mesh else "Material"} = {material(node.material)}')
        if node.at is not None:
            rows, origin = node.at
            numbers = [v for row in rows for v in row] + list(origin)
            lines.append("transform = Transform3D(" + ", ".join("%.9g" % v for v in numbers) + ")")
        if node.mesh in MESHES:
            path = MESHES[node.mesh]
            lines.append(f'mesh = ExtResource("{resource("ArrayMesh" if path.endswith(".obj") else "BoxMesh", path)}")')
        elif node.mesh:  # a mesh kept in the scene file itself
            built_in.append(f'[sub_resource type="{node.mesh}" id="m{len(built_in)}"]')
            lines.append(f'mesh = SubResource("m{len(built_in) - 1}")')
        for key, value in node.properties.items():
            lines.append(f"{key} = {material(value) if isinstance(value, M) else value}")
        lines.append("")
        below = "." if parent is None else node.name if parent == "." else f"{parent}/{node.name}"
        for child in node.children:
            write(child, below)

    write(root, None)
    head = [f"[gd_scene load_steps={len(resources) + len(built_in) + 1} format=3]", ""]
    head += [f'[ext_resource type="{kind}" path="{path}" id="{name}"]' for (kind, path), name in resources.items()]
    head += [""] + [line + "\n" for line in built_in]
    return "\n".join(head + lines + [f'[editable path="{path}"]' for path in editable]) + "\n"


def nodes_of(tree, parent=IDENTITY, path=""):
    """Every node of a tree of the file, parents first: (its path, the node, its transform from the root's parent)."""
    position = tree.get("pos", [0, 0, 0])
    world = compose(parent, from_trs(position, tree.get("scl", 1), tree.get("rot", [0, 0, 0, 1])))
    path = f"{path}/{tree.get('nme', '?')}" if path else tree.get("nme", "?")
    yield path, tree, world
    for child in tree.get("chl", []):
        yield from nodes_of(child, world, path)


def drawn(loaded):
    """Everything the loader's scene draws, as (mesh, its transform in the world, its material):
    the static tree as it was baked, which has the prefabs' nodes where the instances were, and
    the dynamic tree walked down, with an instance's prefab under the instance and in the
    instance's material if it has one, the outermost instance's first."""
    out = []
    prefab = loaded["prefab"]

    def local(node):
        return from_trs(node["pos"], node["scl"], node["rot"])

    def children(tree, index):
        return [i for i, node in enumerate(tree) if node["parent"] == index]

    def walk(tree, index, parent, material):
        node = tree[index]
        world = compose(parent, local(node))
        if node["type"] == "drawable":
            out.append((node["mesh"], world, material or node["material"]))
        if node["type"] == "instance":
            walk(prefab, node["prefab"], world, material or node["material"])
        for child in children(tree, index):
            walk(tree, child, world, material)

    for node in loaded["static"]:
        if node["type"] == "drawable":
            out.append((node["mesh"], local(node), node["material"]))
    walk(loaded["dynamic"], 0, IDENTITY, None)
    return out


@unittest.skipUnless(GODOT and os.path.exists(GODOT), "GODOT not set: the Godot scene exporter is not checked")
class GodotScene(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not os.path.exists(ASSEMBLY):
            raise unittest.SkipTest(f"{ASSEMBLY} not built: run make -C tools/godot dll")
        cls.tmp = tempfile.mkdtemp(prefix="endgame_scene_")

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.tmp, ignore_errors=True)

    def write(self, name, root, editable=()):
        path = os.path.join(self.tmp, name + ".tscn")
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as out:
            out.write(tscn(root, editable))
        return path

    def run_export(self, name, *flags):
        output = os.path.join(self.tmp, name + ".esc")
        if os.path.exists(output):
            os.remove(output)
        return godot("export-scene", os.path.join(self.tmp, name + ".tscn"), "-o", output, *flags), output

    def export(self, name, root, *flags, editable=()):
        """A scene through the exporter: (the file as JSON, its text, what was printed)."""
        self.write(name, root, editable)
        result, output = self.run_export(name, *flags)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        with open(output) as inp:
            text = inp.read()
        return json.loads(text), text, result.stdout

    def load(self, name, budget=None):
        """What the engine's loader makes of an exported file."""
        if not ESC_DUMP or not os.path.exists(ESC_DUMP):
            self.skipTest("ESC_DUMP not set: the loader is not run on the exported file")
        command = [ESC_DUMP, os.path.join(self.tmp, name + ".esc")] + ([str(budget)] if budget else [])
        result = subprocess.run(command, capture_output=True, text=True, timeout=60)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return json.loads(result.stdout)

    def assert_same_draws(self, loaded, expected, tolerance=SAME):
        """The loader's scene draws the expected (mesh, transform) pairs, each once and no others,
        and in the expected material where a third value gives one, else in the mesh's OWN. The
        transforms are Godot's, as the test wrote them into its scenes."""
        self.assertEqual([node["type"] for node in loaded["static"] if node["type"] == "instance"], [])
        left = drawn(loaded)
        self.assertEqual(len(left), len(expected), [mesh for mesh, _, _ in left])
        for mesh, world, *material in expected:
            world = endgame(world)
            best = min((i for i, (m, _, _) in enumerate(left) if m == mesh),
                       key=lambda i: furthest(left[i][1], world), default=None)
            self.assertIsNotNone(best, mesh)
            self.assertLess(furthest(left[best][1], world), tolerance, (mesh, world, left[best][1]))
            self.assertEqual(left[best][2], material[0] if material else OWN[mesh], (mesh, world))
            del left[best]

    # --- the file ---

    def test_a_small_scene_is_this_text(self):
        root = N("Table",
                 N("Board", mesh="chessboard"),
                 N("Stack", N("Pawn", mesh="pawn", at=place((1, 1, 0), scale=0.5), visible="false"),
                   at=place((4, 0, -2.5), degrees=90, scale=2)))
        _, text, _ = self.export("small", root)
        # Godot's (4, 0, -2.5) and quarter turn about y are endgame's (4, 2.5, 0) and one about z.
        self.assertEqual(text, """{
"material": [
 {"nme": "white", "dif": [0.871, 0.847, 0.761], "spp": 16},
 {"nme": "board", "shd": "vt"}
],
"static": {"nme": "Table", "chl": [
 {"nme": "Board", "typ": "drawable", "msh": "chessboard", "mat": "board", "dsp": 1},
 {"nme": "Stack", "pos": [4, 2.5, 0], "rot": [0, 0, 0.707107, 0.707107], "scl": 2, "chl": [
  {"nme": "Pawn", "typ": "drawable", "msh": "pawn", "mat": "white", "dsp": 1, "pos": [1, 0, 1], "scl": 0.5, "flg": ["hidden"]}
 ]}
]}
}
""")

    def test_the_same_scene_gives_the_same_file(self):
        root = N("Table", N("Pawn", mesh="pawn", at=place((1, 2, 3), (1, 2, 3), 77, 1.5)))
        _, first, _ = self.export("same", root)
        _, second, _ = self.export("same", root)
        self.assertEqual(first, second)

    def test_names_can_be_left_out(self):
        self.write("named_pawn", N("Pawn", mesh="pawn"))
        root = N("Table", N("Board", mesh="chessboard"), N("A", instance=os.path.join(self.tmp, "named_pawn.tscn")))
        scene, text, _ = self.export("nameless", root, "--no-names")
        self.assertEqual(text.count('"nme"'), 3)  # the prefab's and the two materials': what the file refers to
        self.assertEqual(scene["material"], [WHITE, BOARD])
        self.assertEqual(scene["prefab"]["chl"][0]["nme"], "named_pawn")
        self.assertEqual(scene["static"]["chl"][1], {"typ": "instance", "ref": "named_pawn"})
        self.load("nameless")

    # --- where things are ---

    def test_nodes_are_where_godot_has_them(self):
        """A tree of turned, scaled and moved nodes: each one's place in the world, from the file
        and from the loader's baked static tree, against this file's matrices."""
        rnd = random.Random(5)
        expected = {}

        def grow(name, depth, parent, path):
            at = place([rnd.uniform(-20, 20) for _ in range(3)], [rnd.uniform(-1, 1) for _ in range(3)],
                       rnd.uniform(-180, 180), rnd.choice([1.0, 1.0, 0.5, 2.0, 1.25, rnd.uniform(0.2, 3.0)]))
            path = f"{path}/{name}" if path else name
            world = compose(parent, at)
            expected[path] = endgame(world)
            children = [grow(f"n{depth}_{i}", depth + 1, world, path) for i in range(3 if depth < 3 else 0)]
            return N(name, *children, at=at, mesh=rnd.choice(["pawn", "chessboard", None]))

        root = grow("root", 0, IDENTITY, "")
        scene, _, _ = self.export("placed", root)
        self.assertNotIn("dynamic", scene)
        self.assertNotIn("prefab", scene)

        found = {path: world for path, _, world in nodes_of(scene["static"])}
        self.assertEqual(sorted(found), sorted(expected))
        self.assertEqual(len(found), 40)
        for path, world in expected.items():
            self.assertLess(furthest(found[path], world), SAME, path)

        # The loader's static tree is in the same order, and in the world's space already.
        loaded = self.load("placed")
        self.assertEqual(len(loaded["static"]), 40)
        for (path, node, _), baked in zip(nodes_of(scene["static"]), loaded["static"]):
            self.assertEqual(baked["type"], node.get("typ", "empty"), path)
            self.assertEqual(baked.get("mesh"), node.get("msh"), path)
            self.assertLess(furthest(from_trs(baked["pos"], baked["scl"], baked["rot"]), expected[path]), SAME, path)

    def test_quarter_turns_are_written_cleanly(self):
        root = N("Table", *[N(f"q{i}", at=place((i, 0, 0), axis, degrees))
                           for i, (axis, degrees) in enumerate([((0, 1, 0), 90), ((1, 0, 0), 180), ((0, 0, 1), -90),
                                                                ((0, 1, 0), 360), ((1, 0, 0), -180)])])
        scene, _, _ = self.export("quarters", root)
        h = 0.707107
        self.assertEqual([node.get("rot") for node in scene["static"]["chl"]],
                         [[0, 0, h, h], [1, 0, 0, 0], [0, h, 0, h], None, [1, 0, 0, 0]])  # Godot's y is z, its z is -y

    # --- the three trees ---

    def test_dynamic_nodes_keep_their_place(self):
        """A node in the "dynamic" group leaves its parents for the dynamic tree, with what is
        under it, and is still where it was."""
        side = place((10, 0, 5), degrees=90, scale=2)
        rank = place((0, 1, 0), (1, 0, 0), 30)
        lifted = place((1, 0, 0), (0, 0, 1), 45, 0.5)
        stacked = place((0, -1, 0), scale=3)
        root = N("Table",
                 N("Side",
                   N("Rank",
                     N("Lifted", N("Stacked", N("Top", mesh="pawn", groups=["dynamic"]), mesh="pawn", at=stacked),
                       mesh="pawn", at=lifted, groups=["dynamic"]),
                     N("Standing", mesh="pawn"),
                     at=rank),
                   at=side),
                 N("Free", mesh="chessboard", groups=["dynamic"]))
        scene, _, _ = self.export("dynamic", root)

        self.assertEqual([path for path, _, _ in nodes_of(scene["static"])], ["Table", "Table/Side", "Table/Side/Rank", "Table/Side/Rank/Standing"])
        moved = {path: (node, world) for path, node, world in nodes_of(scene["dynamic"])}
        self.assertEqual(sorted(moved), ["?", "?/Free", "?/Lifted", "?/Lifted/Stacked", "?/Lifted/Stacked/Top"])
        self.assertEqual(scene["dynamic"]["chl"][0]["nme"], "Lifted")  # in the scene's order
        world = compose(compose(side, rank), lifted)
        self.assertLess(furthest(moved["?/Lifted"][1], endgame(world)), SAME)
        self.assertLess(furthest(moved["?/Lifted/Stacked"][1], endgame(compose(world, stacked))), SAME)
        self.assertEqual(moved["?/Lifted/Stacked"][0]["scl"], 3)  # below the moved node, transforms are as they were
        self.assertNotIn("pos", moved["?/Free"][0])

        loaded = self.load("dynamic")
        self.assertEqual((len(loaded["static"]), len(loaded["dynamic"]), len(loaded["prefab"])), (4, 5, 1))
        self.assert_same_draws(loaded, [("pawn", world), ("pawn", compose(world, stacked)), ("pawn", compose(world, stacked)),
                                        ("pawn", compose(side, rank)), ("chessboard", IDENTITY)])

    def test_a_dynamic_root_takes_the_whole_scene(self):
        root = N("Table", N("Pawn", mesh="pawn"), at=place((1, 2, 3)), groups=["dynamic"])
        scene, text, _ = self.export("all_dynamic", root)
        self.assertEqual(scene["static"], {})
        self.assertEqual(scene["dynamic"]["chl"][0]["pos"], [1, -3, 2])
        self.assertEqual(len(self.load("all_dynamic")["dynamic"]), 3)

    def test_instanced_scenes_are_prefabs(self):
        """An instanced scene is exported once, as a prefab, and each node that instances it is an
        instance: with the prefab's nodes under it, everything is drawn where Godot draws it."""
        stand = place((0.5, 2, 0), (0, 0, 1), 20, 0.25)
        right_at = place((3, 0, 1), degrees=180, scale=0.5)
        own = place((100, 0, 0), degrees=45)  # the root's transform in its own file
        self.write("pre/pawn", N("Pawn", N("Stand", mesh="chessboard", at=stand), mesh="pawn", at=own, layers="6"))
        pawn = os.path.join(self.tmp, "pre", "pawn.tscn")
        self.write("pre/pair", N("Pair", N("Left", instance=pawn, at=IDENTITY), N("Right", instance=pawn, at=right_at)))
        pair = os.path.join(self.tmp, "pre", "pair.tscn")

        half = place((0, 0, -10), degrees=-30, scale=2)
        a = place((5, 0, 0), (1, 1, 0), 60)
        b = place((-5, 0, 0), scale=3)
        rider = place((0, 4, 0))
        root = N("Table",
                 N("Half",
                   N("A", instance=pair, at=a),
                   N("B", N("Rider", mesh="pawn", at=rider), instance=pawn, at=b),
                   N("AsFiled", instance=pawn),  # no transform of its own: where the file's root is
                   N("Jumper", instance=pair, at=place((0, 9, 0)), groups=["dynamic"]),
                   N("Shy", instance=pawn, at=place((0, 0, 30)), visible="false"),
                   at=half))
        scene, _, printed = self.export("prefabs", root)

        # The prefabs: the one that is instanced by the other first, each once, the roots at home.
        self.assertEqual(scene["prefab"], {"chl": [
            {"nme": "pawn", "typ": "drawable", "msh": "pawn", "mat": "white", "dsp": 6, "chl": [
                {"typ": "drawable", "msh": "chessboard", "mat": "board", "dsp": 1, "pos": [0.5, 0, 2], "rot": [0, -0.173648, 0, 0.984808], "scl": 0.25}]},
            {"nme": "pair", "chl": [
                {"typ": "instance", "ref": "pawn"},
                {"typ": "instance", "ref": "pawn", "pos": [3, -1, 0], "rot": [0, 0, 1, 0], "scl": 0.5}]}]})
        self.assertIn("prefabs pawn x5, pair x2", printed)

        by_path = {path: node for path, node, _ in nodes_of(scene["static"])}
        self.assertEqual(sorted(by_path), ["Table", "Table/Half", "Table/Half/A", "Table/Half/AsFiled", "Table/Half/B",
                                           "Table/Half/B/Rider", "Table/Half/Shy"])
        self.assertEqual({k: by_path["Table/Half/A"][k] for k in ("typ", "ref")}, {"typ": "instance", "ref": "pair"})
        self.assertEqual(by_path["Table/Half/Shy"]["flg"], ["hidden"])
        self.assertEqual(by_path["Table/Half/AsFiled"]["pos"], [100, 0, 0])
        self.assertEqual(scene["dynamic"]["chl"][0]["ref"], "pair")

        def pawn_at(world):
            return [("pawn", world), ("chessboard", compose(world, stand))]

        def pair_at(world):
            return pawn_at(world) + pawn_at(compose(world, right_at))

        in_half = lambda t: compose(half, t)  # noqa: E731
        expected = (pair_at(in_half(a)) + pawn_at(in_half(b)) + [("pawn", compose(in_half(b), rider))]
                    + pawn_at(in_half(own)) + pair_at(in_half(place((0, 9, 0)))) + pawn_at(in_half(place((0, 0, 30)))))
        # The loader puts a static instance's prefab in its place: the pair's five nodes for A,
        # the pawn's two for B, AsFiled and Shy, and B's Rider after them.
        loaded = self.load("prefabs")
        self.assertEqual((len(loaded["static"]), len(loaded["dynamic"]), len(loaded["prefab"])), (14, 2, 6))
        self.assertEqual([node["flags"] for node in loaded["static"]], [0] * 12 + [1] * 2)  # Shy's, both hidden
        self.assert_same_draws(loaded, expected)

    def test_editable_children_are_exported_in_place(self):
        stand = place((0.5, 2, 0), scale=0.25)
        self.write("edit/pawn", N("Pawn", N("Stand", mesh="chessboard", at=stand), mesh="pawn"))
        pawn = os.path.join(self.tmp, "edit", "pawn.tscn")
        a = place((5, 0, 0), degrees=90)
        b = place((-5, 0, 0))
        root = N("Table", N("Opened", instance=pawn, at=a), N("Shut", instance=pawn, at=b))
        scene, _, printed = self.export("editable", root, editable=["Opened"])
        self.assertIn("prefabs pawn x1", printed)
        self.assertEqual([path for path, _, _ in nodes_of(scene["static"])], ["Table", "Table/Opened", "Table/Opened/Stand", "Table/Shut"])
        self.assertEqual(scene["static"]["chl"][0]["typ"], "drawable")
        self.assertEqual(scene["static"]["chl"][1]["typ"], "instance")
        self.assert_same_draws(self.load("editable"), [("pawn", a), ("chessboard", compose(a, stand)),
                                                       ("pawn", b), ("chessboard", compose(b, stand))])

    def test_a_dynamic_group_inside_a_prefab_is_only_warned_of(self):
        self.write("warn/pawn", N("Pawn", N("Felt", mesh="pawn", groups=["dynamic"]), mesh="pawn"))
        root = N("Table", N("A", instance=os.path.join(self.tmp, "warn", "pawn.tscn")))
        scene, _, printed = self.export("warned", root)
        self.assertIn('Pawn/Felt is in the group "dynamic" inside a prefab', printed)
        self.assertNotIn("dynamic", scene)
        self.assertEqual(len(scene["prefab"]["chl"][0]["chl"]), 1)

    # --- materials ---

    def test_materials_are_written_with_the_scene(self):
        """The materials the scene's drawables are drawn in, each once, in shader order and then
        by name: a material's name is its Resource Name, else its file's, else its id in the
        scene file that keeps it."""
        red = M(resource_name='"red"', Diffuse="Color(1, 0.5, 0.25, 1)", SpecularPower=40, FresnelFalloff=0.25)
        plain = M()
        glow = M(resource_name='"glow"', EgShader=17, texture="res://assets/textures/uvmapping.png",
                 P0="Vector4(1, 2, 3, 4)", P7="Vector4(0, 0, 0, 0.5)")
        root = N("Table",
                 N("A", mesh="pawn", material=red),
                 N("B", mesh="pawn", material=plain),
                 N("C", mesh="chessboard", material=glow),  # a custom shader's needs are its own
                 N("D", mesh="pawn", material=red),
                 N("E", mesh="chessboard"),
                 N("F", mesh="pawn", material=None, **{"surface_material_override/0": glow}))
        scene, _, _ = self.export("materials", root)
        self.assertEqual(list(scene), ["material", "static"])
        self.assertEqual(scene["material"], [
            {"nme": "mat1"},
            {"nme": "red", "dif": [1, 0.5, 0.25], "spp": 40, "frs": 0.25},
            BOARD,
            {"nme": "glow", "shd": "shader01", "tex": "uvmapping", "p0": [1, 2, 3, 4], "p7": [0, 0, 0, 0.5]}])
        self.assertEqual([node["mat"] for node in scene["static"]["chl"]], ["red", "mat1", "glow", "red", "board", "glow"])

        loaded = self.load("materials")
        self.assertEqual([(m["name"], m["shader"], m["texture"]) for m in loaded["materials"]],
                         [("mat1", "dts", ""), ("red", "dts", ""), ("board", "vt", ""), ("glow", "shader01", "uvmapping")])
        red_loaded, glow_loaded = loaded["materials"][1], loaded["materials"][3]
        self.assertEqual((red_loaded["diffuse"], red_loaded["specularPower"], red_loaded["fresnelFalloff"]), ([1, 0.5, 0.25], 40, 0.25))
        self.assertEqual(glow_loaded["custom"], [[1, 2, 3, 4]] + [[0, 0, 0, 0]] * 6 + [[0, 0, 0, 0.5]])
        self.assertEqual([node.get("material") for node in loaded["static"]], [None, "red", "mat1", "glow", "red", "board", "glow"])

    def test_an_instance_of_a_prefab_can_have_a_material(self):
        """The Material of an EgPrefab, set on a node that instances its scene, is the instance's
        "mat". Every mesh of the prefab is drawn in it, the outermost instance's first, and what
        the scene added under the instance is not."""
        stand = place((0.5, 2, 0), scale=0.25)
        self.write("mat/pawn", N("Pawn", N("Body", N("Stand", mesh="pawn", at=stand, material="black"), mesh="pawn"),
                                 kind="EgPrefab"))
        pawn = os.path.join(self.tmp, "mat", "pawn.tscn")
        right_at = place((3, 0, 1), degrees=180, scale=0.5)
        self.write("mat/pair", N("Pair", N("Left", instance=pawn, at=IDENTITY),
                                 N("Right", instance=pawn, at=right_at, material="black"), kind="EgPrefab"))
        pair = os.path.join(self.tmp, "mat", "pair.tscn")

        red = M(resource_name='"red"', Diffuse="Color(1, 0, 0, 1)")
        a, b, c, d = (place((x, 0, 0), degrees=x) for x in (10, 20, 30, 40))
        e, f = place((0, 0, 50), scale=2), place((0, 0, 60))
        rider = place((0, 4, 0))
        root = N("Table",
                 N("Plain", instance=pawn, at=a),
                 N("Black", N("Rider", mesh="pawn", at=rider), instance=pawn, at=b, material="black"),
                 N("Pair", instance=pair, at=c),
                 N("RedPair", instance=pair, at=d, material=red),
                 N("Mover", instance=pair, at=e, material=red, groups=["dynamic"]),
                 N("Walker", instance=pawn, at=f, groups=["dynamic"]))
        scene, _, _ = self.export("overrides", root)

        self.assertEqual(scene["material"], [BLACK, {"nme": "red", "dif": [1, 0, 0]}, WHITE])
        self.assertEqual(scene["prefab"], {"chl": [
            {"nme": "pawn", "chl": [
                {"typ": "drawable", "msh": "pawn", "mat": "white", "dsp": 1, "chl": [
                    {"typ": "drawable", "msh": "pawn", "mat": "black", "dsp": 1, "pos": [0.5, 0, 2], "scl": 0.25}]}]},
            {"nme": "pair", "chl": [
                {"typ": "instance", "ref": "pawn"},
                {"typ": "instance", "ref": "pawn", "mat": "black", "pos": [3, -1, 0], "rot": [0, 0, 1, 0], "scl": 0.5}]}]})
        self.assertEqual([(node["nme"], node["ref"], node.get("mat")) for node in scene["static"]["chl"]],
                         [("Plain", "pawn", None), ("Black", "pawn", "black"), ("Pair", "pair", None), ("RedPair", "pair", "red")])
        self.assertEqual([(node["nme"], node["ref"], node.get("mat")) for node in scene["dynamic"]["chl"]],
                         [("Mover", "pair", "red"), ("Walker", "pawn", None)])

        def pawn_at(world, body="white", standing="black"):
            return [("pawn", world, body), ("pawn", compose(world, stand), standing)]

        def pair_at(world, material=None):
            return (pawn_at(world, material or "white", material or "black")
                    + pawn_at(compose(world, right_at), material or "black", material or "black"))

        expected = (pawn_at(a) + pawn_at(b, "black", "black") + [("pawn", compose(b, rider), "white")]
                    + pair_at(c) + pair_at(d, "red") + pair_at(e, "red") + pawn_at(f))
        loaded = self.load("overrides")
        # Static: the pawn's 3 nodes for Plain and for Black, with its Rider, and the pair's 7 twice.
        self.assertEqual((len(loaded["static"]), len(loaded["dynamic"]), len(loaded["prefab"])), (22, 3, 7))
        self.assert_same_draws(loaded, expected)

    def test_a_prefabs_material_reaches_nodes_exported_in_place(self):
        """An EgPrefab whose nodes are in the tree they are exported to, with Editable Children or
        as the scene's root, gives them its Material itself: there is no instance to hold it."""
        self.write("place/pawn", N("Pawn", N("Body", N("Stand", mesh="pawn", material="black"), mesh="pawn"), kind="EgPrefab"))
        pawn = os.path.join(self.tmp, "place", "pawn.tscn")
        root = N("Table",
                 N("Opened", N("Extra", mesh="pawn"), instance=pawn, material="black"),
                 N("Shut", instance=pawn, material="black"))
        scene, _, printed = self.export("opened", root, editable=["Opened"])
        self.assertIn("prefabs pawn x1", printed)
        found = {path: node.get("mat") for path, node, _ in nodes_of(scene["static"])}
        self.assertEqual(found, {"Table": None, "Table/Opened": None, "Table/Opened/Body": "black",
                                 "Table/Opened/Body/Stand": "black", "Table/Opened/Extra": "white", "Table/Shut": "black"})
        self.assertEqual(scene["static"]["chl"][0].get("typ", "empty"), "empty")

        scene, _, _ = self.export("as_root", N("Pawn", N("Body", mesh="pawn"), kind="EgPrefab", material="black"))
        self.assertEqual(scene["material"], [BLACK])
        self.assertEqual(scene["static"]["chl"], [{"nme": "Body", "typ": "drawable", "msh": "pawn", "mat": "black", "dsp": 1}])

    # --- what a node becomes ---

    def test_what_is_exported_and_what_is_left_out(self):
        root = N("Level",
                 N("Marker"),  # a plain Node3D is kept, for whatever the game wants it for
                 N("Sun", kind="DirectionalLight3D"),
                 N("Camera", N("Target", at=place((0, 0, -5))), kind="Camera3D", at=place((0, 2, 0))),
                 N("Timer", kind="Timer"),
                 N("NoMesh", kind="MeshInstance3D"),
                 N("Layered", mesh="pawn", layers="32769"),
                 kind="Node")
        scene, _, printed = self.export("kinds", root)
        self.assertEqual(scene["static"], {"nme": "Level", "chl": [
            {"nme": "Marker"},
            {"nme": "Camera", "pos": [0, 0, 2], "chl": [{"nme": "Target", "pos": [0, 5, 0]}]},
            {"nme": "Layered", "typ": "drawable", "msh": "pawn", "mat": "white", "dsp": 32769}]})
        self.assertIn("exported as empty nodes: 1 Camera3D", printed)
        self.assertIn("left out, with nothing in them to export: 1 DirectionalLight3D, 1 MeshInstance3D, 1 Timer", printed)
        self.assertIn("warning: ", printed)
        self.assertIn("Level/NoMesh has no mesh", printed)
        self.assertEqual([node["dispatch"] for node in self.load("kinds")["static"]], [0, 0, 0, 0, 32769])

    def test_the_deepest_tree_the_loader_takes(self):
        def chain(levels):
            node = N(f"n{levels}", mesh="pawn")
            for level in range(levels - 1, 0, -1):
                node = N(f"n{level}", node, at=place((1, 0, 0)))
            return node

        self.export("deep32", chain(32))
        loaded = self.load("deep32")
        self.assertEqual(len(loaded["static"]), 32)
        self.assertEqual(loaded["static"][31]["pos"], [31, 0, 0])

        self.write("deep33", chain(33))
        result, output = self.run_export("deep33")
        self.assertEqual(result.returncode, 1, result.stdout)
        self.assertIn("deeper than 32 levels", result.stderr)
        self.assertIn("n32/n33", result.stderr)
        self.assertFalse(os.path.exists(output))

    # --- what is refused ---

    def test_scenes_endgame_cannot_hold_are_refused(self):
        def fails(text, name, root, where=None):
            self.write(name, root)
            result, output = self.run_export(name)
            self.assertEqual(result.returncode, 1, result.stdout)
            self.assertIn(text, result.stderr)
            if where:
                self.assertIn(where + ":", result.stderr)
            self.assertFalse(os.path.exists(output))

        def table(node):
            return N("Table", N("Side", node))

        fails("the scale is (1, 2, 1)", "wide", table(N("Pawn", mesh="pawn", at=place(scales=(1, 2, 1)))), "Table/Side/Pawn")
        fails("the scale is (1, 1, 1.001)", "nearly", table(N("Pawn", at=place(scales=(1, 1, 1.001)))), "Table/Side/Pawn")
        fails("a mirror image", "mirror", table(N("Pawn", at=place(scales=(-1, 1, 1)))), "Table/Side/Pawn")
        fails("a scale of zero", "flat", table(N("Pawn", at=place(scales=(1, 0, 1)))), "Table/Side/Pawn")
        skewed = (((1.0, 0.5, 0.0), (0.0, single(math.sqrt(0.75)), 0.0), (0.0, 0.0, 1.0)), (0.0, 0.0, 0.0))
        fails("not at right angles", "skew", table(N("Pawn", at=skewed)), "Table/Side/Pawn")
        # A dynamic node's place is its parents' transforms and its own together.
        fails("the scale is (1, 2, 1)", "wide_parent", N("Table", N("Side", N("Pawn", mesh="pawn", groups=["dynamic"]), at=place(scales=(1, 2, 1)))), "Table/Side")

        fails("is on a render layer above 16", "layers", table(N("Pawn", mesh="pawn", layers="65537")), "Table/Side/Pawn")
        fails("has Top Level set", "top", table(N("Pawn", mesh="pawn", top_level="true")), "Table/Side/Pawn")
        fails('is a Node, not a Node3D, and has the Node3D "Pawn" under it', "folder",
              N("Table", N("Folder", N("Pawn", mesh="pawn"), kind="Node")), "Table/Folder")

        fails("the mesh is kept inside the scene", "builtin",
              N("Table", N("Box", mesh="BoxMesh")), "Table/Box")
        box = os.path.join(self.tmp, "box.tres")
        with open(box, "w") as out:
            out.write('[gd_resource type="BoxMesh" format=3]\n\n[resource]\n')
        MESHES["box"] = box
        try:
            fails("box.tres has no EgMeshExport resource", "unexported", table(N("Box", mesh="box")), "Table/Side/Box")
        finally:
            del MESHES["box"]

        # Materials: a drawable has an EgMaterial, whose shader its mesh has the attributes for.
        fails("a drawable needs an EgMaterial", "bare", table(N("Pawn", mesh="pawn", material=None)), "Table/Side/Pawn")
        fails("has a StandardMaterial3D for its material", "standard",
              table(N("Pawn", mesh="pawn", material=M("StandardMaterial3D"))), "Table/Side/Pawn")
        fails('the material "board" is ShaderVT, which needs vertex colours, and the mesh "pawn" is exported without them',
              "uncoloured", table(N("Pawn", mesh="pawn", material="board")), "Table/Side/Pawn")
        fails('the material "white" is ShaderDTS, which needs normals, and the mesh "chessboard" is exported without them',
              "unlit", table(N("Board", mesh="chessboard", material="white")), "Table/Side/Board")
        fails("which needs texture coordinates (ST0)", "unmapped",
              table(N("Pawn", mesh="pawn", material=M(texture="res://assets/textures/uvmapping.png"))), "Table/Side/Pawn")
        fails("has a diffuse colour outside 0 to 1", "bright",
              table(N("Pawn", mesh="pawn", material=M(Diffuse="Color(2, 0, 0, 1)"))), "Table/Side/Pawn")
        fails('would both be the material "red"', "namesakes",
              N("Table", N("A", mesh="pawn", material=M(resource_name='"red"')),
                N("B", mesh="pawn", material=M(resource_name='"red"'))), "Table/B")
        # An instance's material is drawn on its prefab's meshes, which have to take it too.
        self.write("lit/pawn", N("Pawn", N("Body", mesh="pawn"), kind="EgPrefab"))
        fails('the material "board" is ShaderVT, which needs vertex colours, and the mesh "pawn" is exported without them',
              "repainted", N("Table", N("A", instance=os.path.join(self.tmp, "lit", "pawn.tscn"), material="board")), "Table/A")

        self.write("one/pawn", N("Pawn", mesh="pawn"))
        self.write("two/pawn", N("Pawn", mesh="chessboard"))
        fails('would both be the prefab "pawn"', "twins",
              N("Table", N("A", instance=os.path.join(self.tmp, "one", "pawn.tscn")),
                N("B", instance=os.path.join(self.tmp, "two", "pawn.tscn"))), "Table/B")

        result = godot("export-scene", os.path.join(self.tmp, "nowhere.tscn"), "-o", os.path.join(self.tmp, "nowhere.esc"))
        self.assertEqual(result.returncode, 1, result.stdout)
        self.assertIn("no such scene", result.stderr)
        result = godot("export-scene", box, "-o", os.path.join(self.tmp, "box.esc"))
        self.assertEqual(result.returncode, 1, result.stdout)
        self.assertIn("not a scene", result.stderr)

    # --- the project ---

    def test_project_export(self):
        """The project's chess scene: what make assets writes names meshes that were exported with
        it, has every piece on the square its name says and in its side's material, and loads.
        Then the one-node scenes of s02_clipping and s04_bunny, and the paddock."""
        out = os.path.join(self.tmp, "export")
        result = godot("export", "--out", out)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("2 textures, 10 meshes and 4 scenes exported", result.stdout)
        with open(os.path.join(out, "chess.esc")) as inp:
            scene = json.load(inp)
        self.assertEqual(list(scene), ["material", "prefab", "static", "dynamic"])
        self.assertEqual(scene["material"], [BLACK, WHITE, BOARD])
        # The pawn is a prefab, pawn.tscn, and white.
        self.assertEqual(scene["prefab"], {"chl": [
            {"nme": "pawn", "chl": [{"typ": "drawable", "msh": "pawn", "mat": "white", "dsp": 1}]}]})
        named = {node["msh"] for tree in ("static", "dynamic", "prefab") for _, node, _ in nodes_of(scene[tree]) if "msh" in node}
        self.assertEqual(named, {"chessboard", "pawn", "rook", "knight", "bishop", "queen", "king"})
        for mesh in named:
            self.assertTrue(os.path.exists(os.path.join(out, mesh + ".ems")), mesh)

        nodes = {path: (node, world) for path, node, world in nodes_of(scene["static"])}
        self.assertEqual(nodes.pop("Chess")[0], scene["static"])
        board, world = nodes.pop("Chess/Board")
        self.assertEqual((board["typ"], board["msh"], board["mat"], board["dsp"]), ("drawable", "chessboard", "board", 1))
        self.assertLess(furthest(world, IDENTITY), SAME)
        # The pawns on the e file are in the "dynamic" group: s05_chessboard moves them.
        moving = {node["nme"]: (node, world) for _, node, world in nodes_of(scene["dynamic"]) if "nme" in node}
        self.assertEqual(sorted(moving), ["PawnE2", "PawnE7"])

        # A piece is on the square in its name: files a to h along x, ranks 1 to 8 along y (in
        # Godot towards -z), squares of 6, the board's middle at the origin, on the ground at
        # z = 0. White faces +y and black -y, and a knight, which the model has looking along +x,
        # is turned a quarter more about z to face across.
        # - a back-rank piece is a drawable in its side's material;
        # - a pawn is an instance of the prefab, and black's have the material that replaces its.
        back = ["rook", "knight", "bishop", "queen", "king", "bishop", "knight", "rook"]
        for side, material, ranks, facing in (("White", "white", (1, 2), 0.0), ("Black", "black", (8, 7), 180.0)):
            self.assertEqual(nodes.pop("Chess/" + side)[0].get("typ", "empty"), "empty")
            for rank, meshes in zip(ranks, (back, ["pawn"] * 8)):
                for file, mesh in enumerate(meshes):
                    name = "%s%s%d" % (mesh.capitalize(), "ABCDEFGH"[file], rank)
                    node, world = moving.pop(name) if name in moving else nodes.pop("Chess/%s/%s" % (side, name))
                    if mesh == "pawn":
                        self.assertEqual((node["typ"], node["ref"], node.get("mat")),
                                         ("instance", "pawn", None if side == "White" else "black"), name)
                    else:
                        self.assertEqual((node["typ"], node["msh"], node["mat"], node["dsp"]), ("drawable", mesh, material, 1), name)
                    turned = facing + (90.0 if mesh == "knight" else 0.0)
                    there = (turn((0.0, 0.0, 1.0), turned), ((file - 3.5) * 6.0, (rank - 4.5) * 6.0, 0.0))
                    self.assertLess(furthest(world, there), SAME, name)
        self.assertEqual(nodes, {})
        self.assertEqual(moving, {})

        # One drawable each, its mesh where the mesh's own space puts it.
        for name, mesh, material in (("clipping", "checkerboard", "board"), ("bunny", "stanford-bunny", "bunny")):
            with open(os.path.join(out, name + ".esc")) as inp:
                scene = json.load(inp)
            self.assertEqual(list(scene), ["material", "static"], name)
            self.assertEqual([m["nme"] for m in scene["material"]], [material], name)
            drawables = [(node, world) for _, node, world in nodes_of(scene["static"]) if node.get("typ") == "drawable"]
            self.assertEqual(len(drawables), 1, name)
            node, world = drawables[0]
            self.assertEqual((node["msh"], node["mat"], node["dsp"]), (mesh, material, 1), name)
            self.assertLess(furthest(world, IDENTITY), SAME, name)
            self.assertTrue(os.path.exists(os.path.join(out, mesh + ".ems")), mesh)

        # The loader: 14 static pawns as the prefab's two nodes each, the other two as instances.
        shutil.copy(os.path.join(out, "chess.esc"), os.path.join(self.tmp, "chess.esc"))
        loaded = self.load("chess")
        self.assertEqual((len(loaded["static"]), len(loaded["dynamic"]), len(loaded["prefab"])), (48, 3, 3))
        self.assertEqual(sorted((mesh, material) for mesh, _, material in drawn(loaded)),
                         sorted([("chessboard", "board")] + [(mesh, side) for side in ("white", "black") for mesh in back + ["pawn"] * 8]))
        self.assertEqual(sorted(node["dispatch"] for node in loaded["static"]), [0] * 17 + [1] * 31)

        shutil.copy(os.path.join(out, "paddock.esc"), os.path.join(self.tmp, "paddock.esc"))
        loaded = self.load("paddock")
        self.assertEqual((len(loaded["static"]), len(loaded["dynamic"]), len(loaded["prefab"])), (7, 2, 2))
        self.assertEqual(sorted((mesh, material) for mesh, _, material in drawn(loaded)),
                         [("checkerboard", "board")] + [("cow", "cow")] * 4 + [("stanford-bunny", "bunny")])


if __name__ == "__main__":
    unittest.main()
