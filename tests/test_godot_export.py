#!/usr/bin/env python3
# Copyright (c) 2026 Jon Creighton
# SPDX-License-Identifier: AFL-3.0

"""Checks the Godot texture exporter (tools/godot/addons/endgame) against tools/png2gs.py through
the same command line the build uses. The same PNG through both must give the same bytes for every
direct-colour format and for indexed images whose colours fit the CLUT; when the colours have to be
reduced, the same header and data shape, no more colours than the CLUT, and a picture at least as
close to the source as the Python tool's. Then
the project export itself (every .tres under tools/godot/assets) is run into a temporary directory
and read back.

Needs the Godot 4 mono binary in GODOT (tests/Makefile finds it) and the plugin's assembly built
(make -C tools/godot dll). Without GODOT the tests are skipped."""

import importlib.util
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

from PIL import Image, ImageChops, ImageStat

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")
TOOL = os.path.join(ROOT, "tools", "png2gs.py")
PROJECT = os.path.join(ROOT, "tools", "godot")
UVMAPPING = os.path.join(PROJECT, "assets", "textures", "uvmapping.png")
ASSEMBLY = os.path.join(PROJECT, ".godot", "mono", "temp", "bin", "Debug", "endgame_tools.dll")
GODOT = os.environ.get("GODOT") or shutil.which("godot")

spec = importlib.util.spec_from_file_location("png2gs", TOOL)
png2gs = importlib.util.module_from_spec(spec)
spec.loader.exec_module(png2gs)


def gradient(width, height, alpha=None):
    """An RGBA image with every pixel different, opaque unless alpha is given per pixel."""
    pixels = bytearray()
    for y in range(height):
        for x in range(width):
            a = 255 if alpha is None else alpha(x, y)
            pixels += bytes(((x * 255) // max(1, width - 1), (y * 255) // max(1, height - 1), (x + y) & 0xFF, a))
    return Image.frombytes("RGBA", (width, height), bytes(pixels))


def mean_error(a, b):
    """Mean absolute difference per channel between two RGBA images, in 0..255 units."""
    means = ImageStat.Stat(ImageChops.difference(a, b)).mean
    return sum(means) / len(means)


def godot(*args):
    command = [GODOT, "--headless", "--path", PROJECT, "--script", "res://addons/endgame/ExportCli.cs", "--", *args]
    return subprocess.run(command, capture_output=True, text=True, timeout=300)


def flags(colours=None, quantizer=None, dither=False):
    out = []
    if colours is not None:
        out += ["--colours", str(colours)]
    if quantizer is not None:
        out += ["--quantize", quantizer]
    if dither:
        out.append("--dither")
    return out


@unittest.skipUnless(GODOT and os.path.exists(GODOT), "GODOT not set: the Godot texture exporter is not checked")
class GodotExport(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not os.path.exists(ASSEMBLY):
            raise unittest.SkipTest(f"{ASSEMBLY} not built: run make -C tools/godot dll")
        cls.tmp = tempfile.mkdtemp(prefix="endgame_godot_")

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.tmp, ignore_errors=True)

    def encode_both(self, image, name, psm, **options):
        """The same image through the Godot exporter and png2gs.py: (godot bytes, python bytes, python info)."""
        png = os.path.join(self.tmp, name + ".png")
        etx = os.path.join(self.tmp, name + ".etx")
        image.save(png)
        result = godot("encode", png, "-o", etx, "--psm", psm, *flags(**options))
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        with open(etx, "rb") as inp:
            data = inp.read()
        expected, info = png2gs.encode(image, psm, **options)
        return data, expected, info

    def test_direct_formats_identical(self):
        image = gradient(64, 32, alpha=lambda x, y: (x * 8) & 0xFF)
        for psm in ("ct32", "ct24", "ct16"):
            data, expected, _ = self.encode_both(image, "direct_" + psm, psm)
            self.assertEqual(data, expected, psm)

    def test_uvmapping_ct16_identical(self):
        data, expected, info = self.encode_both(Image.open(UVMAPPING), "uvmapping_ct16", "ct16")
        self.assertEqual(info["pages"], 64)
        self.assertEqual(data, expected)

    def test_indexed_exact_identical(self):
        few = gradient(32, 32).quantize(colors=16).convert("RGBA")
        data, expected, info = self.encode_both(few, "exact_t4", "t4")
        self.assertEqual(info["how"], "exact")
        self.assertEqual(data, expected)

        many = gradient(64, 64).quantize(colors=200).convert("RGBA")
        data, expected, info = self.encode_both(many, "exact_t8", "t8")
        self.assertEqual(info["how"], "exact")
        self.assertLessEqual(info["colours"], 200)
        self.assertEqual(data, expected, "the CSM1 CLUT order and the palette order match")

    def test_reduced_same_shape_and_picture(self):
        image = Image.open(UVMAPPING)
        for psm, pages in (("t4", 16), ("t8", 32)):
            data, expected, info = self.encode_both(image, "popular_" + psm, psm, quantizer="popular")
            self.assertEqual(info["how"], "popular")
            self.assertEqual(png2gs.Header.unpack(data), png2gs.Header.unpack(expected))
            self.assertEqual(png2gs.Header.unpack(data).pages, pages)
            header, texels, clut = png2gs.parse(data)
            _, expected_texels, expected_clut = png2gs.parse(expected)
            self.assertEqual(
                (texels.image_tags, len(texels.data), clut.image_tags, len(clut.data)),
                (expected_texels.image_tags, len(expected_texels.data), expected_clut.image_tags, len(expected_clut.data)),
            )
            decoded = png2gs.decode(data)
            self.assertEqual(decoded.size, (512, 512))
            self.assertLessEqual(len(decoded.getcolors(1 << 16)), png2gs.FORMATS[psm].colours)
            # The reductions differ (png2gs.py leans on Pillow's, whose palette match is coarser),
            # so the pictures are compared with the source: Godot's must be at least as close.
            source = image.convert("RGBA")
            self.assertLessEqual(mean_error(decoded, source), mean_error(png2gs.decode(expected), source) * 1.02, psm)

    def test_median_cut_and_dither_bound_the_palette(self):
        image = gradient(64, 64, alpha=lambda x, y: x * 4)
        for options in ({"quantizer": "mediancut"}, {"quantizer": "mediancut", "dither": True}, {"colours": 4, "quantizer": "popular"}):
            name = "reduced_" + "_".join(f"{k}{v}" for k, v in options.items())
            png = os.path.join(self.tmp, name + ".png")
            etx = os.path.join(self.tmp, name + ".etx")
            image.save(png)
            result = godot("encode", png, "-o", etx, "--psm", "t8", *flags(**options))
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            with open(etx, "rb") as inp:
                decoded = png2gs.decode(inp.read())
            self.assertLessEqual(len(decoded.getcolors(1 << 16)), options.get("colours", 256))

    def test_errors_are_reported(self):
        png = os.path.join(self.tmp, "error.png")
        gradient(6, 4).save(png)
        result = godot("encode", png, "-o", os.path.join(self.tmp, "error.etx"), "--psm", "ct16")
        self.assertEqual(result.returncode, 1)
        self.assertIn("multiple of 4", result.stderr)
        gradient(64, 64).save(png)
        result = godot("encode", png, "-o", os.path.join(self.tmp, "error.etx"), "--psm", "ct32", "--colours", "16")
        self.assertEqual(result.returncode, 1)
        self.assertIn("direct colour", result.stderr)
        # [t103]: the file no longer says where the texture goes, so the flag that said it is gone.
        result = godot("encode", png, "-o", os.path.join(self.tmp, "error.etx"), "--psm", "ct32", "--page", "0")
        self.assertEqual(result.returncode, 1)
        self.assertIn("usage", result.stderr)

    def test_project_export(self):
        out = os.path.join(self.tmp, "export")
        result = godot("export", "--out", out)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        path = os.path.join(out, "uvmapping.etx")
        self.assertTrue(os.path.exists(path), result.stdout)
        with open(path, "rb") as inp:
            data = inp.read()
        header, texels, clut = png2gs.parse(data)
        self.assertEqual((header.width, header.height, header.psm), (512, 512, 0x14))
        self.assertEqual((header.tbw, header.pages), (8, 16), "PSMT4 pages are 128x128 texels")
        self.assertEqual(len(texels.data), 512 * 512 // 2)
        self.assertEqual(len(clut.data), 16 * 4, "sixteen colours as an 8x2 PSMCT32 image")
        decoded = png2gs.decode(data)
        self.assertLessEqual(len(decoded.getcolors(1 << 16)), 16)


if __name__ == "__main__":
    unittest.main()
