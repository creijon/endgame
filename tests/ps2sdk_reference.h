// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// The ps2sdk macros, wrapped in functions so the host test can compare the framework's encoders
// against an independent reading of the manuals. Compiled with -D_EE because tamtypes.h insists.

#pragma once

#include <cstdint>

namespace ref {

uint64_t frame(
    uint32_t fbp,
    uint32_t fbw,
    uint32_t psm,
    uint32_t fbmsk);
uint64_t zbuf(
    uint32_t zbp,
    uint32_t psm,
    uint32_t zmsk);
uint64_t xyoffset(
    uint32_t x,
    uint32_t y);
uint64_t scissor(
    uint32_t x0,
    uint32_t x1,
    uint32_t y0,
    uint32_t y1);
uint64_t test(
    uint32_t ate,
    uint32_t atst,
    uint32_t aref,
    uint32_t afail,
    uint32_t date,
    uint32_t datm,
    uint32_t zte,
    uint32_t ztst);
uint64_t prim(
    uint32_t prim,
    uint32_t iip,
    uint32_t tme,
    uint32_t fge,
    uint32_t abe,
    uint32_t aa1,
    uint32_t fst,
    uint32_t ctxt,
    uint32_t fix);
uint64_t rgbaq(
    uint32_t r,
    uint32_t g,
    uint32_t b,
    uint32_t a,
    uint32_t qBits);
uint64_t xyz(
    uint32_t x,
    uint32_t y,
    uint32_t z);
uint64_t prmodecont(uint32_t ctrl);
uint64_t pmode(
    uint32_t en1,
    uint32_t en2,
    uint32_t mmod,
    uint32_t amod,
    uint32_t slbg,
    uint32_t alp);
uint64_t smode2(
    uint32_t interlace,
    uint32_t ffmd,
    uint32_t dpms);
uint64_t dispfb(
    uint32_t fbp,
    uint32_t fbw,
    uint32_t psm,
    uint32_t dbx,
    uint32_t dby);
uint64_t display(
    uint32_t dx,
    uint32_t dy,
    uint32_t magh,
    uint32_t magv,
    uint32_t dw,
    uint32_t dh);
uint64_t bgcolor(
    uint32_t r,
    uint32_t g,
    uint32_t b);
uint64_t gifTag(
    uint32_t nloop,
    uint32_t eop,
    uint32_t pre,
    uint32_t prim,
    uint32_t flg,
    uint32_t nreg);
uint32_t vifCode(
    uint32_t imm,
    uint32_t num,
    uint32_t cmd,
    uint32_t irq);
uint32_t vifUnpackCmd(
    uint32_t m,
    uint32_t vn,
    uint32_t vl);
uint32_t vifCmdMscalf();
uint32_t vifCmdMpg();
uint32_t vifCmdDirect();
uint32_t vifCmdStcycl();
uint32_t vifCmdFlush();
uint64_t dmaTag(
    uint32_t qwc,
    uint32_t pce,
    uint32_t id,
    uint32_t irq,
    uint32_t addr,
    uint32_t spr);
uint32_t dmaIdRefe();
uint32_t dmaIdCnt();
uint32_t dmaIdRef();
uintptr_t gsRegCsr();
uintptr_t gsRegPmode();

} // namespace ref
