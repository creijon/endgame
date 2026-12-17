#!/usr/bin/env python3
# Copyright (c) 2026 Jon Creighton
# SPDX-License-Identifier: AFL-3.0

"""Pre-processes a PNG into a GS texture file (.etx): the texels as the GS takes them, ready to send.

    png2gs.py encode in.png -o out.etx --psm t8 [--colours N]
                                       [--quantize mediancut|maxcoverage|fastoctree|popular] [--dither]
    png2gs.py decode in.etx -o out.png      rebuild the image from the file, for checking
    png2gs.py dump in.etx                   print the header and walk the image data

The file is a 32-byte header followed by GS IMAGE packets, qword aligned: the texels, then the
CLUT if there is one. Nothing in it says where in GS memory the texture goes: that is decided when
it is loaded, and the registers that depend on it (BITBLTBUF, TEX0) are written then
(endgame/graphics/include/graphics/texture.h). The header, little endian:

    offset size  field
    0      4     magic "GSTX"
    4      2     version, 2
    6      2     width in texels
    8      2     height in texels
    10     1     psm: the texture's storage mode (PSMCT32 0x00, PSMCT24 0x01, PSMCT16 0x02,
                 PSMT8 0x13, PSMT4 0x14)
    11     1     cpsm: the CLUT's storage mode (PSMCT32 0x00), 0xFF when there is no CLUT
    12     2     tbw: texture buffer width in units of 64 texels
    14     2     pages: GS pages (8 KB) the texels take, whole page rows tbw wide
    16     4     qwords of texel data, GIFtags included, straight after the header
    20     4     qwords of CLUT data after that, its GIFtag included; 0 when there is no CLUT
    24     8     reserved, 0

The data:

    GIFtag IMAGE, n qwords   as many as needed, each at most 32767 qwords: the texel rows packed
                             as GS p.79, zero padded to a qword
    GIFtag IMAGE, n qwords   the CLUT: PSMCT32, 16x16 in CSM1 order for PSMT8, 8x2 for PSMT4

No GIFtag has EOP: the loader sends BITBLTBUF, TRXPOS, TRXREG and TRXDIR before each of the two and
TEXFLUSH, with EOP, after them.

Alpha: PNG alpha 0..255 becomes 0..0x80, the GS's 1.0; an RGB PNG gets 0x80 everywhere. In PSMCT16
the A bit is set for PNG alpha >= 128. PSMCT24 and the indexed formats carry alpha in TEXA or the
CLUT. The texel rows go to the GS unswizzled: the host-to-local transfer lays them out in local
memory itself.
"""

import argparse
import math
import struct
import sys
from dataclasses import dataclass

from PIL import Image

MAGIC = b"GSTX"
VERSION = 2
HEADER_FORMAT = "<4sHHHBBHHIIQ"
HEADER_SIZE = struct.calcsize(HEADER_FORMAT)
NO_CLUT = 0xFF

QWORD = 16
VRAM_PAGES = 512
MAX_NLOOP = 0x7FFF  # NLOOP is 15 bits, so one IMAGE GIFtag carries at most this many qwords

GIF_IMAGE = 2

PSMCT32 = 0x00

QUANTIZERS = ("mediancut", "maxcoverage", "fastoctree", "popular")


class Png2GsError(Exception):
    pass


@dataclass(frozen=True)
class Format:
    name: str
    psm: int
    bits: int  # per texel
    page_width: int  # texels per GS page (GS p.162-169)
    page_height: int
    width_multiple: int  # host-to-local transfer widths must be a multiple of this (GS p.76)
    colours: int  # CLUT entries, 0 for direct colour


FORMATS = {
    "ct32": Format("PSMCT32", 0x00, 32, 64, 32, 2, 0),
    "ct24": Format("PSMCT24", 0x01, 24, 64, 32, 8, 0),
    "ct16": Format("PSMCT16", 0x02, 16, 64, 64, 4, 0),
    "t8": Format("PSMT8", 0x13, 8, 128, 64, 8, 256),
    "t4": Format("PSMT4", 0x14, 4, 128, 128, 8, 16),
}
FORMAT_BY_PSM = {fmt.psm: fmt for fmt in FORMATS.values()}


def gs_alpha(a):
    """PNG alpha 0..255 to GS alpha 0..0x80 (0x80 = 1.0)."""
    return (a * 128 + 127) // 255


def png_alpha(a):
    """GS alpha 0..0x80 back to PNG alpha; the inverse of gs_alpha for its outputs."""
    return min(255, (a * 255 + 64) // 128)


GS_ALPHA = bytes(gs_alpha(a) for a in range(256))
PNG_ALPHA = bytes(png_alpha(a) for a in range(256))


# --- the GIFtag (EE p.149) ---


def giftag(nloop, eop, flg, nreg=0, regs=0):
    low = (nloop & 0x7FFF) | (eop & 1) << 15 | (flg & 3) << 58 | (nreg & 0xF) << 60
    return struct.pack("<QQ", low, regs)


@dataclass
class Header:
    width: int
    height: int
    psm: int
    cpsm: int
    tbw: int
    pages: int
    texel_qwords: int
    clut_qwords: int
    reserved: int = 0

    def pack(self):
        return struct.pack(
            HEADER_FORMAT,
            MAGIC,
            VERSION,
            self.width,
            self.height,
            self.psm,
            self.cpsm,
            self.tbw,
            self.pages,
            self.texel_qwords,
            self.clut_qwords,
            self.reserved,
        )

    @classmethod
    def unpack(cls, data):
        if len(data) < HEADER_SIZE:
            raise Png2GsError("file shorter than a header")
        fields = struct.unpack(HEADER_FORMAT, data[:HEADER_SIZE])
        if fields[0] != MAGIC:
            raise Png2GsError("not a GSTX file")
        if fields[1] != VERSION:
            raise Png2GsError(f"version {fields[1]}, this tool reads version {VERSION}")
        return cls(*fields[2:])


# --- texel packing (GS p.79) ---


def texels_ct32(rgba):
    out = bytearray(rgba)
    out[3::4] = out[3::4].translate(GS_ALPHA)
    return bytes(out)


def texels_ct24(rgba):
    out = bytearray(rgba)
    del out[3::4]
    return bytes(out)


def texels_ct16(rgba):
    words = [
        (r >> 3) | (g >> 3) << 5 | (b >> 3) << 10 | (a >= 128) << 15
        for r, g, b, a in struct.iter_unpack("<BBBB", rgba)
    ]
    return struct.pack(f"<{len(words)}H", *words)


def pack_nibbles(indices):
    """PSMT4: the texel with the lower x in the low nibble."""
    return bytes(indices[i] | indices[i + 1] << 4 for i in range(0, len(indices), 2))


def unpack_nibbles(data, count):
    out = bytearray(count)
    for i in range(count):
        out[i] = (data[i // 2] >> (4 * (i % 2))) & 0xF
    return bytes(out)


def clut_image_order(entries):
    """CLUT entry held by each pixel of the CLUT image, in raster order (CSM1, GS p.30 and p.56).

    256 entries are a 16x16 PSMCT32 image in 8x2 cells of 16 consecutive entries: row 0 holds
    00-07 then 10-17, row 1 holds 08-0f then 18-1f, and so on. 16 entries are an 8x2 image in
    plain order."""
    if entries == 256:
        return [16 * ((y // 2) * 2 + x // 8) + 8 * (y % 2) + x % 8 for y in range(16) for x in range(16)]
    return list(range(entries))


def clut_image_size(entries):
    return (16, 16) if entries == 256 else (8, 2)


# --- palettes ---


def uniform_alpha(image):
    low, high = image.getchannel("A").getextrema()
    return low if low == high else None


def palette_and_indices(image, colours, quantizer, dither):
    """Reduces an RGBA image to at most `colours` colours.

    Returns (palette, indices, how): palette as (r, g, b, a) with PNG alpha, one index byte per
    texel, and the method used. An image that already has no more than `colours` colours keeps
    them exactly, most frequent first."""
    counts = image.getcolors(colours)
    if counts is not None:
        counts.sort(key=lambda entry: (-entry[0], entry[1]))
        palette = [colour for _, colour in counts]
        lookup = {colour: index for index, colour in enumerate(palette)}
        indices = bytes(lookup[pixel] for pixel in struct.iter_unpack("<BBBB", image.tobytes()))
        return palette, indices, "exact"

    alpha = uniform_alpha(image)
    if quantizer is None:
        quantizer = "mediancut" if alpha is not None else "fastoctree"
    dither_mode = Image.Dither.FLOYDSTEINBERG if dither else Image.Dither.NONE

    if quantizer == "fastoctree":
        quantized = image.quantize(colors=colours, method=Image.Quantize.FASTOCTREE, dither=dither_mode)
    else:
        if alpha is None:
            raise Png2GsError(f"{quantizer} reduces RGB only and this image has varying alpha; use fastoctree")
        rgb = image.convert("RGB")
        if quantizer == "popular":
            # The most frequent colours, kept exactly, with every other pixel mapped to the nearest
            # of them. Suits flat-coloured art, where median cut merges the main colours.
            top = sorted(rgb.getcolors(1 << 24), key=lambda entry: (-entry[0], entry[1]))[:colours]
            flat = [component for _, colour in top for component in colour]
            flat += list(top[-1][1]) * (256 - len(top))  # pad with the last colour, remapped below
            palette_image = Image.new("P", (1, 1))
            palette_image.putpalette(flat)
            quantized = rgb.quantize(palette=palette_image, dither=dither_mode)
            indices = bytes(min(index, len(top) - 1) for index in quantized.tobytes())
            palette = [colour + (alpha,) for _, colour in top]
            return palette, indices, quantizer
        method = Image.Quantize.MEDIANCUT if quantizer == "mediancut" else Image.Quantize.MAXCOVERAGE
        quantized = rgb.quantize(colors=colours, method=method, dither=dither_mode)

    indices = quantized.tobytes()
    used = max(indices) + 1
    if used > colours:
        raise Png2GsError(f"quantizer returned {used} colours for a {colours}-colour CLUT")
    flat = quantized.getpalette("RGBA")
    palette = [tuple(flat[4 * i : 4 * i + 4]) for i in range(used)]
    if alpha is not None:
        palette = [(r, g, b, alpha) for r, g, b, _ in palette]
    return palette, indices, quantizer


# --- the image data ---


def image_data(data):
    """The data of one host-to-local transfer as IMAGE packets: GIFtags, each with its qwords."""
    if len(data) % QWORD:
        data += bytes(QWORD - len(data) % QWORD)
    qwords = len(data) // QWORD
    out = bytearray()
    for start in range(0, qwords, MAX_NLOOP):
        count = min(MAX_NLOOP, qwords - start)
        out += giftag(count, 0, GIF_IMAGE)
        out += data[start * QWORD : (start + count) * QWORD]
    return bytes(out)


def page_footprint(fmt, height, tbw):
    """Pages a texture occupies from its base: whole page rows, tbw wide."""
    pages_per_row = max(1, tbw * 64 // fmt.page_width)
    return pages_per_row * math.ceil(height / fmt.page_height)


def encode(image, format_name, colours=None, quantizer=None, dither=False):
    """Returns (file bytes, info dict) for a PIL image."""
    fmt = FORMATS[format_name]
    width, height = image.size
    if not 1 <= width <= 1024 or not 1 <= height <= 1024:
        raise Png2GsError(f"{width}x{height}: GS textures are 1 to 1024 texels a side")
    if width % fmt.width_multiple:
        raise Png2GsError(f"{fmt.name} transfers need a width that is a multiple of {fmt.width_multiple} texels, not {width}")
    if quantizer is not None and quantizer not in QUANTIZERS:
        raise Png2GsError(f"unknown quantizer {quantizer}")

    rgba = image.convert("RGBA")
    tbw = max(1, math.ceil(width / 64))
    if fmt.bits <= 8 and tbw % 2:
        tbw += 1  # 8- and 4-bit buffers are a multiple of 128 texels wide (GS p.27)
    footprint = page_footprint(fmt, height, tbw)
    if footprint >= VRAM_PAGES:
        raise Png2GsError(f"{footprint} pages: local memory is {VRAM_PAGES} pages, and the display's buffers are in it")

    info = {
        "width": width,
        "height": height,
        "format": fmt.name,
        "pages": footprint,
        "tbw": tbw,
        "power_of_two": width & (width - 1) == 0 and height & (height - 1) == 0,
        "colours": 0,
        "how": "direct",
    }

    clut = b""
    cpsm = NO_CLUT
    if fmt.colours:
        wanted = colours if colours is not None else fmt.colours
        if not 2 <= wanted <= fmt.colours:
            raise Png2GsError(f"{fmt.name} holds 2 to {fmt.colours} colours, not {wanted}")
        palette, indices, how = palette_and_indices(rgba, wanted, quantizer, dither)
        texels = indices if fmt.bits == 8 else pack_nibbles(indices)
        entries = palette + [(0, 0, 0, 0)] * (fmt.colours - len(palette))
        clut = image_data(
            bytes(
                component
                for entry in clut_image_order(fmt.colours)
                for component in (entries[entry][0], entries[entry][1], entries[entry][2], gs_alpha(entries[entry][3]))
            )
        )
        cpsm = PSMCT32
        info.update(colours=len(palette), how=how)
    else:
        if colours is not None or quantizer is not None:
            raise Png2GsError(f"{fmt.name} is direct colour; --colours and --quantize apply to t8 and t4")
        texels = {32: texels_ct32, 24: texels_ct24, 16: texels_ct16}[fmt.bits](rgba.tobytes())

    texels = image_data(texels)
    header = Header(
        width=width,
        height=height,
        psm=fmt.psm,
        cpsm=cpsm,
        tbw=tbw,
        pages=footprint,
        texel_qwords=len(texels) // QWORD,
        clut_qwords=len(clut) // QWORD,
    )
    info["qwords"] = header.texel_qwords + header.clut_qwords
    return header.pack() + texels + clut, info


# --- reading it back ---


@dataclass
class ImageData:
    data: bytes  # what the IMAGE packets carry, their GIFtags taken out
    image_tags: int


def read_images(block, what):
    """The data of a run of IMAGE packets that fills block exactly."""
    data = bytearray()
    count = 0
    position = 0
    while position < len(block):
        low, regs = struct.unpack_from("<QQ", block, position)
        position += QWORD
        nloop = low & 0x7FFF
        if low >> 58 & 3 != GIF_IMAGE:
            raise Png2GsError(f"{what}: the GIFtag at qword {position // QWORD - 1} is not IMAGE")
        if low >> 15 & 1:
            raise Png2GsError(f"{what}: an IMAGE GIFtag has EOP")
        if position + nloop * QWORD > len(block):
            raise Png2GsError(f"{what}: the data ends inside an IMAGE packet")
        data += block[position : position + nloop * QWORD]
        position += nloop * QWORD
        count += 1
    return ImageData(bytes(data), count)


def parse(data):
    """Returns (header, texels, clut): the last two as ImageData, clut None without one."""
    header = Header.unpack(data)
    body = data[HEADER_SIZE:]
    texel_bytes = header.texel_qwords * QWORD
    clut_bytes = header.clut_qwords * QWORD
    if len(body) != texel_bytes + clut_bytes:
        raise Png2GsError(
            f"{len(body)} bytes after the header, which says {header.texel_qwords} + {header.clut_qwords} qwords"
        )
    if (header.cpsm == NO_CLUT) != (header.clut_qwords == 0):
        raise Png2GsError("cpsm and the CLUT's length disagree")
    texels = read_images(body[:texel_bytes], "texels")
    clut = read_images(body[texel_bytes:], "CLUT") if clut_bytes else None
    return header, texels, clut


def decode(data):
    """The image a .etx file describes, as an RGBA PIL image."""
    header, texel_data, clut = parse(data)
    fmt = FORMAT_BY_PSM.get(header.psm)
    if fmt is None:
        raise Png2GsError(f"unknown psm 0x{header.psm:02x}")
    width, height = header.width, header.height
    count = width * height
    texels = texel_data.data
    if fmt.bits == 32:
        rgba = bytearray(texels[: count * 4])
        rgba[3::4] = rgba[3::4].translate(PNG_ALPHA)
    elif fmt.bits == 24:
        return Image.frombytes("RGB", (width, height), texels[: count * 3]).convert("RGBA")
    elif fmt.bits == 16:
        rgba = bytearray()
        for (word,) in struct.iter_unpack("<H", texels[: count * 2]):
            rgba += bytes(((word & 31) << 3, (word >> 5 & 31) << 3, (word >> 10 & 31) << 3, 255 if word >> 15 else 0))
    else:
        if clut is None:
            raise Png2GsError("indexed texture without a CLUT")
        clut_data = clut.data
        entries = [None] * fmt.colours
        for pixel, entry in enumerate(clut_image_order(fmt.colours)):
            r, g, b, a = clut_data[pixel * 4 : pixel * 4 + 4]
            entries[entry] = bytes((r, g, b, png_alpha(a)))
        indices = texels[:count] if fmt.bits == 8 else unpack_nibbles(texels, count)
        rgba = b"".join(entries[index] for index in indices)
    return Image.frombytes("RGBA", (width, height), bytes(rgba))


def dump(data, out=sys.stdout):
    header, texels, clut = parse(data)
    fmt = FORMAT_BY_PSM.get(header.psm)
    print(f"{header.width}x{header.height} {fmt.name if fmt else hex(header.psm)}", file=out)
    print(f"tbw {header.tbw} ({header.tbw * 64} texels), {header.pages} pages", file=out)
    print(f"texels: {header.texel_qwords} qwords in {texels.image_tags} IMAGE packets", file=out)
    if clut is not None:
        clut_width, clut_height = clut_image_size(fmt.colours) if fmt else (0, 0)
        print(
            f"clut: psm 0x{header.cpsm:02x}, {clut_width}x{clut_height}, {header.clut_qwords} qwords in {clut.image_tags} IMAGE packets",
            file=out,
        )


# --- command line ---


def main(argv=None):
    parser = argparse.ArgumentParser(description="PNG to GS texture file, and back for checking")
    commands = parser.add_subparsers(dest="command", required=True)

    enc = commands.add_parser("encode", help="write a .etx from a PNG")
    enc.add_argument("input")
    enc.add_argument("-o", "--output", required=True)
    enc.add_argument("--psm", required=True, choices=FORMATS.keys(), help="GS storage mode of the texture")
    enc.add_argument("--colours", type=int, help="CLUT entries to use, up to 256 for t8 and 16 for t4")
    enc.add_argument(
        "--quantize",
        choices=QUANTIZERS,
        help="colour reduction: mediancut (default for opaque images), maxcoverage, fastoctree (default with alpha), popular (keeps the most frequent colours exactly)",
    )
    enc.add_argument("--dither", action="store_true", help="Floyd-Steinberg dither while reducing colours")

    dec = commands.add_parser("decode", help="rebuild the PNG a .etx describes")
    dec.add_argument("input")
    dec.add_argument("-o", "--output", required=True)

    dmp = commands.add_parser("dump", help="print the header and what the image data holds")
    dmp.add_argument("input")

    args = parser.parse_args(argv)
    try:
        if args.command == "encode":
            image = Image.open(args.input)
            data, info = encode(image, args.psm, args.colours, args.quantize, args.dither)
            with open(args.output, "wb") as out:
                out.write(data)
            if not info["power_of_two"]:
                print(f"png2gs: warning: {info['width']}x{info['height']} is not a power of two; TEX0 rounds TW/TH up", file=sys.stderr)
            colours = f", {info['colours']} colours ({info['how']})" if info["colours"] else ""
            print(
                f"{args.input}: {info['width']}x{info['height']} {info['format']}, {info['pages']} pages{colours}, "
                f"{info['qwords']} qwords -> {args.output} ({len(data)} bytes)"
            )
        elif args.command == "decode":
            with open(args.input, "rb") as inp:
                decode(inp.read()).save(args.output)
        else:
            with open(args.input, "rb") as inp:
                dump(inp.read())
    except (Png2GsError, OSError) as error:
        sys.exit(f"png2gs: {error}")


if __name__ == "__main__":
    main()
