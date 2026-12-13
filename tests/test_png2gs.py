#!/usr/bin/env python3
# Copyright (c) 2026 Jon Creighton
# SPDX-License-Identifier: AFL-3.0

"""Checks tools/png2gs.py on the host: the header, the packet's tags and registers, the texel
packing and the CSM1 CLUT order against the GS manual, and that every format reads back."""

import importlib.util
import os
import struct
import sys
import unittest

from PIL import Image

TOOL = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools", "png2gs.py")
UVMAPPING = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools", "godot", "assets", "textures", "uvmapping.png")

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


def tags(data):
    """(nloop, eop, flg, nreg, regs) for every GIFtag in the packet, with the A+D registers it carries."""
    header = png2gs.Header.unpack(data)
    packet = data[header.packet_offset :]
    out = []
    position = 0
    while position < len(packet):
        low, regs = struct.unpack_from("<QQ", packet, position)
        position += 16
        nloop, eop, flg, nreg = low & 0x7FFF, low >> 15 & 1, low >> 58 & 3, low >> 60 & 0xF
        entries = []
        if flg == 0:
            for _ in range(nloop):
                value, reg = struct.unpack_from("<QQ", packet, position)
                entries.append((reg & 0xFF, value))
                position += 16
        else:
            position += nloop * 16
        out.append((nloop, eop, flg, nreg, regs, entries))
    return out


class HeaderAndPacket(unittest.TestCase):
    def test_header_fields_ct32(self):
        data, info = png2gs.encode(gradient(64, 32), "ct32", 480)
        header = png2gs.Header.unpack(data)
        self.assertEqual((header.width, header.height), (64, 32))
        self.assertEqual(header.psm, 0x00)
        self.assertEqual(header.cpsm, 0xFF)
        self.assertEqual(header.tbp, 480 * 32)
        self.assertEqual(header.tbw, 1)
        self.assertEqual(header.cbp, 0)
        self.assertEqual(header.packet_offset, 32)
        self.assertEqual(len(data), 32 + header.packet_qwords * 16)
        self.assertEqual(info["pages"], 1)
        # TEX0: TBP0[13:0], TBW[19:14], PSM[25:20], TW[29:26], TH[33:30], TCC[34], TFX[36:35], CLD[63:61]
        self.assertEqual(header.tex0, 480 * 32 | 1 << 14 | 0 << 20 | 6 << 26 | 5 << 30 | 1 << 34)

    def test_header_fields_t8(self):
        data, info = png2gs.encode(gradient(64, 64), "t8", 100)
        header = png2gs.Header.unpack(data)
        self.assertEqual(header.psm, 0x13)
        self.assertEqual(header.cpsm, 0x00)
        self.assertEqual(header.tbw, 2, "8-bit buffers are a multiple of 128 texels wide")
        self.assertEqual(info["pages"], 1)
        self.assertEqual(header.cbp, 101 * 32, "the CLUT follows the texture")
        self.assertEqual(header.tex0 >> 37 & 0x3FFF, header.cbp)
        self.assertEqual(header.tex0 >> 51 & 0xF, 0, "CLUT in PSMCT32")
        self.assertEqual(header.tex0 >> 55 & 1, 0, "CSM1")
        self.assertEqual(header.tex0 >> 61, 1, "CLD = load")
        self.assertEqual(header.tex0 >> 20 & 0x3F, 0x13)

    def test_packet_shape_direct(self):
        data, _ = png2gs.encode(gradient(64, 32), "ct16", 10)
        packet = tags(data)
        self.assertEqual(len(packet), 3)
        setup, image, flush = packet
        self.assertEqual(setup[:4], (4, 0, 0, 1))
        self.assertEqual(setup[4] & 0xF, 0xE)
        self.assertEqual([reg for reg, _ in setup[5]], [0x50, 0x51, 0x52, 0x53])
        bltbuf = dict(setup[5])[0x50]
        # BITBLTBUF: SBP[13:0], SBW[21:16], SPSM[29:24] stay 0 for host to local; DBP[45:32], DBW[53:48], DPSM[61:56] (GS p.133)
        self.assertEqual(bltbuf, 10 * 32 << 32 | 1 << 48 | 0x02 << 56)
        self.assertEqual(dict(setup[5])[0x51], 0)
        self.assertEqual(dict(setup[5])[0x52], 64 | 32 << 32)
        self.assertEqual(dict(setup[5])[0x53], 0)
        self.assertEqual(image[:4], (64 * 32 * 2 // 16, 0, 2, 0))
        self.assertEqual(flush[:4], (1, 1, 0, 1))
        self.assertEqual(flush[5], [(0x3F, 0)])

    def test_packet_shape_indexed(self):
        data, _ = png2gs.encode(gradient(128, 16), "t4", 0)
        packet = tags(data)
        self.assertEqual(len(packet), 5)
        setup, image, clut_setup, clut_image, flush = packet
        self.assertEqual(image[0], 128 * 16 // 2 // 16)
        clut_regs = dict(clut_setup[5])
        self.assertEqual(clut_regs[0x50], 1 * 32 << 32 | 1 << 48 | 0x00 << 56, "CLUT at page 1, dbw 1, PSMCT32")
        self.assertEqual(clut_regs[0x52], 8 | 2 << 32, "16 entries as an 8x2 image")
        self.assertEqual(clut_image[:3], (4, 0, 2))
        self.assertEqual(flush[1], 1)
        self.assertTrue(all(tag[1] == 0 for tag in packet[:-1]), "EOP only on the last tag")

    def test_large_upload_splits_image_tags(self):
        data, info = png2gs.encode(gradient(512, 512), "ct32", 0)
        self.assertEqual(info["pages"], 8 * 16)
        image_tags = [tag for tag in tags(data) if tag[2] == 2]
        self.assertEqual([tag[0] for tag in image_tags], [32767, 32767, 65536 - 2 * 32767])

    def test_padding_to_a_qword(self):
        data, _ = png2gs.encode(gradient(8, 1), "ct24", 0)
        image = [tag for tag in tags(data) if tag[2] == 2][0]
        self.assertEqual(image[0], 2, "24 bytes padded to 2 qwords")


class TexelPacking(unittest.TestCase):
    def test_ct32_bytes_and_alpha(self):
        image = Image.frombytes("RGBA", (2, 1), bytes((1, 2, 3, 255, 4, 5, 6, 0)))
        data, _ = png2gs.encode(image, "ct32", 0)
        _, transfers, _ = png2gs.parse(data)
        self.assertEqual(transfers[0].data[:8], bytes((1, 2, 3, 0x80, 4, 5, 6, 0)))

    def test_ct24_packed(self):
        image = Image.frombytes("RGBA", (8, 1), bytes(range(32)))
        data, _ = png2gs.encode(image, "ct24", 0)
        _, transfers, _ = png2gs.parse(data)
        self.assertEqual(transfers[0].data[:6], bytes((0, 1, 2, 4, 5, 6)))

    def test_ct16_fields(self):
        image = Image.frombytes("RGBA", (4, 1), bytes((255, 0, 0, 255, 0, 255, 0, 10, 0, 0, 255, 128, 8, 8, 8, 200)))
        data, _ = png2gs.encode(image, "ct16", 0)
        _, transfers, _ = png2gs.parse(data)
        words = struct.unpack("<4H", transfers[0].data[:8])
        self.assertEqual(words[0], 31 | 1 << 15)
        self.assertEqual(words[1], 31 << 5)
        self.assertEqual(words[2], 31 << 10 | 1 << 15)
        self.assertEqual(words[3], 1 | 1 << 5 | 1 << 10 | 1 << 15)

    def test_t4_nibble_order(self):
        # Two colours, the more frequent one gets index 0: pixel x=0 is index 1, x=1 index 0, ...
        pixels = bytes((255, 255, 255, 255)) + bytes((0, 0, 0, 255)) * 7
        image = Image.frombytes("RGBA", (8, 1), pixels)
        data, _ = png2gs.encode(image, "t4", 0)
        _, transfers, _ = png2gs.parse(data)
        self.assertEqual(transfers[0].data[:4], bytes((0x01, 0x00, 0x00, 0x00)), "texel 0 in the low nibble")

    def test_t8_clut_order_csm1(self):
        # Colour i has 256 - i pixels, so it gets CLUT index i. The CLUT image must then hold, at
        # raster position p, entry p with bits 3 and 4 swapped where they differ: row 0 is 00-07
        # then 10-17, row 1 is 08-0f then 18-1f (GS p.30, p.56).
        pixels = bytearray()
        for i in range(256):
            pixels += bytes((i, 255 - i, i ^ 0x55, 255)) * (256 - i)
        pixels += bytes((0, 255, 0x55, 255)) * (264 * 128 - len(pixels) // 4)  # pad with colour 0
        image = Image.frombytes("RGBA", (264, 128), bytes(pixels))
        data, info = png2gs.encode(image, "t8", 0)
        self.assertEqual(info["how"], "exact")
        _, transfers, _ = png2gs.parse(data)
        clut = transfers[1].data
        for p in range(256):
            entry = p ^ 0x18 if p & 0x18 in (0x08, 0x10) else p
            self.assertEqual(clut[p * 4 : p * 4 + 4], bytes((entry, 255 - entry, entry ^ 0x55, 0x80)), f"position {p}")

    def test_t4_clut_plain_order(self):
        pixels = bytearray()
        for i in range(16):
            pixels += bytes((i * 16, 0, 0, 255)) * (16 - i)
        count = len(pixels) // 4
        image = Image.frombytes("RGBA", (count, 1), bytes(pixels))
        data, _ = png2gs.encode(image, "t4", 0)
        _, transfers, _ = png2gs.parse(data)
        clut = transfers[1].data
        self.assertEqual(transfers[1].width, 8)
        for p in range(16):
            self.assertEqual(clut[p * 4 : p * 4 + 4], bytes((p * 16, 0, 0, 0x80)))


class RoundTrip(unittest.TestCase):
    def assertSameImage(self, a, b):
        self.assertEqual(a.size, b.size)
        self.assertEqual(a.convert("RGBA").tobytes(), b.convert("RGBA").tobytes())

    def test_ct32_opaque(self):
        image = gradient(64, 64)
        data, _ = png2gs.encode(image, "ct32", 0)
        self.assertSameImage(png2gs.decode(data), image)

    def test_ct32_alpha_extremes_survive(self):
        image = gradient(16, 16, alpha=lambda x, y: 255 if x < 8 else 0)
        data, _ = png2gs.encode(image, "ct32", 0)
        self.assertSameImage(png2gs.decode(data), image)

    def test_ct24(self):
        image = gradient(64, 64)
        data, _ = png2gs.encode(image, "ct24", 0)
        self.assertSameImage(png2gs.decode(data), image)

    def test_ct16_keeps_the_top_five_bits(self):
        image = gradient(64, 64)
        decoded = png2gs.decode(png2gs.encode(image, "ct16", 0)[0])
        expected = bytes(c & 0xF8 if i % 4 != 3 else 255 for i, c in enumerate(image.tobytes()))
        self.assertEqual(decoded.tobytes(), expected)

    def test_t8_exact_when_few_colours(self):
        image = gradient(16, 16).quantize(colors=200).convert("RGBA")
        data, info = png2gs.encode(image, "t8", 0)
        self.assertEqual(info["how"], "exact")
        self.assertLessEqual(info["colours"], 200)
        self.assertSameImage(png2gs.decode(data), image)

    def test_t4_exact_when_few_colours(self):
        image = gradient(32, 32).quantize(colors=16).convert("RGBA")
        data, info = png2gs.encode(image, "t4", 0)
        self.assertEqual(info["how"], "exact")
        self.assertSameImage(png2gs.decode(data), image)

    def test_t8_quantizers_bound_the_palette(self):
        image = gradient(64, 64)
        for quantizer in png2gs.QUANTIZERS:
            data, info = png2gs.encode(image, "t8", 0, quantizer=quantizer)
            self.assertEqual(info["how"], quantizer)
            self.assertLessEqual(info["colours"], 256)
            decoded = png2gs.decode(data)
            self.assertLessEqual(len(decoded.getcolors(1 << 16)), 256)

    def test_t4_colours_limit(self):
        data, info = png2gs.encode(gradient(64, 64), "t4", 0, colours=4, quantizer="popular")
        self.assertEqual(info["colours"], 4)
        self.assertLessEqual(len(png2gs.decode(data).getcolors(1 << 16)), 4)

    def test_t8_with_alpha_uses_fastoctree(self):
        image = gradient(64, 64, alpha=lambda x, y: x * 4)
        data, info = png2gs.encode(image, "t8", 0)
        self.assertEqual(info["how"], "fastoctree")
        png2gs.decode(data)

    def test_uvmapping_t8_and_t4(self):
        image = Image.open(UVMAPPING)
        for fmt, pages in (("t8", 32), ("t4", 16)):
            data, info = png2gs.encode(image, fmt, 0, quantizer="popular")
            self.assertEqual(info["pages"], pages)
            decoded = png2gs.decode(data)
            self.assertEqual(decoded.size, (512, 512))
            self.assertLessEqual(len(decoded.getcolors(1 << 16)), png2gs.FORMATS[fmt].colours)


class Placement(unittest.TestCase):
    def test_footprints(self):
        cases = {"ct32": 128, "ct24": 128, "ct16": 64, "t8": 32, "t4": 16}
        image = Image.open(UVMAPPING)
        for fmt, pages in cases.items():
            _, info = png2gs.encode(image, fmt, 0, quantizer="popular" if fmt[0] == "t" else None)
            self.assertEqual(info["pages"], pages, fmt)

    def test_rejects_overflow(self):
        with self.assertRaises(png2gs.Png2GsError):
            png2gs.encode(gradient(64, 64), "ct32", 511)

    def test_rejects_clut_inside_texture(self):
        with self.assertRaises(png2gs.Png2GsError):
            png2gs.encode(gradient(128, 128), "t4", 10, clut_page=10)

    def test_rejects_t8_filling_the_last_pages(self):
        with self.assertRaises(png2gs.Png2GsError):
            png2gs.encode(Image.open(UVMAPPING), "t8", 480)

    def test_rejects_bad_widths(self):
        with self.assertRaises(png2gs.Png2GsError):
            png2gs.encode(gradient(4, 4), "t4", 0)
        with self.assertRaises(png2gs.Png2GsError):
            png2gs.encode(gradient(6, 4), "ct16", 0)

    def test_rejects_direct_colour_options(self):
        with self.assertRaises(png2gs.Png2GsError):
            png2gs.encode(gradient(8, 8), "ct32", 0, colours=16)


if __name__ == "__main__":
    unittest.main()
