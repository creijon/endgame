#!/usr/bin/env python3
# Copyright (c) 2026 Jon Creighton
# SPDX-License-Identifier: AFL-3.0

"""Checks the Godot scene exporter (tools/godot/addons/endgame) through the command line the build
uses. Scenes are written here as .tscn text, exported to .esc, and then read twice: as the JSON
the file is, and through esc_dump, which is the engine's own loader (eg::scene::Scene) as a
command. What is checked is that a mesh ends up where Godot would draw it: this file works out
each node's place in the world from the numbers it wrote into the .tscn, with matrices, and the
loader's nodes must be there. Then the rules for the three trees (the "dynamic" group, instanced
scenes as prefabs), what is left out, and the scenes the exporter must refuse.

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
MESHES = {"cow": "res://assets/models/cow.obj", "checkerboard": "res://assets/models/checkerboard.obj"}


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


# --- scenes ---

class N:
    """A node of a Godot scene to be written."""

    def __init__(self, name, *children, kind="Node3D", at=None, mesh=None, instance=None, groups=(), **properties):
        self.name = name
        self.children = list(children)
        self.kind = "MeshInstance3D" if mesh and kind == "Node3D" else kind
        self.at = at  # None: not written, so the identity, or for an instance what its scene's root has
        self.mesh = mesh  # a key of MESHES, or the text of a resource
        self.instance = instance  # the path of the scene it instances
        self.groups = groups
        self.properties = properties


def tscn(root, editable=()):
    """The text of a scene file."""
    resources, built_in, lines = {}, [], []

    def resource(kind, path):
        return resources.setdefault((kind, path), f"r{len(resources) + 1}")

    def write(node, parent):
        head = f'[node name="{node.name}"'
        if node.instance:
            head += f' parent="{parent}" instance=ExtResource("{resource("PackedScene", node.instance)}")'
        else:
            head += f' type="{node.kind}"' + (f' parent="{parent}"' if parent is not None else "")
        if node.groups:
            head += " groups=[" + ", ".join(f'"{g}"' for g in node.groups) + "]"
        lines.append(head + "]")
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
            lines.append(f"{key} = {value}")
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
    """Everything the loader's scene draws, as (mesh, its transform in the world): the static tree
    as it was baked, the dynamic tree walked down, and an instance's prefab under the instance."""
    out = []
    prefab = loaded["prefab"]

    def local(node):
        return from_trs(node["pos"], node["scl"], node["rot"])

    def children(tree, index):
        return [i for i, node in enumerate(tree) if node["parent"] == index]

    def walk(tree, index, parent):
        node = tree[index]
        world = compose(parent, local(node))
        if node["type"] == "drawable":
            out.append((node["mesh"], world))
        if node["type"] == "instance":
            walk(prefab, node["prefab"], world)
        for child in children(tree, index):
            walk(tree, child, world)

    for node in loaded["static"]:
        if node["type"] == "drawable":
            out.append((node["mesh"], local(node)))
        if node["type"] == "instance":
            walk(prefab, node["prefab"], local(node))
    walk(loaded["dynamic"], 0, IDENTITY)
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
        """The loader's scene draws the expected (mesh, transform) pairs, each once and no others."""
        left = drawn(loaded)
        self.assertEqual(len(left), len(expected), [mesh for mesh, _ in left])
        for mesh, world in expected:
            best = min((i for i, (m, _) in enumerate(left) if m == mesh),
                       key=lambda i: furthest(left[i][1], world), default=None)
            self.assertIsNotNone(best, mesh)
            self.assertLess(furthest(left[best][1], world), tolerance, (mesh, world, left[best][1]))
            del left[best]

    # --- the file ---

    def test_a_small_scene_is_this_text(self):
        root = N("Yard",
                 N("Floor", mesh="checkerboard"),
                 N("Stack", N("Cow", mesh="cow", at=place((1, 1, 0), scale=0.5), visible="false"),
                   at=place((4, 0, -2.5), degrees=90, scale=2)))
        _, text, _ = self.export("small", root)
        self.assertEqual(text, """{
"static": {"nme": "Yard", "chl": [
 {"nme": "Floor", "typ": "drawable", "msh": "checkerboard", "dsp": 1},
 {"nme": "Stack", "pos": [4, 0, -2.5], "rot": [0, 0.707107, 0, 0.707107], "scl": 2, "chl": [
  {"nme": "Cow", "typ": "drawable", "msh": "cow", "dsp": 1, "pos": [1, 1, 0], "scl": 0.5, "flg": ["hidden"]}
 ]}
]}
}
""")

    def test_the_same_scene_gives_the_same_file(self):
        root = N("Yard", N("Cow", mesh="cow", at=place((1, 2, 3), (1, 2, 3), 77, 1.5)))
        _, first, _ = self.export("same", root)
        _, second, _ = self.export("same", root)
        self.assertEqual(first, second)

    def test_names_can_be_left_out(self):
        self.write("named_cow", N("Cow", mesh="cow"))
        root = N("Yard", N("Floor", mesh="checkerboard"), N("A", instance=os.path.join(self.tmp, "named_cow.tscn")))
        scene, text, _ = self.export("nameless", root, "--no-names")
        self.assertEqual(text.count('"nme"'), 1)
        self.assertEqual(scene["prefab"]["chl"][0]["nme"], "named_cow")
        self.assertEqual(scene["static"]["chl"][1], {"typ": "instance", "ref": "named_cow"})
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
            expected[path] = world
            children = [grow(f"n{depth}_{i}", depth + 1, world, path) for i in range(3 if depth < 3 else 0)]
            return N(name, *children, at=at, mesh=rnd.choice(["cow", "checkerboard", None]))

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
        root = N("Yard", *[N(f"q{i}", at=place((i, 0, 0), axis, degrees))
                           for i, (axis, degrees) in enumerate([((0, 1, 0), 90), ((1, 0, 0), 180), ((0, 0, 1), -90),
                                                                ((0, 1, 0), 360), ((1, 0, 0), -180)])])
        scene, _, _ = self.export("quarters", root)
        h = 0.707107
        self.assertEqual([node.get("rot") for node in scene["static"]["chl"]],
                         [[0, h, 0, h], [1, 0, 0, 0], [0, 0, -h, h], None, [1, 0, 0, 0]])

    # --- the three trees ---

    def test_dynamic_nodes_keep_their_place(self):
        """A node in the "dynamic" group leaves its parents for the dynamic tree, with what is
        under it, and is still where it was."""
        herd = place((10, 0, 5), degrees=90, scale=2)
        pen = place((0, 1, 0), (1, 0, 0), 30)
        loose = place((1, 0, 0), (0, 0, 1), 45, 0.5)
        bell = place((0, -1, 0), scale=3)
        root = N("Yard",
                 N("Herd",
                   N("Pen",
                     N("Loose", N("Bell", N("Clapper", mesh="cow", groups=["dynamic"]), mesh="cow", at=bell),
                       mesh="cow", at=loose, groups=["dynamic"]),
                     N("Tied", mesh="cow"),
                     at=pen),
                   at=herd),
                 N("Free", mesh="checkerboard", groups=["dynamic"]))
        scene, _, _ = self.export("dynamic", root)

        self.assertEqual([path for path, _, _ in nodes_of(scene["static"])], ["Yard", "Yard/Herd", "Yard/Herd/Pen", "Yard/Herd/Pen/Tied"])
        moved = {path: (node, world) for path, node, world in nodes_of(scene["dynamic"])}
        self.assertEqual(sorted(moved), ["?", "?/Free", "?/Loose", "?/Loose/Bell", "?/Loose/Bell/Clapper"])
        self.assertEqual(scene["dynamic"]["chl"][0]["nme"], "Loose")  # in the scene's order
        world = compose(compose(herd, pen), loose)
        self.assertLess(furthest(moved["?/Loose"][1], world), SAME)
        self.assertLess(furthest(moved["?/Loose/Bell"][1], compose(world, bell)), SAME)
        self.assertEqual(moved["?/Loose/Bell"][0]["scl"], 3)  # below the moved node, transforms are as they were
        self.assertNotIn("pos", moved["?/Free"][0])

        loaded = self.load("dynamic")
        self.assertEqual((len(loaded["static"]), len(loaded["dynamic"]), len(loaded["prefab"])), (4, 5, 1))
        self.assert_same_draws(loaded, [("cow", world), ("cow", compose(world, bell)), ("cow", compose(world, bell)),
                                        ("cow", compose(herd, pen)), ("checkerboard", IDENTITY)])

    def test_a_dynamic_root_takes_the_whole_scene(self):
        root = N("Yard", N("Cow", mesh="cow"), at=place((1, 2, 3)), groups=["dynamic"])
        scene, text, _ = self.export("all_dynamic", root)
        self.assertEqual(scene["static"], {})
        self.assertEqual(scene["dynamic"]["chl"][0]["pos"], [1, 2, 3])
        self.assertEqual(len(self.load("all_dynamic")["dynamic"]), 3)

    def test_instanced_scenes_are_prefabs(self):
        """An instanced scene is exported once, as a prefab, and each node that instances it is an
        instance: with the prefab's nodes under it, everything is drawn where Godot draws it."""
        horn = place((0.5, 2, 0), (0, 0, 1), 20, 0.25)
        calf_at = place((3, 0, 1), degrees=180, scale=0.5)
        own = place((100, 0, 0), degrees=45)  # the root's transform in its own file
        self.write("pre/cow", N("Cow", N("Horn", mesh="checkerboard", at=horn), mesh="cow", at=own, layers="6"))
        cow = os.path.join(self.tmp, "pre", "cow.tscn")
        self.write("pre/pair", N("Pair", N("Mother", instance=cow, at=IDENTITY), N("Calf", instance=cow, at=calf_at)))
        pair = os.path.join(self.tmp, "pre", "pair.tscn")

        field = place((0, 0, -10), degrees=-30, scale=2)
        a = place((5, 0, 0), (1, 1, 0), 60)
        b = place((-5, 0, 0), scale=3)
        rider = place((0, 4, 0))
        root = N("Yard",
                 N("Field",
                   N("A", instance=pair, at=a),
                   N("B", N("Rider", mesh="cow", at=rider), instance=cow, at=b),
                   N("AsFiled", instance=cow),  # no transform of its own: where the file's root is
                   N("Jumper", instance=pair, at=place((0, 9, 0)), groups=["dynamic"]),
                   N("Shy", instance=cow, at=place((0, 0, 30)), visible="false"),
                   at=field))
        scene, _, printed = self.export("prefabs", root)

        # The prefabs: the one that is instanced by the other first, each once, the roots at home.
        self.assertEqual(scene["prefab"], {"chl": [
            {"nme": "cow", "typ": "drawable", "msh": "cow", "dsp": 6, "chl": [
                {"typ": "drawable", "msh": "checkerboard", "dsp": 1, "pos": [0.5, 2, 0], "rot": [0, 0, 0.173648, 0.984808], "scl": 0.25}]},
            {"nme": "pair", "chl": [
                {"typ": "instance", "ref": "cow"},
                {"typ": "instance", "ref": "cow", "pos": [3, 0, 1], "rot": [0, 1, 0, 0], "scl": 0.5}]}]})
        self.assertIn("prefabs cow x5, pair x2", printed)

        by_path = {path: node for path, node, _ in nodes_of(scene["static"])}
        self.assertEqual(sorted(by_path), ["Yard", "Yard/Field", "Yard/Field/A", "Yard/Field/AsFiled", "Yard/Field/B",
                                           "Yard/Field/B/Rider", "Yard/Field/Shy"])
        self.assertEqual({k: by_path["Yard/Field/A"][k] for k in ("typ", "ref")}, {"typ": "instance", "ref": "pair"})
        self.assertEqual(by_path["Yard/Field/Shy"]["flg"], ["hidden"])
        self.assertEqual(by_path["Yard/Field/AsFiled"]["pos"], [100, 0, 0])
        self.assertEqual(scene["dynamic"]["chl"][0]["ref"], "pair")

        def cow_at(world):
            return [("cow", world), ("checkerboard", compose(world, horn))]

        def pair_at(world):
            return cow_at(world) + cow_at(compose(world, calf_at))

        in_field = lambda t: compose(field, t)  # noqa: E731
        expected = (pair_at(in_field(a)) + cow_at(in_field(b)) + [("cow", compose(in_field(b), rider))]
                    + cow_at(in_field(own)) + pair_at(in_field(place((0, 9, 0)))) + cow_at(in_field(place((0, 0, 30)))))
        loaded = self.load("prefabs")
        self.assertEqual((len(loaded["static"]), len(loaded["dynamic"]), len(loaded["prefab"])), (7, 2, 6))
        self.assert_same_draws(loaded, expected)

    def test_editable_children_are_exported_in_place(self):
        horn = place((0.5, 2, 0), scale=0.25)
        self.write("edit/cow", N("Cow", N("Horn", mesh="checkerboard", at=horn), mesh="cow"))
        cow = os.path.join(self.tmp, "edit", "cow.tscn")
        a = place((5, 0, 0), degrees=90)
        b = place((-5, 0, 0))
        root = N("Yard", N("Opened", instance=cow, at=a), N("Shut", instance=cow, at=b))
        scene, _, printed = self.export("editable", root, editable=["Opened"])
        self.assertIn("prefabs cow x1", printed)
        self.assertEqual([path for path, _, _ in nodes_of(scene["static"])], ["Yard", "Yard/Opened", "Yard/Opened/Horn", "Yard/Shut"])
        self.assertEqual(scene["static"]["chl"][0]["typ"], "drawable")
        self.assertEqual(scene["static"]["chl"][1]["typ"], "instance")
        self.assert_same_draws(self.load("editable"), [("cow", a), ("checkerboard", compose(a, horn)),
                                                       ("cow", b), ("checkerboard", compose(b, horn))])

    def test_a_dynamic_group_inside_a_prefab_is_only_warned_of(self):
        self.write("warn/cow", N("Cow", N("Tail", mesh="cow", groups=["dynamic"]), mesh="cow"))
        root = N("Yard", N("A", instance=os.path.join(self.tmp, "warn", "cow.tscn")))
        scene, _, printed = self.export("warned", root)
        self.assertIn('Cow/Tail is in the group "dynamic" inside a prefab', printed)
        self.assertNotIn("dynamic", scene)
        self.assertEqual(len(scene["prefab"]["chl"][0]["chl"]), 1)

    # --- what a node becomes ---

    def test_what_is_exported_and_what_is_left_out(self):
        root = N("Level",
                 N("Marker"),  # a plain Node3D is kept, for whatever the game wants it for
                 N("Sun", kind="DirectionalLight3D"),
                 N("Camera", N("Target", at=place((0, 0, -5))), kind="Camera3D", at=place((0, 2, 0))),
                 N("Timer", kind="Timer"),
                 N("NoMesh", kind="MeshInstance3D"),
                 N("Layered", mesh="cow", layers="32769"),
                 kind="Node")
        scene, _, printed = self.export("kinds", root)
        self.assertEqual(scene["static"], {"nme": "Level", "chl": [
            {"nme": "Marker"},
            {"nme": "Camera", "pos": [0, 2, 0], "chl": [{"nme": "Target", "pos": [0, 0, -5]}]},
            {"nme": "Layered", "typ": "drawable", "msh": "cow", "dsp": 32769}]})
        self.assertIn("exported as empty nodes: 1 Camera3D", printed)
        self.assertIn("left out, with nothing in them to export: 1 DirectionalLight3D, 1 MeshInstance3D, 1 Timer", printed)
        self.assertIn("warning: ", printed)
        self.assertIn("Level/NoMesh has no mesh", printed)
        self.assertEqual([node["dispatch"] for node in self.load("kinds")["static"]], [0, 0, 0, 0, 32769])

    def test_the_deepest_tree_the_loader_takes(self):
        def chain(levels):
            node = N(f"n{levels}", mesh="cow")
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

        def yard(node):
            return N("Yard", N("Herd", node))

        fails("the scale is (1, 2, 1)", "wide", yard(N("Cow", mesh="cow", at=place(scales=(1, 2, 1)))), "Yard/Herd/Cow")
        fails("the scale is (1, 1, 1.001)", "nearly", yard(N("Cow", at=place(scales=(1, 1, 1.001)))), "Yard/Herd/Cow")
        fails("a mirror image", "mirror", yard(N("Cow", at=place(scales=(-1, 1, 1)))), "Yard/Herd/Cow")
        fails("a scale of zero", "flat", yard(N("Cow", at=place(scales=(1, 0, 1)))), "Yard/Herd/Cow")
        skewed = (((1.0, 0.5, 0.0), (0.0, single(math.sqrt(0.75)), 0.0), (0.0, 0.0, 1.0)), (0.0, 0.0, 0.0))
        fails("not at right angles", "skew", yard(N("Cow", at=skewed)), "Yard/Herd/Cow")
        # A dynamic node's place is its parents' transforms and its own together.
        fails("the scale is (1, 2, 1)", "wide_parent", N("Yard", N("Herd", N("Cow", mesh="cow", groups=["dynamic"]), at=place(scales=(1, 2, 1)))), "Yard/Herd")

        fails("is on a render layer above 16", "layers", yard(N("Cow", mesh="cow", layers="65537")), "Yard/Herd/Cow")
        fails("has Top Level set", "top", yard(N("Cow", mesh="cow", top_level="true")), "Yard/Herd/Cow")
        fails('is a Node, not a Node3D, and has the Node3D "Cow" under it', "folder",
              N("Yard", N("Folder", N("Cow", mesh="cow"), kind="Node")), "Yard/Folder")

        fails("the mesh is kept inside the scene", "builtin",
              N("Yard", N("Box", mesh="BoxMesh")), "Yard/Box")
        box = os.path.join(self.tmp, "box.tres")
        with open(box, "w") as out:
            out.write('[gd_resource type="BoxMesh" format=3]\n\n[resource]\n')
        MESHES["box"] = box
        try:
            fails("box.tres has no EgMeshExport resource", "unexported", yard(N("Box", mesh="box")), "Yard/Herd/Box")
        finally:
            del MESHES["box"]

        self.write("one/cow", N("Cow", mesh="cow"))
        self.write("two/cow", N("Cow", mesh="checkerboard"))
        fails('would both be the prefab "cow"', "twins",
              N("Yard", N("A", instance=os.path.join(self.tmp, "one", "cow.tscn")),
                N("B", instance=os.path.join(self.tmp, "two", "cow.tscn"))), "Yard/B")

        result = godot("export-scene", os.path.join(self.tmp, "nowhere.tscn"), "-o", os.path.join(self.tmp, "nowhere.esc"))
        self.assertEqual(result.returncode, 1, result.stdout)
        self.assertIn("no such scene", result.stderr)
        result = godot("export-scene", box, "-o", os.path.join(self.tmp, "box.esc"))
        self.assertEqual(result.returncode, 1, result.stdout)
        self.assertIn("not a scene", result.stderr)

    # --- the project ---

    def test_project_export(self):
        """The project's own scene: what make assets writes loads, and names meshes that were exported with it."""
        out = os.path.join(self.tmp, "export")
        result = godot("export", "--out", out)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("1 texture, 3 meshes and 1 scene exported", result.stdout)
        with open(os.path.join(out, "paddock.esc")) as inp:
            scene = json.load(inp)
        named = {node["msh"] for key in scene for _, node, _ in nodes_of(scene[key]) if "msh" in node}
        self.assertEqual(named, {"checkerboard", "cow", "stanford-bunny"})
        for mesh in named:
            self.assertTrue(os.path.exists(os.path.join(out, mesh + ".ems")), mesh)

        shutil.copy(os.path.join(out, "paddock.esc"), os.path.join(self.tmp, "paddock.esc"))
        loaded = self.load("paddock")
        self.assertEqual((len(loaded["static"]), len(loaded["dynamic"]), len(loaded["prefab"])), (7, 2, 2))
        draws = sorted(mesh for mesh, _ in drawn(loaded))
        self.assertEqual(draws, ["checkerboard"] + ["cow"] * 4 + ["stanford-bunny"])


if __name__ == "__main__":
    unittest.main()
