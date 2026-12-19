#!/usr/bin/env python3
# Copyright (c) 2026 Jon Creighton
# SPDX-License-Identifier: AFL-3.0

"""Reads a .ems mesh (endgame/graphics/include/graphics/mesh.h) back on the host by doing what the PS2 does
with one. The DMA chain is walked tag by tag as the DMAC walks a source chain; the VIFcodes go
through as much of VIF1 as a mesh uses (STCYCL, ITOP, UNPACK V4-32 and V4-8, MSCNT, and the double buffer's
TOPS and TOP); and each time the microprogram would be started, the vertices it would find at TOP
are taken out of VU memory. The triangles then follow from the kick words and the winding rule.

Written from the format's description and sharing nothing with the exporter, so that the tests
(test_godot_mesh.py) compare two readings of the format. Also a command:

    python3 tests/vum.py mesh.ems      prints the header and what the strips cost
"""

import collections
import struct
import sys

MAGIC = b"VUMS"
VERSION = 3
HEADER = struct.Struct("<4sHHIHHHHIII4f4f4f")

POSITION, NORMAL, ST0, ST1, COLOR = 1, 2, 4, 8, 16
KICK = 0x00000000
NO_KICK = 0x47008000
VU_MEM_QWORDS = 1024

# DMAtag ids (EE User's Manual 5.6) and VIFcode commands (6.4).
DMA_CNT, DMA_RET = 1, 6
VIF_NOP, VIF_STCYCL, VIF_ITOP, VIF_MSCNT, VIF_UNPACK_V4_32, VIF_UNPACK_V4_8 = 0x00, 0x01, 0x04, 0x17, 0x6C, 0x6E


class Error(Exception):
    pass


def f32(bits):
    return struct.unpack("<f", struct.pack("<I", bits))[0]


Header = collections.namedtuple(
    "Header",
    "magic version chain_offset chain_qwords attributes group_qwords packet_vertices packet_qwords "
    "packet_count vertex_count triangle_count bounds_min bounds_max sphere",
)

# A vertex as VU memory holds it. position, normal and the texture coordinates are tuples of bit
# patterns (so that equal means equal), color is (r, g, b, a) integers; what the file does not
# carry is None. kick is the kick word.
Vertex = collections.namedtuple("Vertex", "position kick normal st0 st1 color")


def vertex_key(vertex):
    """Everything about a vertex but whether it draws."""
    return (vertex.position, vertex.normal, vertex.st0, vertex.st1, vertex.color)


def floats(words):
    return tuple(f32(w) for w in words)


def read_header(data):
    if len(data) < HEADER.size:
        raise Error("shorter than a header")
    f = HEADER.unpack_from(data)
    header = Header(*f[:11], f[11:15], f[15:19], f[19:23])
    if header.magic != MAGIC:
        raise Error("no VUMS magic")
    if header.version != VERSION:
        raise Error(f"version {header.version}, not {VERSION}")
    return header


def group_qwords(attributes):
    """Qwords a group of four vertices takes: x y z kick, nx ny nz, s t for each set of texture
    coordinates, then a qword a vertex for the colours."""
    return (4 + (3 if attributes & NORMAL else 0) + sum(2 for bit in (ST0, ST1) if attributes & bit)
            + (4 if attributes & COLOR else 0))


class Vif1:
    """VIF1 and VU1's data memory, as far as a mesh goes. on_start is called each time the
    microprogram is started, after ITOP and TOP have been latched."""

    def __init__(self, base, offset):
        self.memory = [None] * (VU_MEM_QWORDS * 4)  # words; None until written
        self.base = base & 0x3FF
        self.ofst = offset & 0x3FF
        self.tops = self.base  # as BASE then OFFSET leave it (EE User's Manual 6.3.8)
        self.dbf = 0
        self.top = None
        self.itops = 0
        self.itop = None
        self.cycle = None
        self.on_start = None
        self.codes = []  # the names of the VIFcodes met, in order
        self.unpacks = []  # of each UNPACK: (address less TOPS, qwords, FLG, data on a qword boundary)
        self.formats = []  # of each UNPACK: "V4-32" or "V4-8", and the (CL, WL) it was written with
        self.filled = []  # addresses less TOPS written since the microprogram last started
        self.tops_at_unpack = 0  # what the UNPACK being filled adds to its address
        self.pending = None  # an UNPACK still waiting for data: [address, qwords written, qwords left, words so far, words a qword, cycle]

    def start(self):
        """MSCAL, MSCALF or MSCNT: the buffers change over and the microprogram runs."""
        self.itop = self.itops
        self.top = self.tops
        self.tops = self.base if self.dbf else (self.base + self.ofst) & 0x3FF
        self.dbf ^= 1
        if self.on_start:
            self.on_start(self)
        self.filled = []

    def qword(self, address):
        words = self.memory[(address & 0x3FF) * 4:(address & 0x3FF) * 4 + 4]
        if None in words:
            raise Error(f"the microprogram reads VU memory {address & 0x3FF}, which was never written")
        return words

    def feed(self, words):
        """Takes the words of one DMA packet, the two from its tag included."""
        at = 0
        while at < len(words):
            if self.pending:
                start, written, left, got, size, (cl, wl) = self.pending
                got.append(words[at])
                at += 1
                if len(got) == size:
                    if size == 1:  # V4-8, unsigned: a byte a field
                        got = [got[0] >> shift & 0xFF for shift in (0, 8, 16, 24)]
                    # Skipping write: WL qwords written, then CL - WL skipped (EE User's Manual 6.3.6).
                    address = start + written // wl * cl + written % wl
                    self.memory[(address & 0x3FF) * 4:(address & 0x3FF) * 4 + 4] = got
                    self.filled.append(address - self.tops_at_unpack)
                    self.pending = [start, written + 1, left - 1, [], size, (cl, wl)] if left > 1 else None
                continue
            code = words[at]
            at += 1
            command, num, immediate = code >> 24 & 0x7F, code >> 16 & 0xFF, code & 0xFFFF
            if code >> 31:
                raise Error(f"VIFcode {code:08x} asks for an interrupt")
            if command == VIF_NOP:
                self.codes.append("nop")
            elif command == VIF_STCYCL:
                self.cycle = (immediate & 0xFF, immediate >> 8)  # CL, WL
                self.codes.append("stcycl")
            elif command == VIF_ITOP:
                self.itops = immediate & 0x3FF
                self.codes.append("itop")
            elif command == VIF_MSCNT:
                self.codes.append("mscnt")
                self.start()
            elif command in (VIF_UNPACK_V4_32, VIF_UNPACK_V4_8):
                if self.cycle is None:
                    raise Error("UNPACK before any STCYCL")
                cl, wl = self.cycle
                if wl == 0 or cl < wl:
                    raise Error(f"UNPACK with CYCLE {self.cycle}: a mesh writes WL of every CL qwords, WL <= CL")
                v4_8 = command == VIF_UNPACK_V4_8
                if v4_8 and not immediate & 0x4000:
                    raise Error("UNPACK V4-8 without USN: colours are unsigned")
                address = immediate & 0x3FF
                relative = bool(immediate & 0x8000)  # FLG: the address is added to TOPS
                count = num or 256
                self.codes.append("unpack")
                self.unpacks.append((address, count, relative, at % 4 == 0))
                self.formats.append(("V4-8" if v4_8 else "V4-32", (cl, wl)))
                self.tops_at_unpack = self.tops if relative else 0
                self.pending = [address + self.tops_at_unpack, 0, count, [], 1 if v4_8 else 4, (cl, wl)]
            else:
                raise Error(f"VIFcode {code:08x} is none a mesh uses")


class Packet:
    """What the microprogram is given in one run: the count from XITOP and the vertices at XTOP,
    padding included."""

    def __init__(self, top, count, slots):
        self.top = top
        self.count = count
        self.slots = slots

    @property
    def vertices(self):
        return self.slots[:self.count]

    @property
    def padding(self):
        return self.slots[self.count:]


class Mesh:
    def __init__(self, header, packets, tags, vif):
        self.header = header
        self.packets = packets
        self.tags = tags  # (id, qwc) of each DMAtag
        self.codes = vif.codes
        self.unpacks = vif.unpacks
        self.vif_formats = vif.formats  # of each UNPACK: its format and (CL, WL)

    def triangles(self):
        """The triangles drawn, each a tuple of three Vertex in the mesh's winding. The vertex that
        completes one is at an even place in its packet for (two before, one before, itself) and
        at an odd place for (one before, two before, itself)."""
        out = []
        for number, packet in enumerate(self.packets):
            v = packet.vertices
            for i, vertex in enumerate(v):
                if vertex.kick == NO_KICK:
                    continue
                if vertex.kick != KICK:
                    raise Error(f"packet {number} vertex {i} has kick word {vertex.kick:08x}")
                if i < 2:
                    raise Error(f"packet {number} draws at vertex {i}, before there are three")
                out.append((v[i - 2], v[i - 1], v[i]) if i % 2 == 0 else (v[i - 1], v[i - 2], v[i]))
        return out

    def costs(self):
        """Where the vertices go: (drawn, strip starts, turns, carried over a packet boundary).
        A strip start is two undrawn vertices in a row and a turn one on its own. The pair a
        packet opens with is carried over when it repeats the last two of the packet before; when
        only its first is the last of the packet before, the strip was cut at a turn, and the
        pair is one carried and the turn. (A new strip that happens to start on the vertex the
        last packet ended on is taken for that too: these are counts for reading, not a proof.)"""
        drawn = starts = turns = carried = 0
        previous = None
        for packet in self.packets:
            v = packet.vertices
            i = 0
            while i < len(v):
                if v[i].kick == KICK:
                    drawn += 1
                    i += 1
                elif i + 1 < len(v) and v[i + 1].kick == NO_KICK:
                    pair = [vertex_key(v[i]), vertex_key(v[i + 1])]
                    if i == 0 and previous is not None and pair == previous:
                        carried += 2
                    elif i == 0 and previous is not None and pair[0] == previous[1]:
                        carried += 1
                        turns += 1
                    else:
                        starts += 2
                    i += 2
                else:
                    turns += 1
                    i += 1
            previous = [vertex_key(x) for x in v[-2:]]
        return drawn, starts, turns, carried


def canonical(triangle):
    """A triangle of comparable corners turned to start at its least corner: the same for its three
    rotations, different for its mirror image."""
    a, b, c = triangle
    if a <= b and a <= c:
        return (a, b, c)
    return (b, c, a) if b <= c else (c, a, b)


def parse(data, base=0, offset=None):
    """Reads a .ems. base and offset are what the renderer would give VIF1's BASE and OFFSET; the
    default is two buffers of the file's packet size, one after the other."""
    header = read_header(data)
    if header.chain_offset % 16 or header.chain_offset < HEADER.size:
        raise Error(f"chain at {header.chain_offset}")
    if header.group_qwords != group_qwords(header.attributes):
        raise Error(f"{header.group_qwords} qwords a group does not go with attributes {header.attributes:#x}")
    if header.packet_vertices % 4 or header.packet_qwords != header.packet_vertices // 4 * header.group_qwords:
        raise Error("packet size and group size disagree")
    if len(data) != header.chain_offset + header.chain_qwords * 16:
        raise Error(f"{len(data)} bytes, and the header says {header.chain_offset + header.chain_qwords * 16}")
    if offset is None:
        offset = header.packet_qwords

    packets = []

    def on_start(vif):
        count = vif.itop
        if count < 3 or count > header.packet_vertices:
            raise Error(f"a packet of {count} vertices")
        groups = (count + 3) // 4
        # What was unpacked since the last start must be this packet, whole, once, and nothing else.
        if sorted(vif.filled) != list(range(groups * header.group_qwords)):
            raise Error(f"packet {len(packets)}: the UNPACKs wrote {len(vif.filled)} qwords, not each of the "
                        f"{groups * header.group_qwords} of {count} vertices once")
        slots = []
        for group in range(groups):
            q = vif.top + group * header.group_qwords
            xs, ys, zs, kicks = (vif.qword(q + i) for i in range(4))
            q += 4
            normals = None
            if header.attributes & NORMAL:
                normals = [vif.qword(q + i) for i in range(3)]
                q += 3
            texcoords = []
            for bit in (ST0, ST1):
                if header.attributes & bit:
                    texcoords.append((vif.qword(q), vif.qword(q + 1)))  # [s s s s] [t t t t]
                    q += 2
                else:
                    texcoords.append(None)
            colors = None
            if header.attributes & COLOR:
                colors = [vif.qword(q + lane) for lane in range(4)]
                q += 4
            for lane in range(4):
                slots.append(Vertex(
                    position=(xs[lane], ys[lane], zs[lane]),
                    kick=kicks[lane],
                    normal=tuple(n[lane] for n in normals) if normals else None,
                    st0=(texcoords[0][0][lane], texcoords[0][1][lane]) if texcoords[0] else None,
                    st1=(texcoords[1][0][lane], texcoords[1][1][lane]) if texcoords[1] else None,
                    color=tuple(colors[lane]) if colors else None,
                ))
        packets.append(Packet(vif.top, count, slots))

    vif = Vif1(base, offset)
    # The renderer starts the microprogram itself once, to set it up, before it calls the mesh;
    # the mesh's MSCNTs then carry on from where each run stopped.
    vif.start()
    vif.on_start = on_start

    tags = []
    at = header.chain_offset
    while True:
        if at + 16 > len(data):
            raise Error("the chain runs off the end of the file")
        low, high, code0, code1 = struct.unpack_from("<4I", data, at)
        qwc, ident = low & 0xFFFF, low >> 28 & 7
        if low >> 16 & 0xFFF or low >> 31 or high:
            raise Error(f"DMAtag {high:08x}{low:08x} has more than a count and an id")
        if ident not in (DMA_CNT, DMA_RET):
            raise Error(f"DMAtag id {ident}: a mesh uses only cnt and ret")
        end = at + 16 + qwc * 16
        if end > len(data):
            raise Error("a DMA packet runs off the end of the file")
        tags.append((ident, qwc))
        # With TTE on, the tag's upper half goes to the VIF ahead of the packet's data.
        vif.feed([code0, code1])
        vif.feed(list(struct.unpack_from(f"<{qwc * 4}I", data, at + 16)))
        if vif.pending:
            raise Error("a DMA packet ends inside an UNPACK")
        at = end
        if ident == DMA_RET:
            break  # nothing called it here, so the transfer ends
    if at != len(data):
        raise Error("data after the chain's last packet")

    for (address, count, relative, aligned), (_, (cl, wl)) in zip(vif.unpacks, vif.formats):
        if not relative:
            raise Error("an UNPACK to a fixed address: a mesh writes only to the buffer at TOPS")
        last = address + (count - 1) // wl * cl + (count - 1) % wl
        if last >= header.packet_qwords:
            raise Error(f"an UNPACK to {address}..{last + 1} of a {header.packet_qwords}-qword packet")
        if not aligned:
            raise Error("an UNPACK's data does not start on a qword")
    if vif.cycle not in (None, (1, 1)):
        raise Error(f"the chain leaves CYCLE {vif.cycle}, not CL 1, WL 1")
    if vif.filled:
        raise Error("data unpacked after the last MSCNT")
    return Mesh(header, packets, tags, vif)


def load(path, **kwargs):
    with open(path, "rb") as inp:
        return parse(inp.read(), **kwargs)


def describe(mesh):
    h = mesh.header
    names = [name for bit, name in ((POSITION, "position"), (NORMAL, "normal"), (ST0, "ST0"),
                                    (ST1, "ST1"), (COLOR, "color")) if h.attributes & bit]
    drawn, starts, turns, carried = mesh.costs()
    total = drawn + starts + turns + carried
    lines = [
        f"attributes       {', '.join(names)} ({h.group_qwords} qwords a group of four)",
        f"triangles        {h.triangle_count}",
        f"strip vertices   {h.vertex_count} ({h.vertex_count / max(1, h.triangle_count):.3f} a triangle)",
        f"  drawn          {drawn}",
        f"  strip starts   {starts} ({starts // 2} strips begun)",
        f"  turns          {turns}",
        f"  carried over   {carried} (strips cut by a packet's end)",
        f"packets          {h.packet_count} of up to {h.packet_vertices} vertices, {h.packet_qwords} qwords",
        f"chain            {h.chain_qwords} qwords in {len(mesh.tags)} DMA packets",
        f"bounds           {h.bounds_min[:3]} to {h.bounds_max[:3]}",
        f"sphere           centre {h.sphere[:3]}, radius {h.sphere[3]}",
    ]
    assert total == h.vertex_count, (total, h.vertex_count)
    return "\n".join(lines)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    print(describe(load(sys.argv[1])))
