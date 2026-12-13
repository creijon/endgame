#!/usr/bin/env python3
# Copyright (c) 2026 Jon Creighton
# SPDX-License-Identifier: AFL-3.0

"""Pre-processes a PNG into a GS texture file (.gst) that the EE can send to the GS as it stands.

    png2gs.py encode in.png -o out.gst --psm t8 --page 480 [--clut-page N] [--colours N]
                                       [--quantize mediancut|maxcoverage|fastoctree|popular] [--dither]
    png2gs.py decode in.gst -o out.png      rebuild the image from the file, for checking
    png2gs.py dump in.gst                   print the header and walk the packet

The file is a 32-byte header followed by one GS packet, qword aligned, that uploads the texture
and its CLUT if it has one and ends with TEXFLUSH. The header, little endian:

    offset size  field
    0      4     magic "GSTX"
    4      2     version, 1
    6      2     width in texels
    8      2     height in texels
    10     1     psm: the texture's storage mode (PSMCT32 0x00, PSMCT24 0x01, PSMCT16 0x02,
                 PSMT8 0x13, PSMT4 0x14)
    11     1     cpsm: the CLUT's storage mode (PSMCT32 0x00), 0xFF when there is no CLUT
    12     2     tbp: texture base pointer in 64-word blocks (page * 32)
    14     2     tbw: texture buffer width in units of 64 texels
    16     2     cbp: CLUT base pointer in 64-word blocks, 0 when there is no CLUT
    18     2     offset of the packet from the start of the file, in bytes (32)
    20     4     length of the packet in qwords
    24     8     TEX0 for this texture: TCC=1 (RGBA), TFX=0 (modulate), CSM1, CSA=0, CLD=1 with
                 a CLUT; the sample masks in whatever it wants different

The packet suits PATH3 (GIF channel) as it is, or PATH2 wrapped in DIRECT VIFcodes:

    GIFtag PACKED, 4 x A+D: BITBLTBUF (DBP, DBW, DPSM), TRXPOS (0, 0), TRXREG (width, height),
                            TRXDIR (host to local)
    GIFtag IMAGE, n qwords   as many as needed, each at most 32767 qwords: the texel rows packed
                             as GS p.79, zero padded to a qword
    the same two again for the CLUT: PSMCT32, 16x16 in CSM1 order for PSMT8, 8x2 for PSMT4
    GIFtag PACKED, 1 x A+D, EOP: TEXFLUSH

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
VERSION = 1
HEADER_FORMAT = "<4sHHHBBHHHHIQ"
HEADER_SIZE = struct.calcsize(HEADER_FORMAT)
NO_CLUT = 0xFF

QWORD = 16
VRAM_PAGES = 512
BLOCKS_PER_PAGE = 32
MAX_NLOOP = 0x7FFF  # NLOOP is 15 bits, so one IMAGE GIFtag carries at most this many qwords

GIF_PACKED = 0
GIF_IMAGE = 2
GIF_AD = 0xE

REG_TEXFLUSH = 0x3F
REG_BITBLTBUF = 0x50
REG_TRXPOS = 0x51
REG_TRXREG = 0x52
REG_TRXDIR = 0x53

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


# --- register and tag encoders (GS p.79, p.125, p.144-146; GIFtag EE p.149) ---


def giftag(nloop, eop, flg, nreg=0, regs=0):
    low = (nloop & 0x7FFF) | (eop & 1) << 15 | (flg & 3) << 58 | (nreg & 0xF) << 60
    return struct.pack("<QQ", low, regs)


def ad(reg, value):
    return struct.pack("<QQ", value, reg)


def bitbltbuf(dbp, dbw, dpsm):
    # DBP[45:32], DBW[53:48], DPSM[61:56] (GS p.133). The source fields in the low half stay 0:
    # the host is the source.
    return (dbp & 0x3FFF) << 32 | (dbw & 0x3F) << 48 | (dpsm & 0x3F) << 56


def trxreg(width, height):
    return (width & 0xFFF) | (height & 0xFFF) << 32


def tex0(tbp, tbw, psm, tw, th, tcc, tfx, cbp, cpsm, csm, csa, cld):
    return (
        (tbp & 0x3FFF)
        | (tbw & 0x3F) << 14
        | (psm & 0x3F) << 20
        | (tw & 0xF) << 26
        | (th & 0xF) << 30
        | (tcc & 1) << 34
        | (tfx & 3) << 35
        | (cbp & 0x3FFF) << 37
        | (cpsm & 0xF) << 51
        | (csm & 1) << 55
        | (csa & 0x1F) << 56
        | (cld & 7) << 61
    )


def log2_size(n):
    """TW/TH: the power of two that covers n texels."""
    return max(0, math.ceil(math.log2(n)))


@dataclass
class Header:
    width: int
    height: int
    psm: int
    cpsm: int
    tbp: int
    tbw: int
    cbp: int
    packet_offset: int
    packet_qwords: int
    tex0: int

    def pack(self):
        return struct.pack(
            HEADER_FORMAT,
            MAGIC,
            VERSION,
            self.width,
            self.height,
            self.psm,
            self.cpsm,
            self.tbp,
            self.tbw,
            self.cbp,
            self.packet_offset,
            self.packet_qwords,
            self.tex0,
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


# --- the packet ---


def transfer(dbp, dbw, dpsm, width, height, data):
    """One host-to-local transfer: the four registers, then IMAGE tags with the data."""
    if len(data) % QWORD:
        data += bytes(QWORD - len(data) % QWORD)
    qwords = len(data) // QWORD
    out = bytearray(giftag(4, 0, GIF_PACKED, 1, GIF_AD))
    out += ad(REG_BITBLTBUF, bitbltbuf(dbp, dbw, dpsm))
    out += ad(REG_TRXPOS, 0)
    out += ad(REG_TRXREG, trxreg(width, height))
    out += ad(REG_TRXDIR, 0)
    for start in range(0, qwords, MAX_NLOOP):
        count = min(MAX_NLOOP, qwords - start)
        out += giftag(count, 0, GIF_IMAGE)
        out += data[start * QWORD : (start + count) * QWORD]
    return bytes(out)


def page_footprint(fmt, height, tbw):
    """Pages a texture occupies from its base: whole page rows, tbw wide."""
    pages_per_row = max(1, tbw * 64 // fmt.page_width)
    return pages_per_row * math.ceil(height / fmt.page_height)


def encode(image, format_name, page, clut_page=None, colours=None, quantizer=None, dither=False):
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
    if page < 0 or page + footprint > VRAM_PAGES:
        raise Png2GsError(f"pages {page}..{page + footprint - 1} do not fit in the {VRAM_PAGES} pages of local memory")
    tbp = page * BLOCKS_PER_PAGE

    info = {
        "width": width,
        "height": height,
        "format": fmt.name,
        "page": page,
        "pages": footprint,
        "tbw": tbw,
        "power_of_two": width & (width - 1) == 0 and height & (height - 1) == 0,
        "colours": 0,
        "how": "direct",
        "clut_page": None,
    }

    clut = None
    cbp = 0
    cpsm = NO_CLUT
    if fmt.colours:
        wanted = colours if colours is not None else fmt.colours
        if not 2 <= wanted <= fmt.colours:
            raise Png2GsError(f"{fmt.name} holds 2 to {fmt.colours} colours, not {wanted}")
        palette, indices, how = palette_and_indices(rgba, wanted, quantizer, dither)
        texels = indices if fmt.bits == 8 else pack_nibbles(indices)
        entries = palette + [(0, 0, 0, 0)] * (fmt.colours - len(palette))
        clut = bytes(
            component
            for entry in clut_image_order(fmt.colours)
            for component in (entries[entry][0], entries[entry][1], entries[entry][2], gs_alpha(entries[entry][3]))
        )
        if clut_page is None:
            clut_page = page + footprint
        if clut_page < 0 or clut_page >= VRAM_PAGES:
            raise Png2GsError(f"CLUT page {clut_page} is outside local memory")
        if page <= clut_page < page + footprint:
            raise Png2GsError(f"CLUT page {clut_page} lies inside the texture's pages {page}..{page + footprint - 1}")
        cbp = clut_page * BLOCKS_PER_PAGE
        cpsm = PSMCT32
        info.update(colours=len(palette), how=how, clut_page=clut_page)
    else:
        if colours is not None or quantizer is not None:
            raise Png2GsError(f"{fmt.name} is direct colour; --colours and --quantize apply to t8 and t4")
        texels = {32: texels_ct32, 24: texels_ct24, 16: texels_ct16}[fmt.bits](rgba.tobytes())

    packet = transfer(tbp, tbw, fmt.psm, width, height, texels)
    if clut is not None:
        clut_width, clut_height = clut_image_size(fmt.colours)
        packet += transfer(cbp, 1, PSMCT32, clut_width, clut_height, clut)
    packet += giftag(1, 1, GIF_PACKED, 1, GIF_AD) + ad(REG_TEXFLUSH, 0)

    header = Header(
        width=width,
        height=height,
        psm=fmt.psm,
        cpsm=cpsm,
        tbp=tbp,
        tbw=tbw,
        cbp=cbp,
        packet_offset=HEADER_SIZE,
        packet_qwords=len(packet) // QWORD,
        tex0=tex0(
            tbp,
            tbw,
            fmt.psm,
            log2_size(width),
            log2_size(height),
            1,
            0,
            cbp,
            PSMCT32,
            0,
            0,
            1 if clut is not None else 0,
        ),
    )
    info["packet_qwords"] = header.packet_qwords
    return header.pack() + packet, info


# --- reading it back ---


@dataclass
class Transfer:
    dbp: int
    dbw: int
    dpsm: int
    width: int
    height: int
    data: bytes
    image_tags: int = 0


def parse(data):
    """Returns (header, transfers, texflush seen). Only the packet shapes encode() writes are read."""
    header = Header.unpack(data)
    packet = data[header.packet_offset :]
    if len(packet) != header.packet_qwords * QWORD:
        raise Png2GsError(f"packet is {len(packet)} bytes, header says {header.packet_qwords} qwords")
    registers = {}
    transfers = []
    texflush = False
    position = 0
    while position < len(packet):
        low, regs = struct.unpack_from("<QQ", packet, position)
        position += QWORD
        nloop = low & 0x7FFF
        eop = low >> 15 & 1
        flg = low >> 58 & 3
        nreg = low >> 60 & 0xF
        if flg == GIF_PACKED:
            if nreg != 1 or regs & 0xF != GIF_AD:
                raise Png2GsError(f"PACKED tag at qword {position // QWORD - 1} is not A+D only")
            for _ in range(nloop):
                value, reg = struct.unpack_from("<QQ", packet, position)
                position += QWORD
                reg &= 0xFF
                if reg == REG_TRXDIR:
                    if value & 3 != 0:
                        raise Png2GsError("TRXDIR is not host to local")
                    bltbuf = registers.get(REG_BITBLTBUF, 0)
                    region = registers.get(REG_TRXREG, 0)
                    transfers.append(
                        Transfer(
                            dbp=bltbuf >> 32 & 0x3FFF,
                            dbw=bltbuf >> 48 & 0x3F,
                            dpsm=bltbuf >> 56 & 0x3F,
                            width=region & 0xFFF,
                            height=region >> 32 & 0xFFF,
                            data=b"",
                        )
                    )
                elif reg == REG_TEXFLUSH:
                    texflush = True
                else:
                    registers[reg] = value
        elif flg == GIF_IMAGE:
            if not transfers:
                raise Png2GsError("IMAGE data before any TRXDIR")
            transfers[-1].data += packet[position : position + nloop * QWORD]
            transfers[-1].image_tags += 1
            position += nloop * QWORD
        else:
            raise Png2GsError(f"unexpected GIFtag FLG {flg}")
        if eop and position != len(packet):
            raise Png2GsError("EOP before the end of the packet")
    if position != len(packet):
        raise Png2GsError("packet ends inside a tag")
    if not eop:
        raise Png2GsError("the last tag has no EOP")
    return header, transfers, texflush


def decode(data):
    """The image a .gst file describes, as an RGBA PIL image."""
    header, transfers, _ = parse(data)
    fmt = FORMAT_BY_PSM.get(header.psm)
    if fmt is None:
        raise Png2GsError(f"unknown psm 0x{header.psm:02x}")
    width, height = header.width, header.height
    count = width * height
    texels = transfers[0].data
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
        if len(transfers) < 2:
            raise Png2GsError("indexed texture without a CLUT transfer")
        clut_data = transfers[1].data
        entries = [None] * fmt.colours
        for pixel, entry in enumerate(clut_image_order(fmt.colours)):
            r, g, b, a = clut_data[pixel * 4 : pixel * 4 + 4]
            entries[entry] = bytes((r, g, b, png_alpha(a)))
        indices = texels[:count] if fmt.bits == 8 else unpack_nibbles(texels, count)
        rgba = b"".join(entries[index] for index in indices)
    return Image.frombytes("RGBA", (width, height), bytes(rgba))


def dump(data, out=sys.stdout):
    header, transfers, texflush = parse(data)
    fmt = FORMAT_BY_PSM.get(header.psm)
    print(f"{header.width}x{header.height} {fmt.name if fmt else hex(header.psm)}", file=out)
    print(f"tbp {header.tbp} (page {header.tbp // BLOCKS_PER_PAGE}), tbw {header.tbw} ({header.tbw * 64} texels)", file=out)
    if header.cpsm != NO_CLUT:
        print(f"clut psm 0x{header.cpsm:02x}, cbp {header.cbp} (page {header.cbp // BLOCKS_PER_PAGE})", file=out)
    print(f"packet at {header.packet_offset}, {header.packet_qwords} qwords; tex0 {header.tex0:016x}", file=out)
    for index, item in enumerate(transfers):
        item_fmt = FORMAT_BY_PSM.get(item.dpsm)
        print(
            f"transfer {index}: {item.width}x{item.height} {item_fmt.name if item_fmt else hex(item.dpsm)} to block {item.dbp}"
            f" (page {item.dbp // BLOCKS_PER_PAGE}), dbw {item.dbw}, {len(item.data) // QWORD} qwords in {item.image_tags} IMAGE tags",
            file=out,
        )
    print("texflush" if texflush else "no texflush", file=out)


# --- command line ---


def main(argv=None):
    parser = argparse.ArgumentParser(description="PNG to GS texture file, and back for checking")
    commands = parser.add_subparsers(dest="command", required=True)

    enc = commands.add_parser("encode", help="write a .gst from a PNG")
    enc.add_argument("input")
    enc.add_argument("-o", "--output", required=True)
    enc.add_argument("--psm", required=True, choices=FORMATS.keys(), help="GS storage mode of the texture")
    enc.add_argument("--page", required=True, type=int, help="first GS page of the texture (8 KB each, 0..511)")
    enc.add_argument("--clut-page", type=int, help="GS page of the CLUT; by default the page after the texture")
    enc.add_argument("--colours", type=int, help="CLUT entries to use, up to 256 for t8 and 16 for t4")
    enc.add_argument(
        "--quantize",
        choices=QUANTIZERS,
        help="colour reduction: mediancut (default for opaque images), maxcoverage, fastoctree (default with alpha), popular (keeps the most frequent colours exactly)",
    )
    enc.add_argument("--dither", action="store_true", help="Floyd-Steinberg dither while reducing colours")

    dec = commands.add_parser("decode", help="rebuild the PNG a .gst describes")
    dec.add_argument("input")
    dec.add_argument("-o", "--output", required=True)

    dmp = commands.add_parser("dump", help="print the header and the packet's transfers")
    dmp.add_argument("input")

    args = parser.parse_args(argv)
    try:
        if args.command == "encode":
            image = Image.open(args.input)
            data, info = encode(
                image, args.psm, args.page, args.clut_page, args.colours, args.quantize, args.dither
            )
            with open(args.output, "wb") as out:
                out.write(data)
            if not info["power_of_two"]:
                print(f"png2gs: warning: {info['width']}x{info['height']} is not a power of two; TEX0 rounds TW/TH up", file=sys.stderr)
            last = info["page"] + info["pages"] - 1
            colours = f", {info['colours']} colours ({info['how']}), CLUT page {info['clut_page']}" if info["colours"] else ""
            print(
                f"{args.input}: {info['width']}x{info['height']} {info['format']} at pages {info['page']}..{last}{colours}, "
                f"{info['packet_qwords']} qwords -> {args.output} ({len(data)} bytes)"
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
