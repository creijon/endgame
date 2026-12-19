#!/usr/bin/env python3
# Copyright (c) 2026 Jon Creighton
# SPDX-License-Identifier: AFL-3.0

"""Checks the Godot texture exporter (tools/godot/addons/endgame) against tools/png2gs.py through
the same command line the build uses. The same PNG through both must give the same bytes for every
direct-colour format and for indexed images whose colours fit the CLUT; when the colours have to be
reduced, the same header and data shape, no more colours than the CLUT, and a picture at least as
close to the source as the Python tool's. Then the resampling, which png2gs.py does not have:
the size asked for, and the picture Pillow's own resampling gives. Then
the project export itself (every .tres under tools/godot/assets) is run into a temporary directory
and read back.

Needs the Godot 4 mono binary in GODOT (tests/Makefile finds it) and the plugin's assembly built
(make -C tools/godot dll). Without GODOT the tests are skipped."""

import glob
import importlib.util
import os
import re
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


def smooth(width, height):
    """An opaque RGBA image with nothing sharp in it: resampled two ways it is the same picture."""
    pixels = bytearray()
    for y in range(height):
        for x in range(width):
            pixels += bytes(((x * 255) // (width - 1), (y * 255) // (height - 1), 255 - (x * 255) // (width - 1), 255))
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

    def resample(self, image, name, psm, *sizes):
        """An image through the exporter with the size flags: (the file, what was printed)."""
        png = os.path.join(self.tmp, name + ".png")
        etx = os.path.join(self.tmp, name + ".etx")
        image.save(png)
        result = godot("encode", png, "-o", etx, "--psm", psm, *sizes)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        with open(etx, "rb") as inp:
            return inp.read(), result.stdout

    def test_resampled_to_the_size_asked_for(self):
        """Width and height each take the image to one of the sizes, down or up, and the one left
        out stays the image's. The whole picture is there, as Pillow's resampling has it."""
        image = smooth(256, 256)
        for size in (8, 16, 32, 64, 128):
            data, printed = self.resample(image, f"square_{size}", "ct32", "--width", str(size), "--height", str(size))
            header = png2gs.Header.unpack(data)
            self.assertEqual((header.width, header.height), (size, size))
            self.assertIn(f"{size}x{size} (resampled from 256x256)", printed)
            wanted = image.resize((size, size), Image.LANCZOS)
            self.assertLess(mean_error(png2gs.decode(data), wanted), 1.5, size)

        # Each way by itself, and up: 64x32 to 16x32, to 64x128, and to 256x8.
        image = smooth(64, 32)
        for sizes, wanted in ((("--width", "16"), (16, 32)), (("--height", "128"), (64, 128)),
                              (("--width", "256", "--height", "8"), (256, 8))):
            data, printed = self.resample(image, "sides_%dx%d" % wanted, "ct32", *sizes)
            header = png2gs.Header.unpack(data)
            self.assertEqual((header.width, header.height), wanted)
            self.assertIn("%dx%d (resampled from 64x32)" % wanted, printed)
            self.assertLess(mean_error(png2gs.decode(data), image.resize(wanted, Image.LANCZOS)), 3.0, wanted)

        # The size it already is: nothing is resampled, and the bytes are png2gs.py's.
        data, printed = self.resample(image, "as_it_is", "ct32", "--width", "64", "--height", "32")
        self.assertNotIn("resampled", printed)
        self.assertEqual(data, png2gs.encode(image, "ct32")[0])

    def test_resampled_before_the_colours_are_reduced(self):
        """The CLUT is made from the resampled picture, which is about as close to it as
        png2gs.py's reduction of the same picture resampled by Pillow."""
        image = Image.open(UVMAPPING).convert("RGBA")
        wanted = image.resize((128, 64), Image.LANCZOS)
        for psm, colours in (("t4", 16), ("t8", 256)):
            data, _ = self.resample(image, "small_" + psm, psm, "--width", "128", "--height", "64")
            header = png2gs.Header.unpack(data)
            self.assertEqual((header.width, header.height, header.pages), (128, 64, 1))
            decoded = png2gs.decode(data)
            self.assertEqual(decoded.size, (128, 64))
            self.assertLessEqual(len(decoded.getcolors(1 << 16)), colours)
            # Two resamplers and two median cuts: the same picture to within a sixth.
            reference = png2gs.decode(png2gs.encode(wanted, psm)[0])
            self.assertLess(mean_error(decoded, wanted), mean_error(reference, wanted) * 1.15, psm)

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
        for size in ("100", "4", "512", "-8"):
            result = godot("encode", png, "-o", os.path.join(self.tmp, "error.etx"), "--psm", "ct32", "--width", size)
            self.assertEqual(result.returncode, 1, size)
            self.assertIn(f"{size} is not a size to resample to; they are 8, 16, 32, 64, 128, 256 texels", result.stderr)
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

        # Every texture resource of the project: its file is the size its Width and Height say,
        # and where they say nothing (0, Source) the size of its image.
        resources = 0
        for tres in sorted(glob.glob(os.path.join(PROJECT, "assets", "**", "*.tres"), recursive=True)):
            with open(tres) as inp:
                text = inp.read()
            if 'script_class="EgTextureExport"' not in text:
                continue
            resources += 1
            name = os.path.splitext(os.path.basename(tres))[0]
            source = re.search(r'^Source = "res://(.*)"$', text, re.M).group(1)
            with Image.open(os.path.join(PROJECT, source)) as image:
                wanted = list(image.size)
            for i, key in enumerate(("Width", "Height")):
                asked = re.search(rf"^{key} = (\d+)$", text, re.M)
                if asked and int(asked.group(1)):
                    wanted[i] = int(asked.group(1))
            with open(os.path.join(out, name + ".etx"), "rb") as inp:
                header = png2gs.Header.unpack(inp.read())
            self.assertEqual([header.width, header.height], wanted, name)
        self.assertGreaterEqual(resources, 1)


if __name__ == "__main__":
    unittest.main()
