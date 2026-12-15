// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// Register addresses and bit encoders for the parts of the EE and GS this framework drives.
// Every layout was checked against the Sony manuals (docs/notes/*.md cites the pages) and
// against ps2sdk's own macros; tests/test_encoders.cpp compares the two. Nothing here touches
// hardware except the small accessors at the end, so the encoders can be compiled on the host.

#pragma once

#include <bit>
#include <cstdint>

namespace eg::graphics {

// A 128-bit quadword as the DMAC, VIF and GIF see it: lo holds bits 63:0 (words 0 and 1).
struct Qword
{
    uint64_t lo;
    uint64_t hi;
};
static_assert(
    sizeof(Qword) == 16,
    "Qword must be 128 bits");

constexpr uint64_t dword(
    uint32_t low,
    uint32_t high)
{
    return (uint64_t)high << 32 | low;
}
constexpr Qword qword(
    uint32_t w0,
    uint32_t w1,
    uint32_t w2,
    uint32_t w3)
{
    return {dword(w0, w1), dword(w2, w3)};
}
constexpr uint32_t floatBits(float f) { return std::bit_cast<uint32_t>(f); }

// ---------------------------------------------------------------------------------------------
// Memory windows (EE Core manual ch. 5; the window addresses are the PS2 kernel's TLB
// convention, also used by ps2sdk's kernel.h, not a hardware fact).
// ---------------------------------------------------------------------------------------------
namespace mem {

constexpr uintptr_t uncachedAcceleratedWindow = 0x30000000u;
constexpr uintptr_t physicalMask = 0x0FFFFFFFu;

// Main memory seen through the uncached-accelerated window: stores gather in the write-back
// buffer, loads go through the 128-byte UCAB, and nothing lands in the data cache.
template <class T>
inline T *uncachedAccelerated(T *p)
{
    return reinterpret_cast<T *>(reinterpret_cast<uintptr_t>(p) | uncachedAcceleratedWindow);
}

inline uint32_t physical(const void *p) { return (uint32_t)(reinterpret_cast<uintptr_t>(p) & physicalMask); }

// Drain the write-back buffer so a DMA kick that follows sees every store (EEC p.126, ISA p.121).
inline void syncL()
{
#ifdef _EE
    __asm__ __volatile__("sync.l" ::: "memory");
#endif
}

} // namespace mem

// ---------------------------------------------------------------------------------------------
// Memory-mapped 32-bit EE registers (DMAC, VIF, GIF)
// ---------------------------------------------------------------------------------------------
inline void write32(
    uintptr_t reg,
    uint32_t value)
{
#ifdef _EE
    *reinterpret_cast<volatile uint32_t *>(reg) = value;
#else
    (void)reg;
    (void)value;
#endif
}

inline uint32_t read32(uintptr_t reg)
{
#ifdef _EE
    return *reinterpret_cast<volatile uint32_t *>(reg);
#else
    (void)reg;
    return 0;
#endif
}

// ---------------------------------------------------------------------------------------------
// GS general registers (GS manual ch. 4; docs/notes/gs.md section 8)
// ---------------------------------------------------------------------------------------------
namespace gs {

// clang-format off
enum Reg : uint8_t
{
    PRIM = 0x00, RGBAQ = 0x01, ST = 0x02, UV = 0x03, XYZF2 = 0x04, XYZ2 = 0x05,
    TEX0_1 = 0x06, TEX0_2 = 0x07, CLAMP_1 = 0x08, CLAMP_2 = 0x09, FOG = 0x0A,
    XYZF3 = 0x0C, XYZ3 = 0x0D, TEX1_1 = 0x14, TEX1_2 = 0x15, TEX2_1 = 0x16, TEX2_2 = 0x17,
    XYOFFSET_1 = 0x18, XYOFFSET_2 = 0x19, PRMODECONT = 0x1A, PRMODE = 0x1B, TEXCLUT = 0x1C,
    SCANMSK = 0x22, MIPTBP1_1 = 0x34, MIPTBP1_2 = 0x35, MIPTBP2_1 = 0x36, MIPTBP2_2 = 0x37,
    TEXA = 0x3B, FOGCOL = 0x3D, TEXFLUSH = 0x3F, SCISSOR_1 = 0x40, SCISSOR_2 = 0x41,
    ALPHA_1 = 0x42, ALPHA_2 = 0x43, DIMX = 0x44, DTHE = 0x45, COLCLAMP = 0x46,
    TEST_1 = 0x47, TEST_2 = 0x48, PABE = 0x49, FBA_1 = 0x4A, FBA_2 = 0x4B,
    FRAME_1 = 0x4C, FRAME_2 = 0x4D, ZBUF_1 = 0x4E, ZBUF_2 = 0x4F,
    BITBLTBUF = 0x50, TRXPOS = 0x51, TRXREG = 0x52, TRXDIR = 0x53, HWREG = 0x54,
    SIGNAL = 0x60, FINISH = 0x61, LABEL = 0x62, NOP = 0x7F
};
// clang-format on

// Pixel storage modes for FRAME/DISPFB (PSM) and ZBUF (PSM, 4-bit field).
constexpr uint32_t PSMCT32 = 0x00;
constexpr uint32_t PSMCT24 = 0x01;
constexpr uint32_t PSMCT16 = 0x02;
constexpr uint32_t PSMCT16S = 0x0A;
// Texture-only storage modes (TEX0.PSM, BITBLTBUF.DPSM): CLUT indices, 8 and 4 bits a texel.
constexpr uint32_t PSMT8 = 0x13;
constexpr uint32_t PSMT4 = 0x14;
constexpr uint32_t PSMZ32 = 0x0;
constexpr uint32_t PSMZ24 = 0x1;
constexpr uint32_t PSMZ16 = 0x2;
constexpr uint32_t PSMZ16S = 0xA;

enum class Prim : uint32_t
{
    point = 0,
    line = 1,
    lineStrip = 2,
    triangle = 3,
    triangleStrip = 4,
    triangleFan = 5,
    sprite = 6
};
enum class ZTest : uint32_t
{
    never = 0,
    always = 1,
    gequal = 2,
    greater = 3
};

// FRAME: FBP[8:0] in 2048-word pages, FBW[21:16] in 64-pixel units, PSM[29:24], FBMSK[63:32].
constexpr uint64_t frame(
    uint32_t fbp,
    uint32_t fbw,
    uint32_t psm,
    uint32_t fbmsk = 0)
{
    return (uint64_t)(fbp & 0x1FF) | (uint64_t)(fbw & 0x3F) << 16 | (uint64_t)(psm & 0x3F) << 24 |
           (uint64_t)fbmsk << 32;
}

// ZBUF: ZBP[8:0] in pages, PSM[27:24], ZMSK[32] (1 = do not write Z).
constexpr uint64_t zbuf(
    uint32_t zbp,
    uint32_t psm,
    bool zmsk)
{
    return (uint64_t)(zbp & 0x1FF) | (uint64_t)(psm & 0xF) << 24 | (uint64_t)zmsk << 32;
}

// XYOFFSET: OFX[15:0], OFY[47:32], both 12.4 fixed point.
constexpr uint64_t xyoffset(
    uint32_t ofx,
    uint32_t ofy)
{
    return (uint64_t)(ofx & 0xFFFF) | (uint64_t)(ofy & 0xFFFF) << 32;
}

// SCISSOR: SCAX0[10:0], SCAX1[26:16], SCAY0[42:32], SCAY1[58:48], inclusive window coordinates.
constexpr uint64_t scissor(
    uint32_t x0,
    uint32_t x1,
    uint32_t y0,
    uint32_t y1)
{
    return (uint64_t)(x0 & 0x7FF) | (uint64_t)(x1 & 0x7FF) << 16 | (uint64_t)(y0 & 0x7FF) << 32 |
           (uint64_t)(y1 & 0x7FF) << 48;
}

// TEST: ATE[0], ATST[3:1], AREF[11:4], AFAIL[13:12], DATE[14], DATM[15], ZTE[16], ZTST[18:17].
constexpr uint64_t test(
    bool ate,
    uint32_t atst,
    uint32_t aref,
    uint32_t afail,
    bool date,
    bool datm,
    bool zte,
    ZTest ztst)
{
    return (uint64_t)ate | (uint64_t)(atst & 7) << 1 | (uint64_t)(aref & 0xFF) << 4 | (uint64_t)(afail & 3) << 12 |
           (uint64_t)date << 14 | (uint64_t)datm << 15 | (uint64_t)zte << 16 | (uint64_t)ztst << 17;
}

// Depth test only. ZTE=0 is prohibited by the manual, so "no test" is ZTE=1 with ALWAYS.
constexpr uint64_t depthTest(ZTest ztst) { return test(false, 0, 0, 0, false, false, true, ztst); }

// PRIM: PRIM[2:0], IIP[3], TME[4], FGE[5], ABE[6], AA1[7], FST[8], CTXT[9], FIX[10].
constexpr uint64_t prim(
    Prim type,
    bool iip,
    bool tme = false,
    bool fge = false,
    bool abe = false,
    bool aa1 = false,
    bool fst = false,
    bool ctxt = false,
    bool fix = false)
{
    return (uint64_t)type | (uint64_t)iip << 3 | (uint64_t)tme << 4 | (uint64_t)fge << 5 | (uint64_t)abe << 6 |
           (uint64_t)aa1 << 7 | (uint64_t)fst << 8 | (uint64_t)ctxt << 9 | (uint64_t)fix << 10;
}

// RGBAQ: R[7:0], G[15:8], B[23:16], A[31:24], Q[63:32] as a float. 0x80 alpha is 1.0.
constexpr uint64_t rgbaq(
    uint8_t r,
    uint8_t g,
    uint8_t b,
    uint8_t a,
    float q = 1.0f)
{
    return (uint64_t)r | (uint64_t)g << 8 | (uint64_t)b << 16 | (uint64_t)a << 24 | (uint64_t)floatBits(q) << 32;
}

// XYZ2/XYZ3: X[15:0], Y[31:16] in 12.4 fixed point, Z[63:32].
constexpr uint64_t xyz(
    uint32_t x,
    uint32_t y,
    uint32_t z)
{
    return (uint64_t)(x & 0xFFFF) | (uint64_t)(y & 0xFFFF) << 16 | (uint64_t)z << 32;
}

// Texture function (TEX0.TFX, GS p.59): how the texel and the fragment colour combine.
enum class Tfx : uint32_t
{
    modulate = 0,
    decal = 1,
    highlight = 2,
    highlight2 = 3
};
// TEX1.MMAG, and the first two TEX1.MMIN values; MMIN 2..5 pick mipmap filters (GS p.127).
enum class Filter : uint32_t
{
    nearest = 0,
    linear = 1
};
// CLAMP.WMS/WMT (GS p.52-54).
enum class Wrap : uint32_t
{
    repeat = 0,
    clamp = 1,
    regionClamp = 2,
    regionRepeat = 3
};
// TRXDIR.XDIR (GS p.75): writing TRXDIR starts the transfer.
enum class TrxDir : uint32_t
{
    hostToLocal = 0,
    localToHost = 1,
    localToLocal = 2,
    off = 3
};

// TEX0: TBP0[13:0] in 64-word blocks, TBW[19:14] in 64-texel units, PSM[25:20], TW[29:26] and
// TH[33:30] as log2 sizes, TCC[34] (1 = the texel's alpha is used), TFX[36:35], CBP[50:37],
// CPSM[54:51], CSM[55], CSA[60:56], CLD[63:61] (1 = load the CLUT from CBP).
constexpr uint64_t tex0(
    uint32_t tbp,
    uint32_t tbw,
    uint32_t psm,
    uint32_t tw,
    uint32_t th,
    bool tcc,
    Tfx tfx,
    uint32_t cbp,
    uint32_t cpsm,
    bool csm,
    uint32_t csa,
    uint32_t cld)
{
    return (uint64_t)(tbp & 0x3FFF) | (uint64_t)(tbw & 0x3F) << 14 | (uint64_t)(psm & 0x3F) << 20 |
           (uint64_t)(tw & 0xF) << 26 | (uint64_t)(th & 0xF) << 30 | (uint64_t)tcc << 34 | (uint64_t)tfx << 35 |
           (uint64_t)(cbp & 0x3FFF) << 37 | (uint64_t)(cpsm & 0xF) << 51 | (uint64_t)csm << 55 |
           (uint64_t)(csa & 0x1F) << 56 | (uint64_t)(cld & 7) << 61;
}

// TEX1: LCM[0] (1 = the LOD is K alone), MXL[4:2] highest mipmap level, MMAG[5], MMIN[8:6],
// MTBA[9] (1 = mipmap base pointers computed by the GS), L[20:19], K[43:32] as 1:7:4 fixed point.
constexpr uint64_t tex1(
    bool lcm,
    uint32_t mxl,
    Filter mmag,
    uint32_t mmin,
    bool mtba,
    uint32_t l,
    uint32_t k)
{
    return (uint64_t)lcm | (uint64_t)(mxl & 7) << 2 | (uint64_t)mmag << 5 | (uint64_t)(mmin & 7) << 6 |
           (uint64_t)mtba << 9 | (uint64_t)(l & 3) << 19 | (uint64_t)(k & 0xFFF) << 32;
}

// CLAMP: WMS[1:0], WMT[3:2], MINU[13:4], MAXU[23:14], MINV[33:24], MAXV[43:34]; the limits only
// matter to the region modes.
constexpr uint64_t clamp(
    Wrap wms,
    Wrap wmt,
    uint32_t minu = 0,
    uint32_t maxu = 0,
    uint32_t minv = 0,
    uint32_t maxv = 0)
{
    return (uint64_t)wms | (uint64_t)wmt << 2 | (uint64_t)(minu & 0x3FF) << 4 | (uint64_t)(maxu & 0x3FF) << 14 |
           (uint64_t)(minv & 0x3FF) << 24 | (uint64_t)(maxv & 0x3FF) << 34;
}

// TEXA: TA0[7:0], AEM[15], TA1[39:32]: the alpha given to 24-bit texels (TA0) and to 16-bit ones
// by their A bit (0 = TA0, 1 = TA1); AEM makes black 16- and 24-bit texels transparent.
constexpr uint64_t texa(
    uint8_t ta0,
    bool aem,
    uint8_t ta1)
{
    return (uint64_t)ta0 | (uint64_t)aem << 15 | (uint64_t)ta1 << 32;
}

// BITBLTBUF: SBP[13:0], SBW[21:16], SPSM[29:24] for the source and DBP[45:32], DBW[53:48],
// DPSM[61:56] for the destination; base pointers in 64-word blocks, widths in 64-pixel units.
// A host-to-local transfer sets the destination half only.
constexpr uint64_t bitbltbuf(
    uint32_t sbp,
    uint32_t sbw,
    uint32_t spsm,
    uint32_t dbp,
    uint32_t dbw,
    uint32_t dpsm)
{
    return (uint64_t)(sbp & 0x3FFF) | (uint64_t)(sbw & 0x3F) << 16 | (uint64_t)(spsm & 0x3F) << 24 |
           (uint64_t)(dbp & 0x3FFF) << 32 | (uint64_t)(dbw & 0x3F) << 48 | (uint64_t)(dpsm & 0x3F) << 56;
}

// TRXPOS: SSAX[10:0], SSAY[26:16], DSAX[42:32], DSAY[58:48] top-left pixels, DIR[60:59] pixel order
// (local-to-local only).
constexpr uint64_t trxpos(
    uint32_t ssax,
    uint32_t ssay,
    uint32_t dsax,
    uint32_t dsay,
    uint32_t dir = 0)
{
    return (uint64_t)(ssax & 0x7FF) | (uint64_t)(ssay & 0x7FF) << 16 | (uint64_t)(dsax & 0x7FF) << 32 |
           (uint64_t)(dsay & 0x7FF) << 48 | (uint64_t)(dir & 3) << 59;
}

// TRXREG: RRW[11:0], RRH[43:32], the rectangle in pixels.
constexpr uint64_t trxreg(
    uint32_t width,
    uint32_t height)
{
    return (uint64_t)(width & 0xFFF) | (uint64_t)(height & 0xFFF) << 32;
}

constexpr uint64_t trxdir(TrxDir dir) { return (uint64_t)dir; }
constexpr uint64_t texflush() { return 0; } // any value

// 1 = attributes from PRIM, 0 = from PRMODE
constexpr uint64_t prmodecont(bool primRegister) { return primRegister ? 1 : 0; }
constexpr uint64_t colclamp(bool clamp) { return clamp ? 1 : 0; }
constexpr uint64_t dthe(bool dither) { return dither ? 1 : 0; }
constexpr uint64_t fba(bool correct) { return correct ? 1 : 0; }
constexpr uint64_t pabe(bool perPixel) { return perPixel ? 1 : 0; }
constexpr uint64_t finish() { return 0; } // any value

// Privileged registers, written with 64-bit stores from the EE (GS manual ch. 8).
namespace priv {

constexpr uintptr_t PMODE = 0x12000000;
constexpr uintptr_t SMODE2 = 0x12000020;
constexpr uintptr_t DISPFB1 = 0x12000070;
constexpr uintptr_t DISPLAY1 = 0x12000080;
constexpr uintptr_t DISPFB2 = 0x12000090;
constexpr uintptr_t DISPLAY2 = 0x120000A0;
constexpr uintptr_t BGCOLOR = 0x120000E0;
constexpr uintptr_t CSR = 0x12001000;
constexpr uintptr_t IMR = 0x12001010;

// PMODE: EN1[0], EN2[1], CRTMD[4:2] = 001, MMOD[5], AMOD[6], SLBG[7], ALP[15:8].
constexpr uint64_t pmode(
    bool en1,
    bool en2,
    bool mmod,
    bool amod,
    bool slbg,
    uint8_t alp)
{
    return (uint64_t)en1 | (uint64_t)en2 << 1 | (uint64_t)1 << 2 | (uint64_t)mmod << 5 | (uint64_t)amod << 6 |
           (uint64_t)slbg << 7 | (uint64_t)alp << 8;
}

// SMODE2: INT[0] interlace, FFMD[1] 0 = FIELD, 1 = FRAME, DPMS[3:2].
constexpr uint64_t smode2(
    bool interlace,
    bool frameMode,
    uint32_t dpms = 0)
{
    return (uint64_t)interlace | (uint64_t)frameMode << 1 | (uint64_t)(dpms & 3) << 2;
}

// DISPFB: FBP[8:0], FBW[14:9], PSM[19:15], DBX[42:32], DBY[53:43]. Note FBW/PSM differ from FRAME.
constexpr uint64_t dispfb(
    uint32_t fbp,
    uint32_t fbw,
    uint32_t psm,
    uint32_t dbx = 0,
    uint32_t dby = 0)
{
    return (uint64_t)(fbp & 0x1FF) | (uint64_t)(fbw & 0x3F) << 9 | (uint64_t)(psm & 0x1F) << 15 |
           (uint64_t)(dbx & 0x7FF) << 32 | (uint64_t)(dby & 0x7FF) << 43;
}

// DISPLAY: DX[11:0], DY[22:12], MAGH[26:23], MAGV[28:27], DW[43:32], DH[54:44].
constexpr uint64_t display(
    uint32_t dx,
    uint32_t dy,
    uint32_t magh,
    uint32_t magv,
    uint32_t dw,
    uint32_t dh)
{
    return (uint64_t)(dx & 0xFFF) | (uint64_t)(dy & 0x7FF) << 12 | (uint64_t)(magh & 0xF) << 23 |
           (uint64_t)(magv & 3) << 27 | (uint64_t)(dw & 0xFFF) << 32 | (uint64_t)(dh & 0x7FF) << 44;
}

constexpr uint64_t bgcolor(
    uint8_t r,
    uint8_t g,
    uint8_t b)
{
    return (uint64_t)r | (uint64_t)g << 8 | (uint64_t)b << 16;
}

// CSR event bits: writing 1 clears the event and re-arms it.
constexpr uint64_t csrSignal = 1u << 0;
constexpr uint64_t csrFinish = 1u << 1;
constexpr uint64_t csrHsint = 1u << 2;
constexpr uint64_t csrVsint = 1u << 3;
constexpr uint64_t csrFlush = 1u << 8;
constexpr uint64_t csrReset = 1u << 9;

// IMR: SIGMSK[8], FINISHMSK[9], HSMSK[10], VSMSK[11], EDWMSK[12]; 1 = masked; undefined bits must be written 1.
constexpr uint64_t imrMaskAll = ~0ull;

inline void write(
    uintptr_t reg,
    uint64_t value)
{
#ifdef _EE
    *reinterpret_cast<volatile uint64_t *>(reg) = value;
#else
    (void)reg;
    (void)value;
#endif
}

inline uint64_t read(uintptr_t reg)
{
#ifdef _EE
    return *reinterpret_cast<volatile uint64_t *>(reg);
#else
    (void)reg;
    return 0;
#endif
}

} // namespace priv
} // namespace gs

// ---------------------------------------------------------------------------------------------
// GIF tags and PACKED-mode qwords (EE manual ch. 7; docs/notes/ee-dmac-vif-gif.md section 4)
// ---------------------------------------------------------------------------------------------
namespace gif {

enum class Flg : uint32_t
{
    packed = 0,
    reglist = 1,
    image = 2
};

// Register descriptors for the REGS field.
// clang-format off
enum Desc : uint8_t
{
    PRIM = 0x0, RGBAQ = 0x1, ST = 0x2, UV = 0x3, XYZF2 = 0x4, XYZ2 = 0x5, TEX0_1 = 0x6, TEX0_2 = 0x7,
    CLAMP_1 = 0x8, CLAMP_2 = 0x9, FOG = 0xA, XYZF3 = 0xC, XYZ3 = 0xD, AD = 0xE, NOP = 0xF
};
// clang-format on

// REGS field: descriptors packed 4 bits each, first descriptor in the lowest bits.
template <class... D>
constexpr uint64_t regs(D... d)
{
    uint64_t field = 0;
    unsigned shift = 0;
    ((field |= (uint64_t)((uint32_t)d & 0xF) << shift, shift += 4), ...);
    return field;
}

// GIFtag: NLOOP[14:0], EOP[15], PRE[46], PRIM[57:47], FLG[59:58], NREG[63:60] (0 = 16), REGS[127:64].
constexpr Qword tag(
    uint32_t nloop,
    bool eop,
    bool pre,
    uint64_t primValue,
    Flg flg,
    uint32_t nreg,
    uint64_t regsField)
{
    return {
        (uint64_t)(nloop & 0x7FFF) | (uint64_t)eop << 15 | (uint64_t)pre << 46 | (primValue & 0x7FF) << 47 |
            (uint64_t)flg << 58 | (uint64_t)(nreg & 0xF) << 60,
        regsField};
}

// A tag for NLOOP address+data register writes.
constexpr Qword adTag(
    uint32_t nloop,
    bool eop = true)
{
    return tag(nloop, eop, false, 0, Flg::packed, 1, regs(AD));
}

// One A+D qword: DATA[63:0], ADDR[71:64].
constexpr Qword ad(
    gs::Reg reg,
    uint64_t value)
{
    return {value, (uint64_t)reg};
}

// PACKED RGBAQ: R[7:0], G[39:32], B[71:64], A[103:96]; Q comes from the GIF's internal register.
constexpr Qword packedRgbaq(
    uint8_t r,
    uint8_t g,
    uint8_t b,
    uint8_t a)
{
    return qword(r, g, b, a);
}

// PACKED ST: S[31:0], T[63:32], Q[95:64] as floats. Q lands in the GIF's internal register and is
// written with the RGBAQ that follows, so a textured vertex is ST, RGBAQ, XYZ2 in that order. For
// perspective-correct texturing send s/w, t/w and 1/w (GS p.60).
constexpr Qword packedSt(
    float s,
    float t,
    float q)
{
    return qword(floatBits(s), floatBits(t), floatBits(q), 0);
}

// PACKED XYZ2: X[15:0], Y[47:32], Z[95:64], ADC[111]. ADC=1 sends the vertex to XYZ3 (no drawing kick).
constexpr Qword packedXyz2(
    uint32_t x,
    uint32_t y,
    uint32_t z,
    bool adc = false)
{
    return qword(x & 0xFFFF, y & 0xFFFF, z, adc ? 1u << 15 : 0u);
}

} // namespace gif

// ---------------------------------------------------------------------------------------------
// VIFcodes (EE manual ch. 6; docs/notes/ee-dmac-vif-gif.md section 3)
// ---------------------------------------------------------------------------------------------
namespace vif {

// clang-format off
enum Cmd : uint8_t
{
    NOP = 0x00, STCYCL = 0x01, OFFSET = 0x02, BASE = 0x03, ITOP = 0x04, STMOD = 0x05, MSKPATH3 = 0x06,
    MARK = 0x07, FLUSHE = 0x10, FLUSH = 0x11, FLUSHA = 0x13, MSCAL = 0x14, MSCALF = 0x15, MSCNT = 0x17,
    STMASK = 0x20, STROW = 0x30, STCOL = 0x31, MPG = 0x4A, DIRECT = 0x50, DIRECTHL = 0x51
};
// clang-format on

// VIFcode word: IMMEDIATE[15:0], NUM[23:16], CMD[30:24], i[31].
constexpr uint32_t code(
    uint32_t cmd,
    uint32_t num,
    uint32_t imm,
    bool irq = false)
{
    return (imm & 0xFFFF) | (num & 0xFF) << 16 | (cmd & 0x7F) << 24 | (uint32_t)irq << 31;
}

constexpr uint32_t nop() { return 0; }
constexpr uint32_t stcycl(
    uint32_t cl,
    uint32_t wl)
{
    return code(STCYCL, 0, (cl & 0xFF) | (wl & 0xFF) << 8);
}
constexpr uint32_t base(uint32_t qwordAddress) { return code(BASE, 0, qwordAddress & 0x3FF); }
constexpr uint32_t offset(uint32_t qwords) { return code(OFFSET, 0, qwords & 0x3FF); }
constexpr uint32_t itop(uint32_t value) { return code(ITOP, 0, value & 0x3FF); }
constexpr uint32_t flushe() { return code(FLUSHE, 0, 0); }
constexpr uint32_t flush() { return code(FLUSH, 0, 0); }
constexpr uint32_t flusha() { return code(FLUSHA, 0, 0); }

// Program start addresses are Micro Mem instruction indices (byte address / 8).
constexpr uint32_t mscal(uint32_t instructionIndex) { return code(MSCAL, 0, instructionIndex); }
constexpr uint32_t mscalf(uint32_t instructionIndex) { return code(MSCALF, 0, instructionIndex); }
constexpr uint32_t mscnt() { return code(MSCNT, 0, 0); }

// MPG loads 1..256 instructions (256 is encoded as 0). The instruction data that follows must be
// 64-bit aligned, so the code word itself must sit in word 1 or 3 of a qword (EE p.88).
constexpr uint32_t mpg(
    uint32_t instructionCount,
    uint32_t instructionIndex)
{
    return code(MPG, instructionCount & 0xFF, instructionIndex);
}

// DIRECT sends 1..65536 qwords (65536 encoded as 0) to the GS over PATH2; the data must start on
// the next qword, so the code word must be the last word of its qword (EE p.88).
constexpr uint32_t direct(uint32_t qwords) { return code(DIRECT, 0, qwords & 0xFFFF); }

// UNPACK V4-32: CMD = 0x60 | m<<4 | vn<<2 | vl with vn=3, vl=0. IMMEDIATE = ADDR[9:0], USN[14], FLG[15].
constexpr uint32_t unpackV4_32(
    uint32_t qwordAddress,
    uint32_t count,
    bool relativeToTops,
    bool mask = false,
    bool unsignedExtend = false)
{
    const uint32_t cmd = 0x60 | (mask ? 0x10 : 0) | (3 << 2) | 0;
    const uint32_t imm = (qwordAddress & 0x3FF) | (unsignedExtend ? 1u << 14 : 0) | (relativeToTops ? 1u << 15 : 0);
    return code(cmd, count, imm);
}

} // namespace vif

// ---------------------------------------------------------------------------------------------
// DMAC (EE manual ch. 5; docs/notes/ee-dmac-vif-gif.md section 2)
// ---------------------------------------------------------------------------------------------
namespace dma {

enum class Id : uint32_t
{
    refe = 0,
    cnt = 1,
    next = 2,
    ref = 3,
    refs = 4,
    call = 5,
    ret = 6,
    end = 7
};

// DMAtag low 64 bits: QWC[15:0], PCE[27:26], ID[30:28], IRQ[31], ADDR[62:32], SPR[63].
// Bits 127:64 are free; with CHCR.TTE=1 the VIF reads them as its first two VIFcodes.
constexpr uint64_t tag(
    uint32_t qwc,
    Id id,
    uint32_t address = 0,
    bool irq = false,
    bool spr = false)
{
    return (uint64_t)(qwc & 0xFFFF) | (uint64_t)id << 28 | (uint64_t)irq << 31 |
           (uint64_t)(address & 0x7FFFFFFF) << 32 | (uint64_t)spr << 63;
}

enum class Channel : uint32_t
{
    vif0 = 0,
    vif1 = 1,
    gif = 2
};

constexpr uintptr_t channelBase(Channel c)
{
    switch (c)
    {
    case Channel::vif0: return 0x10008000;
    case Channel::vif1: return 0x10009000;
    case Channel::gif: return 0x1000A000;
    }
    return 0;
}

constexpr uintptr_t CHCR(Channel c) { return channelBase(c) + 0x00; }
constexpr uintptr_t MADR(Channel c) { return channelBase(c) + 0x10; }
constexpr uintptr_t QWC(Channel c) { return channelBase(c) + 0x20; }
constexpr uintptr_t TADR(Channel c) { return channelBase(c) + 0x30; }

constexpr uintptr_t D_CTRL = 0x1000E000;
constexpr uintptr_t D_STAT = 0x1000E010;
constexpr uintptr_t D_PCR = 0x1000E020;
constexpr uintptr_t D_SQWC = 0x1000E030;
constexpr uintptr_t D_RBSR = 0x1000E040;
constexpr uintptr_t D_RBOR = 0x1000E050;
constexpr uintptr_t D_STADR = 0x1000E060;

// CHCR: DIR[0], MOD[3:2], ASP[5:4], TTE[6], TIE[7], STR[8], TAG[31:16].
constexpr uint32_t chcrDirFromMemory = 1u << 0;
constexpr uint32_t chcrModeNormal = 0u << 2;
constexpr uint32_t chcrModeChain = 1u << 2;
constexpr uint32_t chcrTte = 1u << 6;
constexpr uint32_t chcrTie = 1u << 7;
constexpr uint32_t chcrStr = 1u << 8;

constexpr uint32_t ctrlEnable = 1u << 0;
constexpr uint32_t statClearAll = 0xE3FF; // CIS0-9, SIS, MEIS, BEIS: write 1 clears; mask bits untouched

} // namespace dma

// VIF1 and GIF control registers (EE manual ch. 2, 6, 7).
namespace vif1 {

constexpr uintptr_t STAT = 0x10003C00;
constexpr uintptr_t FBRST = 0x10003C10;
constexpr uintptr_t ERR = 0x10003C20;

constexpr uint32_t fbrstReset = 1u << 0;
constexpr uint32_t fbrstForceBreak = 1u << 1;
constexpr uint32_t fbrstStop = 1u << 2;
constexpr uint32_t fbrstStallCancel = 1u << 3;

constexpr uint32_t errMaskInterrupt = 1u << 0;
constexpr uint32_t errMaskDmaTagMismatch = 1u << 1; // the manual says this detector is faulty: always set
constexpr uint32_t errMaskUndefinedCode = 1u << 2;

} // namespace vif1

namespace gifregs {

constexpr uintptr_t CTRL = 0x10003000;
constexpr uintptr_t MODE = 0x10003010;
constexpr uintptr_t STAT = 0x10003020;

constexpr uint32_t ctrlReset = 1u << 0;

} // namespace gifregs

} // namespace eg::graphics
