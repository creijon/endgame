// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

#include "ps2sdk_reference.h"

#include <dma_tags.h>
#include <gif_tags.h>
#include <gs_gp.h>
#include <gs_privileged.h>
#include <tamtypes.h>
#include <vif_codes.h>

namespace ref {

uint64_t frame(
    uint32_t fbp,
    uint32_t fbw,
    uint32_t psm,
    uint32_t fbmsk)
{
    return GS_SET_FRAME(fbp, fbw, psm, fbmsk);
}
uint64_t zbuf(
    uint32_t zbp,
    uint32_t psm,
    uint32_t zmsk)
{
    return GS_SET_ZBUF(zbp, psm, zmsk);
}
uint64_t xyoffset(
    uint32_t x,
    uint32_t y)
{
    return GS_SET_XYOFFSET(x, y);
}
uint64_t scissor(
    uint32_t x0,
    uint32_t x1,
    uint32_t y0,
    uint32_t y1)
{
    return GS_SET_SCISSOR(x0, x1, y0, y1);
}
uint64_t test(
    uint32_t ate,
    uint32_t atst,
    uint32_t aref,
    uint32_t afail,
    uint32_t date,
    uint32_t datm,
    uint32_t zte,
    uint32_t ztst)
{
    return GS_SET_TEST(ate, atst, aref, afail, date, datm, zte, ztst);
}
uint64_t prim(
    uint32_t prim,
    uint32_t iip,
    uint32_t tme,
    uint32_t fge,
    uint32_t abe,
    uint32_t aa1,
    uint32_t fst,
    uint32_t ctxt,
    uint32_t fix)
{
    return GS_SET_PRIM(prim, iip, tme, fge, abe, aa1, fst, ctxt, fix);
}
uint64_t rgbaq(
    uint32_t r,
    uint32_t g,
    uint32_t b,
    uint32_t a,
    uint32_t qBits)
{
    return GS_SET_RGBAQ(r, g, b, a, qBits);
}
uint64_t xyz(
    uint32_t x,
    uint32_t y,
    uint32_t z)
{
    return GS_SET_XYZ(x, y, z);
}
uint64_t prmodecont(uint32_t ctrl) { return GS_SET_PRMODECONT(ctrl); }
uint64_t tex0(
    uint32_t tbp,
    uint32_t tbw,
    uint32_t psm,
    uint32_t tw,
    uint32_t th,
    uint32_t tcc,
    uint32_t tfx,
    uint32_t cbp,
    uint32_t cpsm,
    uint32_t csm,
    uint32_t csa,
    uint32_t cld)
{
    return GS_SET_TEX0(tbp, tbw, psm, tw, th, tcc, tfx, cbp, cpsm, csm, csa, cld);
}
uint64_t tex1(
    uint32_t lcm,
    uint32_t mxl,
    uint32_t mmag,
    uint32_t mmin,
    uint32_t mtba,
    uint32_t l,
    uint32_t k)
{
    return GS_SET_TEX1(lcm, mxl, mmag, mmin, mtba, l, k);
}
uint64_t clamp(
    uint32_t wms,
    uint32_t wmt,
    uint32_t minu,
    uint32_t maxu,
    uint32_t minv,
    uint32_t maxv)
{
    return GS_SET_CLAMP(wms, wmt, minu, maxu, minv, maxv);
}
uint64_t texa(
    uint32_t ta0,
    uint32_t aem,
    uint32_t ta1)
{
    return GS_SET_TEXA(ta0, aem, ta1);
}
uint64_t bitbltbuf(
    uint32_t sbp,
    uint32_t sbw,
    uint32_t spsm,
    uint32_t dbp,
    uint32_t dbw,
    uint32_t dpsm)
{
    return GS_SET_BITBLTBUF(sbp, sbw, spsm, dbp, dbw, dpsm);
}
uint64_t trxpos(
    uint32_t ssax,
    uint32_t ssay,
    uint32_t dsax,
    uint32_t dsay,
    uint32_t dir)
{
    return GS_SET_TRXPOS(ssax, ssay, dsax, dsay, dir);
}
uint64_t trxreg(
    uint32_t width,
    uint32_t height)
{
    return GS_SET_TRXREG(width, height);
}
uint64_t trxdir(uint32_t dir) { return GS_SET_TRXDIR(dir); }
uint64_t st(
    uint32_t sBits,
    uint32_t tBits)
{
    return GS_SET_ST(sBits, tBits);
}
uint64_t uv(
    uint32_t u,
    uint32_t v)
{
    return GS_SET_UV(u, v);
}
uint64_t pmode(
    uint32_t en1,
    uint32_t en2,
    uint32_t mmod,
    uint32_t amod,
    uint32_t slbg,
    uint32_t alp)
{
    return GS_SET_PMODE(en1, en2, mmod, amod, slbg, alp);
}
uint64_t smode2(
    uint32_t interlace,
    uint32_t ffmd,
    uint32_t dpms)
{
    return GS_SET_SMODE2(interlace, ffmd, dpms);
}
uint64_t dispfb(
    uint32_t fbp,
    uint32_t fbw,
    uint32_t psm,
    uint32_t dbx,
    uint32_t dby)
{
    return GS_SET_DISPFB(fbp, fbw, psm, dbx, dby);
}
uint64_t display(
    uint32_t dx,
    uint32_t dy,
    uint32_t magh,
    uint32_t magv,
    uint32_t dw,
    uint32_t dh)
{
    return GS_SET_DISPLAY(dx, dy, magh, magv, dw, dh);
}
uint64_t bgcolor(
    uint32_t r,
    uint32_t g,
    uint32_t b)
{
    return GS_SET_BGCOLOR(r, g, b);
}
uint64_t gifTag(
    uint32_t nloop,
    uint32_t eop,
    uint32_t pre,
    uint32_t prim,
    uint32_t flg,
    uint32_t nreg)
{
    return GIF_SET_TAG(nloop, eop, pre, prim, flg, nreg);
}
uint32_t vifCode(
    uint32_t imm,
    uint32_t num,
    uint32_t cmd,
    uint32_t irq)
{
    return VIF_CODE(imm, num, cmd, irq);
}
uint32_t vifUnpackCmd(
    uint32_t m,
    uint32_t vn,
    uint32_t vl)
{
    return VIF_CMD_UNPACK(m, vn, vl);
}
uint32_t vifCmdMscalf() { return VIF_CMD_MSCALF; }
uint32_t vifCmdMpg() { return VIF_CMD_MPG; }
uint32_t vifCmdDirect() { return VIF_CMD_DIRECT; }
uint32_t vifCmdStcycl() { return VIF_CMD_STCYCL; }
uint32_t vifCmdFlush() { return VIF_CMD_FLUSH; }
uint64_t dmaTag(
    uint32_t qwc,
    uint32_t pce,
    uint32_t id,
    uint32_t irq,
    uint32_t addr,
    uint32_t spr)
{
    return DMATAG(qwc, pce, id, irq, addr, spr);
}
uint32_t dmaIdRefe() { return DMA_TAG_REFE; }
uint32_t dmaIdCnt() { return DMA_TAG_CNT; }
uint32_t dmaIdRef() { return DMA_TAG_REF; }
uintptr_t gsRegCsr() { return (uintptr_t)GS_REG_CSR; }
uintptr_t gsRegPmode() { return (uintptr_t)GS_REG_PMODE; }

} // namespace ref
